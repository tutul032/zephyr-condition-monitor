/* SPDX-License-Identifier: Apache-2.0 */

#include "dsp/features.h"

#include <errno.h>
#include <math.h>
#include <stdbool.h>

#include <arm_math.h>

#define N         DSP_BLOCK_SIZE
#define FS        DSP_SAMPLE_RATE_HZ
#define BIN_HZ    (FS / (float)N)
#define TWO_PI    6.28318530718f
#define G_TO_MM_S2 9806.65f /* 1 g in mm/s^2 */

const float dsp_band_edges_hz[DSP_NUM_BANDS + 1U] = {0.0f, 50.0f, 200.0f, 500.0f, 1000.0f,
						      FS / 2.0f};

/* Not shared between threads: see features.h. */
static float hann[N];
static float scratch[N]; /* windowed input; arm_rfft_fast_f32 overwrites it */
static float spectrum[N]; /* packed: [DC, Nyquist, re1, im1, ..., re(N/2-1), im(N/2-1)] */
static arm_rfft_fast_instance_f32 rfft;
static float power_scale; /* 2 / (N * sum(w^2)): one-sided |X_k|^2 -> g^2 */
static bool initialised;

int dsp_init(void)
{
	if (arm_rfft_fast_init_f32(&rfft, N) != ARM_MATH_SUCCESS) {
		return -EINVAL;
	}

	/* Periodic Hann window, and its energy for the Parseval scaling. */
	float sum_w2 = 0.0f;
	for (size_t i = 0; i < N; ++i) {
		hann[i] = 0.5f - 0.5f * cosf(TWO_PI * (float)i / (float)N);
		sum_w2 += hann[i] * hann[i];
	}
	power_scale = 2.0f / ((float)N * sum_w2);
	initialised = true;
	return 0;
}

static size_t band_of(float f_hz)
{
	for (size_t b = 1; b < DSP_NUM_BANDS; ++b) {
		if (f_hz < dsp_band_edges_hz[b]) {
			return b - 1U;
		}
	}
	return DSP_NUM_BANDS - 1U;
}

/* Time domain: mean removed, then RMS, peak, crest factor, kurtosis. */
static void time_features(const float *x, float mean, struct dsp_features *out)
{
	float m2 = 0.0f;
	float m4 = 0.0f;
	float peak = 0.0f;
	for (size_t i = 0; i < N; ++i) {
		const float d = x[i] - mean;
		const float d2 = d * d;
		m2 += d2;
		m4 += d2 * d2;
		peak = fmaxf(peak, fabsf(d));
	}
	m2 /= (float)N;
	m4 /= (float)N;

	out->rms = sqrtf(m2);
	out->peak = peak;
	out->crest_factor = out->rms > 0.0f ? peak / out->rms : 0.0f;
	out->kurtosis = m2 > 0.0f ? m4 / (m2 * m2) : 0.0f;
}

/* One-sided power of bin k (1..N/2) of the last spectrum, in g^2. */
static float bin_power(size_t k)
{
	if (k == N / 2U) {
		/* Nyquist: real, stored in spectrum[1], not doubled. */
		return 0.5f * power_scale * spectrum[1] * spectrum[1];
	}
	const float re = spectrum[2U * k];
	const float im = spectrum[2U * k + 1U];
	return power_scale * (re * re + im * im);
}

/*
 * Sub-bin peak position: fit a parabola through ln(power) of bins k-1, k, k+1
 * and return its vertex as a fractional bin. With a Hann window the main lobe
 * is close to Gaussian, so the log-domain fit has a much smaller bias than a
 * fit on linear power. Falls back to k at the spectrum edges or on zero power.
 */
static float interpolated_bin(size_t k)
{
	if (k < 2U || k >= N / 2U) {
		return (float)k;
	}
	const float p_lo = bin_power(k - 1U);
	const float p_mid = bin_power(k);
	const float p_hi = bin_power(k + 1U);
	if (p_lo <= 0.0f || p_mid <= 0.0f || p_hi <= 0.0f) {
		return (float)k;
	}
	const float a = logf(p_lo);
	const float b = logf(p_mid);
	const float c = logf(p_hi);
	const float denom = a - 2.0f * b + c;
	if (denom >= 0.0f) { /* not a maximum */
		return (float)k;
	}
	const float delta = 0.5f * (a - c) / denom;
	return (float)k + fmaxf(-0.5f, fminf(0.5f, delta));
}

/* Frequency domain: band energies, dominant frequency, velocity RMS. */
static void spectral_features(const float *x, float mean, struct dsp_features *out)
{
	for (size_t i = 0; i < N; ++i) {
		scratch[i] = (x[i] - mean) * hann[i];
	}
	arm_rfft_fast_f32(&rfft, scratch, spectrum, 0);

	for (size_t b = 0; b < DSP_NUM_BANDS; ++b) {
		out->band_energy[b] = 0.0f;
	}
	float best_power = -1.0f;
	size_t best_bin = 1;
	float vel2 = 0.0f; /* (mm/s)^2 */

	/* k = 0 (DC) is ~0 after mean removal and has no frequency: skipped. */
	for (size_t k = 1; k <= N / 2U; ++k) {
		const float power = bin_power(k);
		const float f = (float)k * BIN_HZ;

		out->band_energy[band_of(f)] += power;
		if (power > best_power) {
			best_power = power;
			best_bin = k;
		}
		if (f >= DSP_VELOCITY_F_MIN_HZ && f <= DSP_VELOCITY_F_MAX_HZ) {
			/* a(t) = A sin(wt)  ->  v(t) = -A/w cos(wt): divide by w = 2 pi f. */
			const float gain = G_TO_MM_S2 / (TWO_PI * f);
			vel2 += power * gain * gain;
		}
	}

	out->dominant_hz = interpolated_bin(best_bin) * BIN_HZ;
	out->velocity_rms = sqrtf(vel2);
}

int dsp_compute(const float *x, size_t n, struct dsp_features *out)
{
	if (x == NULL || out == NULL || n != N) {
		return -EINVAL;
	}
	if (!initialised) {
		return -EAGAIN;
	}

	float sum = 0.0f;
	for (size_t i = 0; i < N; ++i) {
		sum += x[i];
	}
	const float mean = sum / (float)N;

	time_features(x, mean, out);
	spectral_features(x, mean, out);
	return 0;
}
