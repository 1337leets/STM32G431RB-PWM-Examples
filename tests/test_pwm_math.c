/*
 * Host-side tests for common/pwm_math.h  (run with: make host-test)
 *
 * Optional argument: path of a CSV file to write with one electrical cycle of
 * every three-phase method; tools/plot_methods.py cross-checks that data
 * against an independent numpy implementation and plots it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "pwm_math.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define CLK 170000000U
#define TWO_PI_F 6.28318530718f

static uint32_t deg_to_phase(double deg) { return (uint32_t)(deg / 360.0 * 4294967296.0); }

static void test_timer_math(void)
{
    static const uint32_t f[] = { 1, 10, 100, 1000, 10000, 20000 };
    for (unsigned i = 0; i < sizeof f / sizeof f[0]; i++) {
        double fe = (double)CLK / ((double)pwm_arr_edge(CLK, f[i]) + 1.0);
        CHECK(fabs(fe - f[i]) / f[i] < 1e-4, "edge f=%u got %.4f", f[i], fe);
    }
    CHECK(pwm_arr_center(CLK, 20000) == 4249, "center ARR for 20 kHz = %u", pwm_arr_center(CLK, 20000));
    CHECK(pwm_arr_edge(CLK, 1) == 169999999U, "1 Hz ARR");
    CHECK(pwm_ccr_from_adc12(8499, 0) == 0, "adc 0 -> 0 %%");
    CHECK(pwm_ccr_from_adc12(8499, 2048) == 4250, "adc mid -> 50 %%");
    CHECK(pwm_ccr_from_adc12(169999999U, 4095) < 170000000U, "no 32-bit overflow");
}

static void test_deadtime(void)
{
    /* every DTG byte decodes monotonic inside its range */
    CHECK(pwm_dtg_ticks(0x00) == 0 && pwm_dtg_ticks(0x7F) == 127, "range 1");
    CHECK(pwm_dtg_ticks(0x80) == 128 && pwm_dtg_ticks(0xBF) == 254, "range 2");
    CHECK(pwm_dtg_ticks(0xC0) == 256 && pwm_dtg_ticks(0xDF) == 504, "range 3");
    CHECK(pwm_dtg_ticks(0xE0) == 512 && pwm_dtg_ticks(0xFF) == 1008, "range 4");

    /* the six presets of example 04 */
    static const uint32_t want[] = { 0, 100, 250, 500, 1000, 2000 };
    for (unsigned i = 0; i < 6; i++) {
        uint32_t act;
        uint8_t dtg = pwm_dtg_encode(want[i], CLK, 1, &act);
        double err = fabs((double)act - want[i]);
        printf("  dead time %4u ns -> DTG 0x%02X = %4u ns\n", want[i], dtg, act);
        CHECK(err <= 25.0, "preset %u ns -> %u ns", want[i], act);   /* 2000 ns lands on a 47 ns grid */
    }
    uint32_t a;
    CHECK(pwm_dtg_encode(100, CLK, 1, &a) == 17, "100 ns -> 17 ticks");
    CHECK(pwm_dtg_encode(1000, CLK, 1, &a) == (0x80 | 21), "1 us -> 0x95");

    /* sweep: error never above half a step of the range in use */
    double tdts = 1e9 / CLK;
    for (uint32_t ns = 0; ns <= 5800; ns += 7) {
        uint32_t act;
        uint8_t dtg = pwm_dtg_encode(ns, CLK, 1, &act);
        double step = (dtg & 0x80) == 0 ? 1 : ((dtg & 0xC0) == 0x80 ? 2 : ((dtg & 0xE0) == 0xC0 ? 8 : 16));
        CHECK(fabs((double)act - ns) <= step * tdts / 2.0 + 1.0, "sweep %u ns -> %u ns (DTG 0x%02X)", ns, act, dtg);
    }
    /* saturation */
    CHECK(pwm_dtg_encode(100000, CLK, 1, &a) == 0xFF, "saturates at 0xFF");
    /* CKD = 2 doubles t_DTS */
    CHECK(pwm_dtg_encode(100, CLK, 2, &a) == 9 || pwm_dtg_encode(100, CLK, 2, &a) == 8, "CKD=2");
}

static void test_sine(void)
{
    pwm_sine_init();
    double worst = 0;
    for (uint32_t p = 0; p < 4000000; p++) {
        uint32_t ph = p * 1073u;                    /* sweep, wraps around */
        double ref = sin((double)ph / 4294967296.0 * 2.0 * M_PI);
        double e = fabs(ref - pwm_sin(ph));
        if (e > worst) worst = e;
    }
    printf("  sine table max error = %.2e\n", worst);
    CHECK(worst < 1e-4, "sine error %.2e", worst);

    uint32_t step = pwm_phase_step(50.0f, 20000.0f);
    double f = (double)step * 20000.0 / 4294967296.0;
    CHECK(fabs(f - 50.0) < 0.01, "50 Hz step -> %.4f Hz", f);
}

static void test_single_phase(void)
{
    double sumA = 0, sumB = 0;
    int n = 3600;
    for (int i = 0; i < n; i++) {
        uint32_t ph = deg_to_phase(i * 0.1);
        float a, b;
        spwm1_duties(SPWM1_UNIPOLAR, ph, 0.9f, &a, &b);
        CHECK(a >= 0 && a <= 1 && b >= 0 && b <= 1, "unipolar range");
        CHECK(fabsf(a + b - 1.0f) < 1e-5f, "unipolar B must be 1-A (a=%f b=%f)", a, b);
        sumA += a; sumB += b;
        float a2, b2;
        spwm1_duties(SPWM1_BIPOLAR, ph, 0.9f, &a2, &b2);
        CHECK(a2 == a && b2 == a2, "bipolar: B uses A's compare value (PWM mode 2)");
    }
    CHECK(fabs(sumA / n - 0.5) < 1e-3 && fabs(sumB / n - 0.5) < 1e-3, "mean duty 0.5");
    float a, b;
    spwm1_duties(SPWM1_UNIPOLAR, deg_to_phase(90), 1.0f, &a, &b);
    CHECK(fabsf(a - 1.0f) < 2e-3f && fabsf(b) < 2e-3f, "m=1 peak: A=1, B=0 (a=%f b=%f)", a, b);
    spwm1_duties(SPWM1_HALF_BRIDGE, deg_to_phase(90), 0.0f, &a, &b);
    CHECK(fabsf(a - 0.5f) < 1e-6f, "m=0 -> 50 %%");
}

/* Ideal (analytic) duty for the phase-to-phase comparison */
static double ideal_line(double depth, double ph_deg, int x, int y)
{
    const double ang[3] = { 0, -120, 120 };
    return 0.5 * depth * (sin((ph_deg + ang[x]) * M_PI / 180.0) - sin((ph_deg + ang[y]) * M_PI / 180.0));
}

static void test_three_phase(const char *csv_path)
{
    FILE *csv = csv_path ? fopen(csv_path, "w") : NULL;
    if (csv) fprintf(csv, "method,depth,phase_deg,da,db,dc\n");

    static const double depths[] = { 0.5, 1.0, 1.1 };
    for (int m = 0; m < PWM3_COUNT; m++) {
        for (unsigned di = 0; di < 3; di++) {
            double depth = depths[di];
            double worst = 0;
            int clamp_a = 0, any_rail = 0, n = 3600;
            for (int i = 0; i < n; i++) {
                double deg = i * 0.1;
                float d[3];
                pwm3_duties((pwm3_method_t)m, deg_to_phase(deg), (float)depth, d);
                if (csv) fprintf(csv, "%d,%.3f,%.1f,%.6f,%.6f,%.6f\n", m, depth, deg, d[0], d[1], d[2]);
                for (int x = 0; x < 3; x++) CHECK(d[x] >= 0.0f && d[x] <= 1.0f, "duty range");
                double e;
                e = fabs((d[0] - d[1]) - ideal_line(depth, deg, 0, 1)); if (e > worst) worst = e;
                e = fabs((d[1] - d[2]) - ideal_line(depth, deg, 1, 2)); if (e > worst) worst = e;
                if (d[0] <= 1e-6f || d[0] >= 1.0f - 1e-6f) clamp_a++;
                if (d[0] <= 1e-6f || d[0] >= 1.0f - 1e-6f || d[1] <= 1e-6f || d[1] >= 1.0f - 1e-6f
                    || d[2] <= 1e-6f || d[2] >= 1.0f - 1e-6f) any_rail++;
            }
            printf("  %-22s m=%.2f  line-line error %.4f  phase a on a rail %5.1f %%\n",
                   pwm3_method_name((pwm3_method_t)m), depth, worst, 100.0 * clamp_a / n);

            if (m == PWM3_SPWM && depth <= 1.0)  CHECK(worst < 2e-3, "SPWM linear to m=1");
            if (m == PWM3_SPWM && depth > 1.05)  CHECK(worst > 0.01, "SPWM must over-modulate above 1.0");
            if (m != PWM3_SPWM)                  CHECK(worst < 2e-3, "method %d must be linear at m=%.2f (err %.4f)", m, depth, worst);
            if (m == PWM3_DPWM1 && depth >= 1.0) {
                CHECK(fabs(100.0 * clamp_a / n - 100.0 / 3.0) < 1.0, "DPWM1: each phase clamped 1/3 of the time");
                CHECK(any_rail == n, "DPWM1: some phase is always on a rail");
            }
            if (m == PWM3_THIPWM && depth <= 1.0) CHECK(clamp_a == 0, "THIPWM at m<=1 never reaches a rail");
        }
    }
    if (csv) fclose(csv);
}

int main(int argc, char **argv)
{
    printf("timer math\n");   test_timer_math();
    printf("dead time\n");    test_deadtime();
    printf("sine\n");         test_sine();
    printf("single phase\n"); test_single_phase();
    printf("three phase\n");  test_three_phase(argc > 1 ? argv[1] : NULL);
    if (failures) { printf("\n%d CHECK(S) FAILED\n", failures); return 1; }
    printf("\nall tests passed\n");
    return 0;
}
