/*
 * g431_common.h - small register-level helpers shared by the examples.
 *
 * Header-only, CMSIS only (no HAL / LL), so it works in a CubeIDE project and
 * in the plain Makefile build in this repo.  Target: NUCLEO-G431RB.
 *
 * What is in here:
 *   - 170 MHz system clock from HSI16 + PLL (same settings CubeMX generates)
 *   - GPIO helpers (alternate function, analog, output, input)
 *   - DWT cycle counter (time base without SysTick, so no interrupt handler
 *     is needed and nothing clashes with CubeMX's stm32g4xx_it.c)
 *   - user button B1 (PC13) with debounce, LED LD2 (PA5) blink helper
 *   - ADC1 + DMA (circular, continuous) for reading potentiometers
 *
 * STATUS: written without access to the board - compiled, not yet run on hardware.
 */
#ifndef G431_COMMON_H
#define G431_COMMON_H

#include "stm32g4xx.h"
#include <stdint.h>

#define SYSCLK_HZ   170000000UL

/* ------------------------------------------------------------------ */
/* Clock: HSI16 -> PLL (M=4, N=85, R=2) -> 170 MHz, range 1 boost mode   */
/* ------------------------------------------------------------------ */
static inline void clock_170mhz_init(void)
{
    /* Voltage scaling: range 1 with boost mode (required above 150 MHz) */
    RCC->APB1ENR1 |= RCC_APB1ENR1_PWREN;
    (void)RCC->APB1ENR1;
    MODIFY_REG(PWR->CR1, PWR_CR1_VOS, PWR_CR1_VOS_0);          /* range 1  */
    PWR->CR5 &= ~PWR_CR5_R1MODE;                               /* boost on */
    while (PWR->SR2 & PWR_SR2_VOSF) { }

    /* 4 wait states for 170 MHz, caches and prefetch on */
    FLASH->ACR = FLASH_ACR_LATENCY_4WS | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    while ((FLASH->ACR & FLASH_ACR_LATENCY) != FLASH_ACR_LATENCY_4WS) { }

    /* HSI16 on */
    RCC->CR |= RCC_CR_HSION;
    while ((RCC->CR & RCC_CR_HSIRDY) == 0U) { }

    /* PLL: 16 MHz / 4 * 85 = 340 MHz VCO, /2 on the R output = 170 MHz */
    RCC->PLLCFGR = RCC_PLLCFGR_PLLSRC_HSI
                 | (3U  << RCC_PLLCFGR_PLLM_Pos)               /* /4       */
                 | (85U << RCC_PLLCFGR_PLLN_Pos)
                 | RCC_PLLCFGR_PLLREN;                         /* PLLR = /2 */
    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0U) { }

    /* Boost-mode transition: switch with AHB /2 first, then back to /1 */
    MODIFY_REG(RCC->CFGR, RCC_CFGR_HPRE | RCC_CFGR_SW, RCC_CFGR_HPRE_DIV2 | RCC_CFGR_SW_PLL);
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) { }
    for (volatile int i = 0; i < 200; i++) { __NOP(); }        /* > 1 us   */
    MODIFY_REG(RCC->CFGR, RCC_CFGR_HPRE, RCC_CFGR_HPRE_DIV1);

    SystemCoreClock = SYSCLK_HZ;
}

/* ------------------------------------------------------------------ */
/* DWT cycle counter                                                   */
/* ------------------------------------------------------------------ */
static inline void cycles_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}
static inline uint32_t cycles(void) { return DWT->CYCCNT; }
static inline void delay_us(uint32_t us)
{
    uint32_t t0 = cycles(), n = us * (SYSCLK_HZ / 1000000UL);
    while ((uint32_t)(cycles() - t0) < n) { }
}
static inline void delay_ms(uint32_t ms) { while (ms--) delay_us(1000); }

/* ------------------------------------------------------------------ */
/* GPIO                                                                */
/* ------------------------------------------------------------------ */
#define GPIO_MODE_IN_   0U
#define GPIO_MODE_OUT_  1U
#define GPIO_MODE_AF_   2U
#define GPIO_MODE_AN_   3U

static inline void gpio_clock(GPIO_TypeDef *g)
{
    RCC->AHB2ENR |= 1U << (((uint32_t)g - GPIOA_BASE) >> 10);
    (void)RCC->AHB2ENR;
}
static inline void gpio_mode(GPIO_TypeDef *g, uint32_t pin, uint32_t mode)
{
    gpio_clock(g);
    MODIFY_REG(g->MODER, 3U << (pin * 2U), mode << (pin * 2U));
}
/* Route pin to a peripheral. af = alternate function number from the datasheet. */
static inline void gpio_af(GPIO_TypeDef *g, uint32_t pin, uint32_t af)
{
    gpio_mode(g, pin, GPIO_MODE_AF_);
    MODIFY_REG(g->AFR[pin >> 3], 0xFU << ((pin & 7U) * 4U), af << ((pin & 7U) * 4U));
    g->OSPEEDR |= 3U << (pin * 2U);                            /* very high speed */
}
static inline void gpio_analog(GPIO_TypeDef *g, uint32_t pin)  { gpio_mode(g, pin, GPIO_MODE_AN_); }
static inline void gpio_output(GPIO_TypeDef *g, uint32_t pin)  { gpio_mode(g, pin, GPIO_MODE_OUT_); }
static inline void gpio_input_pullup(GPIO_TypeDef *g, uint32_t pin)
{
    gpio_mode(g, pin, GPIO_MODE_IN_);
    MODIFY_REG(g->PUPDR, 3U << (pin * 2U), 1U << (pin * 2U));
}
static inline void gpio_write(GPIO_TypeDef *g, uint32_t pin, uint32_t v)
{
    g->BSRR = v ? (1U << pin) : (1U << (pin + 16U));
}

/* ------------------------------------------------------------------ */
/* LED LD2 (PA5) and user button B1 (PC13)                              */
/* ------------------------------------------------------------------ */
static inline void led_init(void)        { gpio_output(GPIOA, 5); }
static inline void led_set(int on)       { gpio_write(GPIOA, 5, on); }

/* Blocking blink burst, e.g. to show the selected mode. The PWM itself runs
 * in hardware and is not affected. */
static inline void led_blink(int n)
{
    led_set(0);
    delay_ms(300);
    for (int i = 0; i < n; i++) { led_set(1); delay_ms(120); led_set(0); delay_ms(180); }
}

static uint8_t g_btn_idle, g_btn_stable, g_btn_last;
static uint32_t g_btn_t;

/* The idle level is read once at start-up, so it does not matter whether the
 * board's button is active-high or active-low (do not hold it during reset). */
static inline void btn_init(void)
{
    gpio_mode(GPIOC, 13, GPIO_MODE_IN_);
    g_btn_idle = (uint8_t)((GPIOC->IDR >> 13) & 1U);
    g_btn_stable = g_btn_last = 0;
    g_btn_t = cycles();
}

/* Call often from the main loop. Returns 1 once per button press. */
static inline int btn_event(void)
{
    uint8_t raw = (uint8_t)((((GPIOC->IDR >> 13) & 1U) != g_btn_idle) ? 1U : 0U);
    if (raw != g_btn_last) { g_btn_last = raw; g_btn_t = cycles(); }
    if ((uint32_t)(cycles() - g_btn_t) > (SYSCLK_HZ / 1000U) * 25U) {   /* 25 ms */
        if (raw != g_btn_stable) {
            g_btn_stable = raw;
            if (raw) return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* ADC1 + DMA1 channel 1: continuous scan, circular buffer             */
/* ------------------------------------------------------------------ */
/*
 * ch[]  : ADC1 input channels (1..9), e.g. {1} for PA0, {1, 2} for PA0 + PA1.
 *         Configure the pins with gpio_analog() first.
 * buf   : uint16_t array, total length = nch * nsets. The DMA fills it
 *         endlessly: sample k of channel c is buf[k * nch + c].
 *
 * ADC clock = HCLK / 4 = 42.5 MHz, sample time 247.5 cycles (potentiometer
 * source impedance is not low), so one conversion takes about 6 us.
 */
static inline void adc1_dma_start(const uint8_t *ch, uint32_t nch,
                                  volatile uint16_t *buf, uint32_t buf_len)
{
    RCC->AHB2ENR |= RCC_AHB2ENR_ADC12EN;
    RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN | RCC_AHB1ENR_DMAMUX1EN;
    (void)RCC->AHB1ENR;

    MODIFY_REG(ADC12_COMMON->CCR, ADC_CCR_CKMODE, ADC_CCR_CKMODE);   /* HCLK/4 */

    /* leave deep power-down, start the voltage regulator */
    ADC1->CR &= ~ADC_CR_DEEPPWD;
    ADC1->CR |= ADC_CR_ADVREGEN;
    delay_us(30);

    /* single-ended calibration */
    ADC1->CR &= ~ADC_CR_ADCALDIF;
    ADC1->CR |= ADC_CR_ADCAL;
    while (ADC1->CR & ADC_CR_ADCAL) { }
    delay_us(2);

    /* 12 bit, right aligned, continuous, DMA circular, overwrite on overrun */
    ADC1->CFGR = ADC_CFGR_CONT | ADC_CFGR_DMAEN | ADC_CFGR_DMACFG | ADC_CFGR_OVRMOD;

    for (uint32_t i = 0; i < nch; i++) {
        ADC1->SMPR1 |= 6U << (3U * ch[i]);                           /* 247.5 clk */
    }
    ADC1->SQR1 = (nch - 1U)
               | ((nch > 0 ? ch[0] : 0U) << ADC_SQR1_SQ1_Pos)
               | ((nch > 1 ? ch[1] : 0U) << ADC_SQR1_SQ2_Pos)
               | ((nch > 2 ? ch[2] : 0U) << ADC_SQR1_SQ3_Pos)
               | ((nch > 3 ? ch[3] : 0U) << ADC_SQR1_SQ4_Pos);

    ADC1->ISR = ADC_ISR_ADRDY;
    ADC1->CR |= ADC_CR_ADEN;
    while ((ADC1->ISR & ADC_ISR_ADRDY) == 0U) { }

    /* DMA1 channel 1 <- DMAMUX request 5 (ADC1), 16 bit in, 16 bit out */
    DMA1_Channel1->CCR   = 0;
    DMA1_Channel1->CPAR  = (uint32_t)&ADC1->DR;
    DMA1_Channel1->CMAR  = (uint32_t)buf;
    DMA1_Channel1->CNDTR = buf_len;
    DMAMUX1_Channel0->CCR = 5U;
    DMA1_Channel1->CCR   = DMA_CCR_MINC | DMA_CCR_CIRC
                         | DMA_CCR_PSIZE_0 | DMA_CCR_MSIZE_0 | DMA_CCR_PL_1;
    DMA1_Channel1->CCR  |= DMA_CCR_EN;

    ADC1->CR |= ADC_CR_ADSTART;
}

/* Average of one channel over the whole buffer (0..4095). */
static inline uint32_t adc_average(const volatile uint16_t *buf, uint32_t nch,
                                   uint32_t nsets, uint32_t c)
{
    uint32_t s = 0;
    for (uint32_t k = 0; k < nsets; k++) s += buf[k * nch + c];
    return s / nsets;
}

#endif /* G431_COMMON_H */
