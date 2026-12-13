// SPDX-License-Identifier: Apache-2.0
//
// Processing pipeline: three threads joined by message queues.
//
//   sampling --(block pointer, k_msgq)--> features --(FeatureRecord, k_msgq)--> health
//
// - sampling: reads one block from the board's SampleSource, one block per
//   kBlockSize / kSampleRateHz (307 ms), on absolute deadlines.
// - features: dsp_compute() on x, y and z (dsp is not reentrant: only this
//   thread calls it).
// - health: HealthMonitor + StatusIndicator, one log line per block.
//   It also hands one TelemetryRecord per block to the board's transport
//   (transport_factory.hpp), which never blocks it.
//
// Blocks come from a static pool of 3, passed by pointer. A full queue drops
// the block or record and counts it; the sampler never blocks on a queue.

#pragma once

#include <cstdint>

#include "dsp/features.h"

namespace pipeline {

// Features of one block, as passed from the features to the health thread.
struct FeatureRecord {
	uint32_t seq;        // feature records produced since start
	float temperature_c;
	dsp_features x;
	dsp_features y;
	dsp_features z;
	uint32_t dsp_us;     // k_cycle_get_32 time for x, y and z (0 on native_sim)
};

struct Stats {
	uint32_t blocks;          // blocks handed to the features thread
	uint32_t dropped_blocks;  // block queue full: block dropped by the sampler
	uint32_t dropped_records; // record queue full: record dropped
	uint32_t resyncs;         // sampler more than one period late: pacing restarted
};

// Initialise dsp and start the three threads. Call once.
// Returns 0 or a negative errno.
int start();

// Counters; safe to call from any thread.
Stats stats();

} // namespace pipeline
