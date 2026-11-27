/*
 * 06_spwm_three_phase - three-phase inverter modulation methods on TIM1
 *
 *   phase a: PA8  (D7)  = CH1,  PA7  (D11) = CH1N
 *   phase b: PA9  (D8)  = CH2,  PB0  (A3)  = CH2N
 *   phase c: PA10 (D2)  = CH3,  PB1  (morpho header) = CH3N
 *   PA0 (A0) <- potentiometer = modulation index m, 0 .. 1.1547
 *   PA1 (A1) <- optional 2nd potentiometer = output frequency 5..100 Hz
 *               (USE_FREQ_POT 1), otherwise fixed 50 Hz
 *   B1 (PC13) -> next method (LED blinks 1..4 times = method number)
 *
 *   method 1: SPWM           sine only. Linear up to m = 1.0, above that the
 *                            duty saturates (over-modulation).
 *   method 2: SPWM + 3rd harmonic (THIPWM)
 *                            adds 1/6 of the third harmonic to all three
 *                            phases. Line-to-line voltage is unchanged (the
 *                            third harmonic is common-mode) but the peak is
 *                            lower, so m can go up to 1.1547 = +15 % voltage.
 *   method 3: SVPWM          subtracts (max+min)/2 from all phases. Same
 *                            linear range as THIPWM, and equal to
 *                            centred space-vector PWM.
 *   method 4: DPWM1          the phase with the largest magnitude is clamped
 *                            to a rail for 60 degrees per half cycle, so
 *                            that phase does not switch then: about 1/3 less
 *                            switching loss, a bit more ripple.
 *
 * With USE_VF 1 the modulation index follows the frequency (constant volts
 * per hertz up to 50 Hz, with a 10 % minimum) - the pot then sets the voltage
 * at 50 Hz. This is the classic open-loop V/f control for induction motors.
 *
 * TIM1: 20 kHz center-aligned, 500 ns dead time, update interrupt once per
 * period. g_isr_max_cycles shows the worst-case ISR run time in CPU cycles
 * (the budget is 8500 cycles).
 *
 * !!! Do not connect a motor or a power stage without current limiting and
 * first checking all six outputs on a scope / logic analyzer. !!!
 */
#include "g431_common.h"
#include "pwm_math.h"

#define PWM_HZ           20000U
#define DEFAULT_SINE_HZ  50.0f
#define DEADTIME_NS      500U
#define USE_FREQ_POT     0
#define USE_VF           0
#define VF_BASE_HZ       50.0f
#define ADC_SETS         16U

#if USE_VF && !USE_FREQ_POT
#error "USE_VF needs USE_FREQ_POT 1 (the frequency pot drives the V/f curve)"
#endif

#define PWM_ARR   ((SYSCLK_HZ / (2U * PWM_HZ)) - 1U)

#if USE_FREQ_POT
#define N_ADC 2U
#else
#define N_ADC 1U
#endif
static volatile uint16_t adc_buf[ADC_SETS * N_ADC];

static volatile uint32_t g_phase;
static volatile uint32_t g_step;
static volatile float    g_depth;
static volatile uint32_t g_method;             /* pwm3_method_t */
volatile uint32_t        g_isr_max_cycles;

/* Called once per PWM period (RCR = 1, see 05_spwm_single_phase). */
void TIM1_UP_TIM16_IRQHandler(void)
{
    if (TIM1->SR & TIM_SR_UIF) {
        uint32_t t0 = cycles();
        TIM1->SR = ~TIM_SR_UIF;

        uint32_t ph = g_phase + g_step;
        g_phase = ph;

        float d[3];
        pwm3_duties((pwm3_method_t)g_method, ph, g_depth, d);
        const float full = (float)(PWM_ARR + 1U);
        TIM1->CCR1 = (uint32_t)(d[0] * full);
        TIM1->CCR2 = (uint32_t)(d[1] * full);
        TIM1->CCR3 = (uint32_t)(d[2] * full);

        uint32_t dt = cycles() - t0;
        if (dt > g_isr_max_cycles) g_isr_max_cycles = dt;
    }
}

void Error_Handler(void) { while (1) { } }

int main(void)
{
    clock_170mhz_init();
    cycles_init();
    btn_init();
    led_init();
    pwm_sine_init();

    gpio_analog(GPIOA, 0);
    gpio_af(GPIOA, 8, 6);                        /* TIM1_CH1  */
    gpio_af(GPIOA, 7, 6);                        /* TIM1_CH1N */
    gpio_af(GPIOA, 9, 6);                        /* TIM1_CH2  */
    gpio_af(GPIOB, 0, 6);                        /* TIM1_CH2N */
    gpio_af(GPIOA, 10, 6);                       /* TIM1_CH3  */
    gpio_af(GPIOB, 1, 6);                        /* TIM1_CH3N */

#if USE_FREQ_POT
    gpio_analog(GPIOA, 1);
    static const uint8_t channels[] = { 1, 2 };
#else
    static const uint8_t channels[] = { 1 };
#endif
    adc1_dma_start(channels, N_ADC, adc_buf, ADC_SETS * N_ADC);

    g_step  = pwm_phase_step(DEFAULT_SINE_HZ, (float)PWM_HZ);
    g_depth = 0.0f;
    g_method = PWM3_SPWM;

    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    (void)RCC->APB2ENR;
    TIM1->PSC   = 0;
    TIM1->ARR   = PWM_ARR;
    TIM1->RCR   = 1;                             /* one update event per PWM period */
    TIM1->CR1   = TIM_CR1_ARPE | TIM_CR1_CMS_0;  /* center-aligned mode 1    */
    TIM1->CCMR1 = ((6U << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE)
                | ((6U << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE);
    TIM1->CCMR2 = ((6U << TIM_CCMR2_OC3M_Pos) | TIM_CCMR2_OC3PE);
    TIM1->CCER  = TIM_CCER_CC1E | TIM_CCER_CC1NE
                | TIM_CCER_CC2E | TIM_CCER_CC2NE
                | TIM_CCER_CC3E | TIM_CCER_CC3NE;
    TIM1->BDTR  = pwm_dtg_encode(DEADTIME_NS, SYSCLK_HZ, 1U, 0)
                | TIM_BDTR_OSSR | TIM_BDTR_OSSI | TIM_BDTR_MOE;
    TIM1->EGR   = TIM_EGR_UG;
    TIM1->SR    = 0;
    TIM1->DIER  = TIM_DIER_UIE;
    NVIC_SetPriority(TIM1_UP_TIM16_IRQn, 0);
    NVIC_EnableIRQ(TIM1_UP_TIM16_IRQn);
    TIM1->CR1  |= TIM_CR1_CEN;

    uint32_t method = 0;
    led_blink((int)method + 1);

    while (1) {
        float m = (float)adc_average(adc_buf, N_ADC, ADC_SETS, 0) * (PWM3_M_MAX / 4095.0f);
#if USE_FREQ_POT
        {
            float f = 5.0f + 95.0f * (float)adc_average(adc_buf, N_ADC, ADC_SETS, 1) * (1.0f / 4095.0f);
            g_step = pwm_phase_step(f, (float)PWM_HZ);
#if USE_VF
            float k = f / VF_BASE_HZ;
            if (k > 1.0f) k = 1.0f;
            if (k < 0.1f) k = 0.1f;
            m *= k;
#endif
        }
#endif
        g_depth = m;

        if (btn_event()) {
            method = (method + 1U) % (uint32_t)PWM3_COUNT;
            g_method = method;
            led_blink((int)method + 1);
        }
    }
}
