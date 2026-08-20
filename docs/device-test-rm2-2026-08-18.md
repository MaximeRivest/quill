# Device test record — reMarkable 2 — 2026-08-18

## Environment

- Device: reMarkable 2 (`armv7l`, i.MX7 Dual, ARM hard-float)
- reMarkable OS image: 3.27.3.0
- OS userspace: 5.7.126 (scarthgap)
- Kernel: 5.4.70-v1.6.3-rm11x
- Qt: 6.8.2
- Build SDK: official RM2 3.27.0.97 / 5.7.119 SDK
- Vendor plugin: SDK and device copies had identical SHA-256 digests

The build produced ARM EABI5 hard-float binaries using
`/lib/ld-linux-armhf.so.3`.

## Framebuffer and update results

Initialization consistently found one plausible external image:

- width: 1404
- height: 1872
- stride: 5616 bytes
- format: `QImage::Format_RGB32`
- model: `QUILL_MODEL_REMARKABLE_2`
- capabilities: monochrome
- pen orientation: rotate 270 degrees

Dynamic symbol inspection confirmed both 32-bit QImage external-buffer
constructor aliases. The additive `quill_get_surface` and
`quill_supports_color` APIs were exported alongside the original C ABI.

The device acceptance suite passed:

- invalid and empty rectangles were rejected;
- top-left and bottom-right clipping returned update tokens;
- 200 consecutive partial monochrome updates completed;
- the modified region was restored with a quality monochrome update;
- Paper Pro color exercises were skipped on the monochrome panel;
- shutdown completed and xochitl was restored.

The adapter and probes also accept RGB16 candidates and use RGB565 packing,
although this device selected RGB32.

## Input and demo results

Runtime input discovery found:

- `Wacom I2C Digitizer`: X 0–20966, Y 0–15725, pressure 0–4095
- `pt_mt`: 1404 by 1872 direct touchscreen, 32 slots
- `SNVS power key`

`scribble` queried the digitizer ranges through `EVIOCGABS`, selected the RM2
pen transform, initialized the vendor framebuffer, and completed timed and
interactive smoke tests. A bounded 12-step `map_demo` run completed normally;
portable surface and map-renderer tests also passed on ARM32.

Manual four-corner pen calibration was not performed during this session.

## Lifecycle results

The standalone native supervisor was cross-built for ARM32 and exercised on
the tablet. It stopped an initially active xochitl service, durably recorded
the app process group, launched a demo, handled process-directed termination,
and restored xochitl before releasing ownership. A subsequent supervised
`scribble` launch reached the running state with the expected framebuffer and
input devices.

Host integration tests cover service-query and stop/start failures, concurrent
owners, signal handling, pre-exec failures, descendant cleanup, TERM-to-KILL
escalation, stale live groups, explicit recovery, malformed records, and
interruption immediately after final state-file removal. The suite passes under
`sh` and `dash` on Linux, including a container whose PID 1 does not reap
orphaned children.

## Remaining coverage

- manual verification of all four pen corners and eraser orientation
- longer soak testing beyond 200 consecutive partial updates
- additional RM2 firmware versions
- Paper Pro hardware regression testing of the shared demo/runtime changes
