# Hardware bring-up: STWIN.box (STEVAL-STWINBX1)

The node runs today on `native_sim`, and `west build -b steval_stwinbx1 app`
compiles in CI. That proves the code is portable. It does not prove the node
works on the board. This page lists what simulation cannot show and the order
in which to bring the real board up.

Board facts this plan relies on (from Zephyr's `boards/st/steval_stwinbx1`):

- STM32U585 (Cortex-M33, FPU, 2 MB flash), 480 mAh LiPo in the kit.
- Flashing: USB DFU via STM32CubeProgrammer by default (hold **User/BOOT0**
  at reset), or SWD with an STLINK-V3MINI on the STDC14 connector (CN4).
- Console: USB CDC ACM by default, or USART2 on CN4 (115200 8N1).
- Two user LEDs: green (`led0`) and orange (`led1`). No red.
- Zephyr's devicetree describes the BlueNRG-M2 (BLE, SPI3), STTS22H
  (temperature, I2C2) and other ST sensors. It has **no IIS3DWB node and no
  EMW3080 Wi-Fi node**: both need an application overlay
  (`app/boards/steval_stwinbx1.overlay`) and, for Wi-Fi, a driver.

## What simulation cannot prove

| Area | Why `native_sim` cannot show it | How to check on the board |
|---|---|---|
| IIS3DWB FIFO timing | `ReplaySource` produces a full block on demand. The real sensor fills a FIFO at a fixed 26.7 kHz; a late read overflows it and loses samples without any error in the app. | Read the FIFO status/overflow flag every batch, count lost samples, log them next to `drops=`. Run for hours. |
| Anti-alias decimation | The replay signal is generated at 3333 Hz, already band-limited. The real sensor delivers 26.7 kHz with content up to its ~6 kHz bandwidth; decimating by 8 without a low-pass folds everything above 1666 Hz into the bands. | Low-pass before decimating (sensor LPF2 and/or CMSIS-DSP `arm_fir_decimate_f32`, cutoff below 1666 Hz). Verify with a shaker or tone sweep: a 3 kHz input must not appear near 333 Hz. |
| IRQ latency and jitter | Simulated time stops while code runs, so every deadline is met. | Toggle a GPIO in the FIFO-threshold ISR and in the sampling thread; measure ISR-to-read latency and its worst case on a scope or logic analyser, with MQTT and BLE active. |
| Sensor noise and mounting | Synthetic noise is Gaussian and chosen by us. Real noise floor, bias, resonance of the case and the mounting (magnet, stud, glue, cable tie) set what velocity RMS and kurtosis actually read. | Record the board at rest and on a known machine; compare noise floor with the datasheet; repeat with each mounting. Re-tune thresholds from measured data, not from the simulation. |
| SPI signal integrity | No wires in simulation. At 26.7 kHz × 7 bytes per FIFO word the IIS3DWB needs ~1.5 Mbit/s of reads before overhead, on a bus it shares with other sensors. | Scope SCK/MISO at the chosen clock; re-read `WHO_AM_I` periodically during streaming and count mismatches and implausible samples over hours. |
| Wi-Fi / BLE | On `native_sim` MQTT uses the host's sockets (`127.0.0.1`). The board has no network stack configured; EMW3080 has no Zephyr devicetree node. | Bring up one link (Wi-Fi via EMW3080, or BLE to a gateway), then measure reconnects, throughput and the effect of radio activity on sampling. |
| Power | A Linux process has no battery. | Measure current per mode (sampling only, + DSP, + radio) with a power analyser; estimate battery life; try tickless idle and radio duty cycling. |
| Real DSP time | The `dsp=` log field reads 0 µs on `native_sim`. | Read `dsp=` on the board. One block (x, y, z) must finish well within 307 ms, with margin for MQTT and logging. |

## Bring-up plan

Each step has a pass criterion. Do not start a step before the previous one
passes; a failure is easiest to find when only one thing changed.

1. **Build, flash, console.**
   `west build -b steval_stwinbx1 app -d build-stwin -p auto`, then
   `west flash -d build-stwin` (DFU) or with SWD.
   *Pass:* the boot banner and `zephyr-condition-monitor v0.1.0 on
   steval_stwinbx1/stm32u585xx` on the console, and the pipeline log line every ~307 ms
   (with the replay source, which also runs on the board).
2. **Real DSP time.** With the replay source still selected, read `dsp=`.
   *Pass:* well below 307 ms per block, with no `drops`. Note the figure in
   the learning log.
3. **LEDs.** Add a GPIO `Led` implementation behind `led_factory`
   (`led0`/`led1` from the devicetree) and map states to green / orange /
   orange blinking, since there is no red.
   *Pass:* the `setScenario` sequence on the replay source drives the LEDs
   as expected.
4. **Temperature (STTS22H).** Read it through the Zephyr sensor API in the
   board sample source.
   *Pass:* plausible room temperature; rises when the sensor is warmed.
5. **IIS3DWB on SPI.** Write the overlay: SPI bus, chip select and interrupt
   pins from the STWIN.box schematic, `st,iis3dwb` node, ODR 26.7 kHz,
   range. Enable `CONFIG_IIS3DWB`.
   *Pass:* `WHO_AM_I` reads correctly; single samples show ~1 g on the axis
   pointing up.
6. **FIFO and decimation.** Implement `iis3dwb_source`: FIFO watermark
   interrupt (or the Zephyr RTIO stream API), read batches, low-pass and
   decimate by 8 to 3333 Hz, fill 1024-sample blocks. Select it in
   `source_factory` for this board.
   *Pass:* no FIFO overflows for 1 h; a tone sweep shows no aliasing; block
   timing stays at 307 ms ± jitter measured on a GPIO.
7. **Health on real data.** Mount the board on a machine (or a fan with an
   added imbalance mass).
   *Pass:* normal operation stays OK; an added imbalance shows up in
   velocity RMS. Record the noise floor and re-check the thresholds.
8. **Connectivity.** Bring up Wi-Fi (EMW3080) or BLE, then switch the board
   from `NullTransport` to `MqttTransport` in `app/boards/steval_stwinbx1.conf`.
   *Pass:* telemetry on the ThingsBoard dashboard; RPC `setLed` changes the
   LED; reconnect after an access-point restart without losing samples.
9. **Power.** Measure current in each mode; enable low-power options.
   *Pass:* a measured battery-life estimate written down, and sampling
   unaffected.

Keep a note of every measured figure (DSP time, ISR latency, noise floor,
current) in [learning-log.md](learning-log.md).
