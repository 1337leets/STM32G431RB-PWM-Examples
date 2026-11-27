/*
 * pwm_math.h - hardware-independent PWM maths (plain C99, no MCU headers).
 *
 * Everything here can be compiled and tested on a PC (see tests/), which is
 * how the three-phase methods and the dead-time encoding were checked before
 * they ever ran on a board.
 */
#ifndef PWM_MATH_H
#define PWM_MATH_H

#include <stdint.h>
#include <math.h>

/* ------------------------------------------------------------------ */
/* Timer period helpers                                                */
/* ------------------------------------------------------------------ */

/* ARR for edge-aligned (up-counting) PWM:  f = clk / (ARR + 1)          */
static inline uint32_t pwm_arr_edge(uint32_t clk_hz, uint32_t f_hz)
{
    return (clk_hz + f_hz / 2U) / f_hz - 1U;
}

/* ARR for center-aligned PWM: the counter goes up AND down, so one PWM
 * period lasts 2 * (ARR + 1) timer ticks:  f = clk / (2 * (ARR + 1))     */
static inline uint32_t pwm_arr_center(uint32_t clk_hz, uint32_t f_hz)
{
    return (clk_hz + f_hz) / (2U * f_hz) - 1U;
}

/* Compare value for a duty cycle given as 12-bit ADC reading (0..4095).   */
static inline uint32_t pwm_ccr_from_adc12(uint32_t arr, uint32_t adc12)
{
    return (uint32_t)(((uint64_t)(arr + 1U) * adc12) >> 12);
}

/* ------------------------------------------------------------------ */
/* Dead-time generator (TIMx_BDTR.DTG) encoding                        */
/* ------------------------------------------------------------------ */
/*
 * t_DTS = ckd_div / timer_clock   (ckd_div = 1, 2 or 4 from TIMx_CR1.CKD)
 *
 *   DTG[7:5] = 0xx : DT = DTG[7:0]            * t_DTS   (0 .. 127)
 *   DTG[7:5] = 10x : DT = (64 + DTG[5:0]) * 2  * t_DTS  (128 .. 254, step 2)
 *   DTG[7:5] = 110 : DT = (32 + DTG[4:0]) * 8  * t_DTS  (256 .. 504, step 8)
 *   DTG[7:5] = 111 : DT = (32 + DTG[4:0]) * 16 * t_DTS  (512 .. 1008, step 16)
 */

/* Number of t_DTS ticks that a given DTG byte produces. */
static inline uint32_t pwm_dtg_ticks(uint8_t dtg)
{
    if ((dtg & 0x80U) == 0U)      return dtg;
    if ((dtg & 0xC0U) == 0x80U)   return (64U + (dtg & 0x3FU)) * 2U;
    if ((dtg & 0xE0U) == 0xC0U)   return (32U + (dtg & 0x1FU)) * 8U;
    return (32U + (dtg & 0x1FU)) * 16U;
}

/* Pick the DTG byte whose dead time is closest to dt_ns.
 * *actual_ns (optional) receives the dead time that the byte really gives.
 * The requested time is converted to t_DTS ticks in 1/16-tick units and rounded
 * ONCE to the grid of the range it falls into, so the error is at most half of
 * that range's step (1, 2, 8 or 16 ticks). */
static inline uint8_t pwm_dtg_encode(uint32_t dt_ns, uint32_t timer_clk_hz,
                                     uint32_t ckd_div, uint32_t *actual_ns)
{
    uint64_t den = 1000000000ULL * ckd_div;                      /* ns*Hz */
    uint64_t t16 = ((uint64_t)dt_ns * timer_clk_hz * 16ULL + den / 2U) / den;  /* ticks * 16 */
    uint8_t  dtg;

    if (t16 < 2040U) {                                           /* < 127.5 ticks */
        dtg = (uint8_t)((t16 + 8U) / 16U);
    } else if (t16 < 255U * 16U) {                               /* range 2 */
        uint32_t n = (uint32_t)((t16 + 16U) / 32U);              /* 64..127 */
        if (n > 127U) n = 127U;
        dtg = (uint8_t)(0x80U | (n - 64U));
    } else if (t16 < 508U * 16U) {                               /* range 3 */
        uint32_t n = (uint32_t)((t16 + 64U) / 128U);             /* 32..63 */
        if (n > 63U) n = 63U;
        dtg = (uint8_t)(0xC0U | (n - 32U));
    } else {                                                     /* range 4 */
        uint32_t n = (uint32_t)((t16 + 128U) / 256U);            /* 32..63 */
        if (n > 63U) n = 63U;
        dtg = (uint8_t)(0xE0U | (n - 32U));
    }
    if (actual_ns) {
        *actual_ns = (uint32_t)(((uint64_t)pwm_dtg_ticks(dtg) * den + timer_clk_hz / 2U)
                                / timer_clk_hz);
    }
    return dtg;
}

/* ------------------------------------------------------------------ */
/* Sine generator: 32-bit phase accumulator (DDS) + 256-point table     */
/* ------------------------------------------------------------------ */
/*
 * phase: 0 .. 2^32-1 represents 0 .. 2*pi, so adding a constant "step" every
 * PWM period gives a sine of frequency  f = step * f_pwm / 2^32  and the
 * natural wrap-around of uint32_t handles the end of the cycle.
 * 120 degrees is 0x55555555 (= 2^32 / 3).
 */
#define PWM_SINE_N      256U
#define PWM_PHASE_120   0x55555555UL

static float pwm_sine_tab[PWM_SINE_N + 1U];

static inline void pwm_sine_init(void)
{
    for (uint32_t i = 0; i <= PWM_SINE_N; i++) {
        pwm_sine_tab[i] = sinf(6.2831853071795864769f * (float)i / (float)PWM_SINE_N);
    }
}

/* sin(2*pi*phase/2^32) with linear interpolation, result in [-1, 1] */
static inline float pwm_sin(uint32_t phase)
{
    uint32_t idx  = phase >> 24;                       /* 8 bit table index  */
    float    frac = (float)(phase & 0x00FFFFFFUL) * (1.0f / 16777216.0f);
    float    a    = pwm_sine_tab[idx];
    float    b    = pwm_sine_tab[idx + 1U];
    return a + (b - a) * frac;
}

/* Phase increment per PWM period for an output frequency f_out. */
static inline uint32_t pwm_phase_step(float f_out_hz, float f_pwm_hz)
{
    return (uint32_t)(f_out_hz / f_pwm_hz * 4294967296.0f);
}

static inline float pwm_clamp01(float x)
{
    return (x < 0.0f) ? 0.0f : ((x > 1.0f) ? 1.0f : x);
}

/* ------------------------------------------------------------------ */
/* Single-phase SPWM (one or two inverter legs)                         */
/* ------------------------------------------------------------------ */
typedef enum {
    SPWM1_HALF_BRIDGE = 0,   /* one leg, output swings around Vdc/2          */
    SPWM1_BIPOLAR     = 1,   /* H-bridge, leg B = complement of leg A (2-level) */
    SPWM1_UNIPOLAR    = 2,   /* H-bridge, leg B uses the inverted reference (3-level) */
    SPWM1_COUNT
} spwm1_mode_t;

/*
 * depth : modulation index m, 0 .. 1  (sine amplitude relative to Vdc/2)
 * dA,dB : duty (0..1) to load into the compare registers of leg A / leg B
 *         using PWM mode 1.  For SPWM1_BIPOLAR leg B must run in PWM mode 2
 *         with the same compare value as A (that is what makes it the
 *         exact complement); dB is returned equal to dA in that case.
 */
static inline void spwm1_duties(spwm1_mode_t mode, uint32_t phase, float depth,
                                float *dA, float *dB)
{
    float r = depth * pwm_sin(phase);
    *dA = pwm_clamp01(0.5f + 0.5f * r);
    switch (mode) {
    case SPWM1_BIPOLAR:  *dB = *dA;                            break;
    case SPWM1_UNIPOLAR: *dB = pwm_clamp01(0.5f - 0.5f * r);   break;
    default:             *dB = 0.5f;                           break;
    }
}

/* ------------------------------------------------------------------ */
/* Three-phase modulation methods                                      */
/* ------------------------------------------------------------------ */
typedef enum {
    PWM3_SPWM  = 0,  /* pure sine; linear up to m = 1.0                        */
    PWM3_THIPWM,     /* sine + 1/6 third harmonic; linear up to m = 1.1547      */
    PWM3_SVPWM,      /* min/max zero-sequence injection (= centred SVPWM);       */
                     /*   linear up to m = 1.1547                                */
    PWM3_DPWM1,      /* discontinuous: the largest phase is clamped to a rail    */
                     /*   (60 deg per half cycle), 1/3 fewer switching events    */
    PWM3_COUNT
} pwm3_method_t;

#define PWM3_M_MAX  1.15470053838f      /* 2 / sqrt(3) */

/*
 * depth: sine amplitude relative to Vdc/2, 0 .. PWM3_M_MAX.
 * d[3] : duty of phases a, b, c (0..1) for PWM mode 1, high-side active.
 *
 * All methods add the SAME zero-sequence value v0 to all three phases, which
 * leaves the line-to-line voltages (and therefore the motor currents)
 * unchanged. Only the common-mode part, the DC-bus utilisation and the
 * switching pattern differ.
 */
static inline void pwm3_duties(pwm3_method_t method, uint32_t phase, float depth,
                               float d[3])
{
    float v[3], v0 = 0.0f;
    v[0] = depth * pwm_sin(phase);
    v[1] = depth * pwm_sin(phase - PWM_PHASE_120);
    v[2] = depth * pwm_sin(phase + PWM_PHASE_120);

    switch (method) {
    case PWM3_THIPWM:
        v0 = depth * (1.0f / 6.0f) * pwm_sin(phase * 3U);
        break;
    case PWM3_SVPWM: {
        float mx = v[0], mn = v[0];
        for (int i = 1; i < 3; i++) {
            if (v[i] > mx) mx = v[i];
            if (v[i] < mn) mn = v[i];
        }
        v0 = -0.5f * (mx + mn);
        break;
    }
    case PWM3_DPWM1: {
        int   k  = 0;
        float ak = fabsf(v[0]);
        for (int i = 1; i < 3; i++) {
            if (fabsf(v[i]) > ak) { ak = fabsf(v[i]); k = i; }
        }
        v0 = ((v[k] > 0.0f) ? 1.0f : -1.0f) - v[k];
        break;
    }
    default:
        break;
    }

    for (int i = 0; i < 3; i++) {
        d[i] = pwm_clamp01(0.5f + 0.5f * (v[i] + v0));
    }
}

static inline const char *pwm3_method_name(pwm3_method_t m)
{
    switch (m) {
    case PWM3_SPWM:  return "SPWM";
    case PWM3_THIPWM:return "SPWM + 3rd harmonic";
    case PWM3_SVPWM: return "SVPWM (min/max)";
    case PWM3_DPWM1: return "DPWM1 (60 deg clamp)";
    default:         return "?";
    }
}

#endif /* PWM_MATH_H */
