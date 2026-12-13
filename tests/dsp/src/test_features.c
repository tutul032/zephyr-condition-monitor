/* SPDX-License-Identifier: Apache-2.0 */
/*
 * dsp_compute() on synthetic signals. Pure C, so features.h is also
 * exercised from a C translation unit.
 */

#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include <errno.h>
#include <math.h>
#include <stdint.h>

#include "dsp/features.h"

#define N        DSP_BLOCK_SIZE
#define FS       DSP_SAMPLE_RATE_HZ
#define BIN_HZ   (FS / (float)N)
#define TWO_PI   6.28318530718f
#define SQRT2    1.41421356237f
#define G_MM_S2  9806.65f

static float buf[N];
static struct dsp_features feat;
static uint32_t rng_state;

/* xorshift32; deterministic, fixed seed per test. */
static uint32_t next_random(void)
{
	uint32_t x = rng_state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng_state = x;
	return x;
}

/* (0, 1]: never 0, so logf() below is finite. */
static float uniform_open0(void)
{
	return ((float)(next_random() >> 8) + 1.0f) * (1.0f / 16777216.0f);
}

/* Standard normal, Box-Muller. */
static float gaussian(void)
{
	const float u1 = uniform_open0();
	const float u2 = uniform_open0();
	return sqrtf(-2.0f * logf(u1)) * cosf(TWO_PI * u2);
}

static void fill_sine(float amplitude_g, float f_hz, float offset_g)
{
	for (size_t i = 0; i < N; ++i) {
		buf[i] = offset_g + amplitude_g * sinf(TWO_PI * f_hz * (float)i / FS);
	}
}

static void *setup(void)
{
	zassert_ok(dsp_init());
	return NULL;
}

ZTEST_SUITE(dsp_features, NULL, setup, NULL, NULL, NULL);

/* RMS of a sine of amplitude A is A/sqrt(2) within 1 %, even with a +1 g
 * offset (gravity on z): the mean is removed. 25 Hz is 7.68 cycles per
 * block, so this also covers a residual mean from the partial cycle. */
ZTEST(dsp_features, test_sine_rms)
{
	const float a = 0.5f;

	fill_sine(a, 25.0f, 1.0f);
	zassert_ok(dsp_compute(buf, N, &feat));

	TC_PRINT("rms=%.5f expected %.5f\n", (double)feat.rms, (double)(a / SQRT2));
	zassert_within(feat.rms, a / SQRT2, 0.01f * a / SQRT2, "rms %f", (double)feat.rms);
}

/* Peak, crest factor and kurtosis of a sine with exactly 8 cycles per block
 * (zero mean, so peak = A): crest sqrt(2), kurtosis 1.5. */
ZTEST(dsp_features, test_sine_peak_crest_kurtosis)
{
	const float a = 0.5f;

	fill_sine(a, 8.0f * BIN_HZ, 1.0f);
	zassert_ok(dsp_compute(buf, N, &feat));

	TC_PRINT("peak=%.5f crest=%.4f kurtosis=%.4f\n", (double)feat.peak,
		 (double)feat.crest_factor, (double)feat.kurtosis);
	zassert_within(feat.peak, a, 0.01f * a, "peak %f", (double)feat.peak);
	zassert_within(feat.crest_factor, SQRT2, 0.02f * SQRT2, "crest %f",
		       (double)feat.crest_factor);
	zassert_within(feat.kurtosis, 1.5f, 0.02f, "kurtosis %f", (double)feat.kurtosis);
}

/* Sine at f: the interpolated FFT peak is within 0.5 Hz of f (bins are
 * 3.26 Hz wide; 160 Hz falls at bin 49.16, between bin centres), and nearly
 * all of its energy is in the band that contains f. */
ZTEST(dsp_features, test_sine_dominant_frequency_and_band)
{
	const float a = 0.3f;

	fill_sine(a, 160.0f, 0.0f);
	zassert_ok(dsp_compute(buf, N, &feat));

	float total = 0.0f;
	for (size_t b = 0; b < DSP_NUM_BANDS; ++b) {
		total += feat.band_energy[b];
	}
	TC_PRINT("dominant=%.2f Hz (bin %.2f Hz) band[50,200)=%.6f total=%.6f var=%.6f\n",
		 (double)feat.dominant_hz, (double)BIN_HZ, (double)feat.band_energy[1],
		 (double)total, (double)(feat.rms * feat.rms));

	zassert_within(feat.dominant_hz, 160.0f, 0.5f, "dominant %f Hz",
		       (double)feat.dominant_hz);
	zassert_true(feat.band_energy[1] > 0.99f * total, "band 50..200 Hz holds %f of %f",
		     (double)feat.band_energy[1], (double)total);
	/* Parseval with the Hann energy correction: bands add up to the variance. */
	zassert_within(total, feat.rms * feat.rms, 0.02f * feat.rms * feat.rms,
		       "band sum %f vs variance %f", (double)total,
		       (double)(feat.rms * feat.rms));
}

/* Velocity RMS of a 25 Hz sine of amplitude A g is A*9806.65/(2 pi 25)/sqrt(2)
 * mm/s within 3 %. */
ZTEST(dsp_features, test_velocity_rms_of_25hz_sine)
{
	const float a = 0.5f;
	const float expected = a * G_MM_S2 / (TWO_PI * 25.0f) / SQRT2;

	fill_sine(a, 25.0f, 1.0f);
	zassert_ok(dsp_compute(buf, N, &feat));

	TC_PRINT("velocity_rms=%.3f mm/s, expected %.3f\n", (double)feat.velocity_rms,
		 (double)expected);
	zassert_within(feat.velocity_rms, expected, 0.03f * expected, "velocity %f",
		       (double)feat.velocity_rms);
}

/* Gaussian noise: kurtosis 3 +/- 0.3. One block's kurtosis has a standard
 * deviation of about sqrt(24/N) = 0.15, so the mean of 16 blocks is checked
 * (sd ~0.04) rather than relying on one lucky seed. */
ZTEST(dsp_features, test_gaussian_noise_kurtosis)
{
	const int blocks = 16;
	float sum = 0.0f;

	rng_state = 12345U;
	for (int b = 0; b < blocks; ++b) {
		for (size_t i = 0; i < N; ++i) {
			buf[i] = 0.1f * gaussian();
		}
		zassert_ok(dsp_compute(buf, N, &feat));
		sum += feat.kurtosis;
	}
	const float mean = sum / (float)blocks;

	TC_PRINT("gaussian: mean kurtosis over %d blocks = %.3f\n", blocks, (double)mean);
	zassert_within(mean, 3.0f, 0.3f, "kurtosis %f", (double)mean);
}

/* Impulse train (bearing-like strikes on low noise): kurtosis > 6. */
ZTEST(dsp_features, test_impulse_train_kurtosis)
{
	rng_state = 777U;
	for (size_t i = 0; i < N; ++i) {
		buf[i] = 0.01f * gaussian() + ((i % 64U) == 0U ? 1.0f : 0.0f);
	}
	zassert_ok(dsp_compute(buf, N, &feat));

	TC_PRINT("impulse train: kurtosis=%.2f crest=%.2f\n", (double)feat.kurtosis,
		 (double)feat.crest_factor);
	zassert_true(feat.kurtosis > 6.0f, "kurtosis %f", (double)feat.kurtosis);
}

ZTEST(dsp_features, test_rejects_bad_arguments)
{
	zassert_equal(dsp_compute(buf, N - 1U, &feat), -EINVAL);
	zassert_equal(dsp_compute(NULL, N, &feat), -EINVAL);
	zassert_equal(dsp_compute(buf, N, NULL), -EINVAL);
}

/* Processing time of one block. On native_sim this reads simulated time,
 * which does not advance while code runs, so it prints 0; on hardware it is
 * the real cycle count. */
ZTEST(dsp_features, test_log_processing_time)
{
	fill_sine(0.5f, 25.0f, 1.0f);

	const uint32_t t0 = k_cycle_get_32();
	zassert_ok(dsp_compute(buf, N, &feat));
	const uint32_t cycles = k_cycle_get_32() - t0;

	TC_PRINT("dsp_compute: %u cycles, %u us (k_cycle_get_32)\n", cycles,
		 k_cyc_to_us_floor32(cycles));
}
