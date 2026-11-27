# 05: Sinusoidal PWM, Single Phase

TIM1 runs a 20 kHz triangular carrier (center-aligned counting). Once per PWM period the update interrupt advances a 32-bit phase accumulator, reads a sine table and writes new compare values, so the average of each leg follows a 50 Hz sine.

![single-phase SPWM](../docs/single_phase_spwm.png)

The figure is simulated from the same duty formulas with 21 carrier periods per output cycle so that the pulses are readable. The firmware runs 400 per cycle.

| Signal | Pin |
|--------|-----|
| Potentiometer, modulation index m from 0 to 1 | PA0 (A0) |
| Second potentiometer, output frequency 5 to 100 Hz (`USE_FREQ_POT 1`, otherwise fixed 50 Hz) | PA1 (A1) |
| Leg A | PA8 (D7) = CH1, PA7 (D11) = CH1N |
| Leg B | PA9 (D8) = CH2, PB0 (A3) = CH2N |
| B1, next method (LED blinks 1 to 3 times) | PC13 |

| Method | Legs | Output voltage | Implementation |
|--------|------|----------------|----------------|
| 1 half-bridge | A only | 0 or Vdc around a Vdc/2 midpoint | leg B outputs disabled |
| 2 bipolar | A and B | +Vdc or -Vdc | leg B uses PWM mode 2 with the compare value of A, which makes it the exact complement |
| 3 unipolar | A and B | +Vdc, 0 or -Vdc | leg B uses PWM mode 1 with the inverted reference `0.5 - 0.5 m sin` |

For the same m the fundamental is the same (m Vdc, checked in `tools/plot_methods.py`). The difference is in the ripple. The largest high-frequency line of the bipolar output sits at 1 × f_pwm with a relative level of 0.82, while that of the unipolar output sits near 2 × f_pwm with a level of 0.31, so the output filter has an easier job. These numbers come from the simulation with a 21:1 carrier ratio.

## Seeing the sine without a motor

Connect PA8 through 1 kΩ to a 100 nF capacitor to GND and put the scope across the capacitor. The corner frequency is about 1.6 kHz, far below the 20 kHz carrier. In method 1 the sine rides on a DC offset of Vdc/2, which is about 1.65 V with the 3.3 V pin levels.

## Notes

* Compare values are written in the update interrupt for the next period (preload on).
* `g_isr_max_cycles` holds the worst-case interrupt time in CPU cycles. Read it in the debugger. The budget is 8500 cycles per PWM period.
* Both legs have 500 ns of dead time (`DEADTIME_NS`).
* Switch methods with no load connected, because the output pattern changes abruptly.
