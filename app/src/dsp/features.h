/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Vibration feature extraction for one axis of one sample block.
 *
 * Pure C, no heap. The Hann window, FFT scratch, spectrum and RFFT instance
 * are file-static (~12 KB), so dsp_compute() is NOT reentrant: call it from
 * one thread only (the features thread).
 */

#ifndef DSP_FEATURES_H_
#define DSP_FEATURES_H_

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Must match sensors::kBlockSize and sensors::kSampleRateHz (checked in main.cpp). */
/* C header: plain macros. An enum would need a fixed base type, which C
 * cannot give, so the C++-only macro-to-enum check is off for these lines. */
/* NOLINTBEGIN(modernize-macro-to-enum) */
#define DSP_BLOCK_SIZE     1024U
#define DSP_NUM_BANDS      5U
/* NOLINTEND(modernize-macro-to-enum) */
#define DSP_SAMPLE_RATE_HZ 3333.0f

/* Velocity RMS band, ISO 10816 style. */
#define DSP_VELOCITY_F_MIN_HZ 10.0f
#define DSP_VELOCITY_F_MAX_HZ 1000.0f

/*
 * Band edges in Hz: [0,50) [50,200) [200,500) [500,1000) [1000, fs/2].
 * A bin belongs to the band that contains its centre frequency.
 */
extern const float dsp_band_edges_hz[DSP_NUM_BANDS + 1U];

struct dsp_features {
	float rms;          /* g, mean removed (gravity does not count) */
	float peak;         /* g, max |x - mean| */
	float crest_factor; /* peak / rms; 0 if rms is 0 */
	float kurtosis;     /* m4 / m2^2 (Pearson: Gaussian = 3); 0 if rms is 0 */
	float band_energy[DSP_NUM_BANDS]; /* g^2, one-sided; sum is about the variance */
	float dominant_hz;  /* strongest bin (DC excluded), refined to sub-bin
			     * accuracy by parabolic interpolation of ln(power) */
	float velocity_rms; /* mm/s over 10..1000 Hz, by integration in the frequency domain */
};

/* Build the Hann window and FFT tables. Call once before dsp_compute().
 * Returns 0, or a negative errno. */
int dsp_init(void);

/* Features of x[0..n-1]. n must be DSP_BLOCK_SIZE. x is not modified.
 * Returns 0, -EINVAL for bad arguments, or -EAGAIN if dsp_init() was not called. */
int dsp_compute(const float *x, size_t n, struct dsp_features *out);

#ifdef __cplusplus
}
#endif

#endif /* DSP_FEATURES_H_ */
