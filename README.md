# STM32G431RB PWM Examples: from 1 Hz PWM to SPWM and SVPWM

[![build](https://github.com/1337leets/STM32G431RB-PWM-Examples/actions/workflows/build.yml/badge.svg)](https://github.com/1337leets/STM32G431RB-PWM-Examples/actions/workflows/build.yml)

Hardware PWM on the STM32G431RB (NUCLEO-G431RB board), one small example per method. It starts with a plain 1 Hz square wave on the user LED and goes on to potentiometer control, edge and center alignment, complementary outputs with dead time, single-phase sinusoidal PWM and the common three-phase modulation methods (SPWM, third harmonic injection, SVPWM and DPWM1).

Looking for the original 1 Hz PWM project (LED blink from a timer, no CPU work)? It is example [`01_1Hz_PWM`](01_1Hz_PWM), unchanged.

![three-phase modulation methods](docs/three_phase_methods.png)

## Examples

| # | Folder | Topic | Controls |
|---|--------|-------|----------|
| 01 | [`01_1Hz_PWM`](01_1Hz_PWM) | 1 Hz, 50 % PWM on PA5 (LD2) with TIM2, prescaler and period maths. STM32CubeIDE project with HAL. | none |
| 02 | [`02_pot_pwm`](02_pot_pwm) | Duty from a potentiometer through ADC and DMA, frequency presets from 1 Hz to 20 kHz on the same pin | pot sets duty, B1 changes frequency |
| 03 | [`03_pwm_alignment`](03_pwm_alignment) | Edge-aligned and center-aligned counting, PWM mode 1 and mode 2 | pot sets duty, B1 changes mode |
| 04 | [`04_complementary_deadtime`](04_complementary_deadtime) | Complementary outputs, hardware dead time, break input | pot sets duty, B1 changes dead time |
| 05 | [`05_spwm_single_phase`](05_spwm_single_phase) | Sinusoidal PWM for a half-bridge and for an H-bridge (bipolar and unipolar) | pot sets modulation index, B1 changes method |
| 06 | [`06_spwm_three_phase`](06_spwm_three_phase) | Three-phase SPWM, SPWM with third harmonic, SVPWM, DPWM1, optional V/f | pot sets modulation index, B1 changes method |

Examples 02 to 06 are register-level C (CMSIS headers only, no HAL), one `main.c` each, so the same file builds in STM32CubeIDE and with the Makefile. Shared code lives in [`common/`](common).

* `g431_common.h` sets up the 170 MHz clock, GPIO, ADC with DMA, the button and the LED.
* `pwm_math.h` holds the hardware-independent maths (timer period, dead-time encoding, sine table, single and three-phase duty formulas). It compiles on a PC, so it is unit tested there.

## Status

| Check | 01 | 02 | 03 | 04 | 05 | 06 |
|-------|:--:|:--:|:--:|:--:|:--:|:--:|
| Builds without warnings (`arm-none-eabi-gcc` 14.3, `-Wall -Wextra`) | yes | yes | yes | yes | yes | yes |
| Maths unit tested on a PC (`make host-test`) | | | | yes | yes | yes |
| Pin and alternate-function numbers checked against ST's pin data | yes | yes | yes | yes | yes | yes |
| **Run on real hardware** | yes | not yet | not yet | not yet | not yet | not yet |

Examples 02 to 06 were written while the board was not at hand. The register sequences follow the reference manual (RM0440) but have not been seen on a scope yet, and the table will be updated as they are tested. Two things need special care.

* In 04, the break input polarity (`USE_BREAK_INPUT`, off by default) and the real dead times.
* In 06, all six outputs and the phase order, before any power stage is connected.

## Wiring (NUCLEO-G431RB)

| Signal | Pin | Arduino header | Used in |
|--------|-----|----------------|---------|
| Potentiometer wiper (outer legs to 3.3 V and GND) | PA0 | A0 | 02 to 06 |
| Second potentiometer (optional) | PA1 | A1 | 05, 06 (`USE_FREQ_POT 1`) |
| LED LD2 (on the board) | PA5 | D13 | 01 and 02 (PWM output), 03 to 06 (mode blink) |
| User button B1 (on the board) | PC13 | | 02 to 06 |
| TIM1_CH1 / CH1N | PA8 / PA7 | D7 / D11 | 03 (CH1), 04 to 06 |
| TIM1_CH2 / CH2N | PA9 / PB0 | D8 / A3 | 03 (CH2), 05, 06 |
| TIM1_CH3 / CH3N | PA10 / PB1 | D2 / morpho | 06 |
| TIM1_BKIN (optional) | PA6 | D12 | 04 |

All TIM1 pins use alternate function 6, PA5 uses AF1 for TIM2_CH1. The numbers come from ST's [STM32_open_pin_data](https://github.com/STMicroelectronics/STM32_open_pin_data).

## Building

### Command line

Needs `arm-none-eabi-gcc` and `make`. STM32CubeIDE ships both in its `plugins` folder (`...gnu-tools-for-stm32.../tools/bin` and `...make.../tools/bin`), so adding those two folders to `PATH` is enough on Windows. The CMSIS headers and the startup file are taken from the CubeIDE project in `01_1Hz_PWM`, nothing is downloaded.

```sh
make                       # every example, output in build/<name>.elf and .bin
make 05_spwm_single_phase  # one example
make host-test             # unit tests of common/pwm_math.h, needs a PC C compiler
```

To flash, copy `build/<name>.bin` onto the drive that the Nucleo's ST-LINK shows up as (`NOD_G431RB`). STM32CubeProgrammer, `st-flash write build/<name>.bin 0x8000000` and OpenOCD work as well.

`python tools/plot_methods.py build/methods.csv` (numpy and matplotlib) compares the C duty values with an independent numpy version and redraws the figures in `docs/`.

### STM32CubeIDE

Example 01 is a complete CubeIDE project. Use File, Import, Existing Projects into Workspace and select the `01_1Hz_PWM` folder.

For examples 02 to 06:

1. Create a new STM32 project, pick NUCLEO-G431RB in the Board Selector and answer No to "Initialize all peripherals with their default mode".
2. Copy `common/g431_common.h` and `common/pwm_math.h` into `Core/Inc/`.
3. Replace `Core/Src/main.c` with the example's `main.c`.
4. Build and run. The examples set up the clock themselves and do not use HAL, so the `.ioc` can stay as it is.

## Background

**Timer maths.** Edge-aligned, `f = f_clk / ((PSC + 1)(ARR + 1))` and duty is `CCR / (ARR + 1)`. Center-aligned, the counter goes up and then down, so `f = f_clk / (2 (PSC + 1)(ARR + 1))`.

**Dead time.** The two transistors of a half-bridge must never conduct at the same time. The advanced timers (TIM1, TIM8) delay the turn-on edge of both complementary outputs by a programmable time set in `BDTR.DTG`. See [`docs/deadtime.png`](docs/deadtime.png).

**Sinusoidal PWM.** A 32-bit phase accumulator and a sine table give a new reference value once per PWM period. That value goes into the compare register, so the average of the switched output follows the sine. See [`docs/single_phase_spwm.png`](docs/single_phase_spwm.png).

## Repository layout

```
01_1Hz_PWM/                 original CubeIDE project (HAL)
02_... to 06_.../           one main.c and README.md each
common/                     g431_common.h, pwm_math.h
tests/test_pwm_math.c       PC unit tests
tools/                      linker script, plot_methods.py
docs/                       figures
Makefile
```

## License

MIT, see [`LICENSE`](LICENSE). The files under `01_1Hz_PWM/Drivers/` and the CubeMX generated files are from STMicroelectronics and keep their own license terms.
