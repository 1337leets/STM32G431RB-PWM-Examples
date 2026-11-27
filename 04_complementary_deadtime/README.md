# 04: Complementary PWM with Dead Time

One half-bridge (high-side and low-side transistor) driven by TIM1. The timer produces two outputs that are never on at the same time and inserts a programmable dead time between one turning off and the other turning on.

![dead time](../docs/deadtime.png)

| Signal | Pin |
|--------|-----|
| TIM1_CH1, high-side gate signal | PA8 (D7) |
| TIM1_CH1N, low-side gate signal | PA7 (D11) |
| Potentiometer, duty | PA0 (A0) |
| Break input, optional (`USE_BREAK_INPUT 1`) | PA6 (D12) |
| B1, next dead-time preset (0, 100, 250, 500, 1000, 2000 ns) | PC13 |

After every press the LED blinks 1 to 6 times to show the preset. The PWM runs at 20 kHz, center-aligned. Set `CENTER_ALIGNED 0` for edge-aligned.

## Dead-time encoding

`BDTR.DTG` is a single byte with four ranges, so the resolution gets coarser for long dead times. `pwm_dtg_encode()` in `common/pwm_math.h` picks the nearest value.

| DTG bits | Dead time | Step at 170 MHz |
|----------|-----------|-----------------|
| `0xxxxxxx` | DTG × t_DTS | 5.9 ns |
| `10xxxxxx` | (64 + DTG[5:0]) × 2 × t_DTS | 11.8 ns |
| `110xxxxx` | (32 + DTG[4:0]) × 8 × t_DTS | 47 ns |
| `111xxxxx` | (32 + DTG[4:0]) × 16 × t_DTS | 94 ns |

With `CKD = 0` the presets come out as 0, 100, 253, 500, 1000 and 2024 ns. The array `dt_actual_ns[]` shows them in the debugger. Confirm them on a scope.

## Other details

* `OSSI = OSSR = 1`. When the outputs are disabled (break, or MOE = 0) they are driven to their idle level (low) instead of floating, so both transistors stay off.
* With `USE_BREAK_INPUT 1`, pulling PA6 low sends both outputs to idle without any CPU involvement, and `AOE` turns them back on when PA6 is released. The polarity bits (`BDTR.BKP`, `TIM1_AF1.BKINP`) are untested on this chip, so check the behaviour with a scope before relying on it.
* Dead time costs duty. At 20 kHz, 500 ns of dead time is 1 % of the period. Real inverters compensate for this, this example does not.
