# Publication record and safeguards

The clean public snapshot was prepared on 2026-12-09 from a separate working copy. The original nine-commit development repository, its uncommitted files and its local credentials were not imported or altered. This public copy began with a new `main` branch and no inherited Git history.

## Release positioning

The `v0.1.0-alpha.1` milestone is an **experimental functional prototype**, not production-qualified hardware. The `final_hardware` GPTimer endurance failure and the unverified MCPWM physical pulse experiment remain open. It is designed for an isolated 24 V AC laboratory source; it must not be connected directly to mains.

The owners confirmed publication, selected-figure use and MIT licensing. The approved public acknowledgments are Mustafa Serdar Sökmen, Sude Yılmaz and Sıla Kara; the [MIT license](../LICENSE) uses the collective copyright holder “ESP32 Smart Lighting Controller contributors.” No personal email addresses or student numbers are published. Individual contributions are not assigned without evidence.

## Published content boundary

The original DOCX report, poster and third-party manufacturer model package are excluded. Thirteen selected original report figures are included in [images](images/), with caption-to-file provenance in [testing](testing.md#image-provenance). `web-dashboard.png` contains only the application, and oscilloscope values were not altered. The images were kept byte-for-byte; visual review found no browser tabs, bookmarks, emails or student numbers. EXIF and GPS metadata were absent.

PlatformIO output, Python/MATLAB caches, LittleFS `data/`, local Wi-Fi credentials and logs are excluded by [`.gitignore`](../.gitignore). Existing model PNG/CSV outputs are intentional reproducibility artifacts. The original repository's Git author metadata and ignored Wi-Fi secret are absent from this new history.

## Validation evidence and open issues

The clean copy passed `bash scripts/check_all.sh` on 2026-12-09: **38 PASS / 0 FAIL / 0 SKIP**, including native tests, web checks, MATLAB/Simulink checks and all 11 configured PlatformIO builds. This is software/build evidence, not physical acceptance. Local Markdown and image links resolved, and GPIO pins, gate lock, 100/150 µs pulse policy, 120 s authorization, 3,200 µs minimum delay and AP address were cross-checked with source. Both READMEs were locally rendered for layout review.

The original nine-commit development history contains a personal non-noreply author email. It was intentionally not imported. The new publication commit must use the current GitHub account's ID-based noreply address. Credentials, private keys and local home-directory paths were not found in the reviewed publication file set.

Physical issues remain: `final_hardware` CH2 gate overrun, unverified three-channel MCPWM pulses under Wi-Fi load, unresolved H11AA1 ringing and AC-zero offset, and no measured lamp RMS/power or long-duration endurance. See the [release notes](release-notes-v0.1.0-alpha.1.md) and [test record](testing.md).
