# cf-input-bridge

**Decouple Android Automotive Cuttlefish multitouch input from WebRTC — bridging host physical touchscreens directly into Cuttlefish's `virtio-input` (`cf_vhost_user_input`) pipeline with zero guest Android changes.**

Companion project to [`cf-audio-reroute`](https://github.com/neurawin-ai/cf-audio-reroute). Together with native Wayland display routing (`crosvm --wayland-sock=`), `cf-input-bridge` removes WebRTC and Chromium completely from the local development bench while keeping **100% of Cuttlefish's virtual in-vehicle interfaces** (VHAL proxy, CAN/VSS, GNSS, vehicle sensors) intact inside an unmodified AAOS guest.

```text
Physical Touchscreen (/dev/input/eventN, EVIOCGRAB)
  └─► cf-input-bridge (C++17 host daemon)
        ├── TouchSource  (evdev implemented; Wayland / X11 / Win32 / macOS adapter interfaces)
        ├── Calibration  (libinput-style 3×3 affine matrix: rotate / flip / crop)
        ├── MtEncoder    (MT Type-B slot & tracking-ID allocator matching Cuttlefish wire shape)
        └── TouchSink    (cf-stream Unix socket | /dev/uinput test harness)
              │
              ▼  /run/user/<uid>/cf-input-bridge/touch_0.sock
      cf-input-attach (reconnecting relay exec'd by wrapper hook; keeps run_cvd PID)
              │  8-byte virtio_input_event frames (whole SYN_REPORT frames only)
              ▼  stdin
      cf_vhost_user_input.real (touchscreen_spec_0)
              │  vhost-user touch_0.sock
              ▼
      crosvm ──► Guest AAOS ("Cuttlefish Vhost User Multitouch Touchscreen 0")
```

---

## Architecture & Extensibility Pattern

`cf-input-bridge` separates **platform input capture** from **VMM delivery** through two clean C++17 interfaces in [`src/touch_model.h`](src/touch_model.h):

| Layer | Implemented (v1) | Documented Adapter Blueprints |
|---|---|---|
| **`TouchSource`** | **Linux `evdev`** (`src/source_evdev.cpp`): auto-detects `INPUT_PROP_DIRECT` + `ABS_MT_POSITION_X`, exclusive `EVIOCGRAB`, handles `SYN_DROPPED` via `EVIOCGMTSLOTS`. | **Wayland (`wl_touch`)**: bind `wl_seat` on a host compositor surface for windowed guests.<br>**X11 (`XInput2`)**: `XI_TouchBegin/Update/End` mapped via `--calibration` crop matrix.<br>**Windows (`WM_POINTER`) / macOS (`NSTouch`)**: normalize contact coordinates to `[0, 1]` and emit `TouchFrame`. |
| **Core** | **Normalized `TouchFrame` → `CalibrationMatrix` → `MtEncoder`**: OS-independent, zero dependencies, builds and runs unit + TSan tests on macOS and Linux. | — |
| **`TouchSink`** | **Cuttlefish stream (`cf-stream`)**: Unix `SOCK_STREAM` server + `cf-input-attach` reconnecting relay (auto-reads guest axes from `touchscreen_spec_N`).<br>**Linux `uinput`**: creates `/dev/uinput` virtual multitouch panel for `evtest` testing or QEMU `input-linux`. | **Cuttlefish `--server_fd` (post-1.57.15)**: connect directly as a multi-client `UnixSocketEventSource` without replacing `stdin`.<br>**`crosvm --input multi-touch` socket**: write identical 8-byte `virtio_input_event` frames directly to a `crosvm` input socket. |

### Why `cf-input-attach` Uses a Reconnecting Relay

Cuttlefish's `cf_vhost_user_input` (`1.57.15`) reads 8-byte `virtio_input_event` frames from `stdin` and **exits permanently on EOF**. Putting `cf-input-attach` between the bridge and `cf_vhost_user_input.real`:
1. Preserves the exact PID launched by `run_cvd` (parent `execv`s `cf_vhost_user_input.real`; child owns the relay loop).
2. Reconnects automatically every `500 ms` if `cf-input-bridge` restarts — no Cuttlefish reboot needed.
3. Buffers bytes until `SYN_REPORT` and synthesizes a clean lift-all frame (`ABS_MT_TRACKING_ID = -1`, `BTN_TOUCH = 0`, `SYN_REPORT`) if the bridge disconnects mid-gesture.
4. Sends a single-line JSON hello containing `--device-config` so `cf-input-bridge` parses the live guest axis ranges directly from `touchscreen_spec_N` (no hard-coded resolutions).

---

## Building & Running Tests

Zero external runtime dependencies (C++17 + CMake + POSIX/Linux headers).

### Build & run unit tests (macOS or Linux)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/cf-input-tests
```

### ThreadSanitizer verification
```bash
cmake -B build-tsan -DCMAKE_CXX_FLAGS="-fsanitize=thread -g"
cmake --build build-tsan -j
./build-tsan/cf-input-tests
```

---

## Quick Start on Linux (Raspberry Pi 5 / Cuttlefish Bench)

### 1. Local `uinput` smoke test (no Cuttlefish required)
```bash
./build/cf-input-bridge --source evdev:auto --sink uinput --verbose
# In another terminal, inspect the virtual touchscreen with evtest:
evtest
```

### 2. Install the reversible `cf_vhost_user_input` hook
```bash
chmod +x hooks/install-input-hook.sh hooks/uninstall-input-hook.sh
./hooks/install-input-hook.sh /usr/lib/cuttlefish-common/bin/cf_vhost_user_input
```
*(When `cf-input-bridge` is stopped, the wrapper execs `cf_vhost_user_input.real` untouched and stock WebRTC browser touch works normally. Run `./hooks/uninstall-input-hook.sh` anytime to restore the original binary. Note: a `cuttlefish-base` apt upgrade overwrites the wrapper; re-running `install-input-hook.sh` safely refreshes `.real`.)*

### 3. Start `cf-input-bridge` before launching Cuttlefish
```bash
./build/cf-input-bridge --source evdev:auto --sink cf-stream:index=0
```
*(Note: `evdev` exclusively grabs the touchscreen via `EVIOCGRAB` while running so taps do not double-trigger on the host desktop. Pass `--no-grab` only for debugging. Ensure your user is in the `input` group so no root privileges are needed.)*

### 4. Native Wayland Display Redirect & Zero-Copy Color Shim (Optional Companion)

To remove Chromium and Cuttlefish's software WebRTC VP8 video encoder completely on a local Linux Wayland bench (e.g., `labwc` / `wlroots` on Raspberry Pi 5):

1. **Install the unified `crosvm` wrapper + zero-copy color shim** (preserves `cf-audio-reroute`'s `--sound=` redirect and `crosvm.real` backup):
   ```bash
   chmod +x hooks/install-display-hook.sh hooks/crosvm.wrapper
   ./hooks/install-display-hook.sh /usr/lib/cuttlefish-common/bin/crosvm
   ```
   *Why `libcf_wl_format_shim.so`?* Upstream `crosvm` (`display_wl.c`) tags `wl_shm` buffers as `WL_SHM_FORMAT_XRGB8888`, whereas Android SurfaceFlinger / `gfxstream` writes `RGBA8888` bytes (`WL_SHM_FORMAT_XBGR8888`). Cuttlefish's internal `webRTC` Wayland server ignores the tag; standards-compliant compositors (`labwc`) obey it, swapping Red and Blue. When `libwayland-dev` is present at build time, CMake builds `libcf_wl_format_shim.so` (`src/wl_format_shim.c`), which intercepts `wl_proxy_marshal_array_flags` once at swapchain buffer creation to rewrite `XRGB8888 → XBGR8888` (`ARGB8888 → ABGR8888`) with **zero pixel copies and zero runtime CPU overhead**.

2. **Point `crosvm` to the host Wayland compositor** by writing the target file before `cvd start`:
   ```bash
   echo "wayland:/run/user/$(id -u)/wayland-0" > /run/user/$(id -u)/cf-display.target
   ```
   *(Delete `/run/user/$(id -u)/cf-display.target` and restart Cuttlefish anytime to return cleanly to stock WebRTC display.)*

3. **Borderless fullscreen rule for `labwc`** (`~/.config/labwc/rc.xml`, then `pkill -HUP -x labwc`):
   ```xml
   <windowRules>
     <windowRule title="crosvm" serverDecoration="no">
       <action name="MoveTo" x="0" y="0"/>
       <action name="ToggleFullscreen"/>
     </windowRule>
   </windowRules>
   ```
   *(Raspberry Pi 5 / Broadcom V3D 7.1 note: if `SurfaceView` layers such as map viewports render solid red due to `gfxstream` `CompositorVk` memory-type failures, run `adb shell 'su 0 service call SurfaceFlinger 1008 i32 1'` after boot to disable HWC overlays.)*

### 5. Calibration examples (`--calibration "a b c d e f"`)
```bash
# Identity (default)
--calibration "1 0 0 0 1 0"

# 90° clockwise rotation
--calibration "0 1 0 -1 0 1"

# 180° rotation (upside-down panel)
--calibration "-1 0 1 0 -1 1"

# Horizontal flip
--calibration "-1 0 1 0 1 0"
```

---

## Known Limitations & Roadmap

- **Browser (WebRTC) touch coexistence (v1 limitation):** While `cf-input-bridge` is attached, `cf-input-attach` quietly drains the original `webRTC` `stdin` fd so `webRTC` stays healthy without blocking or hitting `EPIPE`, and only physical touch drives the guest. **Roadmap (v2):** slot-remapping merge inside `cf-input-attach` (or native multi-client `--server_fd` support on Cuttlefish releases newer than `1.57.15`).
- **X11 display redirect (`--x-display`):** Documented as a companion hook pattern for X11 hosts alongside native Wayland (`--wayland-sock=`), not yet tested on Pi OS Wayland (`labwc`).

---

## License

Licensed under the [Apache License, Version 2.0](LICENSE).
