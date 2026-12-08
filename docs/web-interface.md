# Local web interface

[README](../README.md) · [Firmware](firmware.md)

![Report Figure 13: local dashboard, channels OFF before calibration](images/web-dashboard.png)

The HTML/CSS/JavaScript source is in [`web/`](../web/); `scripts/prepare_web_assets.sh` copies it to Git-ignored `data/` for the LittleFS image. `src/WebPanel.cpp` serves it from the ESP32 at `http://192.168.4.1/` after its WPA2 SoftAP and LittleFS initialize. No CDN or internet connection is required. The panel screenshot contains only the project application; no personal browser tabs or bookmarks were present in the extracted report image, so no crop was needed.

## Per-zone controls and readouts

Each zone has OFF, MANUAL and AUTO controls, a manual RMS-command percentage, an AUTO target percentage, relative LDR reading, ideal phase angle and ideal RMS voltage. On RMT-qualified three-zone/final targets, the panel also shows the **theoretical physical timing cap** and applied delay. Final-target telemetry includes software-reported pulse counts separately from theoretical model output; these counts are not direct oscilloscope measurements. None of these fields is a calibrated lux, physical lamp RMS/power or energy-saving measurement.

| API | Purpose | Valid input |
| --- | --- | --- |
| `GET /api/status` | Three channel states, sync and gate permission | No request body |
| `POST /api/channels/1` (likewise 2, 3) | Update channel control | Form fields `mode=off|manual|auto`, `manualPercent=0..100`, `targetPercent=0..100` |

The POST endpoint accepts `application/x-www-form-urlencoded`, rejects invalid channels/fields/values and returns the updated status JSON on success. The mock server adds `POST /mock/ldr/{1|2|3}`; this route is **not** on the ESP32. The web request itself does not issue `ENABLE ALL 120` or bypass the physical session interlock.

## Local preview and validation

```bash
bash scripts/run_mock_server.sh
# Open http://127.0.0.1:8765/
bash scripts/check_web.sh
```

The mock uses the same C++ control classes through a local bridge and virtual LDR values. It tests dashboard and API behavior, not electrical output. Firmware code runs the web server in a FreeRTOS task and shares controller state under a mutex; the RMT capture path remains separate. See [source web notes](../web/README.md) for the older mock API examples; their historical hardware-readiness wording may predate later physical trials.
