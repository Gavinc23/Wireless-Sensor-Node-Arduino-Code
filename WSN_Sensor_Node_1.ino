#include <SoftwareSerial.h>

// initialization for main DC/DC charging operation
int PWM_PIN = 3;
const int charging_resistance = 13.2;
const float deadband = 0.1;
float target_voltage_drop = 2.0;
const float trickle_voltage_drop = 0.132;

// initialization for temp reading
float T0 = 273.15 + 25;
float B  = 3434;
int VCC  = 5;
int R0   = 10000;

// initialization for bluetooth
SoftwareSerial myBluetooth(10, 11); // Rx, TX

// initialization for circuit mode
bool power_save = false;

// initialize various functions for power saving mode
#define wdt_reset() asm volatile("wdr")
#define _BV(x) (1 << (x))

// Sleep mode control for ATmega328P
#define set_sleep_mode()     SMCR = (1 << SM1)
#define sleep_enable()       SMCR |= (1 << SE)
#define sleep_disable()      SMCR &= ~(1 << SE)
#define sleep_cpu()          asm volatile("sleep")

// Power reduction for ATmega328P
#define power_all_disable()  (PRR = 0xEF)
#define power_all_enable()   (PRR = 0x00)

// Watchdog timer interrupt
ISR(WDT_vect) {}

// Disable watchdog timer safely
void wdt_disable() {
  MCUSR = 0;
  WDTCSR |= (1 << WDCE) | (1 << WDE); // Enable configuration mode
  WDTCSR = 0x00; // Disable WDT
}

// Setup watchdog for 8 seconds in interrupt mode
void resetWatchdog() {
  MCUSR = 0;
  WDTCSR = (1 << WDCE) | (1 << WDE); // Enable configuration mode
  WDTCSR = (1 << WDIE) | (1 << WDP3); // Interrupt 4s
  wdt_reset();
}

// Prepare for low power mode
void prepareForSleep() {
  pinMode(10, INPUT);        // RX
  pinMode(11, INPUT);        // TX
  digitalWrite(10, LOW);     // Disable pull-up
  digitalWrite(11, LOW);     // Disable pull-up

  // Pull down all unused analog inputs to prevent floating
  for (int pin = A0; pin <= A5; pin++) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }

  // Pull down all *unused* digital pins (not 3, 10, or 11)
  for (uint8_t pin = 0; pin <= 13; pin++) {
    if (pin != 3 && pin != 10 && pin != 11 && pin != 2) {
      pinMode(pin, OUTPUT);
      digitalWrite(pin, LOW);  // Pull-down via output low
    }
  }

  // PWM off
  pinMode(PWM_PIN, OUTPUT);
  digitalWrite(PWM_PIN, LOW);
  pinMode(2, OUTPUT);
  digitalWrite(2, HIGH);  // turn off bluetooth
  //ADCSRA &= ~_BV(ADEN);

  // Stop Timer2
  TCCR2A = 0;
  TCCR2B = 0;

  // Disable peripherals to save power
  power_all_disable();
}

// Restore peripherals and timers after sleep
void restoreAfterSleep() {
  //ADCSRA |= _BV(ADEN);    // Re-enable ADC
  power_all_enable();   // Re-enable peripherals

  pinMode(10, INPUT);         // RX (can re-init SoftwareSerial after)
  pinMode(11, OUTPUT);        // TX
  digitalWrite(11, LOW);      // Pull low just in case

  // Restore pin modes for used analog inputs
  pinMode(A0, INPUT);  // Voltage divider
  pinMode(A1, INPUT);  // Voltage divider
  pinMode(A3, INPUT);  // Direct input
  pinMode(A5, INPUT);  // Thermistor

  // Re-init Timer2
  TCCR2A = 0b00100011;
  TCCR2B = 0b00000001;

  OCR2B = 102; // Starting duty cycle
  pinMode(PWM_PIN, OUTPUT);
  pinMode(2, OUTPUT);
  digitalWrite(2, LOW);  // Bluetooth module powered
}

void goToSleep32() {
  prepareForSleep();
  for (int i = 0; i < 7; i++) {  // 4 * 8s = ~32s
    set_sleep_mode();
    noInterrupts();
    resetWatchdog();
    sleep_enable();
    interrupts();        // Enable interrupts before sleeping
    sleep_cpu();         // Enter sleep
    sleep_disable();     // Wake up
  }
  restoreAfterSleep();
}

void setup() {
  myBluetooth.begin(9600);
  pinMode(PWM_PIN, OUTPUT);
  pinMode(2, OUTPUT);
  digitalWrite(2, LOW); // Bluetooth module powered
  wdt_disable();
  //ADCSRA |= _BV(ADEN); // enable ADC

  // This register sets the PWM mode to FAST PWM and the compare-match settings (non-inverting mode)
  TCCR2A = 0b00100011;
  // This sets the prescaler to 1, such that we get a 62.5kHz PWM waveform
  TCCR2B = 0b00000001;
  // OCR0B measures when to turn the PWM to LOW out of 255 (256-step resolution)
  OCR2B = 102; // starting duty cycle at 40%
  delay(5000);
}

void loop() {
  // take data readings
  float DCDC_voltage_raw = analogRead(A0);
  float Battery_voltage_raw = analogRead(A1);
  float Input_voltage_raw = analogRead(A3);
  float Thermistor_voltage_raw = analogRead(A5);
  delay(50);

  // convert data into usable values
  float DCDC_voltage = (DCDC_voltage_raw / 1023.0) * 5 * 3.18471;
  float Battery_voltage = (Battery_voltage_raw / 1023.0) * 5 * 3.20718;
  float Input_voltage = (Input_voltage_raw / 1023.0) * 5;
  float Thermistor_voltage = (Thermistor_voltage_raw / 1023) * 5;

  // convert temp voltage into actual temp data
  float VR = VCC - 0.05 - Thermistor_voltage;      // voltage across resistor
  float RT = (R0 * Thermistor_voltage) / VR;       // value of thermistor resistance

  float temp = 1 / ((1 / T0) + (log(RT / R0) / B)); // find temp in Kelvin
  temp = temp - 273.15;                             // convert to Celsius
  temp = temp * 9 / 5 + 32;                         // convert to Fahrenheit

  // condition to turn power save on
  power_save = (Input_voltage < 3);

  if (power_save) {
    goToSleep32();
    delay(50);
    myBluetooth.print("Temperature: ");
    myBluetooth.print(temp);
    myBluetooth.println(" degrees Fahrenheit");
  }
  else if (Input_voltage > 3.5) {
    // turn on PWM timer
    // set PWM register correctly
    // Timer0 is used for delay() so be careful
    OCR2B = constrain(OCR2B, 100, 200);
    if ((DCDC_voltage - Battery_voltage) < (target_voltage_drop - deadband)) {
      OCR2B++;
    }
    else if ((DCDC_voltage - Battery_voltage) > (target_voltage_drop)) {
      OCR2B--;
    }
    if (Battery_voltage > 10.5) {
      target_voltage_drop = trickle_voltage_drop; // 10mA trickle
    }
    myBluetooth.print("Temperature: ");
    myBluetooth.print(temp);
    myBluetooth.println(" degrees Fahrenheit");
  }
  delay(100);
}
