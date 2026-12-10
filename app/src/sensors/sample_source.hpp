// SPDX-License-Identifier: Apache-2.0
//
// Hardware abstraction for the vibration/temperature sensor.
//
// Application code reads samples only through SampleSource. Concrete sources
// (ReplaySource today, an IIS3DWB source on real hardware later) are created
// by the source factory (source_factory.hpp) and never named by the app.

#pragma once

#include <cstddef>
#include <cstdint>

namespace sensors {

// IIS3DWB nominal output data rate, decimated by 8 for processing. The real
// sensor source decimates the same way, so both sources deliver this rate.
inline constexpr uint32_t kSensorOdrHz = 26667;
inline constexpr uint32_t kDecimation = 8;
inline constexpr uint32_t kSampleRateHz = kSensorOdrHz / kDecimation; // 3333 Hz

// Samples per axis per block. Power of two for the FFT in dsp/.
// One block covers ~0.31 s; FFT bin width ~3.3 Hz.
inline constexpr size_t kBlockSize = 1024;

// One block of 3-axis acceleration plus the temperature for that block.
// Temperature changes slowly compared to vibration, so one value per block.
// ~12 KB: allocate statically, never on a thread stack.
struct SampleBlock {
	float x[kBlockSize]; // acceleration, g
	float y[kBlockSize]; // acceleration, g
	float z[kBlockSize]; // acceleration, g (includes +1 g gravity when mounted flat)
	float temperature_c;
};

class SampleSource {
public:
	static constexpr uint32_t kSampleRateHz = sensors::kSampleRateHz;
	static constexpr size_t kBlockSize = sensors::kBlockSize;

	// Fill `out` with the next block. Blocks until the data is available.
	// Returns 0 on success or a negative errno. Single consumer only.
	virtual int read_block(SampleBlock &out) = 0;

protected:
	// Not virtual: sources are static objects, never deleted through this
	// interface (a virtual destructor would pull in operator delete).
	~SampleSource() = default;
};

} // namespace sensors
