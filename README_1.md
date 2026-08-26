# Solar-Powered Wireless Sensor Node

A self-sustaining wireless temperature sensor node built around an ATmega328P. It runs off a small solar panel, manages its own battery charging, and transmits live temperature readings over Bluetooth, all while dynamically switching into a low-power mode whenever there's no sunlight, so it can run indefinitely without maintenance.

Built as an Electrical and Computer Engineering integrated design project at Virginia Tech.

**Co-authored with Brendan Hoey** — Brendan led the power regulation subsystem (DC/DC converter, battery charging feedback loop) and I led the sensing/communication subsystem (thermistor readings, Bluetooth, power-saving mode). Full design and verification details are in our [final report](./Final_Report.pdf).

## What it does

The system has two operating modes, and switches between them automatically based on whether the solar panel is producing power:

- **Charging mode** — while the sun is out, a boost converter charges a 9V NiMH battery from a 4-5V solar panel. A negative feedback loop dynamically adjusts the converter's PWM duty cycle to hold a constant 2V drop above the battery voltage for fast, efficient constant-current charging, then drops to a 0.1V trickle drop once the battery's nearly full. While all this is happening, the node keeps reading and transmitting temperature data.
- **Power-saving mode** — once the solar panel stops providing power, the microcontroller shuts down almost everything and wakes up roughly every 30 seconds just long enough to sample the thermistor and send one Bluetooth reading, then goes back to sleep. This is what lets the node survive extended periods with no sun instead of just draining the battery.

Temperature data streams out over Bluetooth (HC-05 module) via `SoftwareSerial`, and can be read on any Bluetooth serial terminal.

## Results

The project's spec was to survive at least 5 days on a single 150mAh charge with no solar input. Measured performance beat that target by a wide margin:

- DC/DC converter output ripple: 0.687% (spec was under 1%)
- Peak power efficiency: ~91% (spec was above 80%)
- Measured current draw in power-saving mode: 318µA between transmissions
- Estimated runtime on one 150mAh charge with no sun: **~11.4 days**, more than double the 5-day requirement

Full waveform captures, efficiency curves, and charge/discharge data verifying these numbers are in the report.

## Hardware

- **Microcontroller:** ATmega328P, standalone configuration (no full Arduino board — just the bare-essentials circuit: 16MHz crystal, decoupling caps, pull-up resistor on reset)
- **Power input:** 4-5V solar panel
- **Storage:** 9V, 280mAh NiMH battery
- **Charging:** Boost converter (gapped inductor + Schottky diode) with PWM-controlled duty cycle
- **Sensing:** Thermistor (10kΩ, B-constant 3434) for temperature, plus voltage-divider taps on the solar panel, DC/DC output, and battery lines
- **Communication:** HC-05 Bluetooth module over `SoftwareSerial` (digital pins 10/11)
- **Power gating:** A small CMOS inverter (controlled from digital pin 2) cuts power to the Bluetooth module and thermistor while asleep, since the HC-05 alone draws ~30mA if left powered

See `Final_Report.pdf` for the full system block diagram and both subsystem schematics.

## Code

`WSN_Sensor_Node.ino` is the full firmware. At a high level, `loop()` samples all four analog inputs (DC/DC output, battery, solar input, thermistor), converts the thermistor voltage to a temperature, then branches:

- If input voltage is too low, it calls `goToSleep32()`, which uses the ATmega328P's watchdog timer and power-reduction register to sleep in ~4-second increments (looped to ~28-32s total) with everything but the essentials powered down.
- Otherwise, it runs the charging feedback loop, nudging the PWM duty cycle (`OCR2B`) up or down each pass to hold the target voltage drop across the boost converter, and switches to trickle-charge mode once the battery crosses 10.5V.

Known rough edge: `charging_resistance` is declared but never actually used in the control logic — left over from an earlier version of the feedback loop, safe to remove.

## What we'd do differently

Straight from our own conclusion: we'd build an actual GUI instead of reading raw data off a serial terminal, and we'd switch the charge-termination method to detect the small voltage dip a NiMH battery shows when it hits full capacity, which is a more reliable signal than the fixed voltage threshold we used here.
