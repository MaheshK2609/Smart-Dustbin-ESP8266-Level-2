<img width="1200" height="850" alt="timing-diagram" src="https://github.com/user-attachments/assets/5c0b5987-3589-4204-ade1-5a434a1baa91" /># Smart Dustbin using ESP8266 | Level 2

**Embedded Systems & IoT: Timers and non-blocking code**

This project revises the Level 1 Smart Dustbin firmware to measure waste level without waiting for the ultrasonic Echo pulse. The NodeMCU ESP8266 starts an HC-SR04 measurement every 500 ms and updates the built-in LED every 100 ms. The LED blinks when a valid reading indicates that the bin is at least 85% full.

## What changed from Level 1?

| Level 1 | Level 2 |
| --- | --- |
| `pulseIn()` waits for an Echo pulse | GPIO `CHANGE` interrupt records rising and falling edges |
| Trigger pulse uses `delayMicroseconds()` | A state machine uses `micros()` to end the trigger pulse |
| Sensors sampled every 2.5 seconds | Ultrasonic measurement every 500 ms |
| LED changes when a new sample arrives | Independent LED task every 100 ms |
| DHT11 and local Wi-Fi dashboard | Removed to focus on non-blocking timing and GPIO interrupts |

Neither version uses a blocking `delay()` in the main loop, but the Level 1 ultrasonic and DHT11 functions still performed synchronous measurements. This version removes those blocking paths. It does not require Wi-Fi or extra libraries.

## Hardware and wiring

- NodeMCU ESP8266 (ESP-12E/ESP-12F development board)
- HC-SR04 ultrasonic sensor
- 2.2 kΩ and 3.3 kΩ resistors
- Regulated 5 V supply, USB cable, jumper wires and breadboard

![ESP8266 HC-SR04 wiring](<img width="1200" height="700" alt="wiring-diagram" src="https://github.com/user-attachments/assets/8f97a8eb-f122-4936-ac4a-64c0dea37446" />
)

| HC-SR04 pin | Connection |
| --- | --- |
| VCC | Regulated 5 V |
| TRIG | NodeMCU D5 (GPIO14) |
| ECHO | 2.2 kΩ to D6 (GPIO12), with 3.3 kΩ from D6 to GND |
| GND | Common GND |

Power the NodeMCU via USB and connect its GND to the sensor supply GND. The Echo voltage divider reduces a nominal 5 V pulse to about 3.0 V. Do not wire the HC-SR04 Echo directly to an ESP8266 GPIO. No external LED is needed; this sketch uses `LED_BUILTIN` (active LOW on the selected NodeMCU board).

## Timing and working principle

![Independent tasks and ultrasonic interrupt timing](<img width="1200" height="850" alt="timing-diagram" src="https://github.com/user-attachments/assets/86fca6f2-d8b5-4d98-9468-0e243454ca00" />
)

| Operation | Timing | Method |
| --- | --- | --- |
| Start distance measurement | Every 500 ms | `millis()` periodic scheduler |
| Update LED | Every 100 ms | Independent `millis()` scheduler |
| Trigger pulse | At least 10 µs | `micros()` state transition |
| Echo capture | Rising and falling edges | GPIO interrupt in IRAM |
| Missing or late Echo | 30 ms deadline | Non-blocking timeout |

The sensor state machine moves through three states:

1. **IDLE**: wait for the next 500 ms sensor tick (by returning to the main loop).
2. **TRIGGER_HIGH**: set Trigger high, record the start time, and return. On a later iteration, lower Trigger once at least 10 µs has elapsed.
3. **WAIT_ECHO**: check whether the ISR has captured both edges. If it has, calculate distance and return to IDLE. If 30 ms elapses without a complete valid-time Echo, invalidate the reading and return to IDLE.

The ISR only reads the Echo pin and stores timestamps and flags. It uses `IRAM_ATTR`, avoids printing, floating-point calculations, and delays. Shared ISR variables use `volatile`; the main loop briefly disables interrupts to copy/reset related values consistently. Distance and fill calculations occur outside the ISR.

Both periodic tasks use unsigned elapsed time, so normal 32-bit timer rollover is handled correctly. Updating deadlines by whole periods avoids cumulative drift, while missed ticks are skipped instead of running bursts of overdue tasks. The loop yields to the ESP8266 background tasks except during the short trigger pulse. This is cooperative scheduling, not hard real-time execution: actual timing can vary with interrupt latency and background activity. The timing diagram is illustrative, not a measured oscilloscope trace.

## Fill level and LED output

Distance (cm) = Echo width (µs) × 0.0343 / 2

Fill (%) = (empty distance − measured distance) / (empty distance − full distance) × 100

The default empty distance is 16 cm and full distance is 2 cm. Fill is clamped to 0–100%. The HC-SR04 nominal valid distance range is 2–400 cm; out-of-range or timed-out samples invalidate the result. Calibrate both distances for your bin, keeping the full distance at least 2 cm and lower than the empty distance.

- Valid fill below 85%: LED off.
- Valid fill at least 85%: LED toggles every 100 ms (a nominal 200 ms full blink cycle).
- Invalid measurement: LED off at the next LED update; no full-bin alert is asserted.

## How to run

1. Install Arduino IDE.
2. In Preferences, add this ESP8266 Boards Manager URL:
   `https://arduino.esp8266.com/stable/package_esp8266com_index.json`
3. In Boards Manager install **esp8266 by ESP8266 Community** (3.x). Select **NodeMCU 1.0 (ESP-12E Module)**.
4. Open `Smart_Dustbin_Level2/Smart_Dustbin_Level2.ino`.
5. Connect the circuit according to the wiring diagram. Measure the empty-bin distance and adjust the calibration constants if necessary.
6. Connect the USB cable, select the board's port, click Verify, and Upload.
7. Hold a flat target below the sensor. Move it closer and farther away to test the LED response.

No third-party sensor library or Wi-Fi connection is needed.

## Verification

Expected hardware behavior with the default calibration:

| Target distance | Approx. fill | Expected LED |
| --- | --- | --- |
| 16 cm | 0% | Off |
| 9 cm | 50% | Off |
| 4 cm | 85.7% | Blink |
| 2.5 cm | 96.4% | Blink |
| No valid Echo | Unavailable | Off |

The following desktop test compiles the actual sketch using a minimal mock Arduino API. It exercises the state machine, two task rates, trigger minimum duration, interrupt capture, LED behavior, missing Echo and recovery, timer rollover, and invalid pulses.

On Linux, WSL or another system with g++ installed, run from the repository root:

```sh
g++ -std=c++11 -Wall -Wextra -Werror -Itests tests/test_logic.cpp -o /tmp/dustbin-level2-test
/tmp/dustbin-level2-test
```

The mock-based test passes. It is not an ESP8266 board compile or a hardware simulation; real GPIO interrupt behavior and timing still need to be verified. With a logic analyzer or oscilloscope, check Trigger starts approximately every 500 ms, Trigger stays high for at least 10 µs, and the LED output toggles approximately every 100 ms when the bin is full.

## Level 2 requirements

- **No delay in the main loop:** no `delay()`, `delayMicroseconds()`, or `pulseIn()` calls in the sketch.
- **Timer or interrupt:** `millis()` and `micros()` scheduling, plus a GPIO Echo interrupt.
- **Two different rates:** 500 ms measurement starts and 100 ms LED updates.
- **Explanation and setup:** included in this README with wiring and timing diagrams.

## Repository contents

```text
README.md
Smart_Dustbin_Level2/
  Smart_Dustbin_Level2.ino
docs/
  wiring-diagram.png
  timing-diagram.png
tests/
  Arduino.h
  test_logic.cpp
```

Reference: [ESP8266 Arduino Core reference (GPIO and interrupts)](https://arduino-esp8266.readthedocs.io/en/latest/reference.html).
