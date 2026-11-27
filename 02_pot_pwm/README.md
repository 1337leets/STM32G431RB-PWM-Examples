# 02: Potentiometer-Controlled PWM

The duty cycle follows a potentiometer and the user button switches the frequency. TIM2 generates the PWM in hardware. ADC1 and DMA sample the potentiometer in the background, so the main loop only averages 16 samples and writes one compare register.

| Signal | Pin |
|--------|-----|
| Potentiometer wiper | PA0 (A0) |
| PWM output | PA5 (D13), TIM2_CH1, also the green LED LD2 |
| B1 | next frequency preset, in the order 1 Hz, 10 Hz, 100 Hz, 1 kHz, 10 kHz, 20 kHz |

## What to look for

* At 1 Hz and 10 Hz the LED blinks and the potentiometer changes the on time.
* From 100 Hz upwards the flicker is no longer visible and the LED only gets brighter or dimmer. That is PWM dimming.
* A duty change takes effect at the next period because the compare preload is on. At 1 Hz that can mean up to one second of delay. This is intended, it avoids glitches.

## Key points in the code

* TIM2 is a 32-bit timer, so `PSC = 0` and `ARR = 170 MHz / f - 1` work even for 1 Hz (ARR = 169 999 999).
* After changing ARR the code forces an update event (`EGR.UG`). Without it the 32-bit counter would first have to count up to 2³² - 1 before the new period applies, which takes about 25 s when switching from 1 Hz to 20 kHz.
* The ADC runs at 12 bits with 247.5 sample cycles (a potentiometer is a high-impedance source), in continuous mode with circular DMA.

Ideas to try next. Add a second potentiometer on PA1 for the frequency (`adc1_dma_start()` takes a list of channels), or show duty and frequency on an SSD1306 OLED.
