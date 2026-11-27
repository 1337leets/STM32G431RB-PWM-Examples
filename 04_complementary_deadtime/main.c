/*
 * 04_complementary_deadtime - complementary PWM with hardware dead time
 *
 * One inverter half-bridge needs two signals that are never "on" together:
 *
 *   PA8 (D7)  -> TIM1_CH1   high-side gate signal
 *   PA7 (D11) -> TIM1_CH1N  low-side gate signal (inverse of CH1 minus dead time)
 *   PA0 (A0)  <- potentiometer = duty
 *   B1 (PC13) -> next dead-time preset (LED blinks 1..6 times = preset number)
 *
 * Dead-time presets: 0, 100, 250, 500, 1000, 2000 ns. The DTG byte is
 * computed by pwm_dtg_encode(), the real value you get is in dt_actual_ns[]
 * (visible in the debugger) - measure it on a scope / logic analyzer.
 *
 * PWM: 20 kHz, center-aligned (CENTER_ALIGNED 1) or edge-aligned.
 *
 * Optional break input (USE_BREAK_INPUT 1): pull PA6 (D12) low and both
 * outputs are forced to their idle level (low) within a few clock cycles,
 * independent of the CPU. They come back automatically when PA6 is released
 * (AOE). The polarity handling of the TIM1 break input on this chip is
 * UNTESTED - verify with a scope before trusting it with a power stage.
 */
#include "g431_common.h"
#include "pwm_math.h"

#define PWM_HZ            20000U
#define CENTER_ALIGNED    1
#define USE_BREAK_INPUT   0
#define ADC_SETS          16U

static volatile uint16_t adc_buf[ADC_SETS];

static const uint32_t dt_preset_ns[] = { 0U, 100U, 250U, 500U, 1000U, 2000U };
#define N_PRESETS (sizeof(dt_preset_ns) / sizeof(dt_preset_ns[0]))

volatile uint32_t dt_actual_ns[N_PRESETS];      /* what the DTG byte really gives */

void Error_Handler(void) { while (1) { } }

int main(void)
{
    clock_170mhz_init();
    cycles_init();
    btn_init();
    led_init();

    gpio_analog(GPIOA, 0);
    gpio_af(GPIOA, 8, 6);                        /* TIM1_CH1  (AF6) */
    gpio_af(GPIOA, 7, 6);                        /* TIM1_CH1N (AF6) */
#if USE_BREAK_INPUT
    gpio_af(GPIOA, 6, 6);                        /* TIM1_BKIN (AF6) */
    MODIFY_REG(GPIOA->PUPDR, 3U << (6 * 2), 1U << (6 * 2));   /* pull-up */
#endif

    static const uint8_t channels[] = { 1 };
    adc1_dma_start(channels, 1, adc_buf, ADC_SETS);

    /* t_DTS = t_TIM1CLK because CKD = 0 (TIM1 runs from the 170 MHz APB2 clock) */
    uint8_t dtg[N_PRESETS];
    for (uint32_t i = 0; i < N_PRESETS; i++) {
        uint32_t act;
        dtg[i] = pwm_dtg_encode(dt_preset_ns[i], SYSCLK_HZ, 1U, &act);
        dt_actual_ns[i] = act;
    }

#if CENTER_ALIGNED
    const uint32_t arr = pwm_arr_center(SYSCLK_HZ, PWM_HZ);
#else
    const uint32_t arr = pwm_arr_edge(SYSCLK_HZ, PWM_HZ);
#endif

    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    (void)RCC->APB2ENR;
    TIM1->PSC   = 0;
    TIM1->ARR   = arr;
    TIM1->CCR1  = 0;
    TIM1->CR1   = TIM_CR1_ARPE
#if CENTER_ALIGNED
                | TIM_CR1_CMS_0                  /* center-aligned mode 1 */
#endif
                ;
    TIM1->CCMR1 = (6U << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE;      /* PWM mode 1 */
    TIM1->CCER  = TIM_CCER_CC1E | TIM_CCER_CC1NE;                    /* CH1 + CH1N, active high */

    /* BDTR: dead time, idle level forced (OSSI/OSSR) so a stopped timer
     * leaves both switches OFF, then main output enable. */
    TIM1->BDTR  = dtg[0] | TIM_BDTR_OSSR | TIM_BDTR_OSSI
#if USE_BREAK_INPUT
                | TIM_BDTR_BKE | TIM_BDTR_AOE
#endif
                | TIM_BDTR_MOE;

    TIM1->EGR   = TIM_EGR_UG;
    TIM1->CR1  |= TIM_CR1_CEN;

    uint32_t idx = 0;
    led_blink((int)idx + 1);

    while (1) {
        TIM1->CCR1 = pwm_ccr_from_adc12(arr, adc_average(adc_buf, 1, ADC_SETS, 0));

        if (btn_event()) {
            idx = (idx + 1U) % N_PRESETS;
            MODIFY_REG(TIM1->BDTR, TIM_BDTR_DTG, dtg[idx]);
            led_blink((int)idx + 1);
        }
    }
}
