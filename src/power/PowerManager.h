#pragma once
#include <Arduino.h>
#include <math.h>

#include <functional>

#include "../battery/BatteryMonitor.h"
#include "../buttons/ButtonRoles.h"
#include "../config/Config.h"
#include "../game/GameConfig.h"
#include "../logging/Logger.h"
#include "Bq25628.h"

// Board power management on top of the BQ25628 charger
// (DeviceConfig::chargerEnabled): keeps the charger in host mode, powers the
// LED rail from the battery, feeds BatteryMonitor, and switches the device
// off (ship mode) on a long press of the "power" key or when the battery is
// low. Polled from loop() like every other module; no interrupts.
//
// LED rail: the LEDs hang on the charger's PMID node behind the PMID_GD
// switch. With USB present PMID is VBUS. On battery PMID only has power while
// boost OTG runs, so OTG is switched on whenever the charger reports no
// adapter and off whenever it reports one. The charger itself never drives
// VBUS: boost only starts while VBUS < VBAT + VSLEEP, an adapter plug-in ends
// it, and the input FET stays off in OTG (BQ25628 SLUSEG4C §8.3.6.1,
// §8.3.10.3.1).
class PowerManager {
   public:
    // ICHG 1000 mA with the input limit at INPUT_LIMIT_MA (Rico's first
    // board charged at 1 A with the limit set in software, 2026-11-09).
    // Without a cell charging stays off (see CELL_MV).
    static constexpr uint16_t CHARGE_CURRENT_MA = 1000;
    // Li-ion charge voltage, 4.20 V (board README, charger table and
    // "Over-charge: VREG 4.20 V regulation").
    static constexpr uint16_t CHARGE_VOLTAGE_MV = 4200;
    // Charge termination: 120 mA, about C/40-C/60 for two parallel 18650.
    // The POR 20 mA sits where ITERM is least accurate (+-80 % at 10 mA,
    // +-17 % at 50 mA, +-10 % at 100 mA, ITERM_ACC §7.5).
    static constexpr uint16_t TERMINATION_CURRENT_MA = 120;
    // Boost output on PMID: 5.04 V (the POR value) gives the LEDs full colour
    // (board README, "LED rail = PMID"); bypass (PMID = VBAT) dims blue below
    // ~3.7 V.
    static constexpr uint16_t OTG_VOLTAGE_MV = 5040;

    // Power key hold time for "off". Above the ship-mode exit time on the
    // same key (tSM_EXIT 0.55-0.93 s, §8.3.9.2), so the press that switches
    // the device on cannot also switch it off, and far below the charger's
    // hardware power reset on that key (tQON_RST >= 9 s, Table 8-6). The
    // long hold of every key hold (game::kLongHoldMs).
    static constexpr uint32_t POWER_KEY_HOLD_MS = game::kLongHoldMs;
    // A power-key press that starts within this time of the first loop pass
    // was already held at boot (the press that woke the device) and does not
    // count.
    static constexpr uint32_t POWER_KEY_BOOT_GRACE_MS = 100;

    // Low-battery cut-off: ship mode once VBAT has stayed below this for
    // LOW_BATTERY_HOLD_MS on battery (board README, "Firmware cut-off (the
    // real one)"). The hold time rides out sag from LED and Wi-Fi load peaks.
    static constexpr uint16_t LOW_BATTERY_MV = 3300;
    static constexpr uint32_t LOW_BATTERY_HOLD_MS = 30000;

    // On battery, a firmware update starts only with VBAT at or above
    // UPDATE_MIN_MV (updateBlockReason()). While one is being written, ship
    // mode (power key, low battery) waits for its end unless VBAT is below
    // CRITICAL_BATTERY_MV or has no fresh reading.
    static constexpr uint16_t UPDATE_MIN_MV = 3500;
    static constexpr uint16_t CRITICAL_BATTERY_MV = 3100;

    // Charging without a cell: on USB with an empty BAT node the charger
    // charges, terminates and recharges at 3-5 Hz, and the VSYS steps reset
    // the C5 (first Buzzerboard, 2026-11-04, board repo hardware/README.md
    // open point 10). So charging starts off and goes on once VBAT shows a
    // cell: above CELL_MV in an ADC reading taken CELL_HOLDOFF_MS or more
    // after charging went off (the empty BAT node has drained to ~1.5 V by
    // then). It goes off again when the charge status changes in at least
    // CYCLE_FLIPS of the last CYCLE_POLLS status polls (2 s). Values from
    // the board repo's firmware/boardtest/main/charger.c, "auto" mode.
    // Input current limit: INPUT_LIMIT_MA at every source, ILIM pin off
    // (Rico, 2026-11-09: the LEDs at their cap, the charge current and the
    // board need about 2 A, and many ports advertise less on CC than they
    // deliver). On a weaker source VBUS sags to VINDPM (4.6 V, POR) and the
    // charger takes less. A watchdog expiry falls back to the ILIM pin
    // (R5, 446 mA). On the ILIM pin the LEDs at their cap plus the board
    // tripped PMID_GD in a loop at a Mac port (first Buzzerboard,
    // 2026-11-09). The CC sense node (Buzzerboard R31 / R32 / C67 on GPIO6,
    // 0.51 x the live CC line) is read for the log: below CC_DEFAULT_MV a
    // default USB port, below CC_1A5_MV a 1.5 A source, above a 3 A source,
    // a class after CC_STABLE readings CC_SAMPLE_MS apart.
    static constexpr uint8_t CC_SENSE_PIN = 6;
    static constexpr uint16_t CC_DEFAULT_MV = 340;
    static constexpr uint16_t CC_1A5_MV = 630;
    static constexpr uint32_t CC_SAMPLE_MS = 10;
    static constexpr uint8_t CC_STABLE = 3;
    static constexpr uint16_t INPUT_LIMIT_MA = 2000;

    static constexpr uint16_t CELL_MV = 2800;
    static constexpr uint32_t CELL_HOLDOFF_MS = 15000;
    static constexpr uint8_t CYCLE_POLLS = 10;
    static constexpr uint8_t CYCLE_FLIPS = 5;

    // blank = true: show nothing until called again with false (see main.cpp).
    using LedBlankFn = std::function<void(bool blank)>;
    // The LED rail (PMID) lost power (up = false) or has had it for
    // LED_RAIL_SETTLE_MS (up = true): on true, resend the current frame.
    using LedRailFn = std::function<void(bool up)>;

    // Whether a firmware update is being written (see main.cpp).
    using UpdateBusyFn = std::function<bool()>;
    // Right before ship mode is requested: the device is about to go off.
    using BeforeOffFn = std::function<void()>;

    void setOnLedBlank(LedBlankFn fn) { _onLedBlank = fn; }
    void setOnLedRail(LedRailFn fn) { _onLedRail = fn; }
    void setUpdateBusy(UpdateBusyFn fn) { _updateBusy = fn; }
    void setBeforeOff(BeforeOffFn fn) { _beforeOff = fn; }

    // Why a firmware update must not start now, or nullptr. Only a charger
    // that answers on battery power gives a reason. Called from other tasks
    // too (web handlers, Updater); it only reads word-sized fields.
    const char* updateBlockReason() const {
        if (!_enabled || !_online || !_hasStatus || _status.powerGood()) return nullptr;
        if (!_vbatFresh()) return "no battery reading";
        if (_adc.vbatMv < UPDATE_MIN_MV) return "battery below 3.5 V";
        return nullptr;
    }

    // Call once the device I2C bus (Wire) is up, as early in setup() as
    // possible: on battery below LOW_BATTERY_MV it switches the device off
    // right away (see _checkBatteryAtBoot()). The LED callbacks may run here,
    // before any light exists.
    void begin(bool enabled) {
        _enabled = enabled;
        if (!_enabled) return;
        auto& c = Config::get();
        if (c.i2cSdaPin == PIN_UNUSED || c.i2cSclPin == PIN_UNUSED) {
            Logger::e("[pwr] charger enabled but no I2C bus configured");
            _enabled = false;
            return;
        }
        _connect(millis());
        if (_online && _hasStatus) _checkBatteryAtBoot();
    }

    // Call on every loop() pass, including while an HTTP update downloads,
    // so the watchdog keeps getting reset; internally rate-limited.
    void tick() {
        uint32_t now = millis();
        if (_firstTickMs == 0) _firstTickMs = now;
        if (!_enabled) return;
        _tickPowerKey(now);
        _tickCc(now);
        if (now - _lastPollMs < POLL_INTERVAL_MS) return;
        _lastPollMs = now;

        if (!_online) {
            if (now - _lastProbeMs >= PROBE_INTERVAL_MS) _connect(now);
            return;
        }
        Bq25628::Status st;
        if (!_chg.readStatus(st)) {
            _goOffline("status read failed");
            return;
        }
        // WD_FLAG clears on reading, so keep it until the configure runs.
        if (st.watchdogExpired()) _reconfigurePending = true;
        if (_reconfigurePending && now - _lastConfigureMs >= RECONFIGURE_MIN_MS) {
            _reconfigurePending = false;
            // Default mode: watchdog expired (or the charger reset), so EN_OTG,
            // ADC_EN, EN_EXTILIM, ... are back at their defaults and ICHG is
            // halved (§8.4.1). Configure again; the next poll picks up.
            Logger::w("[pwr] charger in default mode (watchdog) - configuring again");
            _lastConfigureMs = now;
            if (!_chg.configure(_settings)) _goOffline("configure failed");
            _lastKickMs = now;
            _adcBusy = false;
            return;
        }
        if (now - _lastKickMs >= WATCHDOG_KICK_MS && _chg.kickWatchdog()) _lastKickMs = now;

        _logChanges(st);
        _status = st;
        _hasStatus = true;
        _updateCharging(st, now);
        _updateOtg(st, now);
        _updateLedRail(st, now);
        _updateTsAdc(st);
        _tickAdc(now);
        if (_deferredShutdown && !_mustDeferShutdown()) _shutdown(_deferredShutdown);
        _tickShipMode(now);
    }

    // Raw key edges from ButtonManager (see main.cpp): watches the key with
    // role "power".
    void onButtonRaw(uint8_t index, bool pressed, uint32_t ms) {
        if (!_enabled) return;
        if ((int8_t)index != Config::buttonIndexForRole(ButtonRole::POWER)) return;
        if (pressed) {
            if (ms - _firstTickMs < POWER_KEY_BOOT_GRACE_MS) {
                Logger::d("[pwr] power key held since boot - ignored until released");
                return;
            }
            _keyDown = true;
            _keyDownMs = ms;
            _keyArmed = false;
            return;
        }
        bool armed = _keyArmed;
        _keyDown = false;
        _keyArmed = false;
        // Enter ship mode on release: QON low for tSM_EXIT leaves ship mode
        // (§8.3.9.2), so the key has to be up first.
        if (armed) _shutdown("power key");
    }

    // How long the power key has been held toward switching off, 0 when it
    // is up, already armed or would not switch off (charger not available,
    // USB present): for the fill on the column (owner, 2026-12-15).
    uint32_t powerKeyHeldMs(uint32_t now) const {
        if (!_keyDown || _keyArmed || !_online || !_hasStatus || _status.powerGood()) return 0;
        uint32_t held = now - _keyDownMs;
        return held ? held : 1;
    }

    // Charge voltage (VREG), e.g. the fleet's charge target (src/fleet/),
    // rounded to the 10 mV step and held within VREG_MIN_MV and
    // CHARGE_VOLTAGE_MV. Before begin() it sets the value configure() writes;
    // later it writes VREG at once if the charger answers. Watchdog
    // re-configures keep it.
    void setChargeVoltageMv(uint16_t mv) {
        uint32_t step = Bq25628::VREG_STEP_MV;
        mv = (uint16_t)((mv + step / 2) / step * step);
        mv = constrain(mv, Bq25628::VREG_MIN_MV, CHARGE_VOLTAGE_MV);
        _settings.chargeVoltageMv = mv;
        if (_enabled && _online && !_chg.setChargeVoltage(mv)) _goOffline("VREG write failed");
    }
    uint16_t chargeVoltageMv() const { return _settings.chargeVoltageMv; }

    // false: keep the LED rail off on battery (boost OTG off), e.g. in
    // standby. On USB the rail is VBUS and stays up.
    void setLedRailWanted(bool wanted) { _railWanted = wanted; }

    // Ship mode now, like a long press of the power key: on battery only,
    // after a running update (fleet `off`, src/fleet/).
    void requestOff(const char* reason) {
        if (_enabled) _shutdown(reason);
    }

    // Before ESP deep sleep: LED rail off, read back, one retry. False if
    // OTG still reads on: no sleep then. Then the I2C watchdog off, so the
    // charger keeps ICHG and the other host settings through the sleep and
    // its timer wakes (each watchdog expiry halves ICHG, Table 8-9).
    // configure() turns the watchdog on again at the next boot.
    bool prepareDeepSleep() {
        if (!_enabled || !_online) return false;
        bool otgOff = false;
        for (uint8_t i = 0; i < 2 && !otgOff; i++) {
            Bq25628::Status st;
            otgOff = _chg.setOtg(false) && _chg.readStatus(st) && !st.otgEnabled();
        }
        if (!otgOff) {
            Logger::w("[pwr] OTG still on - no sleep now");
            return false;
        }
        if (!_chg.disableWatchdog()) Logger::w("[pwr] charger watchdog still on");
        return true;
    }

    // Charger ADC interval; ADC_INTERVAL_MS unless changed (factory test).
    void setAdcIntervalMs(uint32_t ms) { _adcIntervalMs = ms; }
    void resetAdcInterval() { _adcIntervalMs = ADC_INTERVAL_MS; }
    // Completed ADC conversions since boot.
    uint32_t adcCount() const { return _adcCount; }
    uint8_t revision() const { return _chg.revision(); }
    // TS converted to a temperature, if the TS channel is on (USB only).
    bool tsDeciC(int16_t& out) const {
        return _tsAdcOn == 1 && _adcMs != 0 && _tsToDeciC(_adc.tsPermille, out);
    }
    bool tsAdcOn() const { return _tsAdcOn == 1; }

    // Sleep timer wake (src/fleet/DeepSleep.h): power good and VBAT, without
    // configuring the charger or touching the LED rail. Wire must be begun.
    // ok = false: the charger did not answer. vbatMv = 0: the ADC refused to
    // convert; on battery VBAT is below its threshold then (§8.3.7).
    struct WakeReading {
        bool ok = false;
        bool powerGood = false;
        uint16_t vbatMv = 0;
    };
    static WakeReading readForWake() {
        WakeReading r;
        Bq25628 chg;
        Bq25628::Status st;
        if (!chg.probe() || !chg.readStatus(st)) return r;
        r.powerGood = st.powerGood();
        Bq25628::AdcStart start = chg.startAdcOneShot();
        if (start == Bq25628::AdcStart::Error) return r;
        if (start == Bq25628::AdcStart::Refused) {
            r.ok = true;
            return r;
        }
        uint32_t t0 = millis();
        bool done = false;
        while (!done && millis() - t0 < ADC_TIMEOUT_MS) {
            delay(ADC_POLL_MS);
            if (!chg.adcDone(done)) return r;
        }
        Bq25628::Adc a;
        if (!done || !chg.readAdc(a)) return r;
        r.ok = true;
        r.vbatMv = a.vbatMv;
        return r;
    }

    // Ship mode from the sleep wake path; withdrawn again if the device still
    // runs after SHIP_MODE_TIMEOUT_MS (USB plugged in meanwhile).
    static void shipForWake() {
        Bq25628 chg;
        if (!chg.requestShipMode()) return;
        delay(SHIP_MODE_TIMEOUT_MS);
        chg.cancelShipMode();
    }

    // Battery source for BatteryMonitor::setChargerSource(). No reading
    // while no cell is in (VBAT is the empty BAT node then).
    BatteryMonitor::ChargerReading batteryReading() const {
        BatteryMonitor::ChargerReading r;
        r.valid =
            _online && _hasStatus && !_noCell && _adcMs != 0 && millis() - _adcMs < ADC_STALE_MS;
        r.vbatMv = _adc.vbatMv;
        r.externalPower = _status.powerGood();
        return r;
    }

    bool online() const { return _online; }
    // The charger answered and reports no adapter.
    bool onBattery() const { return _online && _hasStatus && !_status.powerGood(); }
    // On USB with charging kept off because VBAT shows no cell.
    bool noCell() const { return _noCell; }
    const Bq25628::Status& status() const { return _status; }
    // Last completed ADC conversion; adcAgeMs() tells how old it is.
    const Bq25628::Adc& adc() const { return _adc; }
    uint32_t adcAgeMs() const { return _adcMs ? millis() - _adcMs : UINT32_MAX; }

   private:
    // IBAT_PK 6 A, the lower of the two settings (Table 8-22): the board's
    // worst discharge is ~2.9 A (one low cell, all LEDs white on boost,
    // board README "Track widths"), and each cell's PTC trips at 4 A.
    static constexpr Bq25628::Settings kSettings = {CHARGE_CURRENT_MA, CHARGE_VOLTAGE_MV,
                                                    OTG_VOLTAGE_MV, TERMINATION_CURRENT_MA,
                                                    Bq25628::CTRL3_IBAT_PK_6A};

    static constexpr uint32_t POLL_INTERVAL_MS = 200;
    static constexpr uint32_t PROBE_INTERVAL_MS = 5000;
    // Watchdog is 200 s nominal, 136 s minimum (tWDT, §7.5), reset every 10 s
    // from loop(). An HTTP update (Updater) runs in its own task and loop()
    // keeps resetting it. ArduinoOTA blocks loop() for its whole transfer, so
    // only transfers shorter than 136 s keep host mode; after a longer one
    // tick() finds the charger in default mode and configures it again.
    static constexpr uint32_t WATCHDOG_KICK_MS = 10000;
    static constexpr uint32_t OTG_RETRY_MS = 5000;
    static constexpr uint32_t OTG_STUCK_MS = 1000;
    static constexpr uint16_t VBUS_GONE_MV = 3600;
    // At most one re-configure per this time; the rest of tick() keeps
    // running while WD_STAT stays set.
    static constexpr uint32_t RECONFIGURE_MIN_MS = 1000;
    // Time between the rail coming up and the frame resend.
    // UNVERIFIED: the datasheet gives no PMID_GD delay after VBUS_STAT turns
    // OTG; 100 ms is a margin, check the first frame on battery.
    static constexpr uint32_t LED_RAIL_SETTLE_MS = 100;
    static constexpr uint32_t ADC_INTERVAL_MS = 2000;
    // 8 channels x 30 ms at 12 bit (tADC_CONV, §7.5) = 240 ms.
    static constexpr uint32_t ADC_CONVERSION_MS = 250;
    static constexpr uint32_t ADC_TIMEOUT_MS = 1500;
    static constexpr uint32_t ADC_POLL_MS = 20;
    static constexpr uint32_t ADC_STALE_MS = 10000;
    static constexpr uint32_t ADC_LOG_INTERVAL_MS = 30000;
    // Time after a ship-mode request (BATFET_DLY 25 ms) after which a still
    // running device withdraws it.
    static constexpr uint32_t SHIP_MODE_TIMEOUT_MS = 2000;

    // Buzzerboard TS network (hardware/gen/buzzer.py block 2): TS_BIAS -R11
    // 5.1k- TS, TS -R12 27k- GND, TS -TH1 10k B3435 NTC- GND.
    // UNVERIFIED: the conversion below takes the TS ADC's "bias reference"
    // (Table 8-43) to be the TS_BIAS pin voltage; compare with a thermometer.
    static constexpr float TS_RT1_OHM = 5100.0f;
    static constexpr float TS_RT2_OHM = 27000.0f;
    static constexpr float TS_NTC_R25_OHM = 10000.0f;
    static constexpr float TS_NTC_BETA = 3435.0f;

    Bq25628 _chg;
    Bq25628::Settings _settings = kSettings;
    bool _railWanted = true;
    uint32_t _adcIntervalMs = ADC_INTERVAL_MS;
    uint32_t _adcCount = 0;
    bool _enabled = false;
    bool _online = false;
    bool _hasStatus = false;
    Bq25628::Status _status;
    uint32_t _firstTickMs = 0;
    uint32_t _lastPollMs = 0;
    uint32_t _lastProbeMs = 0;
    uint32_t _lastKickMs = 0;
    uint32_t _lastConfigureMs = 0;
    bool _reconfigurePending = false;
    uint32_t _chargeOffMs = 0;
    uint16_t _chgFlagHistory = 0;  // one bit per status poll: CHG_FLAG set
    bool _noCell = false;
    uint32_t _lastOtgAttemptMs = 0;
    uint32_t _otgStuckMs = 0;
    uint32_t _vbusNoneSinceMs = 0;
    uint32_t _lastCcMs = 0;
    uint16_t _ccMv = 0;
    uint16_t _ccPendingMa = 500;
    uint16_t _ccClassMa = 500;
    uint8_t _ccSame = 0;
    bool _otgFailLogged = false;

    int8_t _rail = -1;  // -1 unknown, else 0/1 as last reported
    bool _railRefreshPending = false;
    uint32_t _railUpMs = 0;

    int8_t _tsAdcOn = -1;  // -1 unknown, else 0/1
    bool _adcBusy = false;
    uint32_t _adcStartMs = 0;
    uint32_t _adcResultStartMs = 0;  // start of the conversion in _adc
    uint32_t _lastAdcStartMs = 0;
    uint32_t _adcMs = 0;
    uint32_t _lastAdcLogMs = 0;
    Bq25628::Adc _adc;
    uint32_t _lowSinceMs = 0;

    bool _keyDown = false;
    bool _keyArmed = false;
    uint32_t _keyDownMs = 0;

    bool _shipPending = false;
    uint32_t _shipRequestedMs = 0;
    bool _blanked = false;

    // Reason of a shutdown that waits for an update to end.
    const char* _deferredShutdown = nullptr;

    LedBlankFn _onLedBlank;
    LedRailFn _onLedRail;
    UpdateBusyFn _updateBusy;
    BeforeOffFn _beforeOff;

    void _connect(uint32_t now) {
        _lastProbeMs = now;
        if (!_chg.probe()) {
            if (_online || _lastPollMs == 0) Logger::w("[pwr] no BQ25628 at I2C 0x6A");
            _online = false;
            return;
        }
        _lastConfigureMs = now;
        // Charging off until VBAT shows a cell (see CELL_MV).
        _settings.chargeEnabled = false;
        _chargeOffMs = now;
        _chgFlagHistory = 0;
        // Input limit from CC before configure(): the LEDs keep their last
        // frame through an ESP reset, and a step down to the ILIM pin with
        // them lit trips PMID_GD (first Buzzerboard, 2026-11-09).
        for (uint8_t i = 0; i < CC_STABLE; i++) {
            if (i) delay(CC_SAMPLE_MS);
            _readCcClass();
        }
        if (_ccSame >= CC_STABLE) _ccClassMa = _ccPendingMa;
        _setInputLimitSettings();
        if (!_chg.configure(_settings)) {
            Logger::e("[pwr] BQ25628 configuration failed - charger stays offline");
            return;
        }
        _logInputLimit();
        _online = true;
        // Configured just now; a WD_FLAG left from power-on is stale.
        _reconfigurePending = false;
        _lastKickMs = now;
        _adcBusy = false;
        _tsAdcOn = -1;
        // Power the LED rail right away when on battery, before the first
        // frame goes out.
        Bq25628::Status st;
        _hasStatus = false;
        if (_chg.readStatus(st)) {
            _logChanges(st);
            _status = st;
            _hasStatus = true;
            _updateOtg(st, now);
        }
    }

    // One blocking VBAT reading at boot. On battery below LOW_BATTERY_MV, or
    // with the ADC refusing to convert (VBAT below VBAT_LOWV), switch off
    // without the 30 s hold: Wi-Fi setup can take minutes, and a device in a
    // crash loop would otherwise never reach the regular cut-off.
    void _checkBatteryAtBoot() {
        if (_status.powerGood()) return;
        _updateTsAdc(_status);
        uint32_t start = millis();
        _lastAdcStartMs = start;
        Bq25628::AdcStart r = _chg.startAdcOneShot();
        if (r == Bq25628::AdcStart::Error) return;
        if (r == Bq25628::AdcStart::Refused) {
            Logger::w("[pwr] no VBAT reading at boot on battery - below the ADC threshold");
            _shutdownAtBoot();
            return;
        }
        bool done = false;
        while (!done && millis() - start < ADC_TIMEOUT_MS) {
            delay(ADC_POLL_MS);
            if (!_chg.adcDone(done)) return;
        }
        Bq25628::Adc a;
        if (!done || !_chg.readAdc(a)) {
            Logger::w("[pwr] no VBAT reading at boot");
            return;
        }
        _adc = a;
        _adcMs = millis();
        _adcResultStartMs = start;
        Logger::i("[pwr] VBAT %u mV at boot on battery", a.vbatMv);
        if (a.vbatMv < LOW_BATTERY_MV) _shutdownAtBoot();
    }

    // Ship mode at boot; still running after SHIP_MODE_TIMEOUT_MS (USB
    // plugged in meanwhile) withdraws the request and boots on.
    void _shutdownAtBoot() {
        _shutdown("low battery at boot");
        if (!_shipPending) return;
        delay(SHIP_MODE_TIMEOUT_MS);
        _tickShipMode(millis());
    }

    void _goOffline(const char* why) {
        Logger::w("[pwr] charger offline: %s", why);
        _online = false;
        _hasStatus = false;
        _adcBusy = false;
        _lastProbeMs = millis();
    }

    void _blank(bool blank) {
        if (blank == _blanked) return;
        _blanked = blank;
        if (_onLedBlank) _onLedBlank(blank);
    }

    // Charging on once VBAT shows a cell, off while the charge status cycles
    // (see CELL_MV). The watchdog sets EN_CHG back to 1; the re-configure in
    // tick() writes _settings.chargeEnabled again.
    void _updateCharging(const Bq25628::Status& st, uint32_t now) {
        constexpr uint16_t window = (uint16_t)((1u << CYCLE_POLLS) - 1);
        _chgFlagHistory =
            (uint16_t)((_chgFlagHistory << 1) | ((st.flag1 & Bq25628::FLAG1_CHG) ? 1 : 0));
        bool want = _settings.chargeEnabled;
        if (want) {
            if (__builtin_popcount(_chgFlagHistory & window) >= CYCLE_FLIPS) {
                Logger::w("[pwr] charge status cycling: no cell - charging off");
                want = false;
                _noCell = true;
            }
        } else if (_adcMs != 0 && (int32_t)(_adcMs - _chargeOffMs) >= (int32_t)CELL_HOLDOFF_MS) {
            if (_adc.vbatMv > CELL_MV) {
                Logger::i("[pwr] cell at %u mV - charging on", _adc.vbatMv);
                want = true;
                _noCell = false;
            } else if (!_noCell) {
                Logger::w("[pwr] no cell (VBAT %u mV with charging off) - charging stays off",
                          _adc.vbatMv);
                _noCell = true;
            }
        }
        if (want == _settings.chargeEnabled) return;
        if (!_chg.setChargeEnabled(want)) return;
        _settings.chargeEnabled = want;
        _chgFlagHistory = 0;
        if (!want) _chargeOffMs = now;
    }

    // One CC reading into the pending class (see CC_SENSE_PIN).
    void _readCcClass() {
        _ccMv = (uint16_t)analogReadMilliVolts(CC_SENSE_PIN);
        uint16_t cls = _ccMv < CC_DEFAULT_MV ? 500 : _ccMv < CC_1A5_MV ? 1500 : 3000;
        if (cls == _ccPendingMa) {
            if (_ccSame < CC_STABLE) _ccSame++;
        } else {
            _ccPendingMa = cls;
            _ccSame = 1;
        }
    }

    void _tickCc(uint32_t now) {
        if (now - _lastCcMs < CC_SAMPLE_MS) return;
        _lastCcMs = now;
        _readCcClass();
        if (_ccSame < CC_STABLE || _ccPendingMa == _ccClassMa) return;
        _ccClassMa = _ccPendingMa;
        uint16_t ichgBefore = _settings.chargeCurrentMa;
        _setInputLimitSettings();
        if (!_online) return;
        // A lower ICHG before the input limit, a higher one after it.
        bool lower = _settings.chargeCurrentMa < ichgBefore;
        if (lower) _chg.setChargeCurrent(_settings.chargeCurrentMa);
        if (!_chg.setInputLimit(_settings.inputLimitPin, _settings.inputLimitMa)) {
            Logger::w("[pwr] input limit write failed");
            return;
        }
        _logInputLimit();
        if (!lower && _settings.chargeCurrentMa != ichgBefore)
            _chg.setChargeCurrent(_settings.chargeCurrentMa);
    }

    // Input limit and ICHG for the current CC class into _settings (see
    // CC_SENSE_PIN); configure() and every watchdog re-configure write them.
    void _setInputLimitSettings() {
        _settings.inputLimitPin = false;
        _settings.inputLimitMa = INPUT_LIMIT_MA;
        _settings.chargeCurrentMa = CHARGE_CURRENT_MA;
    }

    void _logInputLimit() {
        Logger::i("[pwr] USB-C source %u mA (CC %u mV) - input limit %u mA, ILIM pin off",
                  _ccClassMa, _ccMv, _settings.inputLimitMa);
    }

    void _updateOtg(const Bq25628::Status& st, uint32_t now) {
        if (st.powerGood()) {
            if (st.otgEnabled()) {
                _chg.setOtg(false);
                Logger::i("[pwr] USB adapter present - OTG off, LEDs on VBUS");
            }
            _otgFailLogged = false;
            return;
        }
        if (!_railWanted) {
            if (st.otgEnabled()) _chg.setOtg(false);
            return;
        }
        // EN_OTG set while the boost does not run (VBUS_STAT not OTG) for
        // OTG_STUCK_MS: clear it, so the retry below starts the boost again.
        // On the first Buzzerboard (2026-11-09) the LEDs lit once on battery
        // and stayed dark with the device running.
        if (!_shipPending && st.otgEnabled() && !st.otgActive() &&
            st.vbusStat() == Bq25628::VBUS_STAT_NONE) {
            if (_otgStuckMs == 0) {
                _otgStuckMs = now;
            } else if (now - _otgStuckMs >= OTG_STUCK_MS) {
                Logger::w(
                    "[pwr] OTG enabled but not running (stat 0x%02X, fault 0x%02X, "
                    "flags 0x%02X 0x%02X) - EN_OTG off for a restart",
                    st.stat1, st.fault, st.flag0, st.flag1);
                _chg.setOtg(false);
                _otgStuckMs = 0;
            }
            return;
        }
        _otgStuckMs = 0;
        if (st.vbusStat() != Bq25628::VBUS_STAT_NONE) {
            _vbusNoneSinceMs = 0;
            return;
        }
        if (_vbusNoneSinceMs == 0) _vbusNoneSinceMs = now;
        if (_shipPending || st.otgEnabled()) return;
        // Boost only once VBUS has really gone: an ADC reading taken after
        // VBUS_STAT turned none shows VBUS below VBUS_GONE_MV (the board
        // repo's firmware/boardtest charger.c, ADAPTER_MV). Started while
        // VBUS was still there, the boost broke down under the LEDs again and
        // again on the first board (2026-11-09: PMID 5.0 / 3.1 V in turn after
        // unplugging, stable after a reboot on battery).
        if (_adcMs == 0 || (int32_t)(_adcResultStartMs - _vbusNoneSinceMs) < 0 ||
            _adc.vbusMv >= VBUS_GONE_MV) {
            if (!_adcBusy) _lastAdcStartMs = 0;  // convert at once
            return;
        }
        // On battery with OTG off: switch it on. The charger clears EN_OTG
        // again by itself on a fault (VBAT below VBAT_OTG, PMID undervoltage,
        // TS outside the OTG window, ... §8.3.10.3), so retry at a slow pace.
        if (_lastOtgAttemptMs != 0 && now - _lastOtgAttemptMs < OTG_RETRY_MS) return;
        bool retry = _lastOtgAttemptMs != 0;
        _lastOtgAttemptMs = now;
        if (!_chg.setOtg(true)) return;
        if (!retry) {
            Logger::i("[pwr] on battery - boost OTG on (%u mV) for the LEDs", OTG_VOLTAGE_MV);
        } else if (!_otgFailLogged) {
            _otgFailLogged = true;
            Logger::w("[pwr] OTG did not stay on (fault 0x%02X) - retrying every %lu s", st.fault,
                      (unsigned long)(OTG_RETRY_MS / 1000));
        }
    }

    // The LED rail is PMID behind the PMID_GD switch (Buzzerboard Q2/Q3,
    // hardware/README.md "LED rail = PMID"). On USB it is up while power is
    // good and OTG_FAULT_STAT (REG0x1F bit 4) is clear: in forward mode that
    // bit means IBUS overcurrent or PMID overvoltage, and PMID_GD is low
    // (§8.3.10.2.7). On battery it is up while VBUS_STAT = OTG. A drop is
    // reported at once, a rise after LED_RAIL_SETTLE_MS, also when the fault
    // clears.
    void _updateLedRail(const Bq25628::Status& st, uint32_t now) {
        bool up = (st.powerGood() && !(st.fault & Bq25628::FAULT_OTG)) || st.otgActive();
        if (up && st.otgActive()) {
            _otgFailLogged = false;
            _lastOtgAttemptMs = 0;
        }
        if (!up) {
            _railRefreshPending = false;
            if (_rail != 0) {
                _rail = 0;
                if (_onLedRail) _onLedRail(false);
            }
            return;
        }
        if (_rail != 1 && !_railRefreshPending) {
            _railUpMs = now;
            _railRefreshPending = true;
        }
        if (_railRefreshPending && now - _railUpMs >= LED_RAIL_SETTLE_MS) {
            _railRefreshPending = false;
            _rail = 1;
            if (_onLedRail) _onLedRail(true);
        }
    }

    // Convert the TS channel on USB only. On battery the ADC runs down to
    // VBAT_LOWV (2.8 V) without it and only down to 3.2 V with it (§8.3.7);
    // the cut-off reads VBAT below 3.3 V.
    void _updateTsAdc(const Bq25628::Status& st) {
        int8_t want = st.powerGood() ? 1 : 0;
        if (want == _tsAdcOn) return;
        if (_chg.setTsAdc(want == 1)) _tsAdcOn = want;
    }

    void _tickAdc(uint32_t now) {
        if (_adcBusy) {
            if (now - _adcStartMs < ADC_CONVERSION_MS) return;
            bool done = false;
            if (!_chg.adcDone(done)) return;
            if (!done) {
                if (now - _adcStartMs >= ADC_TIMEOUT_MS) {
                    Logger::w("[pwr] ADC conversion timed out");
                    _adcBusy = false;
                }
                return;
            }
            _adcBusy = false;
            Bq25628::Adc a;
            if (!_chg.readAdc(a)) return;
            _adc = a;
            _adcMs = now;
            _adcResultStartMs = _adcStartMs;
            _adcCount++;
            _onVbatSample(now, true, a.vbatMv);
            _logAdc(now);
            return;
        }
        if (_lastAdcStartMs != 0 && now - _lastAdcStartMs < _adcIntervalMs) return;
        _lastAdcStartMs = now;
        switch (_chg.startAdcOneShot()) {
            case Bq25628::AdcStart::Started:
                _adcBusy = true;
                _adcStartMs = now;
                return;
            case Bq25628::AdcStart::Refused:
                // Neither VBUS nor VBAT above its ADC threshold (§8.3.7). On
                // battery with the TS channel off that threshold is VBAT_LOWV
                // (2.7-2.9 V), so the battery is below the cut-off.
                Logger::w("[pwr] ADC conversion refused");
                _onVbatSample(now, false, 0);
                return;
            case Bq25628::AdcStart::Error:
                Logger::w("[pwr] ADC start: I2C error");
                return;
        }
    }

    // One VBAT sample for the low-battery cut-off; measured = false for a
    // refused conversion on battery (see _tickAdc).
    void _onVbatSample(uint32_t now, bool measured, uint16_t vbatMv) {
        if (_status.powerGood() || _shipPending) {
            _lowSinceMs = 0;
            return;
        }
        if (measured && vbatMv >= LOW_BATTERY_MV) {
            _lowSinceMs = 0;
            return;
        }
        if (_lowSinceMs == 0) {
            _lowSinceMs = now;
            if (measured)
                Logger::w("[pwr] VBAT %u mV below %u mV on battery", vbatMv, LOW_BATTERY_MV);
            else
                Logger::w("[pwr] no VBAT reading on battery - below the ADC threshold");
            return;
        }
        if (now - _lowSinceMs >= LOW_BATTERY_HOLD_MS) _shutdown("low battery");
    }

    void _tickPowerKey(uint32_t now) {
        if (!_keyDown || _keyArmed || now - _keyDownMs < POWER_KEY_HOLD_MS) return;
        if (!_online || !_hasStatus) {
            Logger::w("[pwr] power key held: charger not available, staying on");
            _keyDown = false;
            return;
        }
        if (_status.powerGood()) {
            Logger::i("[pwr] power key held: USB present, ship mode needs battery power");
            _keyDown = false;
            return;
        }
        _keyArmed = true;
        _blank(true);
        Logger::i("[pwr] power key held %lu s - release to switch off",
                  (unsigned long)(POWER_KEY_HOLD_MS / 1000));
    }

    bool _vbatFresh() const { return _adcMs != 0 && millis() - _adcMs < ADC_STALE_MS; }

    bool _mustDeferShutdown() const {
        if (!_updateBusy || !_updateBusy()) return false;
        return _vbatFresh() && _adc.vbatMv >= CRITICAL_BATTERY_MV;
    }

    void _shutdown(const char* reason) {
        if (_shipPending) return;
        if (!_online || !_hasStatus || _status.powerGood()) {
            Logger::i("[pwr] %s: no ship mode (charger unavailable or USB present)", reason);
            _deferredShutdown = nullptr;
            _blank(false);
            return;
        }
        if (_mustDeferShutdown()) {
            if (!_deferredShutdown) {
                Logger::w("[pwr] %s: update running - switching off once it ends", reason);
                _blank(false);
            }
            _deferredShutdown = reason;
            return;
        }
        _deferredShutdown = nullptr;
        _blank(true);
        Logger::w("[pwr] %s: entering ship mode (wake: hold the power key ~1 s or plug in USB)",
                  reason);
        if (_beforeOff) _beforeOff();
        if (!_chg.requestShipMode()) {
            Logger::e("[pwr] ship mode request failed");
            _blank(false);
            return;
        }
        _shipPending = true;
        _shipRequestedMs = millis();
    }

    void _tickShipMode(uint32_t now) {
        if (!_shipPending || now - _shipRequestedMs < SHIP_MODE_TIMEOUT_MS) return;
        // Withdraw the request (Table 8-6), so only a new request switches
        // the device off, also after an adapter is removed.
        Logger::w("[pwr] ship mode did not engage - cancelled");
        _chg.cancelShipMode();
        _shipPending = false;
        _lowSinceMs = 0;
        _blank(false);
    }

    void _logChanges(const Bq25628::Status& st) {
        if (_hasStatus && st.stat1 == _status.stat1 && st.fault == _status.fault) return;
        static const char* const kCharge[] = {"not charging", "fast (CC)", "taper (CV)", "top-off"};
        const char* vbus = st.powerGood()                             ? "adapter (power good)"
                           : st.otgActive()                           ? "OTG"
                           : st.vbusStat() == Bq25628::VBUS_STAT_NONE ? "none"
                                                                      : "other";
        Logger::i("[pwr] VBUS %s, charge %s, fault 0x%02X, TS zone %u", vbus,
                  kCharge[(uint8_t)st.chargeState()], st.fault & ~Bq25628::FAULT_TS_MASK,
                  st.tsStat());
    }

    void _logAdc(uint32_t now) {
        if (_lastAdcLogMs != 0 && now - _lastAdcLogMs < ADC_LOG_INTERVAL_MS) return;
        _lastAdcLogMs = now;
        char ts[32] = "off";
        int16_t tsDeciC;
        if (_tsAdcOn == 1 && _tsToDeciC(_adc.tsPermille, tsDeciC))
            snprintf(ts, sizeof(ts), "%.1f%% (%.1f C)", _adc.tsPermille / 10.0f, tsDeciC / 10.0f);
        Logger::d(
            "[pwr] VBAT %u mV, IBAT %d mA, VSYS %u mV, VBUS %u mV, IBUS %d mA, PMID %u mV, "
            "TS %s, TDIE %.1f C",
            _adc.vbatMv, _adc.ibatValid ? _adc.ibatMa : 0, _adc.vsysMv, _adc.vbusMv, _adc.ibusMa,
            _adc.vpmidMv, ts, _adc.tdieDeciC / 10.0f);
    }

    // TS pin share of the TS bias -> NTC temperature on the network above.
    static bool _tsToDeciC(uint16_t permille, int16_t& out) {
        if (permille == 0 || permille >= 1000) return false;
        float p = permille / 1000.0f;
        float rLow = TS_RT1_OHM * p / (1.0f - p);  // R12 || TH1
        if (rLow >= TS_RT2_OHM) return false;
        float rNtc = 1.0f / (1.0f / rLow - 1.0f / TS_RT2_OHM);
        float tK = 1.0f / (1.0f / 298.15f + logf(rNtc / TS_NTC_R25_OHM) / TS_NTC_BETA);
        out = (int16_t)lroundf((tK - 273.15f) * 10.0f);
        return true;
    }
};
