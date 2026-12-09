# ES3C40P RTSP Viewer

Firmware that turns the **LCDWIKI ES3C40P** (4.0" ESP32-S3 touch display, 480x320) into a small,
battery-powered monitor for **IP cameras and DVRs**. It plays RTSP streams with sound, one camera
per screen; swipe to switch between them. The number of screens follows the number of URLs you
configure.

Built with ESP-IDF 5.4, no LVGL, no cloud.

**Where to get the board:** search for "ES3C40P" on [Amazon](https://www.amazon.com/s?k=ES3C40P+ESP32-S3+4.0+inch+display)
(often sold under the Hosyond brand). Check that the listing names the ESP32-S3, the ST7796S display
and the FT6336U touch controller; similar 4" boards with an ESP32 (not S3), a resistive touch panel or a
480x480 screen will not work. Vendor documentation: [lcdwiki.com/ES3C40P](https://www.lcdwiki.com/res/ES3C40P/4.0inch_IPS_ESP32-S3_ES3C40P_User_Manual.pdf).

## Features
- **RTSP client** written from scratch: DESCRIBE / SETUP / PLAY, Basic and Digest authentication,
  RTP over TCP (interleaved), keep-alive, H.264 depacketizer (single NAL, STAP-A, FU-A).
- **H.264 software decoding** with [OpenH264](https://github.com/cisco/openh264) on the ESP32-S3:
  Baseline, Main and High profile (including CABAC). About **7–9 fps** for a 640x360 sub-stream,
  scaled to 480x270. When decoding falls behind by more than 1 s it skips to the next keyframe, so
  the delay stays below a second.
- **Sound**: G.711 (PCMA/PCMU) audio track through the on-board ES8311 codec and speaker.
- **Any number of cameras**, one screen each. Swipe left/right to switch; the last screen is remembered.
  Only one stream is decoded at a time, so more cameras cost no extra memory.
- **Info bar**: battery %, Wi-Fi signal %, frame rate, mute state, page dots (or `3/12` with more than four cameras).
- **Touch gestures**: swipe = next/previous camera, tap = mute/unmute, hold 2 s = sleep.
- **Deep sleep** on the BOOT button (display, backlight, amplifier and touch off); BOOT wakes it again.
- Pure logic (RTSP parsing, RTP, G.711, scaling, colour conversion, gestures, info bar) lives in
  plain C components without ESP headers and is **unit-tested on the PC**.

## Hardware
| Part | Details |
|---|---|
| Board | LCDWIKI ES3C40P: ESP32-S3R8 (8 MB octal PSRAM), 16 MB flash |
| Display | ST7796S 480x320 over SPI (80 MHz) |
| Touch | FT6336U (I2C) |
| Audio | ES8311 codec + amplifier + speaker |
| Power | Li-ion battery connector with charger |

Pin mapping: [components/board_pins/include/board_pins.h](components/board_pins/include/board_pins.h).

Hardware notes:
- The LCD reset is tied to the chip enable (EN); there is no reset GPIO, only the software reset.
- IO45 (backlight) and IO46 (LCD DC) are strapping pins; do not pull them externally.
- Touch (0x38), the ES8311 codec (0x18) and the external I2C header share one bus (IO16/IO15).
- The only USB-C port is the native USB-Serial/JTAG. In deep sleep the port disappears; press BOOT
  to wake the board before flashing. If the firmware crashes in a loop, hold BOOT and press RESET.

## Camera requirements
- RTSP with **H.264** video. H.265/HEVC is not supported (the display shows a hint).
- Use the camera's **sub-stream** (e.g. 640x360). Full-HD main streams are too heavy for a
  software decoder on the ESP32-S3.
- Audio is optional; only G.711 (PCMA/PCMU) is played. AAC tracks are ignored.

The firmware was tested with several consumer IP cameras (H.264 High, 640x360, G.711 audio).

### Example: TP-Link Tapo
Mains-powered Tapo cameras with RTSP support, such as the **C200, C210, C310 or C320WS**, fit well:
their low-quality stream (`stream2`) is a small H.264 stream, usually with G.711 audio. Battery-powered
Tapo models may not offer RTSP; check TP-Link's FAQ linked below.
1. In the Tapo app open the camera → *Settings* → *Advanced Settings* → *Camera Account* and create
   a user name and password (avoid special characters).
2. Use the camera's sub-stream `stream2` on port 554:
   ```
   CONFIG_RTSP_URLS="rtsp://tapouser:tapopass@192.168.1.20:554/stream2 rtsp://tapouser:tapopass@192.168.1.21:554/stream2"
   ```
3. Give the cameras fixed IP addresses in your router so the URLs stay valid.

`stream1` is the full-resolution main stream and too heavy for the decoder. If the display cannot connect,
close other apps or recorders that are watching the same camera. Details: [TP-Link FAQ: RTSP/ONVIF on Tapo cameras](https://www.tp-link.com/support/faq/4465/).

## Build and flash
You need [ESP-IDF 5.4](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32s3/get-started/).

1. Copy the example configuration and fill in your Wi-Fi and camera URLs:
   ```powershell
   Copy-Item sdkconfig.local.example sdkconfig.local
   ```
   `sdkconfig.local` is git-ignored, so your passwords stay on your machine.
   `CONFIG_RTSP_URLS` holds all camera URLs, separated by spaces, commas or semicolons. Each URL
   becomes one screen:
   ```
   CONFIG_RTSP_URLS="rtsp://user:password@192.168.1.10:554/stream2 rtsp://user:password@192.168.1.11:554/stream2"
   ```
   Percent-encode special characters in user name or password (`@` → `%40`, space → `%20`,
   `,` → `%2C`, `;` → `%3B`).
2. Build and flash (the board has one USB-C port, the native USB-Serial/JTAG):
   ```powershell
   idf.py set-target esp32s3
   idf.py -p COM5 flash monitor
   ```
   On Linux/macOS the port is something like `/dev/ttyACM0`.

`CMakeLists.txt` loads `sdkconfig.local` after `sdkconfig.defaults`. ESP-IDF applies these defaults
only when it creates `sdkconfig`, so after editing `sdkconfig.local` delete `sdkconfig` and build
again, or change the values in `idf.py menuconfig` → *RTSP Viewer*.

**Before the first flash** you may want to back up the factory firmware (16 MB):
```powershell
python -m esptool --chip esp32s3 --port COM5 -b 921600 read_flash 0 0x1000000 flashdump/factory_full_16MB.bin
```
See [flashdump/README.md](flashdump/README.md) for restoring it.

## Usage
| Action | Result |
|---|---|
| Swipe left / right | Next / previous camera |
| Tap | Mute / unmute |
| Hold 2 s or press BOOT | Deep sleep |
| Press BOOT while asleep | Wake up |

Status messages on screen tell you what is going on, e.g. `SEARCHING WIFI`, `CONNECTING RTSP`,
`LOGIN REJECTED` or `NO H.264 VIDEO` (the camera sends H.265, switch it to H.264).

## Development
```powershell
git config core.hooksPath .githooks
.\scripts\pipeline.ps1 -Stage all -Port COM5
```
The pipeline runs `lint` → host `test` (gcc) → `build` → `verify` (binary size, sdkconfig) →
`flash` → `smoke` (checks boot-log markers over USB). Single stages: `-Stage lint|test|build|...`.
Host tests alone: `python test/host/run_tests.py`.

| Path | Content |
|---|---|
| `main/` | Hardware glue: LCD, touch, Wi-Fi, audio, sleep, RTSP session |
| `components/rtspc` | RTSP/RTP/SDP/G.711 logic (host-tested) |
| `components/camview` | Scaling, YUV→RGB565, info bar, gestures, 5x7 font (host-tested) |
| `components/h264dec` | OpenH264 wrapper and ESP-IDF port shims |
| `components/battery`, `board_pins` | Battery curve, pin map (single source) |
| `third_party/openh264` | OpenH264 v2.7.0, unmodified (BSD-2-Clause) |
| `test/host` | Host unit tests |

## License
MIT, see [LICENSE](LICENSE).
Third-party: OpenH264 © Cisco and contributors, BSD-2-Clause ([third_party/openh264/LICENSE](third_party/openh264/LICENSE)).
ESP-IDF and the Espressif components are Apache-2.0 and are downloaded at build time.
If you distribute a firmware binary, include [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

H.264 may be covered by patents in some countries. This project builds OpenH264 from source, so
Cisco's patent coverage for its own binaries does not apply, and this project does not grant any
patent license.

This project is not affiliated with LCDWIKI, Espressif, Cisco, TP-Link or Amazon. All product names
and trademarks belong to their owners.
