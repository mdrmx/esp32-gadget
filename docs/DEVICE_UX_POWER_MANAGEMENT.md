# Device UX and Power Management — agreed next stage

**Status:** Step 1 hardware audit completed for the V2 / Rev2.0 display and battery-sense pins. Step 2 manual brightness/blackout/wake is implemented on feature branch `device-ux/01-display-power-management` in open PR #86. Both review threads are addressed/resolved and all 22 strict C++11 host suites pass (workflow run #406). Arduino Verify/upload and physical brightness/blackout/wake regression remain pending.  
**Agreed:** 2026-12-20; hardware audit updated 2026-12-21.  
**Hardware baseline:** Waveshare ESP32-S3 Touch LCD 2, V2 / Rev2.0 layout (identified from the user's board photograph and matched to Waveshare's V2 PCB layout).  
**Firmware baseline:** Maps MVP merged and hardware-validated through PRs #82–#84.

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

### Current implementation — feature branch

- `DisplayManager` attaches GPIO1 to LEDC at 5kHz / 8-bit resolution and exposes `setBacklightBrightnessPercent()` for 1–100% brightness. A zero duty is reserved for blackout, not stored as the manual brightness preference.
- The default manual brightness remains 100% to preserve the existing display appearance. The platform exposes `setDisplayBrightnessPercent()` so the future Settings page can adjust it; a user-facing slider is intentionally deferred to the Settings application slice.
- `DisplayPowerPolicy` defaults to a 60-second inactivity timeout. Its timeout is configurable, uses rollover-safe unsigned elapsed-time arithmetic and can be disabled with a zero timeout for controlled testing.
- When blacked out, the ESP32, display controller, touch reader, foreground app, GNSS, connectivity, clock and other platform services remain running. Only the backlight duty is set to zero.
- A touch while blacked out restores the remembered manual brightness and consumes that entire contact through release. It cannot activate a launcher item, Wi-Fi control or application button underneath it.
- The policy has strict C++11 host tests for timeout boundaries, touch activity, wake-contact suppression, brightness updates during blackout, disabled timeout, missing-release recovery and `millis()` rollover. `GestureRecognizer` now also treats a fresh CST816 DOWN event as a new contact even if the preceding UP sample was missed, with its own host regression. All 22 strict C++11 host workflow stages pass in run [50916999222](https://github.com/mdrmx/esp32-gadget/actions/runs/50916999222). Arduino Verify/upload and physical validation are still pending.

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

The user has a photoresistor available for testing. The sensor has not yet been integrated and its divider/pin assignment is deliberately open.

### Hardware audit

- Preferred input: GPIO2 (ADC1 channel 1), exposed as P1 pin 1. It is not used by current IR or GNSS firmware. It also carries camera signal CAM_D7, so it is available only while the camera connector remains unpopulated. The user's photograph shows the camera FPC connector empty. Treat the camera and photoresistor as mutually exclusive uses. Confirm the physical P1 pin orientation before wiring and keep the divider output within 0–3.3V.
- Build a suitable voltage divider for the photoresistor. Keep the ESP32 ADC input within its permitted range; never expose it to battery voltage or a 5V signal.
- Record the resistor value, wiring, board revision, ADC attenuation/range and sensor placement.
- Prefer ADC1 where practical because Wi-Fi concurrency can complicate ADC2 use on ESP32-family devices.

### Policy

- Sample at a modest rate; do not read the ADC continuously in the hot display/touch loop.
- Filter readings to reduce noise and short-lived shadows/reflections.
- Map calibrated sensor values to a bounded brightness range. The mapping should not assume a linear lux response from a bare photoresistor.
- Use hysteresis and gradual brightness transitions to avoid flicker or continual oscillation around thresholds.
- Provide Manual and Automatic modes. In Automatic mode, configurable minimum/maximum brightness limits should constrain the mapped result.
- Provide a diagnostic view or calibration readout showing raw and filtered ADC values to make sensor placement and divider tuning practical.

### Acceptance

Test in darkness, normal indoor light, bright indoor light and outdoors. Confirm stable response, sensible minimum/maximum output and no distracting brightness hunting. Re-check with the sensor installed in its intended enclosure position.

## 5. Settings application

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

Introduce a small shared typography configuration with three named scales: Small, Standard and Large. It should map semantic text roles (for example title, body, secondary label and prominent value) to the existing renderer sizes.

Do not simply multiply every `setTextSize()` call by a global factor. Several renderers have hand-positioned text, fixed row/card dimensions, text clipping and touch geometry. The work must:

- Identify and replace hard-coded text-size choices in shared UI and application renderers with role-based values.
- Keep application renderers responsible for their own geometry and content density.
- Adapt card/list/control layouts where the selected size requires it.
- Preserve current appearance at Standard.
- Keep touch targets and essential status information legible at all sizes.

The first implementation should cover shared header, launcher, Settings and common UI, then Weather, Remote, Maps and Wi-Fi preferences. Add renderer tests for measurements, clipping, alignment and bounds; run visual regressions at all three sizes.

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
| 1 | Display power controller | Manual PWM brightness, 60-second default inactivity blackout, tap-to-wake and wake-touch consumption | Strict C++11 host suite; Arduino Verify/upload; physical brightness/blackout/wake/gesture tests; platform services remain active |
| 2 | Ambient brightness | Photoresistor sampling, calibration, filtering, hysteresis and auto/manual policy | Dark/indoor/outdoor sensor tests |
| 3 | Settings foundation and app | Persistent device settings, Settings registration, launcher entry and existing Wi-Fi preferences reuse | Host tests, restart persistence, app/modal lifecycle and physical launcher regression |
| 4 | Shared typography | Small/Standard/Large role-based text sizing and layout adjustments | Renderer host tests and full visual regression at every scale |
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
