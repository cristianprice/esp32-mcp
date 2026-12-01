# ESP32 MCP Display Server

Firmware that turns an ESP32 touch display into a **Model Context Protocol (MCP) server**.
An LLM agent (Copilot CLI, Claude, MCP Inspector, …) connects over Wi-Fi and can:

- build user interfaces on the screen from **any LVGL widget**;
- **draw freely on an LVGL canvas** (shapes, gradients, text, images, raw pixels);
- arrange content for the current **screen orientation and resolution**;
- receive **touch events** from what it drew;
- take **photos with the camera** on the P4 and look at them;
- configure the device's **Wi-Fi**: join a hotspot or create one.

The reference hardware is the
[Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-3.5).
The **Waveshare ESP32-S3-Touch-LCD-7** is also supported and verified on hardware.
A small board abstraction layer keeps the UI and MCP tools portable across
both boards and their different display resolutions.

> **Status:** early development. See [Feature status](#feature-status) for what
> works today and what is planned.

---

## Contents

- [Hardware](#hardware)
- [Feature status](#feature-status)
- [Capabilities in detail](#capabilities-in-detail)
- [Architecture](#architecture)
- [Project layout](#project-layout)
- [Building and flashing](#building-and-flashing)
- [Connecting an MCP client](#connecting-an-mcp-client)
- [Adding a new board](#adding-a-new-board)
- [Security](#security)
- [Troubleshooting](#troubleshooting)

---

## Hardware

### Reference board: Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5

| Part | Details |
| --- | --- |
| Main SoC | ESP32-P4 (rev v3.x), dual-core RISC-V up to 400 MHz, 32 MB PSRAM at 200 MHz, 16 MB flash |
| Wireless | ESP32-C6 co-processor over SDIO (Wi-Fi 6 at 2.4 GHz, BLE). The P4 has no radio of its own |
| Display | 3.5" 320×480 IPS, ST7796 controller |
| Touch | Capacitive, FT6336 (single-point is used) |
| Camera | MIPI-CSI connector (OV5647 supported by the vendor examples) |
| Other | Backlight control, microSD, audio codec, USB |

### Waveshare ESP32-S3-Touch-LCD-7

The [**Waveshare ESP32-S3-Touch-LCD-7**](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-7)
(original model, not 7B) has a dedicated
`waveshare_s3_lcd7` profile: 800×480 RGB565 display, GT911 touch, CH422G I/O
expander, native Wi-Fi, 16 MB flash and 8 MB octal PSRAM. It has no camera or
software power-off. Its backlight is on/off only: brightness 0 turns it off;
values 1–100 turn it fully on and are reported as 100.

The RGB port uses a PSRAM framebuffer with internal DMA bounce buffers and
partial LVGL draw buffers. A board-owned LVGL task/recursive lock and software
rotation keep the RGB panel in its native geometry at all four orientations.
This initial port does not synchronize updates to VSYNC to eliminate tearing.
The request limit is 512 KB and the graphics buffer budget is 4 MB.

### Other boards

Any ESP32-S3 board with a display (and optionally a camera and touch) can be
supported by adding a board port; see [Adding a new board](#adding-a-new-board).
Board ports report their resolution and capabilities, and the firmware hides
features a board does not have (for example, no camera tools without a camera).

---

## Feature status

| Feature | Status |
| --- | --- |
| PlatformIO project with per-board profiles (ESP-IDF framework) | ✅ Done |
| Board HAL + Waveshare BSP port (display, touch, backlight, PSRAM) | ✅ Done, verified on hardware |
| On-device UI: status toolbar (STA + AP, SSID, IP) and home screen | ✅ Done |
| Ordered command queue for HTTP/MCP requests | ✅ Done |
| Wi-Fi manager: join a hotspot (STA) or create one (AP) | ✅ Done, verified on hardware |
| Wi-Fi configuration screen (scan, password keyboard, hotspot switch) | ✅ Done, verified on hardware |
| MCP server over Streamable HTTP (`POST /mcp`), PSRAM request bodies | ✅ Done, verified on hardware |
| MCP tools: `device_info`, `wifi_status`, `wifi_scan`, `wifi_configure`, `wifi_forget` | ✅ Done |
| UI engine + tools (`ui_render`, `ui_update`, `ui_delete`, `ui_clear`, `ui_get_tree`, `ui_list_widgets`), LVGL heap in PSRAM | ✅ Done, verified on hardware |
| Remaining LVGL widgets, `ui_widget_call`, `ui_animate` | ✅ Done, verified on hardware (32 widget types) |
| Canvas drawing, bulk pixels, PNG/JPEG/BMP images, JPEG screenshots | ✅ Done, verified on hardware |
| P4 PWR button: PMIC power-off / press again to boot | ✅ Done, verified on hardware |
| Display rotation/brightness, adaptive flex layouts, canvas scaling, layout diagnostics | ✅ Done, verified on hardware |
| Touch events for the LLM | ✅ Done, verified on hardware |
| P4 camera capture tools (`camera_capture`, `camera_status`) | ✅ Done, verified on hardware (OV5647); hidden on S3 |
| Waveshare ESP32-S3-Touch-LCD-7 board port | ✅ Done, verified on hardware (display, touch, Wi-Fi, MCP, rotation, graphics) |

---

## Capabilities in detail

### On-device UI

- **P4 PWR button:** press and release to power the board off through the AXP2101
  PMIC; press again to boot. Wi-Fi settings survive, but the UI starts fresh.
  A button held during boot is ignored until released. The hardware long-press
  shutdown remains available. This is power-off, not ESP32 deep sleep: PWR is
  wired to GPIO49, which cannot wake the P4 from deep sleep.
- A **status toolbar** at the top of every screen shows, for each interface:
  - the **station link** (the hotspot the device joined): SSID, the device's
    current IP address on that network, and the station MAC address;
  - the **soft-AP** (the device's own hotspot): SSID, IP address, and the AP
    MAC address (BSSID).
  The MAC addresses are always shown, so the device can be found in a router's
  DHCP list even before it has an IP address.
- The **home screen** has two large symbol buttons:
  - **Wi-Fi** opens Wi-Fi configuration;
  - **Start/Stop MCP** starts or stops the MCP server.
- All sizes are derived from the display resolution, so the same UI works on
  320×480, 240×240, 800×480 and other panels.

### Wi-Fi

- Two exclusive modes: **station** (join a hotspot) or **soft-AP** (create a
  hotspot); never both at once. If the station cannot connect within
  `CONFIG_WIFI_MGR_STA_TIMEOUT_S` (20 s), the device switches to its hotspot
  for that boot so it stays reachable.
- On first boot the device creates a hotspot named `ESP32-MCP` (configurable via
  `CONFIG_WIFI_MGR_AP_SSID`) with a **random WPA2 password**, which is shown on the screen. The
  hotspot is never open.
- Settings are saved in flash (NVS) and restored on boot.
- If the saved network cannot be joined within about 20 s, the device switches
  to its hotspot for the rest of that boot so it stays reachable (the saved
  network is kept and tried again on the next boot).
- Configurable from the touch screen and by the LLM through MCP tools
  (`wifi_status`, `wifi_scan`, `wifi_configure`, `wifi_forget`).
- On ESP32-P4 the standard `esp_wifi` API is provided by `esp_wifi_remote` and
  `esp_hosted`, which talk to the ESP32-C6. On ESP32-S3 the native driver is
  used. The application code is identical.

### MCP server

- Transport: **MCP Streamable HTTP**, `POST http://<device-ip>/mcp`, JSON-RPC 2.0
  (single messages and batches). Replies are plain `application/json`;
  notifications get `202 Accepted`. `GET /` shows a short info page.
- Supports `initialize` (protocol 2025-06-18, 2025-03-26, 2024-11-05), `ping`,
  `tools/list` and `tools/call`. Tool results carry `text` content plus
  `structuredContent`; tool failures come back with `isError: true` and a
  readable message. Screenshots and camera captures return JPEG image content.
- Started and stopped with the **Start/Stop MCP** button (or at boot with
  `CONFIG_MCP_AUTOSTART`). While running, the endpoint URL is shown on the
  home screen and follows the current Wi-Fi address.
- **Large requests are held in PSRAM**: request bodies, parsed JSON, decoded
  pixel/image data and responses all live in PSRAM, so a single call can carry
  up to `CONFIG_MCP_MAX_BODY_KB` (4 MB on the P4, 64 KB on boards without
  PSRAM). Oversized requests get HTTP 413 with a JSON-RPC error stating the
  limit; out-of-memory gets 503. Measured: a 2 MB request is received in about
  5 s over Wi-Fi and parsed in about 130 ms.
- Every request goes through a **FIFO command queue** that runs one command at a
  time, so commands from the LLM are applied in exactly the order they arrive.
- Tools are listed based on board capabilities (no camera → no camera tools).

Available tools:

| Tool | Purpose |
| --- | --- |
| `device_info` | System information: chip (model, revision, cores, CPU MHz, flash/PSRAM size, Wi-Fi co-processor, MAC), board (panel size, touch, camera), display (size, rotation, color depth, LVGL version, content area), firmware, memory (internal RAM and PSRAM: total, used, free, min free, largest block; UI heap), max request size, Wi-Fi summary |
| `wifi_status` | Mode, joined network, IP, RSSI, MACs, hotspot name and clients |
| `wifi_scan` | Nearby networks with signal, channel and security |
| `wifi_configure` | Switch to `sta` (join `ssid`/`password`) or `ap` (`ap_ssid`/`ap_password`); applied ~1 s after replying |
| `wifi_forget` | Forget the saved network and switch to the hotspot |
| `ui_render` | Create widgets from a JSON tree (`replace` or `append` under a parent) |
| `ui_update` | Change props of one widget (`id` + `props`) or many (`updates[]`) |
| `ui_delete` | Delete widgets by `id` / `ids[]` |
| `ui_clear` | Remove all widgets, optional `bg_color` |
| `ui_get_tree` | Widget tree with absolute geometry and current values |
| `ui_list_widgets` | Widget types, props, slots, methods, style keys, selectors, fonts, symbols, limits, display |
| `ui_widget_call` | Run a widget method (`id`, `method`, `args`), e.g. `add_point`, `set_active`, `open`, `close` |
| `ui_animate` | Animate a property (`x y w h opa angle zoom translate_x translate_y value`) or stop animations; one spec or `animations[]` |
| `canvas_create` | Append a canvas (`id`, `w`, `h`, `format`, `bg`) without replacing other widgets |
| `canvas_draw` | Ordered drawing operations; automatically create the target canvas if missing |
| `canvas_set_pixels` | Dense colors, palette indices, rows, sparse points, or base64 pixel data |
| `canvas_load_image` / `canvas_unload_image` | Load PNG/JPEG/BMP data into a reusable named reference, or release it |
| `canvas_get_image` | Return canvas pixels as an MCP JPEG image, with optional crop/downscale |
| `ui_screenshot` | Return the active screen or one widget and its children as an MCP JPEG image |
| `display_get` / `display_set` | Current geometry/brightness; rotate, change brightness, and optionally persist settings |
| `ui_layout_report` | Heuristically report parent overflow, sibling overlap and clipped labels |
| `ui_get_events` | Non-consuming cursor-based polling of widget/canvas touch events |
| `camera_capture` | Take a photo and return it as an MCP JPEG image (width, quality, flips); optionally show it on screen |
| `camera_status` | Camera readiness, sensor name, native resolution and pixel format |

### LVGL widgets

The LLM draws on a dedicated app screen whose content area starts below the
toolbar; the first `ui_render`/`ui_update` switches to it (reset the device to
return to the home screen).

```json
{"widgets": [{"type": "container", "w": "fill", "h": "fill", "flow": "column", "gap": 8,
  "children": [
    {"type": "label", "id": "title", "text": "{home} Living room",
     "style": {"font_size": 24, "text_color": "#FF8C00"}},
    {"type": "bar", "id": "hum", "w": "fill", "value": 55},
    {"type": "button", "id": "go", "text": "{ok} Apply", "w": "fill"}]}]}
```

- Widgets: `container`, `obj`, `label`, `span`, `textarea`, `arclabel`,
  `button`, `buttonmatrix`, `checkbox`, `switch`, `bar`, `slider`, `arc`,
  `spinbox`, `scale`, `led`, `spinner`, `dropdown`, `roller`, `list`, `menu`,
  `calendar`, `chart`, `table`, `tabview`, `tileview`, `win`, `msgbox`,
  `line`, `keyboard`, `qrcode`, `barcode`, `image`, `canvas`. Only types compiled into LVGL are
  offered.
- Composite widgets build their parts from a slot key: `tabs` (tabview),
  `tiles` (tileview), `pages` (menu). Slot items are a title string or an
  object with `id` and `children`. Rendering into a `win` or `msgbox` places
  children in its content area. A `keyboard` with `textarea` set types into
  that textarea.
- Common props: geometry (`x y w h min_w max_w min_h max_h align`) in pixels,
  `"N%"`, `"content"` or `"fill"`; flags (`hidden clickable scrollable checked
  disabled state`); flex (`flow` incl. orientation-aware `auto`, `gap`,
  `flex_align`, `cross_align`, `flex_grow`) and grid (`grid` + `cell`).
- `style` sets main-part styles; `styles` targets `part[:state]` selectors such
  as `indicator` or `main:pressed`. Colors are `#RRGGBB`, `#RGB` or basic
  names; `font_size` picks the nearest compiled Montserrat size.
- Text may contain `{symbol}` names (`{wifi}`, `{ok}`, `{home}`, ...).
- Unknown props and bad values produce warnings while the rest is applied;
  unknown types, duplicate ids and limit violations (`UI_ENGINE_MAX_NODES`,
  `UI_ENGINE_MAX_DEPTH` in menuconfig) fail the call with nothing changed.
- LVGL's heap uses PSRAM (`LV_USE_CUSTOM_MALLOC`); usage is reported by
  `device_info` (`memory.ui_heap`). 200 re-renders of a 15-widget dashboard
  showed no growth.
- `ui_widget_call` runs methods that are not plain props. All widgets share
  `scroll_to`, `scroll_to_view`, `get_scroll`, `move_foreground` and
  `move_background`. Type-specific methods include chart `add_point`,
  tabview `set_active`, tileview `set_tile`, menu `set_page`, dropdown
  `open`/`close`, msgbox `close`, textarea `add_text`/`delete_char`.
  `ui_list_widgets` lists them per type.
- `ui_animate` takes `from` (default: current), `to`, `duration`, `delay`,
  `path` (`linear ease_in ease_out ease_in_out overshoot bounce step`),
  `playback`, and `repeat` (count or `"infinite"`); `"stop": true` stops
  a widget's animations. `angle` is in degrees and `zoom` in percent.
- The `image` widget takes a base64 `src` (PNG/JPEG/BMP or a data URL) or a loaded
  `ref`. Its `zoom` uses 256 for 1x and `angle` uses tenths of a degree;
  `inner_align` supports `contain`, `cover`, `stretch`, `tile`, and `center`.

### Canvas drawing and screenshots

- `canvas_draw` accepts ordered `ops`: `fill`, `clear`, `rect`, `circle`,
  `line`, `polyline`, `triangle`, `polygon`, `ellipse`, `arc`, `bezier`, `text`,
  `image`, and `pixel`. Clear with an operation; delete with `ui_delete`.
  Rectangles/circles support horizontal, vertical, linear, radial, and conical
  gradients with up to eight stops.
- Canvases use `rgb565` (opaque, two bytes per pixel) or `argb8888` (with alpha,
  four bytes per pixel). Resizing or changing format clears the pixels.
  Dimensions default to the parent's content area, with a maximum of 2048 per side.
- Images are decoded from base64 PNG, JPEG, or uncompressed 24/32-bit BMP.
  `canvas_load_image` returns a named `ref` usable by image widgets and drawing
  operations. Unloading/replacing a reference does not invalidate existing
  widgets; their buffers remain alive until the widgets release them. Named
  references survive `ui_clear` but not a reboot; at most 32 may be loaded.
- `canvas_set_pixels` accepts a flat `pixels` color array plus `w`/`h`,
  rectangular `rows`, a `palette` with `indices` or `indices_str`, sparse
  `points: [{x,y,color,opa?}]`, or base64 `data` in little-endian `rgb565`,
  `rgb888`, `rgba8888`, or `l8`. Optional `scale` replicates pixels; opacity
  blends over existing pixels, and out-of-bounds pixels are clipped.
- Drawing coordinates can be **normalized** (0..1). Gradients use local pixels;
  circle/ellipse/arc coordinates are their centers. Up to 1024 operations and
  256 points per shape are accepted. A failed batch may have applied earlier items.
- `ui_screenshot` captures the active screen, including the toolbar, or a widget
  selected by `id`. `canvas_get_image` captures raw canvas pixels. Both return
  JPEG MCP image content plus dimensions and byte count, with optional `x,y,w,h`
  crop, `quality`, and aspect-preserving `max_width`/`max_height` downscaling.
  JPEG encoding runs outside the display lock; transparent canvas pixels are
  composited onto black. JPEG uses the portable software codec.
- Graphics buffers use PSRAM with a shared `UI_ENGINE_GFX_MEM_KB` budget (16 MB
  by default with PSRAM). Current usage and limits appear in
  `ui_list_widgets.graphics`; codec scratch also needs available budget.

Example `canvas_draw` arguments (creates `canvas` automatically):

```json
{
  "w": 320, "h": 240, "bg": "#101820",
  "ops": [
    {"op": "rect", "x": 12, "y": 12, "w": 296, "h": 90, "radius": 16,
     "gradient": {"type": "horizontal", "stops": ["#ff6600", "#ffcc44"]}},
    {"op": "text", "x": 24, "y": 42, "text": "Hello, canvas!", "font_size": 24},
    {"op": "circle", "x": 160, "y": 170, "r": 42, "color": "#1982ff"}
  ]
}
```

### Screen orientation

- The LLM is told the width, height, rotation, orientation and the usable area
  below the toolbar before it designs a layout.
- `display_set` accepts `rotation: 0|90|180|270` or `orientation: "portrait"|"landscape"`,
  plus `brightness: 0..100`. Rotation and brightness persist by default;
  `persist: false` makes temporary changes without overwriting saved settings.
  Settings are restored before the first screen is created. The two landscape
  directions are 90 and 270; use the one matching how the device is held.
- Percent units and `"flow": "auto"` / `"auto_wrap"` adapt on rotation.
  Home, toolbar and Wi-Fi screens use responsive layouts.
- Nodes can provide `"portrait": {...}` and `"landscape": {...}` property
  objects over their base properties. Geometry, flex/grid, cells, flags and
  styles (including part/state styles) are reversible; default or inherited
  styles are restored when an override no longer applies. Unrelated live
  values are left alone. For example:

  ```json
  {"type":"label","id":"title","text":"Status","w":"fill",
   "portrait":{"style":{"font_size":20}},
   "landscape":{"text":"System status","w":"50%","style":{"font_size":28}}}
  ```

  `ui_update` replaces each supplied orientation object; `{}` removes it.
  Simple widget state such as text/value can be restored automatically when
  exposed by `ui_get_tree`; other widget-specific overrides need an explicit
  base value in the same render/update. Structural keys, image sources and
  textarea links cannot be overridden. Canvas pixel dimensions/format/background
  use the canvas tools or `on_rotate`; use a responsive parent to resize its area.
  Retained properties have a 16 KB per-widget budget, depth limit 16, and at most
  192 distinct local style properties/selectors.
- Canvas `on_rotate` defaults to `"scale"`: aspect-fit the artwork into its
  parent's new content area and center it. An original pixel buffer is retained
  until the next drawing/pixel modification, avoiding cumulative scaling loss.
  `"keep"` centers the original buffer without resizing; `"clear"` resizes to
  the parent and clears. Explicit `ui_update` resizing still clears pixels.
- `"redraw"` resizes the canvas to its parent's new content area and replays
  its display list: every successful `canvas_draw` operation since the last
  `fill`/`clear` (or `bg`), up to 256 KB / 256 calls per canvas. Use
  `"normalized": true` so shapes keep their relative positions. Image ops need
  their `ref` to stay loaded. `canvas_set_pixels` or exceeding the limit makes
  the list non-replayable until the next `fill`/`clear`; rotation then falls
  back to `"scale"` with a warning. `ui_get_tree` reports `display_list`
  {batches, bytes, replayable}.
- `ui_layout_report` reports up to 64 overflow, overlap or clipped-label issues;
  intentional overlays and scrolling content may also be reported.
- A `display_rotated` event tells the LLM to re-check its layout.

### Touch events

- Widgets with an `id` default to `clicked`, `value_changed` and `long_pressed`.
  An `events` array replaces subscriptions; `[]` disables them. Other names:
  `focused`, `defocused`, `ready`, `cancel`, `touch`.
- Canvases also default to `touch`: press coordinates are relative to the canvas.
  Presses on blank app-screen content produce `root` touch events.
- `ui_get_events` accepts exclusive `since` (default 0) and `wait_ms` (0..10000).
  Use the returned `next` cursor for the next poll; `dropped` counts overwritten
  events. The bounded 64-entry ring is non-consuming and supports multiple clients.
  Cursors reset at reboot.
- Long polling does not lock the display, but other MCP commands wait in the
  serialized command queue. Numeric controls include a `value`; text, including
  passwords, is never queued. Programmatic updates do not emit input events.

### Camera

- `camera_capture` takes a photo and returns it as a JPEG image plus JSON info
  (size, bytes, sensor resolution). Options: `width` (160–1280, default 640; the
  height follows the sensor's 4:3 aspect), `quality` (10–95, default 70),
  `hflip`/`vflip` (the lens orientation depends on how the module is mounted),
  and `show_on_screen` to also display the photo in an image widget (`id`,
  default `camera`, optionally inside `parent`).
- `camera_status` reports whether the camera is ready, the sensor, its native
  resolution and pixel format, and whether it is streaming. Camera tools are
  only listed when the board has a camera.
- The camera is started on first use. Streaming stops after 10 s without
  captures; the first capture after that takes about 0.8 s while auto exposure
  settles, later ones about 0.2 s (1280×960 takes about 1.2 s to encode).
- P4: OV5647 on MIPI-CSI through `esp_video` (V4L2) and the P4 ISP, which
  outputs RGB565 at 1280×960; frames are box-downscaled and JPEG-encoded in
  software. S3 (planned): DVP cameras via `esp32-camera`.

### System (planned)

- `device_info`: board, chip, memory, firmware version, display and capabilities.
- `device_reboot`.

---

## Architecture

```text
 LLM client ──HTTP POST /mcp──►  MCP server (JSON-RPC)
                                      │
                                      ▼
                               cmd_queue (FIFO, one worker)
                                      │
        ┌──────────────┬──────────────┼──────────────┬──────────────┐
        ▼              ▼              ▼              ▼              ▼
   UI / widgets     canvas       wifi_manager     camera         system
        │              │              │              │
        └──── LVGL ────┘          esp_wifi API       │
              │                       │              │
 ─────────────┴───── board HAL (board_api.h) ────────┴───────────────
      boards/waveshare_p4_lcd35         boards/<other board>
      (Waveshare BSP, esp_hosted/C6)    (esp_lcd, native Wi-Fi)
```

Key rules:

- **Board independence:** application components never include board-specific
  headers; they use `board_api.h` and the capabilities it reports.
- **Display lock:** every LVGL call runs while holding the board display lock.
- **Ordering:** all remote commands are executed by the single `cmd_queue`
  worker, in arrival order.
- **Memory:** large buffers (canvas, images, JSON bodies) are allocated in PSRAM.

---

## Project layout

```text
platformio.ini                  PlatformIO environments (one per board)
CMakeLists.txt                  ESP-IDF project; selects the board port via MCP_BOARD
sdkconfig.defaults              Common Kconfig defaults (PSRAM, fonts, partitions, ...)
partitions.csv                  Flash layout (NVS, OTA data, PHY, 6 MB app)
src/main.c                      Boot sequence and wiring between components
components/
  board_api/                    Board HAL interface (display, lock, backlight, capabilities)
  cmd_queue/                    FIFO command execution for HTTP/MCP requests
  mcp_server/                   MCP transport (esp_http_server), JSON-RPC, tool registry, PSRAM allocator
  mcp_tools/                    Tool implementations, one file per area (system, Wi-Fi, ...)
  ui/                           On-device UI, one file per feature/screen
    ui.c                        Public API, locking, action dispatch
    ui_theme.c                  Colors, fonts, resolution-based sizes
    widgets/ui_toolbar.c        Wi-Fi status toolbar
    widgets/ui_action_button.c  Symbol + caption button
    screens/screen_home.c       Home screen (Wi-Fi / MCP buttons, MCP URL)
    screens/screen_wifi.c       Wi-Fi configuration screen
    ui_lv_mem.c                 LVGL heap in PSRAM
    engine/                     JSON UI engine used by the ui_* tools (core, props, styles, widgets)
  wifi_manager/                 STA / soft-AP manager with NVS persistence
boards/
  waveshare_p4_lcd35/
    sdkconfig.defaults          Board Kconfig (P4 rev3, PSRAM 200 MHz, flash, cache)
    board/                      board_api implementation using the Waveshare BSP
  waveshare_s3_lcd7/
    sdkconfig.defaults          S3 N16R8, RGB DMA/cache settings, bounded memory
    board/                      RGB display, GT911 touch, CH422G, LVGL task/rotation
  generic_s3/
    sdkconfig.defaults          ESP32-S3 Kconfig (octal PSRAM, flash)
```

---

## Building and flashing

### Requirements

- [PlatformIO Core](https://platformio.org/) **6.2.0 or newer**.
- The [pioarduino](https://github.com/pioarduino/platform-espressif32) platform
  **55.03.313** (ESP-IDF 5.5.6). It is pinned in `platformio.ini` and installed
  automatically on the first build.

The Waveshare BSP, LVGL and other dependencies are fetched by the ESP-IDF
Component Manager on the first build.

### Environments

| Environment | Board | Notes |
| --- | --- | --- |
| `waveshare_p4_lcd35` | Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5 | Reference board, default |
| `waveshare_s3_lcd7` | Waveshare ESP32-S3-Touch-LCD-7 | Original 800×480 touch model, CH422G, N16R8; not 7B |
| `generic_s3` | ESP32-S3 with 16 MB flash and 8 MB octal PSRAM | Board port not written yet; the build stops with a clear error |

### Commands

```bash
pio run -e waveshare_p4_lcd35                  # build
pio run -e waveshare_p4_lcd35 -t upload        # build and flash (/dev/ttyACM0)
pio device monitor -e waveshare_p4_lcd35       # serial log at 115200 baud

pio run -e waveshare_s3_lcd7                  # build the 7-inch S3 port
pio run -e waveshare_s3_lcd7 -t upload        # flash (override port with --upload-port)
pio device monitor -e waveshare_s3_lcd7       # USB Serial/JTAG console
```

For the S3, enter download mode by holding BOOT while pressing/releasing RESET,
then releasing BOOT. If USB is not detected, hold BOOT while connecting the USB
cable instead. After flashing, press RESET if it remains in download mode.
The USB device name may change between the USB-to-UART and native USB connectors;
check `/dev/serial/by-id/` rather than assuming `/dev/ttyACM0` is the same board.
If native USB stays in download mode after upload, an esptool watchdog reset
can start the application:

```bash
esptool --port /dev/ttyACM0 --before no-reset --after watchdog-reset chip-id
```

Opening the native USB serial console can reset this board. Attach logging
before tapping **Start MCP**, then keep that connection open during live tests.

Builds are incremental; a clean build (`pio run -t clean`) is only needed after
changing the board profile or when the build directory is corrupted.

### Build notes

- **New component directory:** PlatformIO only re-runs CMake when top-level build
  files change. After adding a component, run `touch CMakeLists.txt`.
- **Board dependencies:** P4 keeps the root `dependencies.lock`; other ports use
  `boards/<board>/dependencies.lock`. Builds in the same checkout must run
  sequentially because ESP-IDF shares the generated `managed_components/` folder.
- **New Kconfig defaults:** defaults only fill options that are missing from
  `sdkconfig.<env>`. To apply changed defaults, delete `sdkconfig.<env>` (this
  causes a full rebuild).
- **Partition table offset:** the P4 bootloader is larger than 24 KB, so the
  partition table is at `0x9000` instead of `0x8000`.
- **esp_ipa tuning workaround:** the prebuilt library in `esp_ipa` 2.5.0 also
  contains a test copy of `esp_ipa_pipeline_get_config()`, which hides the
  generated OV5647 tuning. The P4 board compiles the generated config under
  its own names (`board_ipa_config.c`) and starts the ISP pipeline itself.
- **App partition:** the application lives in an `ota_0` partition at
  `0x20000`, because PlatformIO takes the upload address from `ota_0`.

### Tests

Both board environments build successfully. The S3 port passed all 32 host/live
checks, covering screenshots, graphics, all four rotations, responsive layouts,
backlight control and camera-tool filtering. Physical button and slider events
were also verified with the screen rotated 180 degrees.

Run host-side driver and tool-schema tests with:

```bash
python -m unittest discover -s test -v
```

Without `ESP32_MCP_URL`, live device checks are skipped.

For live display, graphics and orientation checks, install Pillow in your test
environment, start MCP on the device, then run:

```bash
ESP32_MCP_URL=http://<device-ip>/mcp python -m unittest discover -s test -v
```

Live tests replace the on-device UI. Physical touch alignment and visible panel
output still need checking on the board; a screenshot alone cannot verify them.

---

## Connecting an MCP client

1. Power the board. The toolbar shows the hotspot name and IP address.
2. Either join the device's hotspot (password shown on screen), or use the
   **Wi-Fi** screen to connect the device to your network.
3. Tap **Start MCP** on the home screen.
4. Point the client at the device:

```json
{ "mcpServers": { "esp32": { "type": "http", "url": "http://192.168.4.1/mcp" } } }
```

When the device is on your network, use the URL shown under the buttons
(station IP) instead of `192.168.4.1`. Quick check with curl:

```sh
curl -s http://<device-ip>/mcp -H 'Content-Type: application/json' \
  -d '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"device_info"}}'
```

---

## Adding a new board

1. Create `boards/<name>/sdkconfig.defaults` with the chip, flash and PSRAM
   settings.
2. Create `boards/<name>/board/` with a `CMakeLists.txt`, an optional
   `idf_component.yml` for its drivers, and a C file implementing
   `components/board_api/include/board_api.h`:
   - `board_get_caps()`: name, resolution, capabilities;
   - `board_display_start()`: display, touch and LVGL;
   - `board_display_lock()` / `board_display_unlock()`;
   - `board_backlight_set()`.
3. Add an environment to `platformio.ini`:

```ini
[env:<name>]
board = <platformio-board-id>
board_build.cmake_extra_args =
    -DMCP_BOARD=<name>
    "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;boards/<name>/sdkconfig.defaults"
```

Only the selected board's directory is added to the build, so drivers for other
boards are never downloaded or compiled.

---

## Security

There is **no authentication** by design. Anyone who can reach the device on
the network can draw on the screen, use the camera and change Wi-Fi settings.
Use it only on trusted networks.

- The device's own hotspot always uses WPA2 with a random password.
- A camera indicator will be shown on screen after every capture.
- An optional bearer token may be added later.

---

## Troubleshooting

| Symptom | Cause / fix |
| --- | --- |
| Upload succeeds but the device does not boot the new app | The app must be in the `ota_0` partition at `0x20000`; do not change it to `factory` |
| `merge-bin` overlap error | Partition table must stay at `0x9000` (`CONFIG_PARTITION_TABLE_OFFSET`) |
| New component is not compiled | Run `touch CMakeLists.txt` and rebuild |
| Kconfig default change has no effect | Delete `sdkconfig.<env>` and rebuild |
| Wi-Fi does not start on P4 | The ESP32-C6 firmware must be compatible with `esp_hosted` 1.4; check the hosted version printed at boot |
