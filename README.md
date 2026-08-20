# quill

Takeover display host for the reMarkable 2 and reMarkable Paper Pro: acquires
exclusive panel ownership, stops xochitl when it is active, and drives the
e-ink panel through the vendor waveform engine (`libqsgepaper`'s
`EPFramebuffer`), with raw evdev input.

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
semantic wrappers in `src/quill.h`. Monochrome demos also support the vendor's
RGB16 framebuffer variant with correctly packed RGB565 gray values.

- `src/vendor_probe.cpp`, `src/vendor_probe.h` — clean-room Qt/vendor boundary
  and controlled framebuffer discovery
- `src/quill.h`, `src/quill_c.cpp`, `src/quill_surface.h` — C ABI over the
  engine, its trusted vendor surface/profile, coherent-layout checks, pixel
  helpers, and semantic mono/color swap wrappers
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
- `scripts/takeover.sh` — exclusive display-session owner: preserve xochitl's
  original state, run an app, and restore that state after the app exits
- `src/panel_supervisor.c` — standalone native lifecycle owner with typed
  takeover/recovery states and process-group supervision
- `scripts/panel-recover.sh` — explicit operator recovery for a stale takeover
  after its recorded app group has stopped
- `build.sh` — cross-build against the matching official RM2 or ferrari SDK;
  current SDKs include the target's `libqsgepaper.so`, with `vendor/` retained
  as a fallback for older SDKs

Exit the demos: power button, 5-finger tap, or SIGTERM.

## Build, deploy, and verification

The official SDK requires Linux. Set `QUILL_SDK` to the installed SDK root;
reMarkable publishes both x86_64- and AArch64-hosted SDKs for current releases.

```sh
QUILL_SDK=/path/to/rm2-sdk ./build.sh rm2
# or: QUILL_SDK=/path/to/paper-pro-sdk ./build.sh ferrari

./scripts/test-host.sh        # surface/runtime tests and mocked panel lifecycle
./scripts/check-release.sh    # ABI and redistribution checks
./scripts/device-suite.sh     # on-device acceptance suite (run ON the tablet,
                              # detached — see the header comment)
```

Host verification includes sanitizer-backed surface, renderer, input, and pen
tests; native takeover concurrency, failure, and recovery paths; and, on Linux,
signalfd termination and timeout edge cases. Before publishing a Git-derived archive,
run `QUILL_RELEASE_STRICT=1 ./scripts/check-release.sh`; the default mode permits
a dirty developer checkout, while strict mode also requires a clean worktree.

Minimal RM2 deployment and launch:

```sh
KEY="/path/to/remarkable/private-key"
ssh -i "$KEY" root@10.11.99.1 'mkdir -p /home/root/quill'
scp -i "$KEY" build/libquill.so build/panel-supervisor build/scribble \
    scripts/takeover.sh scripts/panel-recover.sh \
    root@10.11.99.1:/home/root/quill/
ssh -i "$KEY" root@10.11.99.1 \
    '/home/root/quill/takeover.sh /home/root/quill/scribble'
```

The pen and input devices are discovered by role and known device names. Pen
demos require live `EVIOCGABS` ranges and select an explicit transform for the
known panel geometry instead of falling back to another model's constants. The
RM2 transform swaps the axes and reverses raw X; automated smoke testing has
passed, while manual four-corner verification remains listed in the RM2 device
record.

`map_demo` runs continuously by default; pass a step count for a bounded smoke
test, for example `takeover.sh /home/root/quill/map_demo 12`.

`takeover.sh` and `panel-recover.sh` are thin entrypoints into the standalone
native supervisor. `device-suite.sh` re-enters through takeover instead of
implementing a second privileged lifecycle. Before inspecting xochitl or
touching wakelocks and vendor lock files, the supervisor atomically publishes a
durable ownership state file. A concurrent or later takeover refuses any
existing state without changing display state. The supervisor records
xochitl's original state, restarts it only when this session stopped it, and
retains ownership through the restoration attempt. Legacy kernel wakelocks are
used only when that interface exists. See the device test records in `docs/`
for model-specific results.

Service-manager calls are non-cancellable critical sections. A catchable signal
received during `systemctl` is remembered while the command and any resulting
restoration finish, then returned as exit status 129, 130, or 143. Killing the
client would not cancel a job already queued in systemd, so Quill keeps durable
ownership instead of pretending that operation can be safely abandoned.
HUP, INT, and TERM all request the same graceful TERM-first app-group cleanup;
the supervisor's own exit status still identifies the signal it received.

One atomically replaced record stores a typed lifecycle phase, original service
state, wakelock obligation, and app process group. A fork/`setsid` handshake
prevents the app from executing until its process group is durably recorded. If
the supervisor is uncatchably killed, every later takeover refuses without
signalling a stale numeric process-group ID or changing xochitl. After
confirming that the recorded group is absent, run the colocated recovery command
(`/home/root/quill/panel-recover.sh` after the deployment above, or
`scripts/panel-recover.sh` in this checkout). It restores the recorded service
state and removes stale ownership. Missing state is a no-op, and a fixed
temporary file left before the first committed record is cleaned safely.
Malformed canonical records, ambiguous launches, live app groups, and failed
restoration remain locked for inspection. Recovery serialization uses a kernel
lock, so an interrupted recovery cannot leave a second stale gate; normal
takeover still never reclaims stale ownership automatically.

Framebuffer selection and display behavior must also be tested on the target
hardware. If initialization reports multiple plausible candidates, validate them
on a development tablet and set `QUILL_AUX_BUFFER_INDEX` to the confirmed
writable auxiliary image. Never guess when selection is ambiguous.

Clean-room provenance is recorded in `CLEANROOM.md`. Quill's independently
authored source is available under the MIT license; `libqsgepaper.so` is
proprietary and is neither covered by that license nor redistributed here.

## C ABI policy

After `quill_init()` succeeds, `quill_get_surface()` is the canonical display
view. Its `quill_surface` result keeps the vendor-owned pixel pointer together
with coherent geometry, stride, format, bytes per pixel, Qt-reported logical
size, model, capabilities, and pen orientation. The intercepted external-buffer
constructor does not expose the allocator's physical capacity, so construction
stays private to the trusted vendor adapter; `quill_surface_is_coherent()` does
not validate fabricated storage. `quill_supports_color()` exposes the resolved
color capability; the scalar `quill_buffer()`/geometry getters remain for ABI
compatibility. Write through the surface (the helpers in `src/quill_surface.h`
are bounds- and format-aware), then use one of these swap calls to push dirty
rectangles:

A coherent framebuffer with an unprofiled geometry initializes as
`QUILL_MODEL_UNKNOWN`, with zero capabilities and no pen orientation. This
keeps generic mono probes available for new-hardware discovery; color and pen
features remain unavailable until an explicit profile defines them.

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
