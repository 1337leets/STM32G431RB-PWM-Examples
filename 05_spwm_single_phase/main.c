/*
 * 05_spwm_single_phase - sinusoidal PWM, half-bridge and full-bridge variants
 *
 *   PA0 (A0)  <- potentiometer = modulation index m (0 .. 1)
 *   PA1 (A1)  <- optional 2nd potentiometer = output frequency 5..100 Hz
 *                (only with USE_FREQ_POT 1, otherwise fixed 50 Hz)
 *   leg A: PA8 (D7) = CH1,  PA7 (D11) = CH1N
 *   leg B: PA9 (D8) = CH2,  PB0 (A3)  = CH2N
 *   B1 (PC13) -> next method (LED blinks 1..3 times = method number)
 *
 *   method 1: half-bridge  - only leg A switches; leg A output swings around
 *                            Vdc/2 (low-pass filter it and you see a sine on
 *                            top of a DC offset)
 *   method 2: bipolar      - H-bridge, leg B is the exact complement of leg A.
 *                            Output between the legs is +Vdc / -Vdc (2-level).
 *   method 3: unipolar     - H-bridge, leg B uses the inverted sine against
 *                            the same carrier. Output is +Vdc / 0 / -Vdc
 *                            (3-level), the effective ripple frequency is
 *                            2 x f_pwm and the ripple is much smaller.
 *
 * How it works: TIM1 counts up/down at 20 kHz (the triangular carrier). Once
 * per PWM period the update interrupt adds a phase step to a 32-bit
 * accumulator, looks up the sine and writes new compare values. All six
 * outputs have hardware dead time (500 ns here).
 *
 * To SEE the sine without a motor: PA8 -> 1k resistor -> 100 nF -> GND, scope
 * across the capacitor (fc about 1.6 kHz, well below the 20 kHz carrier).
 */
#include "g431_common.h"
#include "pwm_math.h"

#define PWM_HZ           20000U
#define DEFAULT_SINE_HZ  50.0f
#define DEADTIME_NS      500U
#define USE_FREQ_POT     0
#define ADC_SETS         16U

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
static volatile uint32_t g_mode;               /* spwm1_mode_t */
volatile uint32_t        g_isr_max_cycles;     /* look at it in the debugger */

/* Called once per PWM period: RCR = 1 makes the update event fire at every
 * second counter extremum. RM0440 says that with an odd RCR written before
 * the counter starts, this is the overflow (counter peak). The PWM pulses
 * are centred on the valley, so either extremum works. */
void TIM1_UP_TIM16_IRQHandler(void)
{
    if (TIM1->SR & TIM_SR_UIF) {
        uint32_t t0 = cycles();
        TIM1->SR = ~TIM_SR_UIF;                /* flags are rc_w0 */

        uint32_t ph = g_phase + g_step;
        g_phase = ph;

        float dA, dB;
        spwm1_duties((spwm1_mode_t)g_mode, ph, g_depth, &dA, &dB);
        TIM1->CCR1 = (uint32_t)(dA * (float)(PWM_ARR + 1U));
        TIM1->CCR2 = (uint32_t)(dB * (float)(PWM_ARR + 1U));

        uint32_t dt = cycles() - t0;
        if (dt > g_isr_max_cycles) g_isr_max_cycles = dt;
    }
}

static void apply_mode(spwm1_mode_t m)
{
    uint32_t ccer = TIM_CCER_CC1E | TIM_CCER_CC1NE;
    uint32_t oc2m = 6U;                                  /* PWM mode 1 */

    if (m == SPWM1_BIPOLAR)  { oc2m = 7U; ccer |= TIM_CCER_CC2E | TIM_CCER_CC2NE; }
    if (m == SPWM1_UNIPOLAR) {            ccer |= TIM_CCER_CC2E | TIM_CCER_CC2NE; }

    TIM1->CCMR1 = ((6U << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE)
                | ((oc2m << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE);
    TIM1->CCER  = ccer;
    g_mode = (uint32_t)m;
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

#if USE_FREQ_POT
    gpio_analog(GPIOA, 1);
    static const uint8_t channels[] = { 1, 2 };
#else
    static const uint8_t channels[] = { 1 };
#endif
    adc1_dma_start(channels, N_ADC, adc_buf, ADC_SETS * N_ADC);

    g_step  = pwm_phase_step(DEFAULT_SINE_HZ, (float)PWM_HZ);
    g_depth = 0.0f;

    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    (void)RCC->APB2ENR;
    TIM1->PSC  = 0;
    TIM1->ARR  = PWM_ARR;
    TIM1->RCR  = 1;                              /* one update event per PWM period */
    TIM1->CR1  = TIM_CR1_ARPE | TIM_CR1_CMS_0;   /* center-aligned mode 1 */
    apply_mode(SPWM1_HALF_BRIDGE);
    TIM1->BDTR = pwm_dtg_encode(DEADTIME_NS, SYSCLK_HZ, 1U, 0)
               | TIM_BDTR_OSSR | TIM_BDTR_OSSI | TIM_BDTR_MOE;
    TIM1->EGR  = TIM_EGR_UG;
    TIM1->SR   = 0;
    TIM1->DIER = TIM_DIER_UIE;
    NVIC_SetPriority(TIM1_UP_TIM16_IRQn, 0);
    NVIC_EnableIRQ(TIM1_UP_TIM16_IRQn);
    TIM1->CR1 |= TIM_CR1_CEN;

    uint32_t mode = 0;
    led_blink((int)mode + 1);

    while (1) {
        g_depth = (float)adc_average(adc_buf, N_ADC, ADC_SETS, 0) * (1.0f / 4095.0f);
#if USE_FREQ_POT
        {
            float f = 5.0f + 95.0f * (float)adc_average(adc_buf, N_ADC, ADC_SETS, 1) * (1.0f / 4095.0f);
            g_step = pwm_phase_step(f, (float)PWM_HZ);
        }
#endif
        if (btn_event()) {
            mode = (mode + 1U) % (uint32_t)SPWM1_COUNT;
            apply_mode((spwm1_mode_t)mode);
            led_blink((int)mode + 1);
        }
    }
}
