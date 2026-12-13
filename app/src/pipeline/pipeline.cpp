// SPDX-License-Identifier: Apache-2.0

#include "pipeline/pipeline.hpp"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <math.h>

#include "control/commands.hpp"
#include "control/status.hpp"
#include "health/health_monitor.hpp"
#include "led/led_factory.hpp"
#include "led/status_indicator.hpp"
#include "sensors/sample_source.hpp"
#include "sensors/source_factory.hpp"
#include "telemetry/telemetry_record.hpp"
#include "transport/transport_factory.hpp"

LOG_MODULE_REGISTER(pipeline, LOG_LEVEL_INF);

static_assert(DSP_BLOCK_SIZE == sensors::kBlockSize, "dsp and sensors block sizes differ");
static_assert(DSP_SAMPLE_RATE_HZ == static_cast<float>(sensors::kSampleRateHz),
	      "dsp and sensors sample rates differ");

namespace pipeline {

namespace {

using sensors::SampleBlock;

// One block being filled, one queued, one being processed. With a block
// queue of one slot, a successful put always leaves a free block (see
// sampling_entry), so the sampler never waits for memory.
constexpr size_t kPoolSize = 3;
constexpr size_t kBlockQueueDepth = kPoolSize - 2;

SampleBlock pool[kPoolSize]; // ~12 KB each

alignas(SampleBlock *) char free_q_buf[kPoolSize * sizeof(SampleBlock *)];
alignas(SampleBlock *) char block_q_buf[kBlockQueueDepth * sizeof(SampleBlock *)];
alignas(FeatureRecord) char features_q_buf[CONFIG_APP_FEATURES_QUEUE_DEPTH * sizeof(FeatureRecord)];
k_msgq free_q;     // free blocks, sampling <- features
k_msgq block_q;    // full blocks, sampling -> features
k_msgq features_q; // FeatureRecord, features -> health

K_THREAD_STACK_DEFINE(sampling_stack, CONFIG_APP_SAMPLING_STACK_SIZE);
K_THREAD_STACK_DEFINE(features_stack, CONFIG_APP_FEATURES_STACK_SIZE);
K_THREAD_STACK_DEFINE(health_stack, CONFIG_APP_HEALTH_STACK_SIZE);
k_thread sampling_thread;
k_thread features_thread;
k_thread health_thread;

atomic_t blocks_count;
atomic_t dropped_blocks;
atomic_t dropped_records;
atomic_t resyncs;

// Block pointer queues: typed wrappers around k_msgq.
int put_block(k_msgq *q, SampleBlock *blk)
{
	return k_msgq_put(q, static_cast<const void *>(&blk), K_NO_WAIT);
}

int get_block(k_msgq *q, SampleBlock **blk, k_timeout_t timeout)
{
	return k_msgq_get(q, static_cast<void *>(blk), timeout);
}

// Ticks from the start of pacing to the end of block n. Exact integer maths
// on the full count, so rounding never accumulates into drift.
int64_t block_deadline_ticks(uint64_t n)
{
	return static_cast<int64_t>(n * sensors::kBlockSize * CONFIG_SYS_CLOCK_TICKS_PER_SEC /
				    sensors::kSampleRateHz);
}

void sampling_entry(void * /*p1*/, void * /*p2*/, void * /*p3*/)
{
	sensors::SampleSource &source = sensors::default_source();
	SampleBlock *cur = nullptr;
	(void)get_block(&free_q, &cur, K_NO_WAIT); // the pool is full at start

	int64_t t0 = k_uptime_ticks();
	uint64_t n = 0;

	while (true) {
		const int rc = source.read_block(*cur);
		if (rc != 0) {
			LOG_ERR("read_block failed: %d", rc);
		} else if (put_block(&block_q, cur) == 0) {
			atomic_inc(&blocks_count);
			if (get_block(&free_q, &cur, K_NO_WAIT) != 0) {
				// Unreachable with kBlockQueueDepth = kPoolSize - 2: after a
				// successful put at most one block is queued and one is
				// being processed, so one is free.
				LOG_ERR("block pool exhausted");
				k_oops();
			}
		} else {
			atomic_inc(&dropped_blocks); // keep `cur`, overwrite it next time
		}

		// Pace on absolute deadlines: a slow read_block() (a real sensor
		// waiting for its FIFO) shortens the sleep instead of adding to it.
		++n;
		const int64_t now = k_uptime_ticks();
		int64_t deadline = t0 + block_deadline_ticks(n);
		if (now - deadline > block_deadline_ticks(1)) {
			// More than a period late: restart pacing, do not burst.
			atomic_inc(&resyncs);
			t0 = now;
			n = 0;
			deadline = now;
		}
		if (deadline > now) {
			k_sleep(K_TIMEOUT_ABS_TICKS(deadline));
		}
	}
}

void features_entry(void * /*p1*/, void * /*p2*/, void * /*p3*/)
{
	uint32_t seq = 0;

	while (true) {
		SampleBlock *blk = nullptr;
		(void)get_block(&block_q, &blk, K_FOREVER);

		FeatureRecord rec{};
		rec.seq = seq++;
		rec.temperature_c = blk->temperature_c;

		const uint32_t t0 = k_cycle_get_32();
		int rc = dsp_compute(blk->x, sensors::kBlockSize, &rec.x);
		if (rc == 0) {
			rc = dsp_compute(blk->y, sensors::kBlockSize, &rec.y);
		}
		if (rc == 0) {
			rc = dsp_compute(blk->z, sensors::kBlockSize, &rec.z);
		}
		// k_cycle_get_32 counts simulated time on native_sim, which does not
		// advance during computation: 0 us there, real on hardware.
		rec.dsp_us = k_cyc_to_us_floor32(k_cycle_get_32() - t0);

		// Cannot fail: the free queue holds the whole pool.
		(void)put_block(&free_q, blk);

		if (rc != 0) {
			LOG_ERR("dsp_compute failed: %d", rc);
		} else if (k_msgq_put(&features_q, &rec, K_NO_WAIT) != 0) {
			atomic_inc(&dropped_records);
		}
	}
}

telemetry::AxisSummary summary(const dsp_features &f)
{
	return telemetry::AxisSummary{f.velocity_rms, f.rms, f.kurtosis, f.crest_factor};
}

telemetry::TelemetryRecord make_telemetry(const FeatureRecord &rec, const health::Status &st,
					  led::Color color, uint32_t drops)
{
	telemetry::TelemetryRecord t{};
	t.x = summary(rec.x);
	t.y = summary(rec.y);
	t.z = summary(rec.z);
	t.dominant_hz_x = rec.x.dominant_hz;
	static_assert(telemetry::kBands == DSP_NUM_BANDS, "band count differs");
	for (size_t b = 0; b < telemetry::kBands; ++b) {
		t.bands_x[b] = rec.x.band_energy[b];
	}
	t.temp_c = rec.temperature_c;
	t.state = st.level;
	t.trigger = st.trigger;
	t.led = color;
	t.drops = drops;
	return t;
}

void health_entry(void * /*p1*/, void * /*p2*/, void * /*p3*/)
{
	transport::Transport &tx = transport::default_transport();

	health::HealthMonitor monitor;
	led::StatusIndicator indicator{led::default_led()};
	indicator.show(monitor.level());

	while (true) {
		FeatureRecord rec{};
		(void)k_msgq_get(&features_q, &rec, K_FOREVER);

		// Remote commands (RPC): applied here, the only thread that owns the
		// monitor and the indicator. At most one block (~307 ms) late.
		control::Command cmd;
		while (control::take(cmd)) {
			if (!control::apply(cmd, monitor, indicator)) {
				LOG_WRN("command rejected (invalid thresholds)");
			}
		}

		const health::Inputs in{
			fmaxf(rec.x.velocity_rms, rec.y.velocity_rms),
			fmaxf(rec.x.kurtosis, rec.y.kurtosis),
			rec.temperature_c,
		};
		const health::Status st = monitor.update(in);
		indicator.show(st.level);

		const led::Color color = led::default_led().color();
		control::Snapshot snap;
		snap.level = st.level;
		snap.trigger = st.trigger;
		snap.led = color;
		snap.led_auto = !indicator.overridden();
		snap.thresholds = monitor.thresholds();
		control::publish(snap);

		const auto blocks_dropped = static_cast<uint32_t>(atomic_get(&dropped_blocks));
		const auto records_dropped = static_cast<uint32_t>(atomic_get(&dropped_records));
		(void)tx.offer(make_telemetry(rec, st, color,
					      blocks_dropped + records_dropped + tx.dropped()));

		LOG_INF("seq=%u state=%s(%s) vel=%.2f mm/s kurt=%.2f temp=%.1f C dom_x=%.1f Hz "
			"led=%s dsp=%u us drops=%u/%u tx_drops=%u",
			rec.seq, health::level_name(st.level), health::metric_name(st.trigger),
			static_cast<double>(in.velocity_rms_mm_s), static_cast<double>(in.kurtosis),
			static_cast<double>(in.temperature_c), static_cast<double>(rec.x.dominant_hz),
			led::color_name(color), rec.dsp_us, static_cast<unsigned>(blocks_dropped),
			static_cast<unsigned>(records_dropped), static_cast<unsigned>(tx.dropped()));
	}
}

} // namespace

int start()
{
	const int rc = dsp_init();
	if (rc != 0) {
		return rc;
	}

	// Before the transport: its thread may post commands (RPC).
	control::init();

	// Telemetry is optional: a transport that cannot start (e.g. no access
	// token) has logged why; sampling, features and health run regardless.
	(void)transport::default_transport().start();

	k_msgq_init(&free_q, free_q_buf, sizeof(SampleBlock *), kPoolSize);
	k_msgq_init(&block_q, block_q_buf, sizeof(SampleBlock *), kBlockQueueDepth);
	k_msgq_init(&features_q, features_q_buf, sizeof(FeatureRecord),
		    CONFIG_APP_FEATURES_QUEUE_DEPTH);
	for (SampleBlock &b : pool) {
		(void)put_block(&free_q, &b);
	}

	// Consumers first, so the first block finds them waiting.
	k_thread_create(&health_thread, health_stack, K_THREAD_STACK_SIZEOF(health_stack),
			health_entry, nullptr, nullptr, nullptr, CONFIG_APP_HEALTH_PRIORITY, 0,
			K_NO_WAIT);
	k_thread_name_set(&health_thread, "health");
	k_thread_create(&features_thread, features_stack, K_THREAD_STACK_SIZEOF(features_stack),
			features_entry, nullptr, nullptr, nullptr, CONFIG_APP_FEATURES_PRIORITY, 0,
			K_NO_WAIT);
	k_thread_name_set(&features_thread, "features");
	k_thread_create(&sampling_thread, sampling_stack, K_THREAD_STACK_SIZEOF(sampling_stack),
			sampling_entry, nullptr, nullptr, nullptr, CONFIG_APP_SAMPLING_PRIORITY, 0,
			K_NO_WAIT);
	k_thread_name_set(&sampling_thread, "sampling");
	return 0;
}

Stats stats()
{
	return Stats{
		static_cast<uint32_t>(atomic_get(&blocks_count)),
		static_cast<uint32_t>(atomic_get(&dropped_blocks)),
		static_cast<uint32_t>(atomic_get(&dropped_records)),
		static_cast<uint32_t>(atomic_get(&resyncs)),
	};
}

} // namespace pipeline
