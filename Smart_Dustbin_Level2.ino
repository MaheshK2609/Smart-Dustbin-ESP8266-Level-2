/*
 * Smart Dustbin | Level 2: timers and non-blocking code
 * Board: NodeMCU ESP8266 (ESP-12E)
 * HC-SR04: trigger D5, echo D6 (3.3 V-safe divider).
 * No polling for an Echo pulse, busy waiting, or blocking delay calls.
 */
#include <Arduino.h>

constexpr uint8_t TRIG_PIN = D5; // GPIO14
constexpr uint8_t ECHO_PIN = D6; // GPIO12
constexpr uint8_t LED_PIN = LED_BUILTIN; // Active LOW

constexpr uint32_t SENSOR_PERIOD_MS = 500;
constexpr uint32_t LED_PERIOD_MS = 100;
constexpr uint32_t TRIGGER_HIGH_US = 10;
constexpr uint32_t ECHO_TIMEOUT_US = 30000;

constexpr float EMPTY_DISTANCE_CM = 16.0f;
constexpr float FULL_DISTANCE_CM = 2.0f;
constexpr float MIN_SENSOR_DISTANCE_CM = 2.0f;
constexpr float FULL_THRESHOLD = 85.0f;

enum MeasurementState { IDLE, TRIGGER_HIGH, WAIT_ECHO };
MeasurementState state = IDLE;

uint32_t sensorTick = 0;
uint32_t ledTick = 0;
uint32_t triggerStarted = 0;
uint32_t echoWaitStarted = 0;

// Shared between interrupt and main loop.
volatile bool captureArmed = false;
volatile bool sawRise = false;
volatile bool echoReady = false;
volatile uint32_t riseUs = 0;
volatile uint32_t echoWidthUs = 0;
volatile uint32_t fallUs = 0;

// Used only by the main loop.
bool measurementValid = false;
bool binFull = false;
bool ledOn = false;
float distanceCm = 0.0f;
float fillPercent = 0.0f;

// Capture timestamps only; no floating point, printing, or waiting in ISR.
void IRAM_ATTR echoISR() {
  if (!captureArmed) return;

  const uint32_t now = micros();
  if (digitalRead(ECHO_PIN) == HIGH) {
    if (!sawRise) {
      riseUs = now;
      sawRise = true;
    }
  } else if (sawRise) {
    echoWidthUs = now - riseUs;
    fallUs = now;
    echoReady = true;
    captureArmed = false; // One pulse per trigger.
  }
}

// Rollover-safe periodic scheduler. Preserve phase and skip missed ticks.
bool periodDue(uint32_t now, uint32_t &last, uint32_t period) {
  const uint32_t elapsed = now - last;
  if (elapsed < period) return false;
  last += (elapsed / period) * period;
  return true;
}

void invalidateMeasurement() {
  measurementValid = false;
  binFull = false;
  distanceCm = 0.0f;
  fillPercent = 0.0f;
}

void processEcho(uint32_t duration) {
  const float cm = duration * 0.0343f / 2.0f;
  if (cm < MIN_SENSOR_DISTANCE_CM || cm > 400.0f) {
    // Below 2 cm is outside the HC-SR04 nominal measurement range.
    invalidateMeasurement();
    return;
  }

  distanceCm = cm;
  fillPercent = 100.0f * (EMPTY_DISTANCE_CM - cm) /
                (EMPTY_DISTANCE_CM - FULL_DISTANCE_CM);
  if (fillPercent < 0.0f) fillPercent = 0.0f;
  if (fillPercent > 100.0f) fillPercent = 100.0f;

  measurementValid = true;
  binFull = fillPercent >= FULL_THRESHOLD;
}

void startMeasurement() {
  noInterrupts();
  captureArmed = false;
  sawRise = false;
  echoReady = false;
  interrupts();

  digitalWrite(TRIG_PIN, HIGH);
  triggerStarted = micros();
  state = TRIGGER_HIGH;
}

// Call repeatedly. Each invocation does a small amount of work and returns.
void serviceMeasurement() {
  switch (state) {
    case IDLE:
      return;

    case TRIGGER_HIGH:
      if (uint32_t(micros() - triggerStarted) >= TRIGGER_HIGH_US) {
        // Arm before lowering Trigger so the first Echo edge is not missed.
        noInterrupts();
        echoWaitStarted = micros();
        captureArmed = true;
        digitalWrite(TRIG_PIN, LOW);
        interrupts();
        state = WAIT_ECHO;
      }
      return;

    case WAIT_ECHO: {
      bool received = false;
      bool finished = false;
      uint32_t duration = 0;

      // Snapshot related ISR variables atomically and disarm on completion.
      noInterrupts();
      if (echoReady) {
        duration = echoWidthUs;
        received = uint32_t(fallUs - echoWaitStarted) < ECHO_TIMEOUT_US;
        finished = true;
      } else if (uint32_t(micros() - echoWaitStarted) >= ECHO_TIMEOUT_US) {
        finished = true;
      }

      if (finished) {
        captureArmed = false;
        echoReady = false;
        sawRise = false;
      }
      interrupts();

      if (finished) {
        if (received) processEcho(duration);
        else invalidateMeasurement();
        state = IDLE;
      }
      return;
    }
  }
}

void updateLed() {
  // Full: blink every 100 ms (200 ms complete cycle).
  // Space available or invalid echo: LED off.
  ledOn = measurementValid && binFull ? !ledOn : false;
  digitalWrite(LED_PIN, ledOn ? LOW : HIGH);
}

void setup() {
  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  attachInterrupt(digitalPinToInterrupt(ECHO_PIN), echoISR, CHANGE);
  sensorTick = millis();
  ledTick = sensorTick;
}

void loop() {
  const uint32_t now = millis();

  serviceMeasurement();

  // Two independent periodic operations; no delay() or pulseIn().
  if (periodDue(now, sensorTick, SENSOR_PERIOD_MS) && state == IDLE) {
    startMeasurement();
  }
  if (periodDue(now, ledTick, LED_PERIOD_MS)) {
    updateLed();
  }

  // Defer background work during the short trigger pulse to reduce jitter.
  // Once waiting for Echo, yield normally to keep the ESP8266 responsive.
  if (state != TRIGGER_HIGH) yield();
}
