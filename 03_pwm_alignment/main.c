/*
 * 03_pwm_alignment - edge-aligned vs center-aligned, PWM mode 1 vs mode 2
 *
 *   PA0 (A0) <- potentiometer = duty of channel 1
 *   PA8 (D7) -> TIM1_CH1
 *   PA9 (D8) -> TIM1_CH2
 *   B1 (PC13) -> next mode (LED blinks 1..4 times = mode number)
 *
 *   mode 1: edge-aligned,   CH1 PWM1, CH2 PWM1            -> identical signals
 *   mode 2: edge-aligned,   CH1 PWM1, CH2 PWM2            -> CH2 = inverse of CH1
 *   mode 3: center-aligned, CH1 PWM1, CH2 PWM2            -> inverse pair, symmetric
 *   mode 4: center-aligned, CH1 PWM1, CH2 PWM1 at half duty -> nested pulses,
 *                                                            same centre
 *
 * Look at PA8 and PA9 together on a logic analyzer / scope. In the
 * center-aligned modes the pulse is centred on the counter minimum, so the
 * edges move symmetrically when the duty changes - this is what inverters use.
 * Note that mode 2 / 3 have NO dead time: that is the next example.
 */
#include "g431_common.h"
#include "pwm_math.h"

#define PWM_HZ    1000U
#define ADC_SETS  16U

static volatile uint16_t adc_buf[ADC_SETS];

typedef struct {
    uint8_t center;       /* 1 = center-aligned (up/down counter)  */
    uint8_t ch2_pwm2;     /* 1 = CH2 in PWM mode 2 (inverted)      */
    uint8_t ch2_half;     /* 1 = CH2 compare value is CH1 / 2      */
} mode_t3;

static const mode_t3 modes[] = {
    { 0, 0, 0 },
    { 0, 1, 0 },
    { 1, 1, 0 },
    { 1, 0, 1 },
};
#define N_MODES (sizeof(modes) / sizeof(modes[0]))

static uint32_t arr;

static void apply_mode(const mode_t3 *m)
{
    TIM1->CR1 &= ~TIM_CR1_CEN;                       /* CMS may only change while stopped */
    /* DIR is read-only in center-aligned mode and may be left at 1 (down)
     * when the counter stops, so clear it, or the edge-aligned modes would
     * count down after a center-aligned one. */
    MODIFY_REG(TIM1->CR1, TIM_CR1_CMS | TIM_CR1_DIR, m->center ? TIM_CR1_CMS_0 : 0U);

    arr = m->center ? pwm_arr_center(SYSCLK_HZ, PWM_HZ)
                    : pwm_arr_edge(SYSCLK_HZ, PWM_HZ);
    TIM1->ARR = arr;

    TIM1->CCMR1 = ((6U << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE)
                | (((m->ch2_pwm2 ? 7U : 6U) << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE);
    TIM1->CNT = 0;
    TIM1->EGR = TIM_EGR_UG;
    TIM1->CR1 |= TIM_CR1_CEN;
}

void Error_Handler(void) { while (1) { } }

int main(void)
{
    clock_170mhz_init();
    cycles_init();
    btn_init();
    led_init();

    gpio_analog(GPIOA, 0);
    gpio_af(GPIOA, 8, 6);                            /* TIM1_CH1 (AF6) */
    gpio_af(GPIOA, 9, 6);                            /* TIM1_CH2 (AF6) */

    static const uint8_t channels[] = { 1 };
    adc1_dma_start(channels, 1, adc_buf, ADC_SETS);

    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    (void)RCC->APB2ENR;
    TIM1->PSC   = 0;
    TIM1->CR1   = TIM_CR1_ARPE;
    TIM1->CCER  = TIM_CCER_CC1E | TIM_CCER_CC2E;
    TIM1->BDTR  = TIM_BDTR_MOE;                      /* TIM1 outputs need MOE */

    uint32_t mode = 0;
    apply_mode(&modes[mode]);
    led_blink((int)mode + 1);

    while (1) {
        uint32_t ccr1 = pwm_ccr_from_adc12(arr, adc_average(adc_buf, 1, ADC_SETS, 0));
        TIM1->CCR1 = ccr1;
        TIM1->CCR2 = modes[mode].ch2_half ? ccr1 / 2U : ccr1;

        if (btn_event()) {
            mode = (mode + 1U) % N_MODES;
            apply_mode(&modes[mode]);
            led_blink((int)mode + 1);
        }
    }
}
