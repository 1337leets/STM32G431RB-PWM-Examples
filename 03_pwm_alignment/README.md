# 03: PWM Alignment and Polarity Modes

Four ways to configure the same timer, switched with the user button. Look at PA8 and PA9 together on a logic analyzer or scope. The PWM frequency is 1 kHz.

| Mode | Counter | CH1 (PA8) | CH2 (PA9) | What you see |
|------|---------|-----------|-----------|--------------|
| 1 | edge-aligned (up) | PWM mode 1 | PWM mode 1 | two identical signals |
| 2 | edge-aligned (up) | PWM mode 1 | PWM mode 2 | CH2 is the inverse of CH1 |
| 3 | center-aligned (up and down) | PWM mode 1 | PWM mode 2 | inverse pair, symmetric around the period centre |
| 4 | center-aligned | PWM mode 1 | PWM mode 1, half duty | nested pulses with the same centre |

After every press the LED blinks 1 to 4 times to show the mode. The potentiometer on PA0 sets the duty of CH1.

## Why it matters

* **Edge-aligned.** All channels start their pulse at the same moment and the period is `ARR + 1` ticks. This is simple and fits LEDs, DC motors and DC-DC converters.
* **Center-aligned.** The pulse grows symmetrically around the counter minimum and the period is `2 (ARR + 1)` ticks. Switching edges of different channels are spread out, the current ripple is lower, and an ADC triggered at the counter peak or valley sees a quiet signal. Inverters use this.
* **PWM mode 2** is the inverted compare. Modes 2 and 3 make a complementary pair with no dead time, so never connect them to the two transistors of one half-bridge. Example 04 adds the dead time.

The counter mode (`CMS`) can only change while the counter is stopped, so the code stops the timer, switches and restarts it. It also clears the `DIR` bit, because a center-aligned run can leave it set and an edge-aligned counter would then count down.
