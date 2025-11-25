## 🚴 AVR Speedometer & Tachometer (Input Capture Timer Project)

This repository contains C code for an **AVR Microcontroller** (typically ATmega328P or similar) designed to implement a high-precision digital speedometer and tachometer (RPM counter). It uses the **Input Capture Unit (ICU)** of Timer 1 to accurately measure the period between pulses from a wheel speed sensor, and Timer 2 to detect a zero-speed condition (timeout). The results are calculated in real-time and displayed on an LCD.

### ⚙️ Core Functionality

* **Period Measurement:** Utilizes **Timer 1 (16-bit)** in Input Capture mode on pin **PD6 (ICP1)** to measure the duration between successive wheel pulses. This allows for precise calculation of speed and RPM.
* **Real-time Calculation:** Converts the measured time period (in Timer 1 ticks) into **Speed ($\text{km/h}$)** and **RPM** using defined physical constants (wheel circumference, pulses per revolution).
* **Zero-Speed Detection:** Uses **Timer 2 (8-bit)** to implement a **1.0-second timeout**. If no pulse is received within this period, the speed and RPM are automatically reset to zero.
* **Noise Filtering:** Includes a software filter (`MIN_PERIOD_TICKS`) within the Timer 1 Interrupt Service Routine (ISR) to reject short, spurious pulses caused by sensor noise or electrical interference.
* **LCD Output:** Formats the calculated float values into strings and displays them clearly on an external LCD (requires an included `lcd.h` library).

---

### 📋 Technical Configuration

The code is highly dependent on precise hardware configuration constants:

| Parameter | Value | Description |
| :--- | :--- | :--- |
| **Microcontroller Clock** | $16 \text{ MHz}$ (`F_CPU`) | Defines the base clock for all timer operations. |
| **Input Pin** | **PD6 (ICP1)** | The pin connected to the external speed sensor. A pull-up resistor is enabled. |
| **Timer 1 Prescaler** | 256 | Sets the Timer 1 clock frequency to $62500 \text{ Hz}$. |
| **Timer 2 Prescaler** | 1024 | Sets the Timer 2 clock frequency to $15625 \text{ Hz}$. |
| **Timeout Threshold** | 15625 ticks | Corresponds precisely to $1.0$ second on Timer 2. |

### 📐 Physical Constants

These values must be updated to match the physical properties of the application (e.g., bicycle, motorcycle, vehicle) for accurate results.

| Constant | Value | Description |
| :--- | :--- | :--- |
| **`WHEEL_CIRC_M`** | $1.257\text{f}$ | **Wheel circumference in meters** (e.g., $1257 \text{ mm}$). |
| **`PULSES_PER_REV`** | $1.0\text{f}$ | Number of sensor triggers **per wheel revolution** (e.g., number of magnets). |
| **`KMPH_CONVERSION`** | $3.6\text{f}$ | Conversion factor from $\text{m/s}$ to $\text{km/h}$. |

