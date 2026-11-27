#!/usr/bin/env python3
"""
Cross-checks the C implementation in common/pwm_math.h against an independent
numpy implementation and draws the figures used in the READMEs (docs/*.png).

  make host-test                      # builds + runs the C tests
  ./build/test_pwm_math build/methods.csv
  python3 tools/plot_methods.py build/methods.csv

Needs numpy and matplotlib.
"""
import csv
import sys
from pathlib import Path

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

DOCS = Path(__file__).resolve().parent.parent / "docs"
DOCS.mkdir(exist_ok=True)
NAMES = ["SPWM", "SPWM + 3rd harmonic", "SVPWM (min/max)", "DPWM1 (60° clamp)"]


# ----------------------------------------------------------------------------
# independent reference implementation (numpy, float64)
# ----------------------------------------------------------------------------
def ref_three_phase(method, deg, depth):
    th = np.deg2rad(deg)
    v = depth * np.stack([np.sin(th), np.sin(th - 2 * np.pi / 3), np.sin(th + 2 * np.pi / 3)])
    if method == 0:
        v0 = np.zeros_like(th)
    elif method == 1:
        v0 = depth / 6 * np.sin(3 * th)
    elif method == 2:
        v0 = -(v.max(axis=0) + v.min(axis=0)) / 2
    else:
        k = np.argmax(np.abs(v), axis=0)
        peak = v[k, np.arange(v.shape[1])]
        v0 = np.sign(peak) - peak
    d = np.clip(0.5 + 0.5 * (v + v0), 0, 1)
    return d, v0


def crosscheck(csv_path):
    rows = list(csv.DictReader(open(csv_path)))
    worst = 0.0
    for m in range(4):
        for depth in sorted({float(r["depth"]) for r in rows}):
            sel = [r for r in rows if int(r["method"]) == m and float(r["depth"]) == depth]
            deg = np.array([float(r["phase_deg"]) for r in sel])
            c = np.array([[float(r["da"]), float(r["db"]), float(r["dc"])] for r in sel]).T
            ref, _ = ref_three_phase(m, deg, depth)
            err = np.abs(c - ref).max(axis=0)
            if m == 3:
                # DPWM1 clamps the phase with the largest |v|. Exactly where two
                # phases tie, either one is a valid choice (the common-mode offset
                # jumps there anyway), so skip those few samples.
                th = np.deg2rad(deg)
                v = np.abs(depth * np.stack([np.sin(th), np.sin(th - 2 * np.pi / 3), np.sin(th + 2 * np.pi / 3)]))
                v.sort(axis=0)
                err = err[(v[2] - v[1]) > 5e-3 * depth]
            worst = max(worst, err.max())
    print(f"C vs numpy: largest duty difference over all methods/depths = {worst:.2e}")
    assert worst < 5e-4, "C and python implementations disagree"


def plot_three_phase():
    deg = np.linspace(0, 360, 1441)
    fig, axs = plt.subplots(2, 2, figsize=(10, 6.2), sharex=True, sharey=True)
    for m, ax in enumerate(axs.flat):
        d, v0 = ref_three_phase(m, deg, 1.0)
        for i, (c, n) in enumerate(zip(["C0", "C1", "C2"], "abc")):
            ax.plot(deg, d[i], c, lw=1.3, label=f"duty {n}")
        ax.plot(deg, 0.5 + 0.5 * v0, "k--", lw=1, label="common-mode part")
        ax.set_title(NAMES[m], fontsize=10)
        ax.set_xlim(0, 360)
        ax.set_xticks(range(0, 361, 60))
        ax.grid(alpha=.3)
        if m == 0:
            ax.legend(fontsize=7, loc="lower left")
    for ax in axs[1]:
        ax.set_xlabel("electrical angle (deg)")
    for ax in axs[:, 0]:
        ax.set_ylabel("duty (0..1)")
    fig.suptitle("Three-phase modulation methods, m = 1.0 (compare values written to CCR1..3)")
    fig.tight_layout()
    fig.savefig(DOCS / "three_phase_methods.png", dpi=130)
    plt.close(fig)


# ----------------------------------------------------------------------------
# single phase: carrier comparison with a triangle, ratio fc/f1 = 21
# ----------------------------------------------------------------------------
def tri(t, fc):
    x = (t * fc) % 1.0
    return 2 * np.abs(x - 0.5)  # 1 at t=0, 0 at the middle -> counter-like triangle in [0, 1]


def single_phase(depth=0.8, ratio=21, n_cycles=1, per=4000):
    t = np.linspace(0, n_cycles, per * n_cycles, endpoint=False)  # in units of 1/f1
    fc = ratio
    c = tri(t, fc)                      # carrier 0..1
    r = depth * np.sin(2 * np.pi * t)
    dA = 0.5 + 0.5 * r
    dB_uni = 0.5 - 0.5 * r
    a = (c < dA).astype(float)          # PWM mode 1: high while CNT < CCR
    b_uni = (c < dB_uni).astype(float)
    b_bip = 1.0 - a                     # PWM mode 2 with A's compare value = exact complement
    return t, c, r, dA, a, b_uni, b_bip


def plot_single_phase():
    t, c, r, dA, a, b_uni, b_bip = single_phase()
    out_half = a                         # leg A relative to the Vdc/2 midpoint: +-0.5 -> use 0..1
    out_bip = a - b_bip
    out_uni = a - b_uni
    fig, axs = plt.subplots(4, 1, figsize=(10, 7.2), sharex=True)
    axs[0].plot(t, c, color="0.6", lw=.8, label="carrier (timer counter)")
    axs[0].plot(t, dA, "C0", lw=1.2, label="leg A reference (CCR1)")
    axs[0].plot(t, 0.5 - 0.5 * r, "C1", lw=1.2, label="leg B reference, unipolar")
    axs[0].legend(fontsize=7, ncol=3, loc="upper center")
    axs[0].set_ylabel("carrier / ref")
    axs[1].fill_between(t, 0, out_half, step="pre", color="C0", alpha=.6)
    axs[1].set_ylabel("half-bridge\nleg A: 0 / Vdc")
    axs[2].fill_between(t, 0, out_bip, step="pre", color="C3", alpha=.6)
    axs[2].set_ylabel("bipolar\n-Vdc / +Vdc")
    axs[3].fill_between(t, 0, out_uni, step="pre", color="C2", alpha=.6)
    axs[3].set_ylabel("unipolar\n-Vdc / 0 / +Vdc")
    axs[3].set_xlabel("time (one output cycle), 21 carrier periods")
    for ax in axs:
        ax.grid(alpha=.3)
    fig.suptitle("Single-phase SPWM, m = 0.8 (simulated from the same duty formulas)")
    fig.tight_layout()
    fig.savefig(DOCS / "single_phase_spwm.png", dpi=130)
    plt.close(fig)

    # spectrum check: where is the first carrier-related component?
    t, c, r, dA, a, b_uni, b_bip = single_phase(ratio=21, per=21 * 400)
    for name, y in [("bipolar", a - (1 - a)), ("unipolar", a - b_uni)]:
        spec = np.abs(np.fft.rfft(y)) / len(y) * 2
        k = np.arange(len(spec))
        fund = spec[1]
        # largest component above 5th harmonic and below 3*fc
        band = (k > 5) & (k < 3 * 21 + 5)
        kp = k[band][np.argmax(spec[band])]
        print(f"{name:9s}: fundamental {fund:.3f} (expected {0.8 if name=='bipolar' else 0.8:.3f} of Vdc), "
              f"largest high-frequency line at harmonic {kp} of f1 = {kp/21:.2f} x f_pwm, level {spec[kp]:.3f}")


def plot_deadtime():
    n = 4000
    t = np.linspace(0, 1, n)
    cnt = 1 - np.abs(2 * ((t * 1.0) % 1.0) - 1)       # one up/down period
    ccr = 0.55
    ref = (cnt < ccr).astype(float)                   # OC1REF (PWM mode 1, high while CNT < CCR)
    dt = 0.035
    # CH1 follows OC1REF rising edge delayed; CH1N = inverse, rising edge delayed
    # The signal is periodic, so look back across the start of the window too
    # (OC1REF is already high at t = 0, it went high in the previous period).
    def delay_rising(sig, d):
        k = int(d * n)
        out = sig.copy()
        for j in range(1, k + 1):
            out = out * np.roll(sig, j)
        return out
    ch1 = delay_rising(ref, dt)
    ch1n = delay_rising(1 - ref, dt)
    fig, axs = plt.subplots(4, 1, figsize=(10, 5.6), sharex=True)
    axs[0].plot(t, cnt, "0.4")
    axs[0].axhline(ccr, color="C3", ls="--", lw=1)
    axs[0].text(0.01, ccr + .04, "CCR1", color="C3", fontsize=8)
    axs[0].set_ylabel("TIM1_CNT\n(center-aligned)")
    axs[1].fill_between(t, 0, ref, step="pre", color="0.7")
    axs[1].set_ylabel("OC1REF")
    axs[2].fill_between(t, 0, ch1, step="pre", color="C0")
    axs[2].set_ylabel("CH1 (PA8)\nhigh side")
    axs[3].fill_between(t, 0, ch1n, step="pre", color="C1")
    axs[3].set_ylabel("CH1N (PA7)\nlow side")
    for ax in axs:
        ax.set_yticks([])
        ax.grid(alpha=.3)
    axs[3].set_xticks([])
    fig.suptitle("Complementary outputs with dead time (dead time exaggerated)")
    fig.tight_layout()
    fig.savefig(DOCS / "deadtime.png", dpi=130)
    plt.close(fig)


if __name__ == "__main__":
    if len(sys.argv) > 1:
        crosscheck(sys.argv[1])
    plot_three_phase()
    plot_single_phase()
    plot_deadtime()
    print("figures written to", DOCS)
