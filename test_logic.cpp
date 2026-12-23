// Desktop test harness: executes the actual sketch with simulated time/GPIO.
// This is not an ESP8266 simulator or hardware timing validation.
#include <cassert>
#include <cmath>
#include <iostream>
#include <cstdint>
#include "Arduino.h"

static uint64_t timeUs = 0;
static int pins[17]{};
static void (*callback)() = nullptr;
static bool irq = true;
static unsigned ledWrites = 0, triggerRises = 0;
uint32_t millis() { return uint32_t(timeUs / 1000); }
uint32_t micros() { return uint32_t(timeUs); }
void pinMode(uint8_t, int) {}
void digitalWrite(uint8_t pin, int value) {
  if (pin == LED_BUILTIN) ++ledWrites;
  if (pin == D5 && value == HIGH && pins[pin] == LOW) ++triggerRises;
  pins[pin] = value;
}
int digitalRead(uint8_t pin) { return pins[pin]; }
int digitalPinToInterrupt(uint8_t pin) { return pin; }
void attachInterrupt(int pin, void (*fn)(), int mode) {
  assert(pin == D6 && mode == CHANGE); callback = fn;
}
void noInterrupts() { irq = false; }
void interrupts() { irq = true; }
void yield() {}

#include "../Smart_Dustbin_Level2/Smart_Dustbin_Level2.ino"

void at(uint64_t t) { timeUs = t; loop(); }
void edge(uint64_t t, int level) {
  timeUs = t; pins[D6] = level; assert(irq && callback); callback();
}
void sample(uint64_t start, uint32_t pulseWidth) {
  at(start);
  assert(state == TRIGGER_HIGH && pins[D5] == HIGH);
  at(start + 9); assert(pins[D5] == HIGH);
  at(start + 10); assert(state == WAIT_ECHO && pins[D5] == LOW);
  edge(start + 200, HIGH);
  edge(start + 200 + pulseWidth, LOW);
  at(start + 201 + pulseWidth);
  assert(state == IDLE);
}

int main() {
  setup();
  ledWrites = 0;
  at(100000); at(200000); at(300000); at(400000);
  assert(ledWrites == 4 && triggerRises == 0);

  sample(500000, 933); // approx. 16 cm
  assert(measurementValid && !binFull && fillPercent < 1);
  assert(ledWrites == 5 && triggerRises == 1);

  for (uint64_t t = 600000; t < 1000000; t += 100000) at(t);
  sample(1000000, 233); // approx. 4 cm
  assert(measurementValid && binFull && fillPercent >= 85);
  at(1100000); assert(pins[LED_BUILTIN] == LOW);
  at(1200000); assert(pins[LED_BUILTIN] == HIGH);
  at(1300000); at(1400000);

  // No Echo: timeout without preventing the scheduler from running.
  at(1500000); at(1500010);
  assert(state == WAIT_ECHO);
  at(1530009); assert(state == WAIT_ECHO);
  at(1530010); assert(state == IDLE && !measurementValid && !binFull);
  at(1600000); assert(pins[LED_BUILTIN] == HIGH);

  at(1700000); at(1800000); at(1900000);
  sample(2000000, 525); // approx. 9 cm; recovery after timeout
  assert(measurementValid && !binFull && fabs(fillPercent - 50) < 1);
  assert(triggerRises == 4 && ledWrites == 20);

  // Scheduler arithmetic across uint32_t rollover.
  uint32_t last = 0xFFFFFFF0u;
  assert(!periodDue(5u, last, 30u));
  assert(periodDue(14u, last, 30u) && last == 14u);
  assert(periodDue(114u, last, 30u) && last == 104u);

  // Echo pulse crossing micros() rollover.
  captureArmed = true; sawRise = false; echoReady = false;
  edge(0xFFFFFFF0ull, HIGH); edge(0x100000064ull, LOW);
  assert(echoReady && echoWidthUs == 116);

  // A falling edge without a rising edge cannot produce a result.
  captureArmed = true; sawRise = false; echoReady = false;
  edge(0x100000100ull, LOW);
  assert(!echoReady);

  // Glitch / out-of-range measurement rejected.
  processEcho(30);
  assert(!measurementValid && !binFull);
  processEcho(30000);
  assert(!measurementValid && !binFull);

  std::cout << "PASS: periodic tasks, trigger timing, both Echo edges, "
               "fill threshold, LED blinking, timeout/recovery, "
               "rollover, and invalid pulse handling.\n";
}
