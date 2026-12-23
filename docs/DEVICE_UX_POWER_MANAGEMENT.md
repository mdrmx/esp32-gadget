# Device UX and Power Management

**Status (updated 2026-12-22):** The hardware audit and Device UX Steps 1–5 are implemented. Step 1 confirmed the Waveshare V2 / Rev2.0 board and relevant power/display interfaces. Step 2 (manual brightness, inactivity blackout and tap-to-wake) merged through [PR #86](https://github.com/mdrmx/esp32-gadget/pull/86) at `ea1b43073947e334aa483526ba9ce268f2317dd7`; the user confirmed the full physical regression, and the Arduino-ESP32 3.3.12 upload/hash-verification log is recorded. Step 3 (photoresistor/adaptive brightness) merged through [PR #87](https://github.com/mdrmx/esp32-gadget/pull/87) at `d2c84af399a866da3d27078a3804ea687683468b`. It uses GPIO2 / ADC1, non-blocking 21-sample burst averaging, a 1/16 EMA, five-point target deadband and one-point-per-150ms output slew, with a 5–95% range and 415/3500 ADC dark/bright defaults. All 24 strict C++11 stages passed in [workflow 51033122276](https://github.com/mdrmx/esp32-gadget/actions/runs/51033122276); the user accepted the smoothing. The final 5% dark-floor physical check remains a separate follow-up. Steps 4–5 (Settings, persistent preferences and shared typography) are complete as the agreed MVP and merged through [PR #88](https://github.com/mdrmx/esp32-gadget/pull/88) at `7aadf56cdef1a75907309ad70d50e2c10a18e14c`. The Settings app provides Display, Text and Network pages, CRC-checked NVS preferences, incremental redraw, direct Network-tab entry to the existing Wi-Fi modal and persisted Small/Standard/Large typography. The final strict C++11 workflow passed all stages in [workflow #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445). The user accepted the Settings MVP. A separate Arduino Verify/upload and whole-device regression record for the exact merged PR #88 revision is not present in this document. Step 6, battery monitoring and the shared header indicator, is being implemented on branch `device-ux/06-battery-monitor`. The first firmware slice uses the onboard GPIO5 calibrated-millivolt path, a bounded non-blocking reader, a provisional voltage-derived percentage and an independent header indicator. GPIO18 charging detection remains disabled until its physical level and polarity are verified. The full strict C++11 host workflow passed in [workflow #473](https://github.com/mdrmx/esp32-gadget/actions/runs/51203437596); Arduino Verify/upload, multimeter calibration and whole-device hardware acceptance remain outstanding.
**Agreed:** 2026-12-20; hardware audit updated 2026-12-21.
**Hardware baseline:** Waveshare ESP32-S3 Touch LCD 2, V2 / Rev2.0 layout (identified from the user's board photograph and matched to Waveshare's V2 PCB layout).
**Firmware baseline:** Maps MVP merged and hardware-validated through PRs #82–#84; display power management merged and physically validated through PR #86; adaptive brightness merged through PR #87, with the final 5% dark-floor check outstanding; Settings/typography MVP merged through PR #88, with strict host CI passed.

This is an intervening platform/UX stage before the next hardware-focused feature work. It does not reopen the paused Home Portal/boiler work, activate NFC, or change the current prototype hardware.

## 1. Goals and scope

Improve the Gadget's everyday usability and battery experience across all applications:

1. Manual display brightness, inactivity blackout and tap-to-wake.
2. Automatic brightness using the user's photoresistor, with manual/automatic modes.
3. A launcher-accessible Settings application for display, typography and network settings.
4. Consistent global font-size preferences.
5. A shared battery monitor and compact battery/charging indicator in the top header.

Deliver this incrementally. Keep the current Waveshare board and all existing working applications as the regression baseline.

## 2. Verified baseline and hardware constraints

### Current device and power path

- The current board is the Waveshare ESP32-S3 Touch LCD 2: ESP32-S3R8, 2-inch 240 × 320 ST7789 display, CST816D capacitive touch, 8MB PSRAM and 16MB flash.
- The user reports a 2,000mAh single-cell battery connected directly to the board's 3.7V MX1.25 battery connector.
- The Adafruit PowerBoost 1000C is no longer part of the prototype power path. Do not use the earlier PowerBoost/5V arrangement as a current assumption.
- Waveshare's V2 schematic maps the onboard battery-voltage sense net `BAT_ADC` to ESP32-S3 GPIO5 (ADC1 channel 4). The divider is R19 = 200kΩ from VBAT and R20 = 100kΩ to GND, giving the nominal conversion `VBAT ≈ VADC × 3`. GPIO5 is an onboard ADC input and is not brought out on P1/P2.
- The V2 schematic includes `BAT_STATUS` / `CHG_DET` charge-detection circuitry. A secondary V2 pinout cross-reference associates charge status with GPIO18. PR #85 merged the IR transmitter reassignment to GPIO17; the user moved the emitter signal wire and has loaded the new firmware. The firmware appears to run normally, but IR transmission has deliberately not yet been tested; a dedicated IR regression is deferred. GPIO18 remains reserved for charge-status validation. Do not enable charge-status reads until its signal level and polarity are confirmed on the physical board.
- The user's photograph clearly shows the `Rev2.0` PCB marking and matches the V2 P1/P2 connector layout. The installed board is therefore identified as V2 / Rev2.0.
- Do not add an external battery divider. First use the onboard network, establish the ADC GPIO mapping, and calibrate the measured cell voltage against a multimeter.

References: [Waveshare ESP32-S3-Touch-LCD-2 documentation](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2), [V1 schematic](https://files.waveshare.com/wiki/ESP32-S3-LCD-2/ESP32-S3-Touch-LCD-2-SchDoc.pdf), [V2 schematic](https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-2/ESP32-S3-Touch-LCD-2_V2.pdf).

### Current firmware observations

- `src/hardware/DisplayManager.h` maps `LCD_BL` to GPIO1. The V2 GPIO table maps IO1 to `LCD_BL`; the active-high signal drives an SS8050 NPN backlight switch through a 1kΩ base resistor. `LCD_RST = -1` retains the Waveshare software-reset arrangement; the schematic shows the optional panel-reset connection through R16 (NC/0R) to GPIO0. Do not change the reset wiring or pin as part of brightness control.
- The Device UX implementation adds 5kHz, 8-bit LEDC backlight control to `DisplayManager`. If LEDC cannot attach, the display keeps a full-on GPIO fallback with on/off blackout support; intermediate brightness cannot be provided in that fallback mode.
- `src/ui/HeaderRenderer.h` draws the app title, clock and Wi-Fi indicator. Its Wi-Fi indicator has a reserved visual region and an expanded touch target; the new battery display must preserve the Wi-Fi hit target and avoid making the battery icon interactive.
- `src/ui/TextRenderer.h` accepts per-call text sizes, but application renderers also contain fixed sizes and geometry. A global font setting therefore needs a coordinated renderer/layout update, not only one change to `TextRenderer`.
- The platform already owns Wi-Fi preferences and connection management. Settings must reuse that existing path rather than create a second network manager.
- `ApplicationManager` now has a fixed capacity of eight registered applications, with Weather, Remote Control, Maps and Settings registered. The bounded array remains statically allocated and introduces no dynamic application allocation.
- The launcher now uses eight fixed tiles in a 4×2 grid, including Settings and a spare placeholder position, on the 320 × 240 panel.

Known active pin uses include IR receiver GPIO6, relocated IR transmitter GPIO17, GNSS Serial1 RX GPIO44 and TX GPIO43. The V2 mapping confirms `LCD_BL` GPIO1 and `BAT_ADC` GPIO5. GPIO18 is now reserved for the V2 charge-status signal; a secondary V2 pinout cross-reference associates charge status with this pin, but its electrical level/polarity still needs physical validation. GPIO17 is exposed on P1 and is CAM_PWDN when a camera is attached; the camera connector is empty on the current device, so it is available for IR TX in this build. If a camera is fitted later, the IR transmitter must be reassigned. GPIO2 (ADC1 channel 1) is exposed at P1 pin 1 and remains the preferred photoresistor input, also conditional on the camera remaining disconnected because it is CAM_D7. Keep the photoresistor divider entirely within 0–3.3V.

## 3. Display power management

### Ownership

Keep low-level backlight control in `DisplayManager`. `DisplayPowerPolicy` is a small platform-neutral policy component; the sketch connects its state transitions to the display and feeds it the generic touch lifecycle observations. Applications do not manage the backlight themselves.

### Completed implementation — merged to main (PR #86)

- `DisplayManager` attaches GPIO1 to LEDC at 5kHz / 8-bit resolution and exposes `setBacklightBrightnessPercent()` for 1–100% brightness. A zero duty is reserved for blackout, not stored as the brightness preference.
- The default manual brightness is 100%, preserving the existing appearance. The platform brightness setter is now shared with the adaptive-brightness controller; a user-facing control remains deferred to Settings.
- `DisplayPowerPolicy` defaults to a 60-second inactivity timeout. Its timeout is configurable, uses rollover-safe unsigned elapsed-time arithmetic and can be disabled with a zero timeout for controlled testing.
- When blacked out, the ESP32, display controller, touch reader, foreground app, GNSS, connectivity, clock and other platform services remain running. Only the backlight duty is set to zero.
- A touch while blacked out restores the remembered brightness and consumes that entire contact through release. It cannot activate a launcher item, Wi-Fi control or application button underneath it.
- The policy has strict C++11 host tests for timeout boundaries, touch activity, wake-contact suppression, brightness updates during blackout, disabled timeout, missing-release recovery and `millis()` rollover. `GestureRecognizer` also treats a fresh CST816 DOWN event as a new contact even if the preceding UP sample was missed.
- PR #86 is merged at `ea1b43073947e334aa483526ba9ce268f2317dd7`. All 22 strict C++11 host workflow stages passed in run [50916999222](https://github.com/mdrmx/esp32-gadget/actions/runs/50916999222). The user confirmed the physical brightness, blackout, wake-touch and whole-device regression tests passed.
- The supplied Arduino-ESP32 3.3.12 build/upload log shows a successful compile, flash write and esptool hash verification. Firmware uses 42% of the 3MB application partition and 32% of dynamic memory.
- IR transmission has not been tested and remains deferred to a dedicated future regression session.

### Required behaviour

- Expose a bounded manual brightness setting through the verified GPIO1 / LEDC backlight path. Keep the setting in the 1–100% range; reserve zero output for the blackout state.
- Keep the last non-zero brightness so it can be restored after blackout.
- Track the last meaningful user interaction and apply a configurable inactivity timeout.
- On timeout, turn the backlight off without deep-sleeping the ESP32 or powering down touch.
- Keep platform services and foreground application updates running while the backlight is off. GNSS acquisition, connectivity, clock and other existing platform work must not be suspended by this feature.
- The first touch after blackout wakes the display and restores the remembered brightness. Consume the wake touch/gesture so it cannot also activate an underlying app control.
- Prevent repeated wake events while the screen is already awake from resetting unrelated input state.

Initial implementation should be limited to backlight blackout, not ESP32 deep sleep, display reset or full peripheral power-down. This keeps wake deterministic and protects current Maps/Weather/network behaviour.

### Acceptance

- Brightness changes predictably across its supported range, including low settings without visible flicker.
- The configured timeout is honoured using rollover-safe elapsed-time arithmetic.
- Manual brightness remains available through the platform setter and is restored unchanged after blackout; a user-facing Settings control is added in the later Settings slice.
- Wake restores the previous brightness.
- The wake touch is consumed and does not press a control underneath it.
- If a CST816 UP sample is missed, a subsequent explicit DOWN event must recover touch dispatch rather than leaving the wake suppression latch active.
- The clock, connectivity, GNSS and foreground app continue operating during blackout.
- Existing touch gestures, launcher navigation and Wi-Fi modal restoration remain correct.

## 4. Adaptive brightness and photoresistor

The photoresistor input and adaptive policy are merged into `main` by PR #87. The user has wired the divider and confirmed the expected sensor response on the device. Initial readings were approximately 415 ADC with the sensor covered, 2,940–2,973 ADC under a ceiling bulb about 1.8m away, and 4,095 ADC with an iPhone torch close to the sensor. These are commissioning observations rather than final enclosure calibration values.

### Hardware integration

- Selected input: GPIO2 (ADC1 channel 1), exposed as P1 pin 1. It is shared with camera signal CAM_D7, so the camera connector must remain unpopulated while the photoresistor is connected. Do not use GPIO2 for both.
- Divider orientation is deliberate: connect 3V3 to one leg of the photoresistor (LDR); connect the other LDR leg to the GPIO2 ADC node; connect a 10kΩ fixed resistor from that ADC node to GND. With this orientation, more light lowers the LDR resistance and raises the ADC reading.
- Use the V2 header's 3V3 and GND pins, not 5V or VBAT. Keep the ADC node within 0–3.3V under every condition. Confirm connector orientation against the V2 board markings before wiring.
- `PhotoresistorReader` configures 12-bit reads and ADC1 11dB attenuation, discards the first conversion after setup and starts a new burst every 250ms. Each reported sample is the rounded mean of 21 ADC conversions, taken at least 1ms apart across approximately 20ms (one 50Hz mains cycle). Acquisition is non-blocking: one conversion is taken per platform-loop call, so the display and touch loop is not paused for the burst. This reduces instantaneous-sample aliasing from mains-powered indoor lighting before the policy's 1/16 EMA is applied.
- The ESP32-S3's 11dB ADC range tops out at approximately 3.1V; a divider node close to the 3.3V rail may saturate at the bright end. That is acceptable as a calibrated upper endpoint, but the raw range must be observed on the actual board. Do not interpret raw counts as a calibrated voltage or lux value.
- Record the exact fixed-resistor value, wiring, board revision and final sensor placement during physical validation.

### Policy and current defaults

- `AdaptiveBrightnessPolicy` is platform-neutral C++11. It keeps manual brightness, Automatic/Manual mode, calibrated dark/bright raw ADC endpoints and automatic minimum/maximum brightness bounds separate from hardware reads.
- The current commissioning defaults are dark ADC 415, bright ADC 3500 and automatic output limits 5–95%. The 415 dark endpoint is based on the user's previously measured covered-sensor value (~415 ADC), so a covered/near-dark sensor maps to the 5% minimum rather than remaining above the floor. These are provisional calibration endpoints; recheck them with the sensor in its final enclosure position and in real darkness and daylight.
- The policy applies a 1/16 exponential moving average at the 250ms sample cadence, a five-percentage-point target deadband and an output ramp of at most one brightness point every 150ms (approximately 6.7 percentage points per second). The first valid sensor sample seeds the automatic target directly so the deadband cannot suppress the initial adjustment. The wider deadband and slower output ramp are intended to prevent small sensor variations from producing visible brightness steps while retaining gradual response to sustained daylight changes. It maps calibrated ADC counts to a bounded brightness preference and does not claim to derive lux from a bare photoresistor.
- Firmware starts in Automatic mode when the ADC reader and PWM backlight are available. If PWM is unavailable, it retains Manual mode because intermediate brightness cannot be controlled reliably.
- `setDisplayBrightnessPercent()` changes the retained manual level and selects Manual mode. `setDisplayBrightnessMode()`, `setDisplayAutomaticBrightnessLimits()` and `setPhotoresistorCalibration()` provide the platform interface for the future Settings application.
- Sensor sampling continues during display blackout. Automatic changes update the retained brightness level while the backlight remains off; tap-to-wake restores the latest level.
- A serial diagnostic line is emitted every two seconds while samples are arriving, reporting burst-averaged raw ADC, filtered ADC, target/output brightness and current mode. This supports placement and calibration without adding a temporary UI.

### Validation

The policy and reader have dedicated strict C++11 host tests for mapping, bounds, manual/automatic transitions, filtering, hysteresis, output slew, sample cadence, ADC clamping and `millis()` rollover. All 24 strict C++11 workflow stages passed on the final PR code in [run 51033122276](https://github.com/mdrmx/esp32-gadget/actions/runs/51033122276), including the regression that the default covered-sensor reading (415 ADC) maps to 5%. PR #87 merged into `main` at `d2c84af399a866da3d27078a3804ea687683468b`. The user has accepted the smoothing behaviour; the physical divider response has been checked under cover, indoor ceiling light and close torch, but the final 5% dark-floor setting still needs an on-device check. Arduino Verify/upload and physical low-light/daylight regression remain outstanding.

Physical acceptance remains: inspect serial readings in darkness, indoor light and daylight; calibrate dark and bright endpoints; confirm stable output without hunting or noticeable stepping; then re-check with the sensor in its intended enclosure position. Also verify Manual/Automatic mode changes and that display blackout/wake still restores the latest adaptive level.

## 5. Settings application

**MVP complete — merged in PR #88** at `7aadf56cdef1a75907309ad70d50e2c10a18e14c` on 2026-12-22. The Settings application has stable ID `settings`; the eight-slot manager and eight 56px launcher tiles use a 4×2 grid. Display edits brightness mode/levels and inactivity timeout; Text edits the persisted global Small/Standard/Large preference; Network opens the existing platform Wi-Fi modal directly. Device-wide preferences use a bounded, versioned `device_settings` NVS record with CRC validation. Invalid/unsupported records are not overwritten automatically; recovery requires explicit confirmation. The user accepted this as the completed Settings MVP. The final strict C++11 host workflow passed in [workflow #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445).

Button interaction no longer calls the full-screen Settings draw. `SettingsApp` routes tap updates through an incremental renderer hook: tab changes repaint the body below the shared header, while Display controls repaint only their affected row (and reset/recovery repaints only the Display body). Full-screen composition remains for app entry/resume and restoring Settings after the Wi-Fi modal closes. The Network page is now a simple status/return view, not an intermediate page with an extra Open Wi-Fi button.

Global typography is implemented in merged PR #88. Standard retains Arduino_GFX's original 5x7 bitmap typeface; Small and Large use derived 4x6 and 6x8 glyph variants respectively. Each renderer keeps its existing base magnification, so the preference changes glyph proportions gently instead of jumping between integer text sizes. Shared `TextRenderer` and direct Weather metric/forecast, graph, Remote command and preset-editor paths apply the same font for both drawing and measurement. The Text page keeps its three sample previews at fixed comparison sizes. The strict C++11 workflow passed all steps in [run #467](https://github.com/mdrmx/esp32-gadget/actions/runs/51191305445), including generated-font metrics, proportional line spacing, targeted redraw, direct Network entry and representative Weather/Remote renderer regressions. The user supplied device feedback that drove the final font proportions; a separate Verify/upload record for the exact merged revision is not included here.

### Application and launcher

- **Complete in PR #88:** Settings is registered under stable ID `settings` and uses the existing `Application` lifecycle and `ApplicationManager`.
- **Complete in PR #88:** `ApplicationManager::MaxApplications` is eight, retaining a fixed-capacity array and no dynamic allocation. Strict C++11 tests cover registration capacity, duplicate IDs and launcher selection.
- **Complete in PR #88:** the launcher uses an eight-tile 4×2 catalogue on the 320 × 240 display, with 56px tiles and one spare placeholder position. The catalogue remains separate from registration: only apps registered with the manager can be selected.
- Settings retains its selected page through normal suspend/resume.

### Pages

**Display**
- Manual/automatic brightness mode.
- Manual brightness level.
- Automatic brightness minimum and maximum.
- Screen inactivity timeout / blackout enable.
- A clear indication of current mode and live brightness.

**Text**
- Small, Standard and Large global text preferences.
- Standard is the default and must preserve the current baseline appearance.

**Network**
- Reuse the existing platform-owned Wi-Fi preferences interface and `ConnectivityManager`.
- Do not create a second profile store, scanner, connection state machine or credential path.
- Closing the Wi-Fi interface from Settings must restore Settings, not the launcher or the previously foregrounded application.
- Preserve existing saved-profile, scan, connection and failure-recovery behaviour.

### Persistent settings

Add a small platform-neutral device-settings model and a Preferences/NVS adapter in a dedicated namespace. Use a bounded, versioned record with integrity validation and fail-safe handling, following the existing storage patterns.

Persist only device-wide settings here: display policy, brightness bounds, inactivity timeout and typography scale. Do not duplicate Wi-Fi credentials, Remote presets or other domain-specific stores. A corrupt/unsupported record must not silently overwrite previously stored values; define safe defaults and a recoverable reset path.

### Acceptance

- Settings is selectable from the launcher and survives normal app suspend/resume.
- Settings values persist across restart and are validated on load.
- Network opens the existing Wi-Fi preferences flow and returns to Settings.
- Launcher entries remain correctly registered/selectable, including unimplemented placeholder tiles remaining non-selectable.
- Existing Weather, Remote, Maps and Wi-Fi behaviour remains unchanged with default settings.

## 6. Shared typography

**Complete in merged PR #88:** shared `Typography` provides Small, Standard and Large typefaces. Standard retains the original 5×7 bitmap font; Small and Large use 4×6 and 6×8 variants derived from that typeface. Renderers preserve their base magnification and use the active font for both drawing and text measurement. The setting loads from persisted preferences at boot and applies immediately when changed.

Do not simply multiply every `setTextSize()` call by a global factor. Several renderers have hand-positioned text, fixed row/card dimensions, text clipping and touch geometry. The work must:

- Identify and replace hard-coded text-size choices in shared UI and application renderers with role-based values.
- Keep application renderers responsible for their own geometry and content density.
- Adapt card/list/control layouts where the selected size requires it.
- Preserve current appearance at Standard.
- Keep touch targets and essential status information legible at all sizes.

PR #88 wires the shared header, launcher, Settings, shared `TextRenderer`, Weather metric/forecast/graph, Remote command and preset-editor paths. Maps and Wi-Fi use the shared `TextRenderer` path. Host coverage verifies generated font dimensions/metrics, proportional line spacing and representative direct renderers. Small/Standard/Large use is part of the accepted MVP; further visual refinements can be treated as normal post-MVP polish.

## 7. Battery monitor and header indicator

### Hardware approach

Use the V2 onboard `BAT_ADC` network on GPIO5 (ADC1 channel 4): R19 = 200kΩ and R20 = 100kΩ, nominally `VBAT ≈ VADC × 3`. The photograph confirms Rev2.0 and the schematic identifies the ADC pin. Physical calibration against a multimeter remains required before reporting a percentage. The V2 schematic includes `BAT_STATUS` / `CHG_DET` logic; a secondary V2 pinout reference associates charge status with GPIO18. IR TX has been moved to GPIO17 to leave GPIO18 available for that status function. Validate GPIO18's actual logic level and polarity on the physical board before enabling the charging indicator; do not infer charging state from USB presence alone.

Do not guess the ADC pin, copy pin assignments from another Waveshare product, or introduce an external divider before this audit. Check for contention with the existing IR/GNSS/backlight pin assignments and any exposed accessory wiring.

### Implemented firmware slice — branch `device-ux/06-battery-monitor`

- `BatteryVoltageReader` reads calibrated millivolts from GPIO5 using ADC1 at 6dB attenuation. The 8-reading burst runs one conversion per loop call, with 1ms minimum spacing and a 2-second sample cadence.
- `BatteryMonitorPolicy` reconstructs cell voltage with the nominal ×3 divider ratio, applies a 1/8 EMA, rejects implausible values and marks readings stale after 10 seconds.
- A provisional generic single-cell Li-ion voltage curve produces an explicitly approximate percentage. The mapping is not calibrated to the user's pack; compare cell voltage against a multimeter at multiple charge levels before treating the percentage as meaningful.
- The shared header now has an independent battery glyph and percentage/unknown label to the left of the existing Wi-Fi indicator. Its draw path does not expand or move the Wi-Fi touch target.
- The first slice intentionally does not read GPIO18 or infer charging from USB connection. The charge icon/state remains unavailable until the V2 signal's electrical level and polarity are verified on the physical board.
- The firmware logs ADC-side millivolts, reconstructed cell millivolts and the provisional percentage every 10 seconds after successful samples.

A voltage-derived percentage is an estimate, not a fuel-gauge reading. Cell chemistry, load, temperature and voltage recovery affect the mapping. Calibrate a sensible state-of-charge curve for the actual cell and describe it as approximate.

### Runtime remaining

Do not report hours/minutes remaining from voltage alone. A defensible time-to-empty estimate needs measured current/energy consumption and a representative discharge/runtime profile across screen brightness, Wi-Fi, GNSS and application activity. Current measurement or a characterised power model can be considered later; it is not a prerequisite for the first percentage/charging indicator.

### Acceptance

- Compare ADC-derived battery voltage with a multimeter at several charge levels.
- Check battery-only, USB-connected/charging and fully charged behaviour.
- Test at different brightness levels and with Wi-Fi/GNSS activity.
- Confirm charging status only when the GPIO18 hardware signal has been traced and validated; this first firmware slice intentionally leaves it disabled.
- Check header fit, title truncation, clock placement, Wi-Fi indicator and touch hit-target preservation.
- Verify that battery sampling does not produce visible flicker, touch latency or unnecessary redraws.

## 8. Prioritised delivery sequence

| Order | Slice | Main deliverable | Key validation |
|---:|---|---|---|
| 0 | Hardware/interface audit | Identify V2 / Rev2.0; confirm `LCD_BL` GPIO1 / PWM path and `BAT_ADC` GPIO5 / ×3 divider; allocate photoresistor to GPIO2 ADC1 and IR TX to GPIO17 while camera is unused; validate GPIO18 charge-status signal electrically | Schematic trace and pin-conflict review completed for display/battery ADC/IR reassignment; charge-status electrical validation remains pending |
| 1 | Display power controller | Manual PWM brightness, 60-second default inactivity blackout, tap-to-wake and wake-touch consumption — merged in PR #86 | 22 strict C++11 suites passed; Arduino-ESP32 3.3.12 upload/hash verification passed; user-confirmed physical regression passed |
| 2 | Ambient brightness | Photoresistor/adaptive-brightness policy — merged in PR #87; 5–95% range, GPIO2 sensor, 21-sample non-blocking burst and gradual output slew | All 24 strict C++11 stages passed; user accepted smoothing; final 5% dark-floor physical check remains |
| 3 | Settings foundation and app | Complete MVP, merged in PR #88: Display/Text/Network app, eight-slot launcher, CRC-checked NVS preferences, incremental redraw and direct Network-tab Wi-Fi entry | User accepted MVP; strict C++11 workflow #467 passed; future fixes can be tracked as post-MVP refinements |
| 4 | Shared typography | Complete in PR #88: Standard 5×7, Small 4×6 and Large 6×8 bitmap variants; base renderer hierarchy and text measurement retained | Strict C++11 workflow #467 passed; user accepted the Settings MVP and typography approach |
| 5 | Battery monitor/header | GPIO5 ADC reader, nominal ×3 voltage policy, provisional percentage and shared header indicator implemented on `device-ux/06-battery-monitor`; GPIO18 charging state excluded pending electrical validation | Strict C++11 reader/policy/header tests and the full host CI passed in [workflow #473](https://github.com/mdrmx/esp32-gadget/actions/runs/51203437596); next: Arduino Verify/upload, multimeter comparison, load/charging tests and header regression |

Keep each slice reviewable and independently testable. Use strict C++11 host tests for platform-neutral policy/storage/rendering components, then Arduino Verify/upload and physical-device acceptance.

## 9. Whole-device regression requirements

After relevant changes, validate:

- Weather current conditions, hourly list/graph, scroll/gesture behaviour and refresh.
- Remote Control commands, preset editor and NEC learning.
- Maps pan/zoom, tile loading/cache, follow/recenter and live location.
- Launcher opening/selection and return/resume behaviour.
- Wi-Fi saved profiles, scanning, password entry, connection/recovery and overlay restoration.
- Settings page navigation, suspend/resume and persisted values.
- Display awake/blackout/wake transitions during each application and while Wi-Fi preferences is open.
- Font scale in every application, shared header, launcher and modal.
- Battery indicator under battery-only, charging and different runtime loads.
- Memory/PSRAM, main-loop responsiveness and long-run stability.

## 10. Explicit non-goals and sequencing

- No replacement of the current ESP32-S3 Touch LCD 2 hardware for this stage.
- No PowerBoost 1000C in the current power architecture.
- No deep sleep or full ESP32/peripheral power-down in the first blackout implementation.
- No new battery/fuel-gauge hardware unless the onboard sensing path proves unusable.
- No unverified pin assignments or ADC voltage exposure.
- No claim of remaining runtime in hours/minutes until the power profile is measured.
- No NFC, boiler/Home Portal, generic RF or LoRa companion implementation as part of this stage.
- Phase 6 remains paused unless the user explicitly reopens it. NFC and other hardware additions remain deferred until this UX stage is complete and a subsequent workstream is agreed.

## 11. References and source-of-truth files

- [Waveshare ESP32-S3-Touch-LCD-2 product documentation](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2)
- [Waveshare ESP32-S3-Touch-LCD-2 V1 schematic](https://files.waveshare.com/wiki/ESP32-S3-LCD-2/ESP32-S3-Touch-LCD-2-SchDoc.pdf)
- [Waveshare ESP32-S3-Touch-LCD-2 V2 schematic](https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-2/ESP32-S3-Touch-LCD-2_V2.pdf)
- `src/hardware/DisplayManager.h`
- `src/ui/HeaderRenderer.h`
- `src/ui/TextRenderer.h`
- `src/apps/ApplicationManager.h`
- `src/apps/ApplicationLauncherController.h`
- `src/ui/ApplicationLauncherRenderer.h`
- `src/ui/WiFiSettingsRenderer.h`
- `src/services/PreferencesWiFiProfileStorage.h`
- `src/services/PreferencesRemotePresetStorage.h`

The manufacturer documents and schematic are hardware references; the user's board is confirmed Rev2.0. The GPIO5 voltage path is implemented using that revision's onboard divider, but its conversion still requires multimeter calibration. The GPIO18 charge-status electrical level/polarity remains unverified and is not read by firmware.
