#define F_CPU               16000000UL // 16 MHz Clock Speed

#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdlib.h>     // For itoa
#include <stdio.h>      // For snprintf
#include "lcd.h"        // External LCD library

// --- CRITICAL APPLICATION CONFIGURATION CONSTANTS (Physical Parameters) ---
// Physical constants used for precise speed calculation
#define PULSES_PER_REV      1.0f      // Pulses Per wheel Revolution. (1 magnet = 1.0f)
#define WHEEL_CIRC_M        1.257f    // Wheel circumference in meters (1257 mm)
#define KMPH_CONVERSION     3.6f      // Factor to convert m/s to km/h (m/s * 3600 / 1000 = m/s * 3.6)

// --- TIMER 1 (PERIOD MEASUREMENT - ICU) ---
// Timer 1 runs with Prescaler 256 (16 MHz / 256 = 62500 Hz).
// This ensures the 16-bit timer does not overflow during the 1.0s timeout period.
#define TIMER1_CLK_FREQ     62500.0f
#define PERIOD_MAX_TICKS    65535UL   // Max value for 16-bit Timer 1
#define MIN_PERIOD_TICKS    100       // Filter out noise pulses shorter than 100 ticks (0.0016s).
                                      // This prevents spurious high-speed readings from noise/bounce.

// --- TIMER 2 (TIMEOUT / ZERO SPEED DETECTION) ---
// Timer 2 clock = F_CPU / 1024 = 15625 Hz.
// Timeout set to 1.0 second: 15625 Hz * 1.0 s = 15625 ticks.
#define TIMEOUT_TICKS_T2    15625     // Ticks needed for 1.0 second @ 15625 Hz
volatile uint16_t timeout_counter = 0; // Counter for Timer 2 ticks (increments by 256 every interrupt)
volatile uint8_t timeout_flag = 0;     // Flag set on 1.0s timeout

// --- Global Variables (Volatile) ---
volatile uint16_t period_ticks = 0;        // Calculated period in Timer 1 ticks (time between two pulses)
volatile uint16_t last_capture = 0;        // Stores the ICR1 value from the previous pulse capture
volatile uint8_t new_pulse_flag = 0;       // Flag set by Timer 1 Capture ISR to trigger calculation

volatile float rpm = 0.0f;
volatile float speed_kmph = 0.0f;

// --- Strings to hold the formatted results for the display ---
#define MAX_STR_LEN         10
char rpm_str[MAX_STR_LEN] = "0";
char speed_whole_str[MAX_STR_LEN] = "0";
char speed_frac_str[MAX_STR_LEN] = "00";

// --- Function Prototypes ---
void timer1_init_input_capture(void);
void timer2_init_timeout(void);
void calculate_speed(void);
void display_metrics(void);


/**
 * @brief Initializes Timer 1 (16-bit) for Input Capture on PD6 (ICP1)
 * to measure the period between falling edges.
 */
void timer1_init_input_capture(void)
{
    // 1. Configure PD6 (ICP1) as Input
    DDRD &= ~(1 << DDD6);
    PORTD |= (1 << PORTD6); // Enable Pull-up resistor

    // 2. Set Timer 1 to Normal Mode (WGM13:0 = 0000)
    TCCR1A = 0;

    // 3. Configure Input Capture Unit (ICU):
    //    - ICES1=0: Capture on Falling Edge (Trigger on falling edge)
    //    - ICNC1=1: Enable Noise Canceler (Recommended for external signals)
    TCCR1B = (1 << ICNC1);

    // 4. Set Prescaler to 256 (CS12=1, CS11=0, CS10=0). This sets the max measurable period to ~1.048s.
    TCCR1B |= (1 << CS12);

    // 5. Initialize Timer 1 count to zero
    TCNT1 = 0;

    // 6. Enable Timer 1 Input Capture Interrupt
    TIMSK |= (1 << TICIE1);
}

/**
 * @brief Initializes Timer 2 (8-bit) in CTC mode for a 1.0 second timeout period.
 * This is used to detect zero speed when no pulses are received.
 */
void timer2_init_timeout(void)
{
    // 1. Configure for CTC mode
    TCCR2 = (1 << WGM21);

    // 2. Set compare match value (Max for 8-bit timer to minimize interrupts before timeout)
    OCR2 = 255;

    // 3. Set prescaler to 1024
    TCCR2 |= (1 << CS22) | (1 << CS21) | (1 << CS20);

    // 4. Enable Output Compare Match Interrupt
    TIMSK |= (1 << OCIE2);
}


/**
 * @brief Calculates RPM and Speed based on the captured period (time between pulses).
 * Speed (m/s) = Circumference / Period (s)
 * Speed (km/h) = (Circumference / Period (s)) * 3.6
 */
void calculate_speed(void)
{
    // Atomically read the captured period
    cli();
    uint16_t ticks = period_ticks;
    sei();

    // Check if the period is valid
    if (ticks > 0)
    {
        // 1. Calculate Period in Seconds: Period_s = Ticks / F_CPU
        float period_s = (float)ticks / TIMER1_CLK_FREQ;

        // 2. Calculate Speed (km/h): V = (Circumference / Period_s) * 3.6
        speed_kmph = (WHEEL_CIRC_M / period_s) * KMPH_CONVERSION;

        // 3. Calculate RPM: RPS = 1 / Period_s. RPM = RPS * 60
        // RPM = (1 / (Period_s * PULSES_PER_REV)) * 60
        rpm = (1.0f / (period_s * PULSES_PER_REV)) * 60.0f;
    }
    else
    {
        rpm = 0.0f;
        speed_kmph = 0.0f;
    }

    // Reset Timer 2 timeout counter to zero after a pulse is successfully received and processed.
    timeout_counter = 0;
}

/**
 * @brief Converts the calculated float values into strings and updates the LCD.
 */
void display_metrics(void)
{
    // --- 1. Process RPM ---
    // Round to the nearest whole number
    uint32_t rpm_int = (uint32_t)(rpm + 0.5f);
    itoa(rpm_int, rpm_str, 10);

    // --- 2. Process Speed (Scaled integer conversion for 2 decimal places) ---
    // Scale by 100, then round: (e.g., 5.123 -> 512.3 -> 512)
    uint32_t speed_scaled = (uint32_t)(speed_kmph * 100.0f + 0.5f);
    uint32_t speed_whole = speed_scaled / 100;
    uint32_t speed_frac = speed_scaled % 100;

    itoa(speed_whole, speed_whole_str, 10);

    // Handle fractional leading zero padding (e.g., 0.05 km/h)
    snprintf(speed_frac_str, MAX_STR_LEN, "%02lu", speed_frac);

    LCD_clearScreen();
    LCD_displayStringRowColumn(0,0,"RPM:");
    LCD_displayStringRowColumn(0,5,rpm_str);
    LCD_displayStringRowColumn(1,0,"SPD:");
    LCD_displayStringRowColumn(1,5,speed_whole_str);
    LCD_displayStringRowColumn(1,7,".");
    LCD_displayStringRowColumn(1,8,speed_frac_str);
}


// --- ISR: Timer 1 Input Capture (Period Measurement) ---
ISR(TIMER1_CAPT_vect)
{
    // 1. Get the current capture time (stored automatically in ICR1)
    uint16_t current_capture = ICR1;

    // Check if this is the second or subsequent capture (i.e., we have a period to calculate)
    if (last_capture != 0)
    {
        // 2. Calculate the period (difference between current and last capture).
        // Standard 16-bit subtraction handles timer overflow gracefully since the
        // prescaler ensures the period is less than the max timer value (65535 ticks).
        uint16_t measured_period = current_capture - last_capture;

        // 3. IMPLEMENT NOISE FILTERING: Check if the measured period is long enough to be a real pulse.
        if (measured_period >= MIN_PERIOD_TICKS)
        {
            period_ticks = measured_period;

            // Signal the main loop to recalculate speed
            new_pulse_flag = 1;

            // Store the current capture only if it was a valid pulse
            last_capture = current_capture;

            // 4. Reset Timer 2 timeout counter (we just got a valid pulse)
            timeout_counter = 0;
        }
        // If the period is less than MIN_PERIOD_TICKS, it's considered noise.
        // We do *not* update last_capture or set new_pulse_flag, thus rejecting the noise.
    } else {
        // This is the first pulse (no period to calculate yet), so just store the capture
        last_capture = current_capture;

        // Reset Timer 2 timeout counter for the first time
        timeout_counter = 0;
    }
}


// --- ISR: Timer 2 Output Compare Match (Timeout/Zero Speed) ---
// This runs approximately every 16.32 ms.
ISR(TIMER2_COMP_vect)
{
    // Increment the timeout counter by (OCR2 + 1) ticks (which is 256)
    timeout_counter += (OCR2 + 1);

    // If the timeout threshold (15625 ticks = 1.0 second) is reached, signal zero speed
    if (timeout_counter >= TIMEOUT_TICKS_T2)
    {
        // Only set the flag if the speed is not already zero
        if (speed_kmph > 0.0f) {
            timeout_flag = 1;
        }

        // Keep the counter reset so the flag is only triggered once per timeout period
        // if speed > 0
        timeout_counter = TIMEOUT_TICKS_T2;
    }
}


int main(void)
{
    // Initialization (Requires an external lcd.h and its implementations)
    LCD_init();

    // Initialize Timer 1 for ICU period measurement (PD6)
    timer1_init_input_capture();

    // Initialize Timer 2 for zero speed timeout detection
    timer2_init_timeout();

    LCD_clearScreen();
    LCD_displayStringRowColumn(0,0,"Speedometer Ready");
    LCD_displayStringRowColumn(1,0,"ICU on PD6");

    // Enable global interrupts
    sei();

    // --- Main Loop: Non-blocking execution ---
    while (1)
    {
        // 1. Check for a new pulse measurement
        if (new_pulse_flag)
        {
            new_pulse_flag = 0;

            // Calculate speed and RPM based on the captured period
            calculate_speed();

            // Update display
            display_metrics();
        }

        // 2. Check for timeout (zero speed)
        if (timeout_flag)
        {
            timeout_flag = 0;

            // Set speed to zero
            rpm = 0.0f;
            speed_kmph = 0.0f;
            period_ticks = 0;
            last_capture = 0; // Reset last capture time as well

            // Update display with zeros
            display_metrics();
        }
    }

    return 0;
}
