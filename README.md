# quill

Takeover display host for the reMarkable 2 and reMarkable Paper Pro: stops
xochitl and drives the e-ink panel through the vendor waveform engine
(`libqsgepaper`'s `EPFramebuffer`), with raw evdev input.

Quill is designed as a low-latency third-party drawing path without
reverse-engineering the FPGA transport frame format.

Verified targets:

- **reMarkable 2** — ARMv7 hard-float, monochrome SWTCON backend, reMarkable OS
  3.27.3.0 with the 3.27.0.97 / 5.7.119 RM2 SDK.
- **reMarkable Paper Pro** — AArch64, monochrome and color ACEP backend,
  reMarkable OS 3.27.3.0.

Quill supports two verified update classes on the Paper Pro:

- **fast mono dirty-rects** — `EPContentType::Mono`, mode `0`; best for live ink.
- **color dirty-rects** — `EPContentType::Color`, modes `3`/`4`/`5`; usable for
  static color UI, images, highlights, translucent overlays, and small partial
  region updates. Mode `1` was observed to collapse to grayscale even with
  `EPContentType::Color`.

On the Paper Pro, color is written through the captured RGB32 aux framebuffer
(`B,G,R,0xFF`) and pushed with `quill_swap_ex(..., QUILL_CONTENT_COLOR)` or the
semantic wrappers in `src/quill.h`. Monochrome clients also support the
vendor's RGB16 framebuffer variant with correctly packed RGB565 gray values.

- `src/vendor_probe.cpp`, `src/vendor_probe.h` — clean-room Qt/vendor boundary
  and controlled framebuffer discovery
- `src/quill.h`, `src/quill_c.cpp`, `src/quill_surface.h` — C ABI over the
  engine, its model-aware surface/profile, pixel helpers, and semantic
  mono/color swap wrappers
- `src/demo_runtime.*`, `src/demo_evdev.*` — compiled demo resource/event
  orchestration that blocks termination signals before vendor initialization,
  consumes them via signalfd, and discovers role-based Linux input devices
- `src/demo_surface.*`, `src/demo_cli.*`, `src/pen_*.h` — focused display setup,
  strict argument parsing, and model-aware pen mapping helpers
- `src/scribble.c` — C1 milestone: pen-to-glass latency demo (exit: pen
  side-button in hover, 5-finger tap, power button, or SIGTERM)
- `examples/vanishing_trail.c` — no-AI drawing experiment demonstrating live
  ink and delayed erasure, built as `build/vanishing_trail`
- `src/map_demo.c` — Marauder's-Map-style demo: full map render + tiny
  partial-update animated footsteps; the map is rendered procedurally
  (`marauders_map.png` is reference art, while `medium-map.gif` and
  `deviant-map.gif` are recordings)
- `src/map_renderer.c`, `src/map_renderer.h` — portable map renderer over an
  explicit `quill_surface`, tested independently of device input and startup
- `src/image_demo.cpp` — render a PNG/JPEG/etc. image through Qt's QImage
  loader, scaled to the panel
- `src/color_probe.c` — Paper Pro-only full-screen RGB/CMY color path probe
- `src/color_mode_compare.c` — side-by-side mode comparison (`1`, `3`, `4`, `5`)
- `src/color_partial_probe.c` — small dirty-rect color add/erase/churn probe
- `src/color_blend_probe.c` — software alpha, color mixing, and stacked partial
  color updates
- `src/image_anim_demo.cpp`, `src/gif_demo.cpp` — partial-update animation
  experiments (sprites over a still image; GIF playback)
- `scripts/takeover.sh` — stop xochitl, run app, ALWAYS restore xochitl
- `build.sh` — cross-build against the matching official RM2 or ferrari SDK;
  current SDKs include the target's `libqsgepaper.so`, with `vendor/` retained
  as a fallback for older SDKs

Exit the demos: power button, 5-finger tap, or SIGTERM.

## Build and verification

The official SDK requires Linux. Set `QUILL_SDK` to the installed SDK root.

```sh
QUILL_SDK=/path/to/rm2-sdk ./build.sh rm2
# or: QUILL_SDK=/path/to/paper-pro-sdk ./build.sh ferrari

./scripts/test-host.sh        # surface, runtime, input, and renderer tests
./scripts/check-release.sh    # ABI and redistribution checks
./scripts/device-suite.sh     # Paper Pro on-device suite (run ON the tablet,
                              # detached — see the header comment)
```

On Paper Pro firmware exposing legacy kernel wakelocks, `scripts/takeover.sh`
holds one while xochitl is stopped. The RM2 firmware tested here does not
expose that interface.

The pen and input devices are discovered by role and known device names. Pen
demos require live `EVIOCGABS` ranges and select an explicit transform for the
known panel geometry instead of falling back to another model's constants.

`map_demo` runs continuously by default; pass a step count for a bounded smoke
test, for example `takeover.sh /home/root/quill/map_demo 12`.

Framebuffer selection and display behavior must also be tested on the target
hardware. If initialization reports multiple valid candidates, validate them
on a development tablet and set `QUILL_AUX_BUFFER_INDEX` to the confirmed
writable auxiliary image. Never guess when selection is ambiguous.

Clean-room provenance is recorded in `CLEANROOM.md`. Quill's independently
authored source is available under the MIT license; `libqsgepaper.so` is
proprietary and is neither covered by that license nor redistributed here.

## C ABI policy

After `quill_init()` succeeds, `quill_get_surface()` returns the canonical
display view: vendor-owned pixels together with coherent geometry, stride,
format, model, capabilities, and pen orientation. The scalar
`quill_buffer()`/geometry getters remain for ABI compatibility. Pixel helpers
in `src/quill_surface.h` support both RGB32 and RGB16 surfaces.

Unknown panel geometry initializes as `QUILL_MODEL_UNKNOWN` with no optional
capabilities or pen orientation, keeping generic monochrome discovery usable
without enabling model-specific behavior. Write pixels, then use one of these
swap calls to push dirty rectangles:

```c
quill_swap_mono_fast(x, y, w, h);      // Mono, mode 0, full=0: live ink
quill_swap_mono_quality(x, y, w, h);   // Mono, mode 3, full=0
quill_swap_color(x, y, w, h);          // Color, mode 4, full=0: normal color UI
quill_swap_color_full(x, y, w, h);     // Color, mode 4, full=1: cleanup/full reveal

quill_swap_ex(x, y, w, h, mode, full, QUILL_CONTENT_COLOR); // raw escape hatch
```

Dirty rectangles are clipped at the C ABI boundary. Keep `full=0` for local
work: the vendor backend may promote `CompleteRefresh` to a whole-panel update
even when the supplied rectangle is small. `quill_swap_mono_fast()`,
`quill_swap_mono_quality()`, and `quill_swap_color()` are partial by contract.

Empirical Paper Pro findings (the RM2 is monochrome):

- `QUILL_CONTENT_COLOR + mode 3/4/5` renders color.
- `QUILL_CONTENT_COLOR + mode 1` renders grayscale/mono.
- `QUILL_CONTENT_MONO` renders grayscale/mono regardless of mode.
- Small partial color dirty-rects work; software-composited transparency and
  stacked color updates are viable. There is no hardware alpha channel — alpha
  means preblend in software, then write opaque RGB pixels.
