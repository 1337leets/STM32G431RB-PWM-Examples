/*
 * 02_pot_pwm - potentiometer-controlled PWM (NUCLEO-G431RB)
 *
 *   PA0 (A0)  <- potentiometer wiper (3.3 V / GND on the outer pins) = duty
 *   PA5 (D13) -> TIM2_CH1 PWM output, also drives the green LED LD2
 *   B1 (PC13) -> each press switches to the next frequency preset
 *
 * ADC1 + DMA read the pot continuously in the background; the main loop only
 * averages the samples and writes the compare register. The PWM itself runs
 * in hardware. TIM2 is a 32-bit timer, so with PSC = 0 even 1 Hz works
 * without a prescaler: ARR = 170 MHz / f - 1.
 *
 * Preset frequencies: 1 Hz, 10 Hz, 100 Hz, 1 kHz, 10 kHz, 20 kHz.
 * Watch the LED: at 1 Hz / 10 Hz it blinks, from 100 Hz upwards it looks like
 * a dimmer (that is PWM brightness control).
 */
#include "g431_common.h"
#include "pwm_math.h"

#define ADC_SETS 16U                       /* samples averaged per channel   */

static volatile uint16_t adc_buf[ADC_SETS * 1U];

static const uint32_t preset_hz[] = { 1U, 10U, 100U, 1000U, 10000U, 20000U };
#define N_PRESETS (sizeof(preset_hz) / sizeof(preset_hz[0]))

void Error_Handler(void) { while (1) { } }

int main(void)
{
    clock_170mhz_init();
    cycles_init();
    btn_init();

    /* ---- pins ---- */
    gpio_analog(GPIOA, 0);                 /* PA0 = ADC1_IN1                  */
    gpio_af(GPIOA, 5, 1);                  /* PA5 = TIM2_CH1 (AF1)            */

    /* ---- ADC + DMA ---- */
    static const uint8_t channels[] = { 1 };
    adc1_dma_start(channels, 1, adc_buf, ADC_SETS * 1U);

    /* ---- TIM2: edge-aligned PWM mode 1 on CH1 ---- */
    uint32_t idx = 0;
    uint32_t arr = pwm_arr_edge(SYSCLK_HZ, preset_hz[idx]);

    RCC->APB1ENR1 |= RCC_APB1ENR1_TIM2EN;
    (void)RCC->APB1ENR1;
    TIM2->PSC   = 0;
    TIM2->ARR   = arr;
    TIM2->CCR1  = arr / 2U;
    TIM2->CCMR1 = (6U << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE;   /* PWM mode 1, preload */
    TIM2->CCER  = TIM_CCER_CC1E;                                  /* output enable       */
    TIM2->CR1   = TIM_CR1_ARPE;                                   /* ARR preload         */
    TIM2->EGR   = TIM_EGR_UG;                                     /* load the registers  */
    TIM2->CR1  |= TIM_CR1_CEN;

    while (1) {
        /* duty from the pot (a new value takes effect at the next period) */
        uint32_t adc = adc_average(adc_buf, 1, ADC_SETS, 0);
        TIM2->CCR1 = pwm_ccr_from_adc12(arr, adc);

        if (btn_event()) {
            idx = (idx + 1U) % N_PRESETS;
            arr = pwm_arr_edge(SYSCLK_HZ, preset_hz[idx]);
            TIM2->ARR = arr;
            TIM2->EGR = TIM_EGR_UG;        /* restart counter: otherwise going from
                                              1 Hz to 20 kHz would wait for a wrap
                                              of the 32-bit counter (~25 s) */
        }
    }
}
