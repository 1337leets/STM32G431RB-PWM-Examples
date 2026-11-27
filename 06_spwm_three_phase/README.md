# 06: Three-Phase Modulation Methods

Six complementary outputs from TIM1 (three half-bridges) at 20 kHz, center-aligned, with 500 ns of dead time. The update interrupt computes three duties per PWM period from a phase accumulator and the selected method. Every method adds the same zero-sequence value to all three phases, so the line-to-line voltage that the motor sees is identical. Only the DC bus utilisation and the switching pattern differ.

![three-phase methods](../docs/three_phase_methods.png)

| Signal | Pin |
|--------|-----|
| Phase a | PA8 (D7) = CH1, PA7 (D11) = CH1N |
| Phase b | PA9 (D8) = CH2, PB0 (A3) = CH2N |
| Phase c | PA10 (D2) = CH3, PB1 (morpho header) = CH3N |
| Potentiometer, modulation index m from 0 to 1.1547 | PA0 (A0) |
| Second potentiometer, frequency 5 to 100 Hz (`USE_FREQ_POT 1`, otherwise fixed 50 Hz) | PA1 (A1) |
| B1, next method (LED blinks 1 to 4 times) | PC13 |

| # | Method | Zero-sequence value | Linear range | Property |
|---|--------|---------------------|--------------|----------|
| 1 | SPWM | 0 | m ≤ 1.0 | simplest, over-modulates above 1.0 |
| 2 | SPWM with third harmonic | `m/6 · sin 3θ` | m ≤ 1.1547 | 15 % more output voltage |
| 3 | SVPWM (min/max) | `-(max + min)/2` | m ≤ 1.1547 | same as centred space-vector PWM, triangular offset |
| 4 | DPWM1 | clamps the phase with the largest magnitude to a rail | m ≤ 1.1547 | each phase stops switching for 60° twice per cycle, about 1/3 less switching loss |

Checked on the PC with `make host-test`. Methods 2 to 4 reproduce the ideal line-to-line voltages to within 0.002 of duty up to m = 1.1, SPWM clearly saturates above m = 1.0, and in DPWM1 each phase sits on a rail exactly 1/3 of the time.

## DPWM1 steps

For m below 1.1547 the common-mode offset jumps by `2 - √3 m` every 60°, which shows up as steps in the figure. The line-to-line voltage does not change, but all three duties move at once at that instant. This is normal for discontinuous PWM and disappears at m = 1.1547.

## V/f control

With `USE_FREQ_POT 1` and `USE_VF 1` the modulation index is scaled by `f / 50 Hz`, limited to between 10 % and 100 %. The potentiometer on PA0 then sets the voltage at 50 Hz and the one on PA1 sets the speed. This is the classic open-loop V/f control for an induction motor. `USE_VF` without `USE_FREQ_POT` stops the build with an error.

## Safety

Check all six outputs and the phase order on a logic analyzer before connecting a gate driver. Never connect a motor to a power stage without current limiting. This code has not run on hardware yet.

`g_isr_max_cycles` holds the worst-case interrupt time. The budget is 8500 cycles.

Ideas to extend it. Use the CORDIC unit instead of the sine table, trigger ADC sampling from TIM1 TRGO at the counter valley, add a current limit through the break input and the comparators, or close a PI voltage loop.
