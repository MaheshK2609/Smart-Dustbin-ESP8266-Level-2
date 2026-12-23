#pragma once
#include <cstdint>
#define IRAM_ATTR
constexpr uint8_t D5 = 14, D6 = 12, LED_BUILTIN = 2;
constexpr int LOW = 0, HIGH = 1, INPUT = 0, OUTPUT = 1, CHANGE = 3;
uint32_t millis();
uint32_t micros();
void pinMode(uint8_t, int);
void digitalWrite(uint8_t, int);
int digitalRead(uint8_t);
int digitalPinToInterrupt(uint8_t);
void attachInterrupt(int, void (*)(), int);
void noInterrupts();
void interrupts();
void yield();
