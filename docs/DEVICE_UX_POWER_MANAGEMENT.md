# Device UX and Power Management — agreed next stage

**Status:** Step 1 hardware audit is complete for the Waveshare V2 / Rev2.0. Step 2 (manual brightness, inactivity blackout and tap-to-wake) is merged into `main` by PR #86 (merge commit `ea1b43073947e334aa483526ba9ce268f2317dd7`), and the user has confirmed all physical tests pass. The Arduino-ESP32 3.3.12 firmware upload completed and esptool verified the written image hash; all 22 strict C++11 host suites passed in workflow [50916999222](https://github.com/mdrmx/esp32-gadget/actions/runs/50916999222). Step 3 (photoresistor and adaptive brightness) is now merged into `main` by [PR #87](https://github.com/mdrmx/esp32-gadget/pull/87), merge commit `d2c84af399a866da3d27078a3804ea687683468b`. It uses GPIO2 / ADC1 with a non-blocking 21-sample burst, a 1/16 EMA, five-point target deadband and a 1%-per-150ms output slew. The automatic range is 5–95%, with dark/bright calibration defaults of 415/3500 ADC; the dark endpoint is based on the user's covered-sensor reading (~415 ADC). All 24 strict C++11 host stages passed in [workflow 51033122276](https://github.com/mdrmx/esp32-gadget/actions/runs/51033122276). The user has confirmed the smoothing is acceptable. Arduino Verify/upload and a physical check of the newly lowered 5% dark floor remain outstanding. Steps 4–5 (Settings, persistent device preferences and global typography) are implemented on `device-ux/03-settings-application` and under review in [PR #88](https://github.com/mdrmx/esp32-gadget/pull/88). The Settings app uses a targeted update hook: a control tap repaints the affected row/card or page body, preserving the shared header and avoiding `fillScreen()`; full composition remains for app entry/resume and modal restoration. The Network tab opens the platform-owned Wi-Fi modal directly, with no intermediate Network page button, and the modal returns to Settings. The persisted Small/Standard/Large text scale is applied at boot and when changed through `Typography`, used by shared `TextRenderer` methods and direct Weather/Remote renderers. All host workflow steps passed in [run #462](https://github.com/mdrmx/esp32-gadget/actions/runs/51190472836). Arduino Verify/upload and physical regression of redraw behaviour, all three scales and direct Wi-Fi entry remain outstanding.
**Agreed:** 2026-12-20; hardware audit updated 2026-12-21.
**Hardware baseline:** Waveshare ESP32-S3 Touch LCD 2, V2 / Rev2.0 layout (identified from the user's board photograph and matched to Waveshare's V2 PCB layout).
**Firmware baseline:** Maps MVP merged and hardware-validated through PRs #82–#84; display-power management merged and physically validated through PR #86; photoresistor/adaptive brightness merged through PR #87, with the final 5% dark-floor physical check outstanding.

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
- `ApplicationManager` currently has a fixed capacity of four registered applications. Weather, Remote Control and Maps are registered; Settings would be the fourth. The agreed design is to increase the bounded capacity to eight to leave room for future applications without dynamic allocation.
- The launcher currently has a fixed six-item visual catalogue. Settings adds another entry; the catalogue geometry/navigation must be revised and tested on the 320 × 240 panel.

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

**Implementation in review:** PR #88 on `device-ux/03-settings-application` contains the Settings application with stable ID `settings`, eight-slot application manager and eight 56px launcher tiles in a 4×2 grid. The Display page edits brightness mode/levels and inactivity timeout; Text edits the persisted global Small/Standard/Large preference; Network opens the existing platform Wi-Fi modal immediately when its tab is tapped. Device-wide preferences are stored in the bounded, versioned `device_settings` NVS record with CRC validation. Invalid/unsupported records are not overwritten automatically; restore requires deliberate confirmation.

Button interaction no longer calls the full-screen Settings draw. `SettingsApp` routes tap updates through an incremental renderer hook: tab changes repaint the body below the shared header, while Display controls repaint only their affected row (and reset/recovery repaints only the Display body). Full-screen composition remains for app entry/resume and restoring Settings after the Wi-Fi modal closes. The Network page is now a simple status/return view, not an intermediate page with an extra Open Wi-Fi button.

Global typography is implemented in this PR. Standard retains Arduino_GFX's original 5x7 bitmap typeface; Small and Large use derived 4x6 and 6x8 glyph variants respectively. Each renderer keeps its existing base magnification, so the preference changes glyph proportions gently instead of jumping between integer text sizes. Shared `TextRenderer` and direct Weather metric/forecast, graph, Remote command and preset-editor paths apply the same font for both drawing and measurement. The Text page keeps its three sample previews at fixed comparison sizes. The strict C++11 workflow passed all steps in [run #462](https://github.com/mdrmx/esp32-gadget/actions/runs/51190472836), including the custom font metrics, targeted redraw, direct Network entry and typography regression coverage. Arduino Verify/upload and physical screen/interaction validation remain outstanding.

### Application and launcher

- Add a registered application with stable ID `settings`, using the existing `Application` lifecycle and `ApplicationManager`.
- Increase `ApplicationManager::MaxApplications` from four to eight while preserving its fixed-capacity, no-dynamic-allocation design. Add host coverage for registration capacity, duplicate IDs and launcher selection.
- Add Settings to the launcher catalogue. The visual catalogue must accommodate the existing six entries plus Settings and retain a spare position for a future app. Choose the final compact grid/scroll arrangement after checking it on the physical 320 × 240 display; do not reduce touch targets below usable sizes merely to fit the existing two-row geometry.
- Settings must retain its selected page/scroll position when suspended and resumed.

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

**Implemented in PR #88 (under review):** a shared `Typography` configuration provides Small, Standard and Large typefaces. Standard retains the original 5x7 bitmap font; Small and Large use 4x6 and 6x8 variants derived from that typeface. Renderers preserve their base magnification and use the active font for both rendering and text measurement. The setting is loaded from persisted preferences at boot and applied immediately when changed.

Do not simply multiply every `setTextSize()` call by a global factor. Several renderers have hand-positioned text, fixed row/card dimensions, text clipping and touch geometry. The work must:

- Identify and replace hard-coded text-size choices in shared UI and application renderers with role-based values.
- Keep application renderers responsible for their own geometry and content density.
- Adapt card/list/control layouts where the selected size requires it.
- Preserve current appearance at Standard.
- Keep touch targets and essential status information legible at all sizes.

PR #88 wires the shared header, launcher, Settings, shared `TextRenderer`, Weather metric/forecast/graph, Remote command and preset-editor paths. Maps and Wi-Fi use the shared `TextRenderer` path. Host coverage verifies scale resolution and representative direct renderers; physical visual regression, wrapping/clipping review and layout checks at all three scales remain outstanding.

## 7. Battery monitor and header indicator

### Hardware approach

Use the V2 onboard `BAT_ADC` network on GPIO5 (ADC1 channel 4): R19 = 200kΩ and R20 = 100kΩ, nominally `VBAT ≈ VADC × 3`. The photograph confirms Rev2.0 and the schematic identifies the ADC pin. Physical calibration against a multimeter remains required before reporting a percentage. The V2 schematic includes `BAT_STATUS` / `CHG_DET` logic; a secondary V2 pinout reference associates charge status with GPIO18. IR TX has been moved to GPIO17 to leave GPIO18 available for that status function. Validate GPIO18's actual logic level and polarity on the physical board before enabling the charging indicator; do not infer charging state from USB presence alone.

Do not guess the ADC pin, copy pin assignments from another Waveshare product, or introduce an external divider before this audit. Check for contention with the existing IR/GNSS/backlight pin assignments and any exposed accessory wiring.

### First firmware capability

- Add a platform-owned battery snapshot/service. It should expose validity, measured cell voltage, estimated state of charge and charging state where the board provides a verified signal.
- Sample at a bounded cadence and smooth readings. Record/handle the effect of load and charging state.
- Calibrate voltage scaling against a multimeter and verify the measured range across USB charging, battery-only use and different operating loads.
- Render a compact battery glyph and percentage in the shared top header. Preserve the existing clock and Wi-Fi status/hit target.
- Show an explicit unknown/unavailable state rather than inventing a percentage when the measurement is invalid.

A voltage-derived percentage is an estimate, not a fuel-gauge reading. Cell chemistry, load, temperature and voltage recovery affect the mapping. Calibrate a sensible state-of-charge curve for the actual cell and describe it as approximate.

### Runtime remaining

Do not report hours/minutes remaining from voltage alone. A defensible time-to-empty estimate needs measured current/energy consumption and a representative discharge/runtime profile across screen brightness, Wi-Fi, GNSS and application activity. Current measurement or a characterised power model can be considered later; it is not a prerequisite for the first percentage/charging indicator.

### Acceptance

- Compare ADC-derived battery voltage with a multimeter at several charge levels.
- Check battery-only, USB-connected/charging and fully charged behaviour.
- Test at different brightness levels and with Wi-Fi/GNSS activity.
- Confirm charging status only when the hardware signal has been traced and validated.
- Check header fit, title truncation, clock placement, Wi-Fi indicator and touch hit-target preservation.
- Verify that battery sampling does not produce visible flicker, touch latency or unnecessary redraws.

## 8. Prioritised delivery sequence

| Order | Slice | Main deliverable | Key validation |
|---:|---|---|---|
| 0 | Hardware/interface audit | Identify V2 / Rev2.0; confirm `LCD_BL` GPIO1 / PWM path and `BAT_ADC` GPIO5 / ×3 divider; allocate photoresistor to GPIO2 ADC1 and IR TX to GPIO17 while camera is unused; validate GPIO18 charge-status signal electrically | Schematic trace and pin-conflict review completed for display/battery ADC/IR reassignment; charge-status electrical validation remains pending |
| 1 | Display power controller | Manual PWM brightness, 60-second default inactivity blackout, tap-to-wake and wake-touch consumption — merged in PR #86 | 22 strict C++11 suites passed; Arduino-ESP32 3.3.12 upload/hash verification passed; user-confirmed physical regression passed |
| 2 | Ambient brightness | Photoresistor ADC reader, calibration, filtering, hysteresis and auto/manual policy — active on `device-ux/02-photoresistor-adaptive-brightness`; automatic range 5–95% | Strict C++11 policy/reader tests; user-confirmed wiring and dark/indoor/torch response; reflash and validate revised smoothing, then check daylight response |
| 3 | Settings foundation and app | Implemented on PR #88: eight-slot launcher, NVS settings record, incremental tap redraw and direct Network-tab Wi-Fi entry | Host workflow #462 passed; Arduino Verify/upload and physical launcher/settings/modal regression pending |
| 4 | Shared typography | PR #88 now uses Standard 5x7, Small 4x6 and Large 6x8 bitmap variants without changing renderer magnification | New host regressions pending; physical visual/wrapping check remains required |
| 5 | Battery monitor/header | Onboard battery ADC integration, charge status if validated, percentage/icon | Meter comparison, load tests, charging tests and header regression |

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

The manufacturer documents and schematic are hardware references; the user's actual board revision and the firmware's currently assigned pins must be checked before implementation.
