#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_now.h>
#include <esp_random.h>
#include <esp_rtc_time.h>
#include <esp_system.h>
#include <esp_wifi.h>

#include <functional>

#include "../battery/BatteryMonitor.h"
#include "../buttons/ButtonRoles.h"
#include "../config/BoardProfile.h"
#include "../config/Config.h"
#include "../config/Identity.h"
#include "../config/LightLevel.h"
#include "../game/GameManager.h"
#include "../game/RxRing.h"
#include "../led/LedDriver.h"
#include "../logging/Crash.h"
#include "../logging/Logger.h"
#include "../mesh/MeshManager.h"
#include "../mesh/SoftAp.h"
#include "../mesh/WifiElection.h"
#include "../power/PowerManager.h"
#include "../power/PowerReport.h"
#include "../update/Updater.h"
#include "AsideRender.h"
#include "DeepSleep.h"
#include "FactoryTest.h"
#include "FleetConfig.h"
#include "FleetFrames.h"
#include "FleetLink.h"
#include "FleetRadio.h"
#include "FleetRender.h"
#include "FleetTypes.h"
#include "HelpKey.h"
#include "Imu.h"
#include "MoveKey.h"
#include "PowerState.h"
#include "TraceSend.h"
#include "UsbSettle.h"

static_assert(fleet::kWifiNetworksMax == MAX_WIFI_NETWORKS,
              "config wifi takes as many networks as Config stores");
static_assert(fleet::kTokenMax + 1 == sizeof(DeviceConfig::githubToken),
              "config token takes as long a token as Config stores");
static_assert(fleet::kNameMax + 1 == sizeof(DeviceConfig::deviceName),
              "config name takes as long a name as Config stores");
static_assert(fleet::kEventVregMv <= PowerManager::CHARGE_VOLTAGE_MV,
              "the event target stays at or below the board's charge voltage");
static_assert(fleet::kUsbSleepHoldMs == PowerManager::LOW_BATTERY_HOLD_MS,
              "the sleep on USB waits as long as the low-battery cut-off");
static_assert(MAX_BUTTONS <= 16, "the muted-key mask holds one bit per button");
static_assert(sizeof(fleet::FleetTraceMsg) <= game::kMaxFrameLen, "RxRing slots hold a FleetTrace");

// The battery count since the last full charge over a deep sleep and a
// restart (energy::Meter); checked by its magic and checksum.
RTC_NOINIT_ATTR static energy::Meter::Saved fleetPowerSaved;

// The event memory (Trace.h) runs on the buzzers; a hub writes its events to
// the technical log.
#if defined(BOARD_BUZZERBOARD) && !defined(BOARD_HUB_C5_LCD35)
#define FLEET_TRACE 1
RTC_NOINIT_ATTR static fleet::TraceMem fleetTraceMem;
// Buzzers without a session (AsideBuzzer.h, docs/room-games.md): the
// buzzers' side. The presses of a Feedback-Buzzer since the last write to
// flash; checked by its magic and checksum.
#define FLEET_ASIDE 1
RTC_NOINIT_ATTR static uint8_t fleetAsideMem[sizeof(fleet::AsideStore)];
#else
#define FLEET_TRACE 0
#define FLEET_ASIDE 0
#endif

// Arduino side of the fleet package (src/fleet/): device states with their
// effects on radio, keys and LEDs, the charge target in NVS, FleetStatus and
// FleetCommand on the mesh, "update all", the maintenance AP, deep sleep and
// the USB namespaces `config`, `fleet` and `test` through the game link.
// main.cpp wires it like every other module. Only a detected board (a
// Buzzerboard, or a hub with its touch chip) sends FleetStatus and acts on
// fleet commands, and every hub build acts on `update`; any device can be
// the bridge that sends them. Without a charger the device stays active.
class FleetManager {
   public:
    struct Io {
        std::function<void(bool enabled)> keysEnabled;  // button actions on or off
        std::function<void(uint16_t mask)> mutedKeys;   // ButtonManager::setMuted
        // An update or OTA runs outside the fleet (Updater checking,
        // downloading or done, ArduinoOTA): no standby, no sleep.
        std::function<bool()> updateBusy;
        // Whether the short-press action of button slot `index` is a
        // brightness step (LightBrightnessOverrideStep); with run, it runs it.
        std::function<bool(uint8_t index, bool run)> brightnessKey;
        // Sets light 0's brightness override to level (0-255), stored, as the
        // keys do (fleet `brightness`).
        std::function<void(uint8_t level)> setBrightness;
        // The dimmed mode (FleetConfig.h kDimMs): the LEDs at most kDimLevel.
        std::function<void(bool dimmed)> setDimmed;
        // A display outside the fleet and the session holds the brightness
        // (the mesh test).
        std::function<bool()> displayBusy;
        // The piezo (docs/sound.md): the stored volume 0-10 (fleet `volume`),
        // and the locate signal of identify for ms, 0 = stop. Unset without
        // a piezo.
        std::function<void(uint8_t volume)> setVolume;
        std::function<void(uint32_t ms)> locate;
        // Mesh hops to the root for FleetInfo, 0xFF = no route.
        std::function<uint8_t()> meshHops;
        // The mesh parent (null: none) with its RSSI, and the counters since
        // the start: unicasts without an ACK, parent changes.
        struct RadioFacts {
            const uint8_t* parent = nullptr;
            int8_t rssi = 0;
            uint16_t failed = 0;
            uint16_t switches = 0;
        };
        std::function<RadioFacts()> radioFacts;
        // Light 0's brightness 0-255 for the power report.
        std::function<uint8_t()> brightness;
        // What the device keeps for the hub's settings (SettingsReport.h):
        // light 0's brightness 0-255 before the board's scale and limit, and
        // the stored volume 0-10 (unset without a piezo).
        std::function<uint8_t()> brightSet;
        std::function<uint8_t()> volume;
        // Light 0's LED output for `test info` (Ws2812bDriver::outputPath).
        std::function<const char*()> ledOutput;
        // `test display` (FleetLink::Io::displayBench); unset without a display.
        std::function<bool(JsonObject reply)> displayBench;
        // `test screen` (FleetLink::Io::displayScreen); unset without a display.
        std::function<bool(game::Link& link, bool info)> displayScreen;
        // The WiFi list's tag and how its last try ended (WifiStore.h), for
        // the FleetStatus.
        uint8_t (*wifiTag)() = nullptr;
        uint8_t (*wifiState)() = nullptr;
        // Deletes the network key (core::Manager::forget, fleet op Forget)
        // and what belongs to the network.
        std::function<bool(uint32_t now)> forgetNetwork;
        // To another hub (MoveKey.h): the hold was long enough; how far it is.
        void (*moveStart)(uint32_t now) = nullptr;
        fleet::MoveView (*moveView)(uint32_t now) = nullptr;
        // `test hall`, `hall-cal`, `sound` (FleetLink::Io::hallSound).
        fleet::HallSoundTest::Io hallSound;
        // `test vibration`, `config vibration` (FleetLink::Io::vibration);
        // level and setLevel also serve the settings report and fleet op
        // vibration. Unset without the motor's driver.
        fleet::VibrationTest::Io vibration;
        // The help key set a new mark (the device's own confirmation).
        std::function<void()> helpMarked;
        // Right before the ESP deep sleep: sensors that keep drawing current
        // go to sleep (the Hall keys).
        std::function<void()> beforeDeepSleep;
    };

    // Before power.begin(): the stored charge target, so the charger starts
    // with it, and the device's own colours.
    void loadStored() {
        Preferences p;
        if (p.begin(NVS_NS, /*readOnly=*/true)) {
            _target = p.getUChar(KEY_TARGET, 0) == (uint8_t)fleet::Target::Event
                          ? fleet::Target::Event
                          : fleet::Target::Store;
            fleet::Look l;
            if (p.getBytesLength(KEY_LOOK) == sizeof(l) && p.getBytes(KEY_LOOK, &l, sizeof(l)) &&
                (l.count == 0 || l.count == fleet::kLookLeds))
                _look = l;
            _parked = p.getBool(KEY_PARKED, false);
#ifdef BOARD_BUZZERBOARD
            _autoUpdate = p.getBool(KEY_AUTO, true);
#endif
            p.end();
        }
    }

    uint16_t vregMv() const {
        return _target == fleet::Target::Event ? fleet::kEventVregMv : fleet::kStoreVregMv;
    }

    // After power.begin(): USB power without a host (no SOF on the
    // USB-Serial-JTAG within kHostDetectMs) boots straight into charging mode,
    // without a WiFi connection.
    static bool bootInCharging(PowerManager& power) {
        if (!power.online() || !power.status().powerGood()) return false;
        uint32_t t0 = millis();
        do {
            if (_usbHost()) return false;
            delay(10);
        } while (millis() - t0 < fleet::kHostDetectMs);
        return true;
    }

    // A hub that restarted for its update (_setHubUpdate): main.cpp starts
    // it without web server, mDNS and ArduinoOTA, for the download's memory.
    static bool hubUpdateBoot() {
        if (!kHubBuild) return false;
        Preferences p;
        if (!p.begin("upd", true)) return false;
        bool on = p.isKey("hsrc");
        p.end();
        return on;
    }

    // The light the fleet renders on: the first one with the Buzzerboard's
    // game::kLedCount LEDs.
    void setLight(LedDriver* led, uint16_t ledCount) {
        if (!_led && ledCount == game::kLedCount) _led = led;
    }

    // After mesh.begin(), before gameSession.begin().
    void begin(const Io& io, PowerManager* power, BatteryMonitor* battery, GameManager* game,
               MeshManager* mesh, WifiElection* wifi, bool bootCharging, uint32_t now) {
        _io = io;
        _power = power;
        _battery = battery;
        _game = game;
        _mesh = mesh;
        _wifi = wifi;
        _radioInactive = bootCharging;
        _fleetDevice = boardDetected();
        // Rev 1 has no help key fitted: Up + Down held instead (#603).
#if defined(BOARD_BUZZERBOARD) && !(defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2)
        _help.begin(_fleetDevice, (uint8_t)esp_random());
        _bright.begin(_fleetDevice);  // no R2 either: Links + Rechts held
#else
        _help.begin(false, (uint8_t)esp_random());
        _bright.begin(false);
#endif
        if (Config::wifiCount() == 0) Config::loadWifi();

        WiFi.macAddress(_mac);
        _filter.begin(_mac);
        if (!_rx.allocate(fleet::kRxQueue))
            Logger::e("[fleet] out of memory for the receive queue");
        // A key wake from sleep: the short timeout, and the time in sleep so
        // far goes on toward ship mode unless a real interaction follows.
        _bootMs = now;
        if (_meter.restore(fleetPowerSaved))
            Logger::i("[fleet] %lu mAh used since the last full charge",
                      (unsigned long)(_meter.usedUah() / 1000));
        _sleptCarryS = fleet::DeepSleep::sleptS();
        _ps.begin(now, fleet::DeepSleep::keyWake());
        _dim.begin(now);
        if (fleet::DeepSleep::keyWake())
            Logger::i("[fleet] woken by a key: standby after %lu s without interaction",
                      (unsigned long)(fleet::kWakeInactiveMs / 1000));
        auto rnd = [](uint32_t lo, uint32_t hi) { return lo + esp_random() % (hi - lo + 1); };
        _beacon.begin(rnd, now);
        _sender.begin([this](const uint8_t* d, size_t n) { _mesh->broadcastFleetFrame(d, n); },
                      rnd);
        _sweep.begin(
            [this](const uint8_t* d, size_t n) { _mesh->broadcastFleetFrame(d, n); },
            [](uint8_t ch) { return esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE) == ESP_OK; });

#if FLEET_TRACE
        _trace.begin(&fleetTraceMem, _traceClock(), now);
        const crash::Record* panic = crash::restarted() ? crash::held() : nullptr;
        _trace.start((uint8_t)esp_reset_reason(), panic != nullptr, panic ? panic->pc : 0);
#endif

        fleet::FactoryTest::Io tio;
        tio.chargeMode = [this](bool on) {
            if (on) {
                _power->setChargeVoltageMv(fleet::kEventVregMv);
                _power->setAdcIntervalMs(fleet::kTestAdcIntervalMs);
            } else {
                _power->setChargeVoltageMv(vregMv());
                _power->resetAdcInterval();
            }
        };
        _test.begin(tio);
        _link.begin(game->link(), _linkIo(), &_table, &_sender, &_test);
        game->setLinkExtension(&_link);
#if FLEET_ASIDE
        _asideBegin(now);
#endif
        game->setJoinBlocked(_parked || _feedback());
        if (_parked) Logger::i("[fleet] parked: dark, no session, only the hub's commands");
        _infoAt = now + rnd(fleet::kInfoBootMinMs, fleet::kInfoBootMaxMs);
        Logger::i("[fleet] charge target %s (VREG %u mV)", fleet::kTargetNames[(uint8_t)_target],
                  vregMv());
    }

    // ESP-NOW receive callback (WiFi task): copy only, processed in tick().
    void onFrame(const uint8_t* mac, const uint8_t* data, int len, int8_t rssi) {
        if (len <= 0) return;
        // Only a hub and a gateway read the event memory of other devices.
        if (data[0] == fleet::kMsgFleetTrace && !_traceWanted) return;
        _rx.push(data, (size_t)len, rssi, mac);
    }

    // Raw key edge of button slot `index`. True: the fleet takes it
    // (charging mode, standby wake, dimmed-mode wake, the key that woke the
    // device, key test, a brightness step), so no other module sees it, and
    // that key's actions stay muted until it has been up for kKeyQuietMs.
    bool onKey(uint8_t index, const char* role, bool pressed, uint32_t ms) {
        if (index >= MAX_BUTTONS) return false;
        uint16_t bit = (uint16_t)(1u << index);
        game::Key k = game::keyFromName(role);
        bool keyTest = _test.takesKeys();
#if FLEET_TRACE
        if (pressed && !_game->participant().secret()) _trace.key(millis());
#endif
        // To another hub: also parked and on the charger, a kit without its
        // hub gets out of both this way.
        _move.onKey(k, pressed, _ticked && ms - _firstTickMs >= fleet::kBootPressGraceMs, millis());
        // Parked: the keys do nothing until the hub takes the device back.
        if (_parked && !keyTest) {
            if (pressed) _quietMask |= bit;
            return true;
        }
#if FLEET_ASIDE
        // Without a session: a Feedback-Buzzer counts every key, a game takes
        // them all.
        if (!keyTest && k != game::Key::None && !_game->radioQuiet() &&
            _aside.onKey(k, pressed, millis())) {
            _dim.wake(millis());
            _aside.store(_asideRtc());
            if (pressed) {
                _quietMask |= bit;
                _keysDown |= bit;
            } else {
                _keysDown &= (uint16_t)~bit;
                _keyUpMs[index] = ms;
            }
            return true;
        }
#endif
        // Pairing from the hub: the sequence takes the keys between rounds.
        if (_pairLen && !keyTest && !_game->roundRunning() && k != game::Key::None) {
            if (pressed) _pairKey(k, millis());
            if (pressed) _quietMask |= bit;
            return true;
        }
        // A press ends the update result display and does nothing else.
        if (pressed && _updResult != fleet::UpdateResult::None && !_test.takesKeys() &&
            !(_managed() && _ps.state() == fleet::State::Standby)) {
            _updResult = fleet::UpdateResult::None;
            if (_managed() && _ps.state() == fleet::State::Active) _ps.interaction(millis());
            _quietMask |= bit;
            return true;
        }
        if (k == game::Key::L1) _l1Down = pressed;
        if (k == game::Key::R2) _r2Down = pressed;
        if (k == game::Key::R2) {
            // R2 toward its long press (bringing the brightness back), unless
            // the fleet or the session takes this press.
            _r2From = pressed ? ms : 0;
            _r2Done = false;
            _r2Index = index;
        }
        // Dimmed mode: every press brings the brightness back; the press that
        // ends the dimmed mode does only that, as a standby wake.
        bool dimWake = pressed && _dim.dimmed();
        if (pressed) {
            _dim.wake(millis());
            _inputAt = millis();
        }
        // Helligkeit stellen in a session (owner, 2026-12-17, BrightKey.h).
        if (_fleetDevice && _led && _game->ownsLeds() && !dimWake && !keyTest && !_dark) {
            int8_t step = 0;
            if (_bright.onKey(k, pressed, _game->sideInRound(), millis(), step)) {
                if (step) _stepBright(step);
                if (pressed) _quietMask |= bit;
                return true;
            }
        }
        // R2 (owner, 2026-11-09) or the centre key (owner, 2026-12-09: the
        // battery level only on a key press, on every board), active and
        // outside a session: the battery level for kBatteryOverlayMs.
        if ((k == game::Key::R2 || k == game::Key::Enter) && pressed && !dimWake && _led &&
            _managed() && _ps.state() == fleet::State::Active && !_game->radioQuiet() &&
            !_test.running() && !_upd.running && _batteryPercent() != fleet::kNoBattery)
            _batteryOverlayUntil = millis() + fleet::kBatteryOverlayMs;
        if (pressed) {
            _keysDown |= bit;
        } else {
            _keysDown &= (uint16_t)~bit;
            _keyUpMs[index] = ms;
        }
        // A press that wakes the device: from standby, or held at the first
        // loop pass (the press that woke it from sleep).
        bool standbyWake = pressed && _managed() && _ps.state() == fleet::State::Standby;
        bool bootPress = !_ticked || ms - _firstTickMs < fleet::kBootPressGraceMs;
        bool take = false;
        if (_test.takesKeys()) {
            if (pressed && k != game::Key::None) _link.onTestKey(k, millis());
            take = true;
        } else if (dimWake) {
            _ps.interaction(millis());
            take = true;
        } else if (_managed() && _ps.state() != fleet::State::Active) {
            // Charging mode takes every key; in standby a press wakes the device.
            if (pressed && _ps.state() == fleet::State::Standby) _ps.interaction(millis());
            take = true;
        } else if (_managed() && pressed) {
            // A press already held at the first loop pass woke the device:
            // it keeps the device awake but is no interaction.
            if (bootPress)
                _ps.activity(millis());
            else
                _ps.interaction(millis());
            take = bootPress;
        }
        // Up / Down step the brightness on the press, in every state outside
        // a session and the key tests (`test keys`, `test light`); a wake
        // press only wakes, and while an invite shows they do nothing (owner,
        // 2026-11-10, FleetConfig.h).
        if (pressed && (k == game::Key::Up || k == game::Key::Down) && _fleetDevice &&
            !_game->ownsLeds() && !_test.takesKeys() && _io.brightnessKey &&
            _io.brightnessKey(index, false)) {
            take = true;
            if (!standbyWake && !dimWake && !bootPress && !_game->inviteVisible(millis())) {
                _io.brightnessKey(index, true);
                _showStep();
            }
        }
        // The help key (owner, 2026-12-15, #603): R1 is never a game key; on
        // an active device its press marks a problem. Up and Down feed the
        // combination of boards without R1 (rev 1).
        if (k == game::Key::R1 || k == game::Key::Up || k == game::Key::Down) {
            bool active = !keyTest && !take && !_parked &&
                          !(_managed() && _ps.state() != fleet::State::Active);
            if (!pressed || active) {
                if (_help.onKey(k, pressed, millis())) take = true;
            } else if (k == game::Key::R1) {
                take = true;
            }
        }
        if (take && pressed) _quietMask |= bit;
        return take || (_quietMask & bit);
    }

    // Every loop() pass, also during an update download.
    void tick(uint32_t now) {
        if (!_ticked) {
            _ticked = true;
            _firstTickMs = now;
        }
        game::RxRing::Frame f;
        while (_rx.pop(f)) _onFrameLoop(f, now);

        _usbSettle.feed(_managed() && _power->status().powerGood(), now);
        bool usb = _usb();
        // Power saving lasts until the next charge.
        if (usb && _save) _setSave(0, now);
        bool session = _game->radioQuiet();
        if (!session && _game->inviteVisible(now)) _ps.interaction(now);
        const bool aside = _tickAside(session, now);
        if (aside) _ps.interaction(now);
        uint32_t adcCount = _managed() ? _power->adcCount() : 0;
        bool sample = adcCount != _lastAdcCount;
        _lastAdcCount = adcCount;
        uint16_t vbat = _managed() ? _vbatMv() : 0;

        fleet::PowerState::Inputs in;
        in.managed = _managed();
        in.usb = usb;
        // A host seen once counts until USB power goes away: an idle Mac
        // suspends the port and stops the SOF frames HWCDC::isPlugged() reads.
        if (!usb) {
            _hostSeen = false;
        } else if (_usbHost()) {
            _hostSeen = true;
        }
        in.hostLink = _game->linkActive() || _hostSeen;
        _hostLink = in.hostLink;
        in.session = session;
        in.invite = !session && (_game->inviteVisible(now) || aside);
        in.hold = _upd.running || channelSweep() || _test.running() || _moving(now) ||
                  (_io.updateBusy && _io.updateBusy());
        in.battery = _batteryPercent();
        in.vbatMv = vbat;
        fleet::State before = _ps.state();
        fleet::PowerState::Action action = _ps.tick(in, now);
        if (!_applied || _ps.state() != before || _feedback() != _feedbackQuiet)
            _apply(_ps.state());
        if (action == fleet::PowerState::Action::Sleep && !in.hold) _sleep(now, false);
        _tickDim(usb, in.hostLink, in.hold, now);

        // The USB supply: too weak in charging mode, or VBAT low on USB.
        const Bq25628::Adc& adc = _power->adc();
        _usbSupply.tick(usb, _ps.state() == fleet::State::Charging, sample, adc.ibatValid,
                        adc.ibatMa, vbat, now);
        bool weak = _weakNow();
        if (weak != _weakLogged) {
            _weakLogged = weak;
            if (weak) Logger::w("[fleet] USB supply too weak: LEDs off, radio low duty");
        }
        _setStandbyRadio(_ps.state() == fleet::State::Standby || weak || _feedback());
        if (_usbSupply.sleep(now) && !in.hold) _sleep(now, true);

        fleet::ChargerFacts facts = _facts(vbat);
        _charge = fleet::chargeStatus(facts);
        _errors = fleet::chargerErrors(facts);
        if (sample) {
            _meter.sample(now, adc.ibatMa, adc.ibatValid, _charge == fleet::Charge::Full);
            _meter.save(fleetPowerSaved);
        }
        if (_charge != fleet::Charge::Full) {
            _full = false;
        } else if (!_full) {
            _full = true;
            _fullSince = now;
        }

        _sender.tick(now);
        _tickSweep(now);
        _tickUpdate();
#ifdef BOARD_BUZZERBOARD
        _tickAutoUpdate(now, session || aside);
#endif
        if (_updResult != fleet::UpdateResult::None && (int32_t)(now - _updResultUntil) >= 0)
            _updResult = fleet::UpdateResult::None;
        if (sample) _testSample();
        _link.tick(now);
        _tickHubOps(now);
        _tickCombo(now);
        _tickHelp(now);
        _tickMove(now);
        _tickTrace(now);
        _tickBright(now);
        _tickR2(now);
        _tickIdle(now);
        SoftAp::tick(now);
        _tickKeys(now);

        // `fleet update` on the bridge: it updates itself once the command's
        // repeats and channel sweep are out.
        if (_selfUpdate && _sender.idle() && !channelSweep()) {
            _selfUpdate = false;
            _startUpdate(_selfSource, _selfPr);
        }
        // From the command on: a session would take the radio from the download.
        _game->setUpdating(_selfUpdate || _upd.running);
        // The start for the update lacks the web server: an update that ends
        // here without installing goes back into normal operation.
        if (_updateBoot && !_selfUpdate && !_upd.running) {
            Logger::w("[fleet] update over without a new firmware: restarting normally");
            if (_upd.error != fleet::UpdateError::None) _setUpdateMark(true, _upd.error);
            delay(200);
            ESP.restart();
        }

        if (!session && _fleetDevice) {
            const bool told = _reportUsb(usb);
            fleet::StatusBeacon::Snapshot s = _snapshot(told);
            if (_beacon.tick(s, now)) _sendStatus(s, told, now);
        }
    }

    // Volume, brightness and vibration level as the device keeps them, for
    // FleetStatus and the session's QuizStatus (owner, 2026-12-17: the hub
    // shows them).
    fleet::SettingsReport settingsReport() const {
        fleet::SettingsReport r{};
        r.flags = fleet::kSetKnown;
        if (_io.volume) {
            r.flags |= fleet::kSetPiezo;
            r.volume = _io.volume();
        }
        if (_io.vibration.level) fleet::setVibe(r, _io.vibration.level());
        r.bright = _io.brightSet ? _io.brightSet() : 0;
        return r;
    }

    // Rest state and radio counters, for FleetStatus and the session's
    // QuizStatus. An anonymous round gets no rest state.
    fleet::DiagReport diagReport() const {
        fleet::DiagReport r{};
        r.state = fleet::kDiagKnown;
        if (!_game->participant().secret()) r.state |= (uint8_t)_game->restDetect().rest();
        Io::RadioFacts f = _io.radioFacts ? _io.radioFacts() : Io::RadioFacts{};
        r.switches = (uint8_t)f.switches;
        r.failed = f.failed;
        return r;
    }

    // The battery's report since the last one (energy::Meter), for
    // FleetStatus and the session's QuizStatus.
    energy::Report powerReport(uint32_t now) {
        if (!_managed()) return energy::Report{};
        uint8_t mode = 0;
        if (_game->radioQuiet()) mode |= energy::kModeSession;
        if (_dim.dimmed()) mode |= energy::kModeDimmed;
        if (_managed() && _ps.state() == fleet::State::Standby)
            mode |= energy::kModeStandby | energy::kModeRailOff;
        if (_weakNow() || (_save >= 2 && _dim.dimmed())) mode |= energy::kModeRailOff;
        if (_usb()) mode |= energy::kModeUsb;
        if (_hostLink) mode |= energy::kModeHost;
        if (_target == fleet::Target::Event) mode |= energy::kModeEvent;
        uint8_t level = _io.brightness ? _io.brightness() : 0;
        return _meter.take(now, _managed() ? _vbatMv() : 0, level, mode, _save);
    }

    // Power saving level 0-2 from the hub (op save), until the next charge.
    uint8_t saveLevel() const { return _save; }

    // Charging or standby: the main loop leaves WiFi, web, OTA, MQTT, time
    // and scene/playlist sync alone, as during a game session.
    bool radioInactive() const { return _radioInactive; }
    // The fleet's USB namespaces, to chain more extensions behind them.
    game::Link::Extension* linkExtension() { return &_link; }
    // Pairing for the network key (src/core/CoreManager.h): the same input
    // and display as the hub's fleet `pair`; len 0 stops.
    void keyPairInput(uint16_t bits, uint8_t len, uint32_t now) {
        _pairStart(len, bits, now);
        _keyPair = _pairLen != 0;
        _keyPairEntered = false;
    }
    // True once after the person entered the whole sequence.
    bool keyPairEntered() {
        bool e = _keyPairEntered;
        _keyPairEntered = false;
        return e;
    }
    // Hubs have no direction keys: the touch screen enters the sequence
    // (HubCmd KeyIn), a: 0 Mitte, 1-4 up, right, down, left.
    void keyPairTap(uint8_t a, uint32_t now) {
        if (!_keyPair || !_pairLen || a > 4) return;
        _pairInput(a == 0 ? game::Input::Enter
                          : (game::Input)((uint8_t)game::Input::Up + (uint8_t)(a - 1)),
                   now);
    }
    // For the hub's screen: the directions asked for the network key (0 =
    // none), the step reached (0 none, 1 Mitte, then one per direction), and
    // whether the whole sequence came in the last kPairDoneShowMs.
    uint8_t keyPairLen() const { return _keyPair ? _pairLen : 0; }
    uint8_t keyPairStep() const { return _keyPair ? _pairStep : 0; }
    bool keyPairDone(uint32_t now) const {
        return _keyDoneAt && now - _keyDoneAt < fleet::kPairDoneShowMs;
    }
    // A fleet update runs: WifiElection keeps ticking for its connection,
    // also in charging mode.
    bool updateRunning() const { return _upd.running; }
    // The bridge sends `update` on the other channels (or is about to): the
    // main loop leaves the channel and the WiFi connection alone meanwhile.
    bool channelSweep() const { return _sweep.held() || _sweepLeaving || _sweep.active(); }
    // After the restart (main.cpp): the new firmware runs on trial, or the
    // previous firmware runs again after the new one restarted during its
    // trial. The update result display shows it, also an update that ended
    // in a restart while it checked or downloaded.
    void updateAfterRestart(bool trial, bool rolledBack, uint32_t now) {
        const uint8_t mark = _takeUpdateMark();
        if (kHubBuild && _takeHubUpdate(_selfSource, _selfPr)) {
            Logger::i("[fleet] restarted for the update");
            _selfUpdate = true;
            _freshUpdate = true;
            _updateBoot = true;
            _game->setUpdating(true);
        }
        if (trial) {
            Logger::i("[fleet] new firmware installed");
            _showResult(fleet::UpdateResult::Installed, now);
        } else if (rolledBack) {
            Logger::w("[fleet] the new firmware did not hold, this one runs again");
            _updateFailed(fleet::UpdateError::RolledBack);
        } else if (mark >= kMarkError && mark - kMarkError < fleet::kUpdateErrorCount) {
            _updateFailed((fleet::UpdateError)(mark - kMarkError));
        } else if (mark) {
            Logger::w("[fleet] update ended in a restart (reset reason %d)",
                      (int)esp_reset_reason());
            _updateFailed(fleet::UpdateError::Restarted);
        }
    }
    bool hasLight() const { return _led != nullptr; }
    // Standby: LEDs and LED rail off.
    bool standby() const { return _ps.state() == fleet::State::Standby; }
    // Charging mode: on the charger, not in use.
    bool chargingMode() const { return _ps.state() == fleet::State::Charging; }
    // The dimmed mode: the LEDs at most kDimLevel.
    bool dimmed() const { return _dim.dimmed(); }

    // ── For the hub (src/display/HubDevices.h) ──────────────────────────────
    using InfoFn = std::function<void(const uint8_t* mac, const fleet::FleetInfoMsg& m, int8_t rssi,
                                      uint32_t now)>;
    // FleetInfo frames of the other devices.
    void setInfoListener(InfoFn f) { _infoFn = f; }
    using TraceFn =
        std::function<void(const uint8_t* mac, const fleet::FleetTraceMsg& m, uint32_t now)>;
    // FleetTrace frames: the event memory of the device `mac`, in parts, each
    // twice. Call before begin().
    void setTraceListener(TraceFn f) { _traceFn = f; }
    // FleetAside frames of the buzzers (docs/room-games.md), and the hub's
    // own to them. Set the listener before begin().
    using AsideFn = std::function<void(const fleet::FleetAsideUpMsg& m, uint32_t now)>;
    void setAsideListener(AsideFn f) { _asideFn = f; }
    void sendAside(const uint8_t* d, size_t n) { _mesh->broadcastFleetFrame(d, n); }
    // Right before the device goes off: the presses not in flash yet.
    void beforeOff() {
#if FLEET_ASIDE
        if (_aside.unsaved()) _asideSave(_asideRtc());
#endif
    }
    // The latest FleetStatus per device (outside a session).
    bool allocateTable() { return _table.allocate(); }
    const fleet::FleetTable& table() const { return _table; }
    // Sends op to the listed devices (count 0: every device), kCommandRepeats
    // times; the mesh passes it on. False while kCommandSlots commands are
    // in flight.
    bool command(fleet::Op op, uint8_t arg, uint16_t pr, const uint8_t (*macs)[6], uint8_t count,
                 uint32_t now) {
        if (count > fleet::kMaxTargets) return false;
        fleet::FleetCommandMsg m;
        memset(&m, 0, sizeof(m));
        m.type = fleet::kMsgFleetCommand;
        m.proto = fleet::kProto;
        m.nonce = esp_random();
        m.op = (uint8_t)op;
        m.arg = arg;
        m.pr = pr;
        m.targetCount = count;
        for (uint8_t i = 0; i < count; i++) memcpy(m.targets[i], macs[i], 6);
        if (!_sender.queue(m, now)) return false;
        _filter.own(m.nonce, now);
        return true;
    }
    // This device's own update from the hub's queue
    // (src/display/HubUpdateJob.h): a hub restarts for it. False while one
    // runs already.
    bool updateSelf(fleet::Source src, uint16_t pr) {
        if (_selfUpdate || _upd.running) return false;
        _selfUpdate = true;
        _selfSource = src;
        _selfPr = pr;
        return true;
    }
    // Where this device's own update stands, as its FleetStatus says it.
    fleet::Update updateState() const { return _selfUpdate ? fleet::Update::Checking : _upd.state; }
    fleet::UpdateError updateError() const { return _updateError(); }
    // This start is for the hub's own update.
    bool updateBoot() const { return _updateBoot; }
    // Parked from the hub (op park): dark, no session, the keys do nothing.
    bool parked() const { return _parked; }
    // The device may look for another hub: outside a session, no test, no
    // update, not a laptop's gateway.
    bool mayMove() const {
        return !_game->radioQuiet() && !_game->gatewayActive() && !_test.running() &&
               !_upd.running && !_selfUpdate && !channelSweep();
    }
    // It left its network: nobody there fetches it back from parking or reads
    // its Feedback.
    void leaveNetwork() {
        if (_parked) _setParked(false);
#if FLEET_ASIDE
        _aside.leave(millis());
#endif
    }
    void restartIn(uint32_t ms, uint32_t now) { _rebootAt = now + ms ? now + ms : 1; }
    // On USB power (a Buzzerboard's charger reports it).
    bool usbPowered() const { return _usb(); }
    // A hub's own cell for its FleetStatus and FleetInfo (owner, 2026-12-15:
    // the other hubs list it with its real level): percent from its fuel
    // gauge, fleet::kNoBattery without a cell; usb: USB power at its port.
    // Without a call a hub reports the Buzzerboard's charger.
    void setHubBattery(uint8_t percent, bool usb) {
        _hubBat = true;
        _hubPct = percent;
        _hubUsb = usb;
    }
    // The firmware runs the charger and measures the battery current.
    bool managesCharger() const { return _managed(); }
    // Current flows into the battery (fleet::charging).
    bool charging() const { return _managed() && fleet::charging(_ibatMa()); }
    // Auto-update is on and this build installs releases.
    bool autoUpdateOn() const { return kAutoUpdateBuild && _autoUpdate; }
    // The hub's displays, drawn over a game session too: identify, pairing
    // progress, dark, parked.
    bool overridesLeds() const {
        return _led && !_test.running() && !_updShowing() &&
               (_holdView(millis()).needMs != 0 || _help.blinking(millis()) || _bright.open() ||
                _identifying() || _pairShowing() || _moving(millis()) || _dark || _parked);
    }

    // The fleet draws the light: factory test, update, update result,
    // charging, standby, switched off on USB, the battery overlay, the calm
    // idle breath.
    bool ownsLeds() const {
        return _led && (_test.running() || _updShowing() || channelSweep() || overridesLeds() ||
                        _asideShows() || _updResult != fleet::UpdateResult::None ||
                        _ps.state() != fleet::State::Active || _offLevel() || _batteryOverlay() ||
                        _gatewayShowing() || _idle);
    }

    // Full frame while ownsLeds().
    void render(uint32_t now) {
        if (!_led) return;
        _ledsOwned = true;
        game::Rgb px[game::kLedCount];
        if (_test.kind() == fleet::FactoryTest::Kind::Light) {
            // The zone gains are in the picture already.
            fleet::RgbFine f[game::kLedCount];
            _test.lightFrame(now, f, _test.lightLevel() ? _test.lightLevel() : showLevel());
            for (uint16_t i = 0; i < game::kLedCount; i++)
                _led->setPixelFine(i, f[i].r, f[i].g, f[i].b);
            _led->show();
            return;
        }
        if (_test.running())
            _test.frame(now, px,
                        showLevel() < fleet::kTestLevelMin ? fleet::kTestLevelMin : showLevel());
        else if (_updShowing() || channelSweep())
            fleet::renderUpdate(_upd.pct, now, px, showLevel());
        else if (_help.blinking(now))
            _renderHelp(now, px);
        else if (_holdView(now).needMs != 0) {
            HoldView h = _holdView(now);
            fleet::RgbFine f[game::kLedCount];
            if (h.power)
                fleet::renderPowerOff(h.heldMs, h.needMs, showLevel(), f);
            else
                fleet::renderHold(h.heldMs, h.needMs, showLevel(), f);
            _showFine(f);
            return;
        } else if (_bright.open()) {
            fleet::RgbFine f[game::kLedCount];
            fleet::renderBright(showLevel(), f);
            _showFine(f);
            return;
        } else if (_identifying())
            _renderIdentify(now, px);
        else if (_pairShowing())
            _renderPair(now, px);
        else if (_moving(now))
            fleet::renderMove(_io.moveView(now), now, px, showLevel());
        else if (_dark || _parked)
            fleet::clearFrame(px);
#if FLEET_ASIDE
        else if (_asideShows()) {
            fleet::RgbFine f[game::kLedCount];
            fleet::renderAside(_aside.look(now), now, showLevel(), f);
            _showFine(f);
            return;
        }
#endif
        else if (_updResult != fleet::UpdateResult::None)
            fleet::renderUpdateResult(_updResult, (uint8_t)_upd.error, now, px, showLevel());
        else if (_batteryOverlay()) {
            fleet::RgbFine f[game::kLedCount];
            fleet::renderLevel(_batteryPercent(), _ibatMa(), now, f, showLevel());
            _showFine(f);
            return;
        } else if (_offLevel()) {
            fleet::RgbFine f[game::kLedCount];
            fleet::renderOffLevel(_batteryPercent(), _ibatMa(), now, f);
            _showFine(f);
            return;
        } else if (_ps.state() == fleet::State::Charging && !_weakNow() && !_ledsSwitchedOff()) {
            fleet::RgbFine f[game::kLedCount];
            fleet::renderCharging(_chargeView(now), now, f, showLevel());
            _showFine(f);
            return;
        } else if (_gatewayShowing())
            fleet::renderGateway(_look, now, showLevel(), px);
        else if (_idle) {
            _renderCalm(now);
            return;
        } else
            fleet::clearFrame(px);
        _show(px);
    }

    enum class Overlay : uint8_t { None, Drawn, Ended };

    // While the maintenance AP is open: the status dot pulses blue slowly
    // over the normal pattern. Ended: the caller repaints the pattern.
    Overlay renderOverlay(uint32_t now) {
        if (!_led) return Overlay::None;
        if (SoftAp::maintenanceOpen() && _ps.state() == fleet::State::Active) {
            game::Rgb c = fleet::level(game::colorRgb(game::Color::Blue),
                                       fleet::slowPulse(now, fleet::kApPulseMs, showLevel()));
            _setPixel(game::kStatusDot, c);
            _led->show();
            _overlayOn = true;
            return Overlay::Drawn;
        }
        if (!_overlayOn) return Overlay::None;
        _overlayOn = false;
        return Overlay::Ended;
    }

    // The update display while an update writes the flash (any trigger).
    void renderUpdate(uint32_t now, uint8_t percent) {
        if (!_led) return;
        _ledsOwned = true;
        game::Rgb px[game::kLedCount];
        fleet::renderUpdate(percent, now, px, showLevel());
        _show(px);
    }

    // A computer is on the USB cable now; false on a board that cannot tell.
    static bool usbHost() { return _usbHost(); }

    // True once after the fleet stopped drawing: the caller repaints the pattern.
    bool takeLedsReleased() {
        if (!_ledsOwned) return false;
        _ledsOwned = false;
        return true;
    }

   private:
    static constexpr const char* NVS_NS = "fleet";
#if defined(BOARD_HUB_C5_LCD35) || defined(BOARD_HUB_S3_LCD35)
    static constexpr bool kHubBuild = true;
#else
    static constexpr bool kHubBuild = false;
#endif
    // Auto-update runs on Buzzerboards; a hub updates with "update all".
#if defined(BOARD_BUZZERBOARD) && !defined(BOARD_HUB_C5_LCD35)
    static constexpr bool kAutoUpdateBuild = true;
#else
    static constexpr bool kAutoUpdateBuild = false;
#endif
    static constexpr const char* KEY_TARGET = "target";
    static constexpr const char* KEY_LOOK = "look";
    static constexpr const char* KEY_PARKED = "parked";
    static constexpr const char* KEY_AUTO = "autoupd";
    static constexpr const char* KEY_ASIDE = "aside";

    Io _io;
    PowerManager* _power = nullptr;
    BatteryMonitor* _battery = nullptr;
    GameManager* _game = nullptr;
    MeshManager* _mesh = nullptr;
    WifiElection* _wifi = nullptr;
    LedDriver* _led = nullptr;

    fleet::PowerState _ps;
    fleet::UsbSettle _usbSettle;
    fleet::Dimmer _dim;
    uint16_t _motionsSeen = 0;
    uint16_t _changesSeen = 0;
    fleet::StatusBeacon _beacon;
    fleet::CommandFilter _filter;
    fleet::CommandSender _sender;
    fleet::FleetTable _table;
    fleet::FactoryTest _test;
    fleet::FleetLink _link;
    game::RxRing _rx;

    fleet::Target _target = fleet::Target::Store;
    fleet::Charge _charge = fleet::Charge::None;
    uint16_t _errors = 0;
    bool _full = false;
    uint32_t _fullSince = 0;
    bool _idle = false;                 // active and idle (see _tickIdle)
    fleet::CalmBreath _calm;            // the idle display (see _tickIdle)
    fleet::Look _look;                  // the device's own colours (`config look`), count 0: none
    uint32_t _batteryOverlayUntil = 0;  // millis(); 0 = no overlay
    bool _applied = false;
    bool _radioInactive = false;
    bool _standbyRadio = false;
    wifi_ps_type_t _psBefore = WIFI_PS_NONE;
    bool _ledsOwned = false;
    bool _overlayOn = false;
    bool _fleetDevice = false;  // a detected board: FleetStatus and fleet commands
    bool _hubBat = false;       // setHubBattery came
    uint8_t _hubPct = fleet::kNoBattery;
    bool _hubUsb = false;
    uint32_t _bootMs = 0;
    bool _ticked = false;
    uint32_t _firstTickMs = 0;
    uint32_t _sleptCarryS = 0;  // time in sleep before a key wake
    bool _sleepTried = false;
    uint32_t _lastSleepTry = 0;
    fleet::UsbSupply _usbSupply;
    bool _weakLogged = false;
    bool _hostSeen = false;  // a USB host since USB power came on
    bool _hostLink = false;  // PowerState's hostLink of the last tick
    uint8_t _save = 0;       // power saving level from the hub (op save)
    energy::Meter _meter;

    uint16_t _keysDown = 0;               // bit per button slot
    uint32_t _keyUpMs[MAX_BUTTONS] = {};  // last release per slot
    uint16_t _quietMask = 0;              // taken keys: muted until up for kKeyQuietMs
    int8_t _keysOn = -1;                  // last value given to Io::keysEnabled
    int32_t _mutedSent = -1;              // last mask given to Io::mutedKeys
    bool _l1Down = false;
    bool _r2Down = false;
    fleet::HelpKey _help;    // the help key (#603)
    fleet::MoveKey _move;    // to another hub (#586)
    uint16_t _moveMask = 0;  // its keys: muted like _quietMask, but not taken
    TraceFn _traceFn;
    volatile bool _traceWanted = false;  // a hub, or a gateway with its link open
    AsideFn _asideFn;
    bool _feedbackQuiet = false;  // the radio rests for a Feedback-Buzzer
#if FLEET_ASIDE
    fleet::AsideBuzzer _aside;
    bool _asideImu = false;  // the accelerometer watches for shocks
    uint32_t _asidePollAt = 0;
#endif
#if FLEET_TRACE
    fleet::TraceRecorder _trace;
    fleet::TraceSender _traceSend;
    uint32_t _traceAt = 0;  // last look at the radio and the battery
    game::Lage _traceLage = game::Lage::Unknown;
    fleet::Rest _traceRest = fleet::Rest::Unknown;
#endif
    bool _comboHeld = false;
    uint32_t _comboSince = 0;
    bool _comboFired = false;
    fleet::BrightKey _bright;   // Helligkeit stellen in a session
    bool _brightRound = false;  // a round ran at the last tick
    uint32_t _r2From = 0;       // R2 down since (millis), 0 = up
    bool _r2Done = false;
    uint8_t _r2Index = 0;
    uint32_t _holdDoneAt = 0;  // a fleet hold went off, 0 = none

    uint32_t _lastAdcCount = 0;
    uint8_t _mac[6] = {};

    bool _selfUpdate = false;
    fleet::Source _selfSource = fleet::Source::Release;
    uint16_t _selfPr = 0;
    bool _freshUpdate = false;  // a hub restarted for this update (_startUpdate())
    bool _updateBoot = false;   // this start is for the update (hubUpdateBoot())

    fleet::ChannelSweep _sweep;
    bool _sweepLeaving = false;  // waiting for the WiFi connection to end
    uint32_t _sweepLeaveBy = 0;
    bool _sweepResume = false;  // connect WiFi again after the sweep
    // The connection before the sweep: the bridge returns to this access
    // point and channel (a network can have several on different channels).
    bool _sweepAp = false;
    char _sweepSsid[33] = {};
    uint8_t _sweepBssid[6] = {};
    uint8_t _sweepChannel = 0;

    fleet::UpdateResult _updResult = fleet::UpdateResult::None;
    uint32_t _updResultUntil = 0;

    // The hub's device ops (owner, 2026-12-07).
    InfoFn _infoFn;
    bool _parked = false;         // NVS KEY_PARKED
    bool _autoUpdate = true;      // NVS KEY_AUTO
    uint32_t _autoAt = 0;         // next auto-update look, 0 = not planned yet
    uint32_t _inputAt = 0;        // last key press
    bool _dark = false;           // op light 0, until op light 1 or a restart
    uint32_t _identifyUntil = 0;  // 0 = no identify blink
    uint32_t _identifyFrom = 0;
    uint32_t _rebootAt = 0;  // 0 = none
    uint32_t _infoAt = 0;    // next FleetInfo, 0 = none due
    uint8_t _pairLen = 0;    // directions of the sequence, 0 = no pairing
    uint8_t _pairSeq[fleet::kPairMax] = {};
    uint8_t _pairStep = 0;  // 0 waits for the centre key, then 1 + directions done
    bool _pairDone = false;
    uint32_t _pairUntil = 0;
    uint32_t _pairKeyAt = 0;  // last key of the sequence
    bool _keyPair = false;    // the sequence is for the network key
    bool _keyPairEntered = false;
    uint32_t _keyDoneAt = 0;  // the network key's sequence complete, 0 = not lately

    struct UpdateRun {
        bool running = false;
        bool launched = false;   // Updater::installSourceAsync() was called
        bool automatic = false;  // auto-update: no result on the LEDs, quiet on errors
        fleet::Update state = fleet::Update::Idle;
        uint8_t pct = 0;
        fleet::UpdateError error = fleet::UpdateError::None;
        uint32_t since = 0;  // millis() at the start
    };
    UpdateRun _upd;

    static bool _usbHost() {
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
        // SOF frames from a host within the last few ms (IDF connection monitor).
        // UNVERIFIED on the ESP32-C5: that a power-only USB source reads false
        // and a laptop reads true within kHostDetectMs of boot.
        return HWCDC::isPlugged();
#else
        return false;  // UART bridge: only link traffic counts
#endif
    }

    bool _managed() const { return _power && _power->online(); }
    // USB power, settled (UsbSettle.h): the charger's power-good bit after it
    // held fleet::kUsbSettleMs; tick() feeds it.
    bool _usb() const { return _managed() && _usbSettle.settled(); }

    uint8_t _batteryPercent() const {
        const auto& bs = _battery->status();
        return bs.present ? bs.percent : fleet::kNoBattery;
    }

    // What FleetStatus and FleetInfo report: a hub's own cell, else the
    // charger's battery and USB power.
    uint8_t _reportBattery() const { return _hubBat ? _hubPct : _batteryPercent(); }
    bool _reportUsb(bool usb) const { return _hubBat ? _hubUsb : usb; }

    uint16_t _vbatMv() const {
        BatteryMonitor::ChargerReading r = _power->batteryReading();
        return r.valid ? r.vbatMv : 0;
    }

    // Weak USB supply with its effects: in charging mode only.
    bool _weakNow() const { return _usbSupply.weak() && _ps.state() == fleet::State::Charging; }

    fleet::ChargerFacts _facts(uint16_t vbat) const {
        fleet::ChargerFacts f;
        f.enabled = Config::get().chargerEnabled;
        f.online = _managed();
        if (!f.online) return f;
        const Bq25628::Status& st = _power->status();
        f.powerGood = st.powerGood();
        f.charging = st.chargeState() != Bq25628::ChargeState::NotCharging;
        // TS and the safety timer matter while charging. On battery TS_STAT
        // can read cold because the TS resistor string has no supply
        // (SLUSEG4C Table 8-28, TS_STAT 001b).
        if (f.powerGood) {
            f.tsZone = st.tsStat();
            f.safetyTimer = st.stat0 & Bq25628::STAT0_SAFETY_TMR;
        }
        f.thermalShutdown = st.fault & Bq25628::FAULT_TSHUT;
        f.batteryFault = st.fault & Bq25628::FAULT_BAT;
        f.supplyFault = st.fault & (Bq25628::FAULT_VBUS | Bq25628::FAULT_SYS);
        f.lowBattery = vbat != 0 && vbat < PowerManager::UPDATE_MIN_MV;
        f.weakSupply = _weakNow();
        f.vbatMv = vbat;
        f.vregMv = _power->chargeVoltageMv();
        return f;
    }

    fleet::ChargeView _chargeView(uint32_t now) const {
        fleet::ChargeView v;
        v.charge = _charge;
        v.battery = _batteryPercent();
        v.fullForMs = _full ? now - _fullSince : 0;
        v.ibatMa = _ibatMa();
        return v;
    }

    // The LEDs switched off with a key (light 0's brightness override at 0,
    // see config/BoardProfile.cpp): on battery everything stays dark, on USB
    // only _offLevel() shows (owner, 2026-11-09).
    bool _ledsSwitchedOff() const {
        const LightHardwareConfig& l = Config::get().lights[0];
        return l.brightnessOverrideEnabled && l.brightnessOverride == 0;
    }

    bool _batteryOverlay() const {
        return _batteryOverlayUntil != 0 && (int32_t)(millis() - _batteryOverlayUntil) < 0;
    }

    // After a brightness step the display shows the new brightness at once:
    // idle, the calm breath's bar at its new width and intensity (owner,
    // 2026-12-09). A battery level on show ends.
    void _showStep() { _batteryOverlayUntil = 0; }

    // The console's gateway, active and not switched off: renderGateway()
    // (owner, 2026-11-09: any device can be the gateway, it shows that on its
    // column instead of a device of its own).
    bool _gatewayShowing() const {
        return _led && _game->gatewayActive() && _ps.state() == fleet::State::Active &&
               !_test.running() && !_upd.running && !_ledsSwitchedOff();
    }

    // The calm idle breath (owner, 2026-12-09) in the device's own colours:
    // the column's end and middle colour of `config look`, else the colour
    // of light 0's group.
    void _renderCalm(uint32_t now) {
        fleet::RgbFine px[game::kLedCount];
        calmFrame(now, px);
        _showFine(px);
    }

   public:
    // The calm breath's frame at now: for the idle display and, in a
    // session, between rounds without an avatar (owner, 2026-12-15).
    void calmFrame(uint32_t now, fleet::RgbFine* px) {
        game::Rgb a, b;
        if (_look.count == fleet::kLookLeds) {
            const uint8_t* e = _look.rgb[fleet::kLookLeds - 1];
            const uint8_t* m = _look.rgb[fleet::kLookLeds / 2];
            a = {e[0], e[1], e[2]};
            b = {m[0], m[1], m[2]};
        } else {
            const GroupConfig* g = Config::group(Config::get().lights[0].groupId);
            a = g ? game::Rgb{g->light.color.r, g->light.color.g, g->light.color.b}
                  : game::Rgb{255, 255, 255};
            b = a;
        }
        _calm.frame(a, b, _batteryPercent(), showLevel(), now, px);
    }

   private:
    // Stores the device's own colours (count 0 removes them) and shows them
    // at once.
    bool _setLook(const fleet::Look& l) {
        Preferences p;
        bool stored = p.begin(NVS_NS, false);
        if (stored) {
            if (l.count)
                stored = p.putBytes(KEY_LOOK, &l, sizeof(l)) == sizeof(l);
            else if (p.isKey(KEY_LOOK))
                stored = p.remove(KEY_LOOK);
            p.end();
        }
        if (!stored) {
            Logger::e("[fleet] own colours could not be stored");
            return false;
        }
        _look = l;
        Logger::i("[fleet] own colours %s", l.count ? "set" : "removed");
        return true;
    }

    // Switched off with a key, on USB with a cell: renderOffLevel()
    // (owner, 2026-11-09).
    bool _offLevel() const {
        return _ledsSwitchedOff() && _usb() && !_weakNow() &&
               _batteryPercent() != fleet::kNoBattery;
    }

    int16_t _ibatMa() const {
        if (!_managed()) return 0;
        const Bq25628::Adc& a = _power->adc();
        return a.ibatValid ? a.ibatMa : 0;
    }

    // Active and idle (no session, invite, test, update or maintenance AP):
    // the calm breath (_renderCalm), from a dark start each time the device
    // becomes idle.
    void _tickIdle(uint32_t now) {
        bool idle = _led && _ps.state() == fleet::State::Active && !_test.running() &&
                    !_upd.running && !_game->radioQuiet() && !_game->inviteVisible(now) &&
                    !SoftAp::maintenanceOpen() && !_ledsSwitchedOff();
        if (idle && !_idle) {
            uint32_t seed = 0;
            for (uint8_t i = 0; i < 6; i++) seed = seed * 131u + _mac[i];
            _calm.restart(now, seed);
        }
        _idle = idle;
    }

    void _show(const game::Rgb* px) {
        for (uint16_t i = 0; i < game::kLedCount; i++) _setPixel(i, px[i]);
        _led->show();
    }

    void _showFine(const fleet::RgbFine* px) {
        for (uint16_t i = 0; i < game::kLedCount; i++) {
            uint16_t r = px[i].r, g = px[i].g, b = px[i].b;
            brightness::gainFine(r, g, b, game::ledGain(i));
            _led->setPixelFine(i, r, g, b);
        }
        _led->show();
    }

    // One pixel of a display drawn for the device brightness, with its zone
    // gain (led/Brightness.h).
    void _setPixel(uint16_t i, game::Rgb c) {
        uint8_t gain = game::ledGain(i);
        if (gain == 255) {
            _led->setPixel(i, c.r, c.g, c.b);
            return;
        }
        uint16_t r = dither::fine(c.r), g = dither::fine(c.g), b = dither::fine(c.b);
        brightness::gainFine(r, g, b, gain);
        _led->setPixelFine(i, r, g, b);
    }

    // ── States ───────────────────────────────────────────────────────────────
    void _apply(fleet::State s) {
        _applied = true;
        _feedbackQuiet = _feedback();
        bool inactive = s != fleet::State::Active || _feedbackQuiet;
        if (inactive != _radioInactive) {
            _radioInactive = inactive;
            if (inactive) {
                _wifi->suspend();
                SoftAp::off();
                _mesh->setFleetOnly(true);
            } else {
                _mesh->setFleetOnly(false);
                _wifi->resume();
            }
        }
        if (inactive) SoftAp::off();
        _applyRail(s);
        Logger::i("[fleet] state %s", fleet::kStateNames[(uint8_t)s]);
    }

    // The LED supply: off in standby, and dimmed at power saving level 2.
    void _applyRail(fleet::State s) {
        if (!_power) return;
        _power->setLedRailWanted(s != fleet::State::Standby && !(_save >= 2 && _dim.dimmed()));
    }

    // Power saving from the hub (op save, FleetConfig.h kSaveLevel): the
    // LED clamp, the dim time and the mesh flag follow it.
    void _setSave(uint8_t level, uint32_t now) {
        if (level == _save) return;
        _save = level;
        Logger::i("[fleet] power saving %u%s", level, level ? " from the hub" : " off");
        _dim.tick(false, now, level ? fleet::kSaveDimMs : fleet::kDimMs);
        _applyRail(_ps.state());
        if (_io.setDimmed) _io.setDimmed(_dim.dimmed());
    }

    // The dimmed mode (owner, 2026-12-07; FleetConfig.h kDimMs): a Buzzerboard
    // on battery, active or in its game session. A key press (onKey), a
    // movement, a change of the session's state (joining, admitted, a new
    // round state) and the console's `brightness` bring the brightness back.
    // USB power, a host link, an update or factory test, an invite, a round
    // announced or open, the named-or-anonymous question and the mesh test
    // hold it.
    void _tickDim(bool usb, bool hostLink, bool hold, uint32_t now) {
        bool watch =
            _fleetDevice && _led && _managed() && !usb && _ps.state() == fleet::State::Active;
        _game->setMotionWatch(watch);
        uint16_t m = _game->motions();
        uint16_t c = _game->sessionChanges();
        bool moved = m != _motionsSeen;
        bool changed = c != _changesSeen;
        _motionsSeen = m;
        _changesSeen = c;
        if (moved || changed) _dim.wake(now);
        bool holdLit = !watch || hostLink || hold || _asideShows() || _game->inviteVisible(now) ||
                       _game->sessionWantsLight(now) || (_io.displayBusy && _io.displayBusy());
        uint32_t after = _save ? fleet::kSaveDimMs : fleet::kDimMs;
        if (!_dim.tick(holdLit, now, after)) return;
        _applyRail(_ps.state());
        if (_dim.dimmed())
            Logger::i("[fleet] LEDs dimmed after %lu s without key, movement or round",
                      (unsigned long)(after / 1000));
        else if (watch)
            Logger::i("[fleet] LEDs back to their brightness%s",
                      moved ? " (movement)" : (changed ? " (session)" : ""));
        if (_io.setDimmed) _io.setDimmed(_dim.dimmed());
    }

    // Standby: ESP-NOW listens kStandbyWakeWindowMs of every
    // kStandbyWakeIntervalMs (modem sleep while disconnected,
    // CONFIG_ESP_WIFI_STA_DISCONNECTED_PM_ENABLE).
    // UNVERIFIED: the current saved and that ESP-NOW frames arrive in the
    // window on the ESP32-C5 with this IDF.
    void _setStandbyRadio(bool on) {
        if (on == _standbyRadio) return;
        _standbyRadio = on;
        if (on) {
            esp_wifi_get_ps(&_psBefore);
            esp_wifi_connectionless_module_set_wake_interval(fleet::kStandbyWakeIntervalMs);
            esp_now_set_wake_window(fleet::kStandbyWakeWindowMs);
            esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        } else {
            esp_now_set_wake_window(65535);  // the maximum, the default (esp_now.h)
            esp_wifi_connectionless_module_set_wake_interval(
                ESP_WIFI_CONNECTIONLESS_INTERVAL_DEFAULT_MODE);
            esp_wifi_set_ps(_psBefore);
        }
    }

    // Deep sleep (src/fleet/DeepSleep.h): standby down to the storage level
    // (on battery), or VBAT low on USB (usbLow). Skipped this pass if the
    // LED rail does not read off.
    void _sleep(uint32_t now, bool usbLow) {
        if (!_managed() || (!usbLow && _usb())) return;
        if (_sleepTried && now - _lastSleepTry < fleet::kSleepRetryMs) return;
        _sleepTried = true;
        _lastSleepTry = now;
        if (!_power->prepareDeepSleep()) return;
        if (usbLow)
            Logger::w(
                "[fleet] VBAT %u mV on USB - deep sleep while charging, timer wake every %lu s",
                _vbatMv(), (unsigned long)fleet::kSleepWakeIntervalS);
        else
            Logger::i("[fleet] battery at %u %%, standby ends - deep sleep, timer wake every %lu s",
                      _batteryPercent(), (unsigned long)fleet::kSleepWakeIntervalS);
        SoftAp::off();
        if (_led) {
            game::Rgb px[game::kLedCount];
            fleet::clearFrame(px);
            _show(px);
        }
        Serial.flush();
        // Still on the short timeout of a key wake: the earlier sleep and
        // this wake count toward ship mode.
        uint32_t carry = _ps.shortWake() ? _sleptCarryS + (now - _bootMs) / 1000 : 0;
        if (_io.beforeDeepSleep) _io.beforeDeepSleep();
        auto& c = Config::get();
        fleet::DeepSleep::enter(c.i2cSdaPin, c.i2cSclPin, _wakePins(), carry);
    }

    // The keys that wake the device from sleep (owner decision): BUZZ, UP,
    // DOWN, LEFT, ENTER and POWER, where their GPIO can wake the chip. On
    // the Buzzerboard that is GPIO 0-5; RIGHT (GPIO12) cannot.
    static uint64_t _wakePins() {
        static const char* const kRoles[] = {ButtonRole::BUZZ,  ButtonRole::UP,
                                             ButtonRole::DOWN,  ButtonRole::LEFT,
                                             ButtonRole::ENTER, ButtonRole::POWER};
        uint64_t mask = 0;
        for (const char* role : kRoles) {
            int8_t i = Config::buttonIndexForRole(role);
            if (i < 0) continue;
            const ButtonHardwareConfig& b = Config::get().buttons[i];
            if (b.viaExpander || b.viaHall || !b.activeLow) continue;
            if (esp_sleep_is_valid_wakeup_gpio((gpio_num_t)b.pin)) mask |= 1ULL << b.pin;
        }
        return mask;
    }

    // ── Keys ─────────────────────────────────────────────────────────────────
    // Button actions: on in active state outside a key test; a taken key
    // stays muted until it has been up for kKeyQuietMs, so a stuck key
    // mutes only itself.
    void _tickKeys(uint32_t now) {
        bool on = _ps.state() == fleet::State::Active && !_test.running();
        if (on) {
            for (uint8_t i = 0; i < MAX_BUTTONS; i++) {
                uint16_t bit = (uint16_t)(1u << i);
                if (((_quietMask | _moveMask) & bit) && !(_keysDown & bit) &&
                    now - _keyUpMs[i] >= fleet::kKeyQuietMs) {
                    _quietMask &= (uint16_t)~bit;
                    _moveMask &= (uint16_t)~bit;
                }
            }
        }
        if ((int8_t)on != _keysOn) {
            _keysOn = on;
            if (_io.keysEnabled) _io.keysEnabled(on);
        }
        const uint16_t muted = _quietMask | _moveMask;
        if ((int32_t)muted != _mutedSent) {
            _mutedSent = muted;
            if (_io.mutedKeys) _io.mutedKeys(muted);
        }
    }

    // Holds the fleet shows (owner, 2026-12-15: every hold fills the
    // column, the power key counts down from both ends to the middle): the
    // power key toward switching off, L1 + R2 toward the maintenance AP,
    // Up + Down toward a help mark (rev 1, after fleet::kHelpShowMs), R2
    // toward its long press (the configured brightness back); full for
    // game::kHoldDoneMs after one went off.
    struct HoldView {
        uint32_t heldMs = 0, needMs = 0;
        bool power = false;
    };
    HoldView _holdView(uint32_t now) const {
        if (!_led) return {};
        if (_holdDoneAt && now - _holdDoneAt < game::kHoldDoneMs) return {1, 1};
        uint32_t power = _power ? _power->powerKeyHeldMs(now) : 0;
        if (power) return {power, PowerManager::POWER_KEY_HOLD_MS, true};
        if (_comboHeld && !_comboFired && _comboCounts())
            return {now - _comboSince, fleet::kApComboMs};
        fleet::HelpKey::Hold help = _help.hold(now);
        if (help.needMs && help.heldMs >= fleet::kHelpShowMs) return {help.heldMs, help.needMs};
        const uint32_t move = _move.heldMs(now);
        if (move >= fleet::kHelpShowMs && _moveCounts(now)) return {move, fleet::kMoveHoldMs};
        fleet::BrightKey::Hold bright = _bright.hold(now);
        if (bright.needMs && bright.heldMs >= fleet::kHelpShowMs)
            return {bright.heldMs, bright.needMs};
        if (_r2Counts()) return {now - _r2From, game::kShortHoldMs};
#if FLEET_ASIDE
        uint32_t held = 0;
        if (_aside.held(now, held) && held >= fleet::kHelpShowMs)
            return {held, fleet::kAsideLeaveMs};
#endif
        return {};
    }

    // L1 + R2 opens the maintenance AP: active, outside a session (owner,
    // 2026-12-15, #603: R1 is the help key and in no combination).
    bool _comboCounts() const {
        return _ps.state() == fleet::State::Active && !_game->radioQuiet();
    }

    // R2 held toward its long press: outside a session and the key tests,
    // active, its actions not muted, a long press action configured
    // (ButtonManager fires it after game::kShortHoldMs).
    bool _r2Counts() const {
        if (!_r2From || _r2Done || _r2Index >= MAX_BUTTONS) return false;
        if (_quietMask & (1u << _r2Index)) return false;
        if (_test.takesKeys() || _game->ownsLeds()) return false;
        if (_managed() && _ps.state() != fleet::State::Active) return false;
        return Config::get().buttons[_r2Index].onLongPress.action != ActionId::None;
    }

    void _tickR2(uint32_t now) {
        if (!_r2Counts() || now - _r2From < game::kShortHoldMs) return;
        _r2Done = true;
        _holdDoneAt = now;
    }

    // L1 + R2 held kApComboMs: maintenance AP (active, outside a session).
    void _tickCombo(uint32_t now) {
        if (!(_l1Down && _r2Down)) {
            _comboHeld = false;
            _comboFired = false;
            return;
        }
        if (!_comboHeld) {
            _comboHeld = true;
            _comboSince = now;
        }
        if (_comboFired || now - _comboSince < fleet::kApComboMs) return;
        _comboFired = true;
        if (!_comboCounts()) return;
        _holdDoneAt = now;
        if (!SoftAp::openMaintenance(fleet::kApMinutesDefault, now))
            Logger::i("[fleet] L1+R2: this board runs its fallback AP instead");
    }

    // Großer Knopf + Mitte held kMoveHoldMs: to another hub.
    bool _moveCounts(uint32_t now) const {
        // Without a session (docs/room-games.md) the same hold ends that first.
        return _fleetDevice && _led && _io.moveStart && mayMove() && !_game->inviteVisible(now) &&
               !_asideShows();
    }
    bool _moving(uint32_t now) const {
        return _io.moveView && _io.moveView(now).light != fleet::MoveLight::None;
    }
    void _tickMove(uint32_t now) {
        const bool counts = _moveCounts(now);
        const bool held = _move.tick(counts, now);
        if (!counts) return;
        if (_move.heldMs(now) || held) {
            // Neither key does anything else in this hold; the game session
            // sees both go up.
            _moveMask |= _keysDown;
            _batteryOverlayUntil = 0;
        }
        if (!held) return;
        _holdDoneAt = now;
        Logger::i("[fleet] Buzz + Mitte: looking for another hub");
        _io.moveStart(now);
    }

    // The help key's combination (rev 1) and a new mark: into the log and,
    // in a session, into the device's QuizStatus at once. Outside a
    // session the FleetStatus carries it (_snapshot()).
    void _tickHelp(uint32_t now) {
        if (_managed() && _ps.state() != fleet::State::Active) _help.reset();
        _help.tick(now);
        if (!_help.takeNew()) return;
        Logger::i("[fleet] help key: mark %u", _help.seq());
        _game->noteHelp(_help.seq(), now);
        if (_io.helpMarked) _io.helpMarked();
#if FLEET_TRACE
        _trace.mark(_help.seq());
        _sendTrace(fleet::kTraceHelpDs, _help.seq(), now);
#endif
    }

    // ── Event memory (Trace.h, LightWitch #602) ──────────────────────────────
#if FLEET_TRACE
    static constexpr uint32_t kTraceTickMs = 200;

    // 0.1 s since the last power-up, on over a restart.
    static uint32_t _traceClock() { return (uint32_t)(esp_rtc_get_time_us() / 100000); }

    // The entries at most ageDs old go out in FleetTrace frames.
    void _sendTrace(uint32_t ageDs, uint8_t mark, uint32_t now) {
        _trace.settle(now);
        fleet::TraceCrash c;
        if (const crash::Record* r = crash::held()) {
            c.there = true;
            c.at = _trace.ring().crashAt();
            c.pc = r->pc;
            c.reason = r->reason;
            c.bt = r->bt;
            c.depth = r->depth;
        }
        _traceSend.start(_trace.ring(), ageDs, mark, &c, now);
    }
#endif

    void _tickTrace(uint32_t now) {
        _traceWanted = _traceFn || _game->link()->active();
#if FLEET_TRACE
        const bool secret = _game->participant().secret();
        _trace.secret(secret, now);
        const game::Lage l = _game->lage();
        if (l != _traceLage) {
            _traceLage = l;
            if (l != game::Lage::Unknown) _trace.lage((uint8_t)l);
        }
        const fleet::Rest r = _game->restDetect().rest();
        if (r != _traceRest) {
            _traceRest = r;
            if (r != fleet::Rest::Unknown) _trace.rest(r);
        }
        if (now - _traceAt >= kTraceTickMs) {
            _traceAt = now;
            fleet::TraceRecorder::Now n;
            if (_io.radioFacts) {
                Io::RadioFacts f = _io.radioFacts();
                n.parent = f.parent;
                n.rssi = f.rssi;
                n.failed = f.failed;
            }
            uint8_t ch = 0;
            wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
            if (esp_wifi_get_channel(&ch, &second) == ESP_OK) n.channel = ch;
            n.again = _game->participant().againCount();
            n.vbatMv = _managed() ? _vbatMv() : 0;
            n.battery = _batteryPercent();
            n.usb = _usb();
            _trace.tick(n, _traceClock(), now);
        }
        uint8_t mark = 0;
        if (_traceSend.takeQueued(mark))
            _sendTrace(mark ? fleet::kTraceHelpDs : fleet::kTraceAll, mark, now);
        fleet::FleetTraceMsg m;
        if (size_t len = _traceSend.tick(_trace.ring(), secret, now, m)) {
            memcpy(m.mac, _mac, 6);
            m.number = _game->number();
            _mesh->broadcastFleetFrame((const uint8_t*)&m, len);
            _link.onTrace(m);  // this device on the cable
        }
#endif
    }

    // Helligkeit stellen: only in a session, closed by the hub's Licht aus
    // and by a round that opens.
    void _tickBright(uint32_t now) {
        if (!_game->ownsLeds() || _dark) _bright.reset();
        const bool round = _game->roundRunning();
        if (round && !_brightRound) _bright.close();
        _brightRound = round;
        _bright.tick(now);
    }

    // One brightness step in a session, stored like the steps outside it.
    void _stepBright(int8_t dir) {
        const uint8_t was = currentLightLevel(0);
        const uint8_t next = fleet::brightStep(was, dir);
        if (next == was || !_io.setBrightness) return;
        _io.setBrightness(next);
        Logger::i("[fleet] brightness %u in the session", next);
    }

    // A help mark: the ring blinks amber twice (owner, #603).
    void _renderHelp(uint32_t now, game::Rgb* px) {
        fleet::clearFrame(px);
        if (!_help.blinkOn(now)) return;
        game::fillRing(game::kBuzzerboardZones, px,
                       fleet::level(game::colorRgb(game::Color::Yellow), showLevel()));
    }

    // ── Charge target ────────────────────────────────────────────────────────
    // Stores the target first and applies it then; false (nothing changed)
    // if NVS does not take it. Lowering it below VBAT on USB trips the
    // charger's battery over-voltage protection for a while, which
    // chargerErrors() does not count (batteryOvpExpected).
    bool _setTarget(fleet::Target t) {
        if (t != _target) {
            Preferences p;
            bool stored = p.begin(NVS_NS, false) && p.putUChar(KEY_TARGET, (uint8_t)t) == 1;
            p.end();
            if (!stored) {
                Logger::e("[fleet] charge target %s could not be stored",
                          fleet::kTargetNames[(uint8_t)t]);
                return false;
            }
            _target = t;
        }
        // A running charge test restores the target when it ends.
        if (_test.kind() != fleet::FactoryTest::Kind::Charge) _power->setChargeVoltageMv(vregMv());
        Logger::i("[fleet] charge target %s (VREG %u mV)", fleet::kTargetNames[(uint8_t)t],
                  vregMv());
        return true;
    }

    // ── Brightness ───────────────────────────────────────────────────────────
    // fleet `brightness`: light 0's brightness override, stored, as Up and
    // Down set it (owner, 2026-11-10, FleetConfig.h).
    void _setBrightness(uint8_t level) {
        if (_io.setBrightness) _io.setBrightness(level);
        Logger::i("[fleet] brightness %u from the console", level);
    }

    // ── Radio ────────────────────────────────────────────────────────────────
    void _onFrameLoop(const game::RxRing::Frame& f, uint32_t now) {
        if (f.data[0] == fleet::kMsgFleetStatus) {
            fleet::FleetStatusMsg m;
            if (_table.allocated() &&
                fleet::decodeFleetFrame(f.data, f.len, fleet::kMsgFleetStatus, m))
                _table.onStatus(f.mac, m, f.rssi, now, f.len);
            return;
        }
        if (f.data[0] == fleet::kMsgFleetInfo) {
            fleet::FleetInfoMsg m;
            if (!fleet::decodeFleetFrame(f.data, f.len, fleet::kMsgFleetInfo, m)) return;
            if (_infoFn) _infoFn(f.mac, m, f.rssi, now);
            _link.onInfo(f.mac, m, f.rssi);
            return;
        }
        if (f.data[0] == fleet::kMsgFleetTrace) {
            fleet::FleetTraceMsg m;
            if (!fleet::decodeFleetFrame(f.data, f.len, fleet::kMsgFleetTrace, m)) return;
            if (_traceFn) _traceFn(m.mac, m, now);
            _link.onTrace(m);
            return;
        }
        if (f.data[0] == fleet::kMsgFleetAside) {
            _onAside(f, now);
            return;
        }
        fleet::FleetCommandMsg m;
        if (!fleet::decodeFleetFrame(f.data, f.len, fleet::kMsgFleetCommand, m)) return;
        // A detected board acts on fleet commands, and every hub build on
        // `update`, with its own release file (Updater::firmwareAssetName());
        // in a game session and parked only on some (fleet::opReaches).
        if (!_fleetDevice && !(kHubBuild && (fleet::Op)m.op == fleet::Op::Update)) return;
        if (!fleet::opReaches((fleet::Op)m.op, _game->radioQuiet(), _parked, m.targetCount > 0))
            return;
        if (!_filter.accept(m, now)) return;
        if ((fleet::Op)m.op >= fleet::Op::Identify && m.op <= fleet::kOpLast) {
            _hubOp(m, now);
            return;
        }
        switch ((fleet::Op)m.op) {
            case fleet::Op::Brightness:
                _dim.wake(now);
                _setBrightness(m.arg);
                return;
            case fleet::Op::Update:
                _startUpdate((fleet::Source)m.arg, m.pr);
                return;
            case fleet::Op::Charge:
                if (m.arg <= (uint8_t)fleet::Target::Event) _setTarget((fleet::Target)m.arg);
                return;
            case fleet::Op::Off:
                if (!_managed() || _usb()) {
                    Logger::i("[fleet] off: ignored (USB power or no charger)");
                    return;
                }
                _power->requestOff("fleet off");
                return;
            case fleet::Op::Ap: {
                if (_ps.state() == fleet::State::Charging) {
                    Logger::i("[fleet] ap: ignored in charging mode");
                    return;
                }
                _ps.activity(now);
                uint8_t minutes =
                    m.arg == 0 || m.arg > fleet::kApMinutesMax ? fleet::kApMinutesDefault : m.arg;
                SoftAp::openMaintenance(minutes, now);
                return;
            }
            default:
                return;
        }
    }

    // ── Without a session (AsideBuzzer.h, docs/room-games.md) ────────────────
    void _onAside(const game::RxRing::Frame& f, uint32_t now) {
        if (fleet::asideFromHub(f.data[offsetof(fleet::FleetAsideMsg, kind)])) {
#if FLEET_ASIDE
            fleet::FleetAsideMsg m;
            if (!fleet::decodeFleetFrame(f.data, f.len, fleet::kMsgFleetAside, m)) return;
            const bool free = _fleetDevice && !_game->radioQuiet() && !_game->teacher() &&
                              !_parked && !_selfUpdate && !_upd.running && !_test.running();
            _aside.onHub(m, free, now);
#endif
            return;
        }
        fleet::FleetAsideUpMsg m;
        if (!fleet::decodeFleetFrame(f.data, f.len, fleet::kMsgFleetAside, m)) return;
        if (_asideFn) _asideFn(m, now);
#if FLEET_ASIDE
        _aside.onBuzzer(m, f.rssi, memcmp(f.mac, m.mac, 6) == 0, now);
#endif
    }

#if FLEET_ASIDE
    static constexpr uint32_t kAsidePollMs = 5;  // the tap detection's latch

    // A Feedback-Buzzer: no session, the radio as in standby.
    bool _feedback() const { return _aside.feedback(); }
    bool _asideShows() const { return _aside.on(millis()); }

    static fleet::AsideStore& _asideRtc() {
        return *reinterpret_cast<fleet::AsideStore*>(fleetAsideMem);
    }
    void _asideBegin(uint32_t now) {
        _aside.begin(_mac,
                     [](uint32_t lo, uint32_t hi) { return lo + esp_random() % (hi - lo + 1); });
        fleet::AsideStore flash;
        Preferences p;
        if (p.begin(NVS_NS, true)) {
            if (p.getBytesLength(KEY_ASIDE) == sizeof(flash))
                p.getBytes(KEY_ASIDE, &flash, sizeof(flash));
            p.end();
        }
        _aside.restore(flash, _asideRtc(), now);
        _aside.store(_asideRtc());
        if (_feedback()) Logger::i("[fleet] Feedback-Buzzer: counts on after the restart");
    }
    void _asideSave(const fleet::AsideStore& s) {
        Preferences p;
        if (!p.begin(NVS_NS, false)) return;
        if (s.id ? p.putBytes(KEY_ASIDE, &s, sizeof(s)) != sizeof(s)
                 : p.isKey(KEY_ASIDE) && !p.remove(KEY_ASIDE))
            Logger::e("[fleet] Feedback counts could not be stored");
        p.end();
    }

    // Every pass; true while the buzzer shows something of its own.
    bool _tickAside(bool session, uint32_t now) {
        const fleet::AsideMode was = _aside.mode();
        if (session && was != fleet::AsideMode::End) _aside.leave(now);
        uint32_t held = 0;
        const bool holding = _aside.held(now, held);
        _aside.tick(now);
        if (holding && _aside.mode() == fleet::AsideMode::End) _holdDoneAt = now;
        if (_aside.wantsShocks() != _asideImu) {
            _asideImu = _aside.wantsShocks();
            if (_asideImu)
                _asideImu = _game->startMotionRecord(true);
            else
                _game->endMotionRecord();
            if (!_asideImu && _aside.wantsShocks()) {
                Logger::w("[fleet] Farben-Crash: no accelerometer");
                _aside.leave(now);
            }
        }
        if (_asideImu && now - _asidePollAt >= kAsidePollMs) {
            _asidePollAt = now;
            if (fleet::Imu::tapSeen()) _aside.shock(now);
        }
        fleet::FleetAsideUpMsg m;
        while (_aside.next(m, now)) _mesh->broadcastFleetFrame((const uint8_t*)&m, sizeof(m));
        fleet::AsideStore s;
        if (_aside.takeSave(s, now)) {
            _asideRtc() = s;
            _asideSave(s);
        }
        if (_feedback() != _feedbackQuiet) {
            _game->setJoinBlocked(_parked || _feedback());
            Logger::i("[fleet] %s", _feedback() ? "Feedback-Buzzer" : "Feedback is over");
        }
        return _aside.on(now);
    }
#else
    bool _feedback() const { return false; }
    bool _asideShows() const { return false; }
    bool _tickAside(bool, uint32_t) { return false; }
#endif

    // ── The hub's device ops ─────────────────────────────────────────────────
    void _hubOp(const fleet::FleetCommandMsg& m, uint32_t now) {
        bool answer = true;  // a FleetInfo goes out as the answer
        switch ((fleet::Op)m.op) {
            case fleet::Op::Identify:
                _identifyFrom = now;
                _identifyUntil =
                    m.arg ? now + (uint32_t)(m.arg > fleet::kIdentifyMaxS ? fleet::kIdentifyMaxS
                                                                          : m.arg) *
                                      1000
                          : 0;
                _dim.wake(now);
                if (_io.locate) _io.locate(_identifyUntil ? _identifyUntil - now : 0);
                break;
            case fleet::Op::Volume:
                if (_io.setVolume && m.arg <= 10) _io.setVolume(m.arg);
                answer = false;
                break;
            case fleet::Op::Vibration:
                if (_io.vibration.setLevel && !_io.vibration.setLevel(m.arg))
                    Logger::e("[fleet] vibration level %u not taken", m.arg);
                answer = false;
                break;
            case fleet::Op::Save:
                _setSave(m.arg > fleet::kSaveMax ? fleet::kSaveMax : m.arg, now);
                break;
            case fleet::Op::Light:
                _dark = m.arg == 0;
                Logger::i("[fleet] LEDs %s from the hub", _dark ? "dark" : "lit");
                break;
            case fleet::Op::Role:
                // pr: the hub's room tag; the teacher joins its session.
                if (!_game->storeTeacher(m.arg != 0, m.pr))
                    Logger::e("[fleet] role could not be stored");
                Logger::i("[fleet] role %s from the hub", m.arg ? "teacher" : "player");
                break;
            case fleet::Op::Anonymous:
                _game->makeAnonymous(now);
                break;
            case fleet::Op::Lage:
                if (m.arg < game::kLageCount) _game->setLageOverride((game::Lage)m.arg);
                break;
            case fleet::Op::Park:
                _setParked(m.arg != 0);
                break;
            case fleet::Op::Reboot:
                Logger::i("[fleet] restart from the hub");
                _rebootAt = now + fleet::kRebootDelayMs;
                answer = false;
                break;
            case fleet::Op::Info:
                break;
            case fleet::Op::Join:
                if (!_parked) _game->joinFromHub(m.pr, m.arg, now);
                answer = false;
                break;
            case fleet::Op::Move:
                if (!_parked) _game->moveFromHub(m.pr, m.arg, now);
                answer = false;
                break;
            case fleet::Op::Forget:
                // Never to every device at once.
                if (m.targetCount == 0 || !_io.forgetNetwork) return;
                _game->leaveForRestart();
                if (!_io.forgetNetwork(now)) {
                    Logger::e("[fleet] network key could not be deleted");
                    return;
                }
                Logger::i("[fleet] network key deleted from the hub, restart");
                _rebootAt = now + fleet::kRebootDelayMs;
                answer = false;
                break;
            case fleet::Op::Trace:
#if FLEET_TRACE
                // Never from every device at once.
                if (m.targetCount) _sendTrace(fleet::kTraceAll, 0, now);
#endif
                return;
            case fleet::Op::Pair:
                if (_feedback()) return;
                _pairStart(m.arg, m.pr, now);
                _keyPair = false;
                answer = false;
                break;
#ifdef BOARD_BUZZERBOARD
            case fleet::Op::AutoUpdate:
                _storeAutoUpdate(m.arg != 0);
                break;
            case fleet::Op::Equip:
                if (!caps::storeEquipment(m.arg, m.pr))
                    Logger::e("[fleet] equipment %u could not be stored", m.arg);
                else
                    Logger::i("[fleet] equipment %u = %u from the hub", m.arg, m.pr);
                break;
#endif
            default:
                return;
        }
        if (answer) _infoSoon(now);
    }

#ifdef BOARD_BUZZERBOARD
    bool _storeAutoUpdate(bool on) {
        if (on != _autoUpdate) {
            Preferences p;
            bool stored = p.begin(NVS_NS, false) && p.putBool(KEY_AUTO, on) > 0;
            p.end();
            if (!stored) {
                Logger::e("[fleet] auto-update setting could not be stored");
                return false;
            }
        }
        _autoUpdate = on;
        Logger::i("[fleet] auto-update %s", on ? "on" : "off");
        return true;
    }
#endif

    void _setParked(bool on) {
        if (on != _parked) {
            Preferences p;
            bool stored = p.begin(NVS_NS, false) && p.putBool(KEY_PARKED, on) > 0;
            p.end();
            if (!stored) {
                Logger::e("[fleet] parked state could not be stored");
                return;
            }
        }
        _parked = on;
        _game->setJoinBlocked(on || _feedback());
        Logger::i("[fleet] %s", on ? "parked from the hub" : "back from parking");
    }

    void _infoSoon(uint32_t now) {
        uint32_t at = now + fleet::kInfoDelayMinMs +
                      esp_random() % (fleet::kInfoDelayMaxMs - fleet::kInfoDelayMinMs + 1);
        if (_infoAt == 0 || (int32_t)(at - _infoAt) < 0) _infoAt = at;
    }

    void _tickHubOps(uint32_t now) {
        if (_rebootAt && (int32_t)(now - _rebootAt) >= 0) {
            Serial.flush();
            ESP.restart();
        }
        if (_identifyUntil && (int32_t)(now - _identifyUntil) >= 0) {
            _identifyUntil = 0;
            _infoSoon(now);
        }
        if (_pairLen && (int32_t)(now - _pairUntil) >= 0) {
            _pairLen = 0;
            _pairStep = 0;
            _keyPair = false;
        }
        if (_pairDone && now - _pairKeyAt >= fleet::kPairDoneShowMs && _infoAt == 0)
            _pairDone = false;
        if (_infoAt && (int32_t)(now - _infoAt) >= 0) {
            _infoAt = 0;
            if (_fleetDevice) _sendInfo(now);
        }
    }

    void _sendInfo(uint32_t now) {
        fleet::FleetInfoMsg m;
        memset(&m, 0, sizeof(m));
        m.type = fleet::kMsgFleetInfo;
        m.proto = fleet::kProto;
        m.number = _game->number();
        bool session = _game->inSession();
        m.flags = (uint8_t)((_game->teacher() ? fleet::kInfoTeacher : 0) |
                            (session && _game->playsAnonymously() ? fleet::kInfoAnonymous : 0) |
                            (_dark ? fleet::kInfoDark : 0) | (_parked ? fleet::kInfoParked : 0) |
                            (session ? fleet::kInfoSession : 0) |
                            (_identifying() ? fleet::kInfoIdentify : 0) |
                            (_reportUsb(_usb()) ? fleet::kInfoUsb : 0) |
                            (kAutoUpdateBuild && _autoUpdate ? fleet::kInfoAutoUpdate : 0));
        m.lage = (uint8_t)((uint8_t)_game->lage() | (uint8_t)_game->lageOverride() << 4);
        m.pair = _pairDone ? fleet::kPairDone : (_pairLen ? _pairStep : 0);
        m.resetReason = (uint8_t)esp_reset_reason();
        m.uptimeS = now / 1000;
        m.heapKb = (uint16_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024);
        uint8_t ch = 0;
        wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
        if (esp_wifi_get_channel(&ch, &second) == ESP_OK) m.channel = ch;
        int8_t q = 0;
        if (esp_wifi_get_max_tx_power(&q) == ESP_OK) m.txDbm = (int8_t)(q / 4);
        m.hops = _io.meshHops ? _io.meshHops() : 0xFF;
        m.battery = _reportBattery();
        m.fw = _game->fwBuild();
        strncpy(m.name, Config::get().deviceName, sizeof(m.name));
        m.ident = caps::own();
        _mesh->broadcastFleetFrame((const uint8_t*)&m, sizeof(m));
    }

    bool _identifying() const {
        return _identifyUntil != 0 && (int32_t)(millis() - _identifyUntil) < 0;
    }

    // Pairing (owner, 2026-12-07): the centre key, then the directions in
    // order, in the key mapping the device uses now. A wrong key starts over.
    void _pairStart(uint8_t len, uint16_t bits, uint32_t now) {
        _pairDone = false;
        _pairStep = 0;
        if (len == 0 || len > fleet::kPairMax) {
            _pairLen = 0;
            return;
        }
        _pairLen = len;
        for (uint8_t i = 0; i < len; i++) _pairSeq[i] = (uint8_t)(bits >> (2 * i) & 3);
        _pairUntil = now + fleet::kPairTimeoutMs;
        _pairKeyAt = 0;
    }

    void _pairKey(game::Key k, uint32_t now) {
        game::Lage l = _game->inSession() ? _game->inputLage() : game::Lage::Hochkant;
        _pairInput(game::logicalInput(l, k), now);
    }

    void _pairInput(game::Input in, uint32_t now) {
        uint8_t before = _pairStep;
        if (in == game::Input::Enter) {
            _pairStep = 1;
        } else if (_pairStep >= 1 && in >= game::Input::Up && in <= game::Input::Left &&
                   (uint8_t)in - (uint8_t)game::Input::Up == _pairSeq[_pairStep - 1]) {
            _pairStep++;
        } else {
            _pairStep = 0;
        }
        _pairKeyAt = now;
        _dim.wake(now);
        if (_pairStep == _pairLen + 1) {
            _pairDone = true;
            _pairLen = 0;
            _pairStep = 0;
            if (_keyPair) {
                _keyPairEntered = true;
                _keyDoneAt = now;
            }
            _keyPair = false;
            Logger::i("[fleet] pairing sequence complete");
        }
        if (_pairStep != before || _pairDone) _infoSoon(now);
    }

    bool _pairShowing() const {
        if (_pairKeyAt == 0) return false;
        uint32_t since = millis() - _pairKeyAt;
        if (_pairDone) return since < fleet::kPairDoneShowMs;
        return _pairLen && _pairStep > 0 && since < fleet::kPairShowMs;
    }

    // Identify: the whole device blinks yellow.
    void _renderIdentify(uint32_t now, game::Rgb* px) {
        bool on = ((now - _identifyFrom) / fleet::kIdentifyBlinkMs) % 2 == 0;
        game::Rgb c = on ? fleet::level(game::colorRgb(game::Color::Yellow), showLevel())
                         : game::Rgb{0, 0, 0};
        for (uint16_t i = 0; i < game::kLedCount; i++) px[i] = c;
    }

    // Pairing: the column fills white step by step; done: green, the green
    // of every other done state (joined, installed, full).
    void _renderPair(uint32_t now, game::Rgb* px) {
        (void)now;
        fleet::clearFrame(px);
        uint8_t lvl = showLevel();
        if (_pairDone) {
            fleet::fillColumn(px, game::kScoreCount,
                              fleet::level(game::colorRgb(game::Color::Green), lvl));
            return;
        }
        uint8_t n = (uint8_t)((uint16_t)_pairStep * game::kScoreCount / (_pairLen + 1));
        fleet::fillColumn(px, n, fleet::level(game::Rgb{255, 255, 255}, lvl));
    }

    fleet::StatusBeacon::Snapshot _snapshot(bool usb) const {
        fleet::StatusBeacon::Snapshot s;
        s.state = _ps.state();
        s.charge = _charge;
        s.target = _target;
        s.usb = usb;
        s.update = _upd.state;
        s.updatePct = _upd.pct;
        s.errors = _errors;
        s.number = _game->number();
        s.help = _help.report(millis());
        s.settings = settingsReport();
        s.wifiTag = _io.wifiTag ? _io.wifiTag() : 0;
        s.wifiState = _io.wifiState ? _io.wifiState() : 0;
        return s;
    }

    // Broadcast; a bridge also lists itself in its own table (ESP-NOW does
    // not deliver a broadcast to its sender), with RSSI 0.
    void _sendStatus(const fleet::StatusBeacon::Snapshot& s, bool usb, uint32_t now) {
        fleet::FleetStatusMsg m;
        memset(&m, 0, sizeof(m));
        m.type = fleet::kMsgFleetStatus;
        m.proto = fleet::kProto;
        m.number = s.number;
        m.state = (uint8_t)s.state;
        m.battery = _reportBattery();
        m.vbatMv = _managed() ? _vbatMv() : 0;
        m.charge = (uint8_t)s.charge;
        m.target = (uint8_t)s.target;
        m.flags = (usb ? fleet::kFlagUsb : 0) | (Config::wifiCount() > 0 ? fleet::kFlagWifi : 0) |
                  (_parked ? fleet::kFlagParked : 0) | (_hostLink ? fleet::kFlagUsbData : 0);
        m.fw = _game->fwBuild();
        m.update = (uint8_t)s.update;
        m.updatePct = s.updatePct;
        m.updateError = (uint8_t)_updateError();
        m.errors = s.errors;
        m.power = powerReport(now);
        m.help = s.help;
        m.settings = s.settings;
        m.wifiTag = s.wifiTag;
        m.wifiState = s.wifiState;
        m.diag = diagReport();
        _mesh->broadcastFleetFrame((const uint8_t*)&m, sizeof(m));
        if (_table.allocated()) _table.onStatus(_mac, m, 0, now);
    }

    // ── Update all ───────────────────────────────────────────────────────────
    // Idle with the error `download`: the firmware is in, its web interface is
    // still to come (docs/usb-link.md, `updErr`).
    fleet::UpdateError _updateError() const {
        if (_upd.state == fleet::Update::Idle && _upd.error == fleet::UpdateError::None &&
            Updater::webUiMissing())
            return fleet::UpdateError::Download;
        return _upd.error;
    }
    void _startUpdate(fleet::Source src, uint16_t pr, bool automatic = false) {
        if (_upd.running) return;
        bool fresh = _freshUpdate;
        _freshUpdate = false;
        if (!automatic) _updResult = fleet::UpdateResult::None;
        if (Config::wifiCount() == 0) {
            if (!automatic) _updateFailed(fleet::UpdateError::NoWifi);
            return;
        }
        if (_power->updateBlockReason()) {
            if (!automatic) _updateFailed(fleet::UpdateError::LowBattery);
            return;
        }
        String tag = src == fleet::Source::Pr ? String("pr-") + pr : String();
        // A hub updates from a fresh start: TLS needs internal DMA memory,
        // and a hub that has run for hours can lack it (hub test 2026-12-08).
        if (kHubBuild && !fresh) {
            Logger::i("[fleet] update from %s: restarting first",
                      tag.isEmpty() ? "the latest release" : tag.c_str());
            if (_setHubUpdate(src, pr)) {
                delay(100);
                ESP.restart();
            }
            Logger::w("[fleet] update: NVS not writable, updating without a restart");
        }
        _setUpdateMark(true);
        _upd = UpdateRun{};
        _upd.running = true;
        _upd.automatic = automatic;
        _upd.state = fleet::Update::Checking;
        _upd.since = millis();
        Logger::i("[fleet] %supdate from %s", automatic ? "auto-" : "",
                  tag.isEmpty() ? "the latest release" : tag.c_str());
        _wifi->requestTemporary([this, tag, automatic]() {
            _upd.launched = true;
            Updater::installSourceAsync(tag, automatic);
        });
    }

    // Auto-update: a newer release with the same major version, see
    // fleet::kAutoFirstMs.
    // An update on the LEDs: an auto-update shows only once it downloads.
    bool _updShowing() const {
        return _upd.running && (!_upd.automatic || _upd.state >= fleet::Update::Downloading);
    }

#ifdef BOARD_BUZZERBOARD
    void _tickAutoUpdate(uint32_t now, bool session) {
        if (!kAutoUpdateBuild || !_autoUpdate || !_fleetDevice || _upd.running || session ||
            _parked || _moving(now))
            return;
        if (fwver::channelOf(caps::own().fw) != fwver::Channel::Release) return;
        if (_autoAt == 0) {
            _autoAt = now + fleet::kAutoFirstMs + esp_random() % fleet::kAutoSpreadMs;
            return;
        }
        if ((int32_t)(now - _autoAt) < 0 || now - _inputAt < fleet::kAutoIdleMs) return;
        if (_test.running() || _game->isBridge() ||
            (_managed() && _ps.state() == fleet::State::Standby))
            return;
        _autoAt = now + fleet::kAutoPeriodMs;
        _startUpdate(fleet::Source::Release, 0, true);
    }
#endif

    // NVS "upd"/"run": 1 while an update runs, so the restart that ends it
    // without a new firmware shows as `restarted`. kMarkError and up: the
    // error a hub's own update ended with before it restarted.
    static constexpr uint8_t kMarkError = 16;
    static void _setUpdateMark(bool on, fleet::UpdateError e = fleet::UpdateError::None) {
        Preferences p;
        if (!p.begin("upd", false)) return;
        if (on)
            p.putUChar("run",
                       e == fleet::UpdateError::None ? 1 : (uint8_t)(kMarkError + (uint8_t)e));
        else
            p.remove("run");
        p.end();
    }
    static uint8_t _takeUpdateMark() {
        Preferences p;
        if (!p.begin("upd", false)) return 0;
        const uint8_t mark = p.getUChar("run", 0);
        if (mark) p.remove("run");
        p.end();
        return mark;
    }

    // NVS "upd"/"hsrc", "upd"/"hpr": the update a hub restarts for.
    static bool _setHubUpdate(fleet::Source src, uint16_t pr) {
        Preferences p;
        if (!p.begin("upd", false)) return false;
        bool ok = p.putUChar("hsrc", (uint8_t)src) == 1 && p.putUShort("hpr", pr) == 2;
        p.end();
        return ok;
    }
    static bool _takeHubUpdate(fleet::Source& src, uint16_t& pr) {
        Preferences p;
        if (!p.begin("upd", false)) return false;
        bool on = p.isKey("hsrc");
        if (on) {
            src = (fleet::Source)p.getUChar("hsrc", 0);
            pr = p.getUShort("hpr", 0);
            p.remove("hsrc");
            p.remove("hpr");
        }
        p.end();
        return on;
    }

    void _updateFailed(fleet::UpdateError e) {
        _upd = UpdateRun{};
        _upd.state = fleet::Update::Failed;
        _upd.error = e;
        Logger::w("[fleet] update failed: %s", fleet::kUpdateErrorNames[(uint8_t)e]);
        _showResult(fleet::UpdateResult::Failed, millis());
    }

    void _showResult(fleet::UpdateResult r, uint32_t now) {
        _updResult = r;
        _updResultUntil = now + fleet::kUpdateResultMs;
    }

    // `update` on the bridge: once its repeats are out, the bridge leaves its
    // WiFi connection (the channel stays fixed while connected), sends the
    // command on every other channel, returns to its own channel and connects
    // again, first to the access point it had.
    void _tickSweep(uint32_t now) {
        if (_sweep.held() && !_sweepLeaving && !_sweep.active() && _sender.idle()) {
            _sweepAp = WiFi.status() == WL_CONNECTED && WiFi.BSSID();
            if (_sweepAp) {
                strlcpy(_sweepSsid, WiFi.SSID().c_str(), sizeof(_sweepSsid));
                memcpy(_sweepBssid, WiFi.BSSID(), sizeof(_sweepBssid));
                _sweepChannel = WiFi.channel();
            }
            _sweepResume = WiFi.status() == WL_CONNECTED || _wifi->isAttempting();
            if (_sweepResume) _wifi->suspend();
            _sweepLeaving = true;
            _sweepLeaveBy = now + fleet::kSweepLeaveMs;
        }
        if (_sweepLeaving) {
            if (WiFi.status() == WL_CONNECTED) {
                if ((int32_t)(now - _sweepLeaveBy) < 0) return;
                Logger::w("[fleet] update: WiFi stays connected, sent on this channel only");
                _sweepLeaving = false;
                _sweep.drop();
                return;
            }
            _sweepLeaving = false;
            uint8_t home = 0;
            wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
            if (esp_wifi_get_channel(&home, &second) != ESP_OK || home == 0) {
                Logger::w("[fleet] update: own channel unknown, sent on this channel only");
                _sweep.drop();
                _sweepReconnect();
                return;
            }
            Logger::i("[fleet] update: sending on channels 1-%u (own channel %u)",
                      fleet::kSweepLastChannel, home);
            _sweep.start(home, now);
        }
        if (_sweep.tick(now)) {
            Logger::i("[fleet] update: sent on every channel");
            _sweepReconnect();
        }
    }

    void _sweepReconnect() {
        if (!_sweepResume) return;
        if (_sweepAp)
            _wifi->resumeAt(_sweepSsid, _sweepBssid, _sweepChannel);
        else
            _wifi->resume();
    }

    void _tickUpdate() {
        if (!_upd.running) return;
        // A check past fleet::kUpdateCheckMs waits on something that no
        // longer answers: restart, the update mark reports it as `restarted`.
        if (_upd.state == fleet::Update::Checking &&
            millis() - _upd.since >= fleet::kUpdateCheckMs) {
            Logger::e("[fleet] update still checking after %lu min: restarting",
                      (unsigned long)(fleet::kUpdateCheckMs / 60000UL));
            delay(200);
            ESP.restart();
        }
        if (!_upd.launched) return;
        const Updater::Status& st = Updater::status();
        switch (st.state) {
            case Updater::State::Checking:
                _upd.state = fleet::Update::Checking;
                return;
            case Updater::State::Downloading:
                _upd.state = fleet::Update::Downloading;
                _upd.pct = (uint8_t)constrain(st.progress, 0, 100);
                return;
            case Updater::State::Done:
                _upd.state = fleet::Update::Installing;
                _upd.pct = 100;
                return;
            case Updater::State::Idle: {
                Logger::i("[fleet] update: this build is installed already");
                _setUpdateMark(false);
                bool automatic = _upd.automatic;
                _upd = UpdateRun{};
                if (!automatic) _showResult(fleet::UpdateResult::Current, millis());
                break;
            }
            case Updater::State::Error: {
                fleet::UpdateError e = fleet::UpdateError::Failed;
                if (st.error && strcmp(st.error, "not connected to WiFi") == 0)
                    e = fleet::UpdateError::WifiFailed;
                else if (_power->updateBlockReason())
                    e = fleet::UpdateError::LowBattery;
                else if (st.fail == Updater::Fail::Lookup)
                    e = fleet::UpdateError::Lookup;
                else if (st.fail == Updater::Fail::NoFile)
                    e = fleet::UpdateError::NoFile;
                else if (st.fail == Updater::Fail::Download)
                    e = fleet::UpdateError::Download;
                if (st.error) Logger::w("[fleet] update: %s", st.error);
                _setUpdateMark(false);
                if (_upd.automatic)
                    _upd = UpdateRun{};
                else
                    _updateFailed(e);
                break;
            }
        }
        // Hand the radio back: WifiElection releases its temporary hold in
        // loop(); charging mode and standby have no station connection.
        if (_radioInactive) WiFi.disconnect(false);
    }

    // ── Factory test ─────────────────────────────────────────────────────────
    void _testSample() {
        const Bq25628::Adc& a = _power->adc();
        _test.onAdcSample(a.ibusMa, a.ibatMa, a.ibatValid, a.vbusMv);
    }

    void _testInfo(fleet::FleetLink::TestInfo& t) {
        WiFi.macAddress(t.mac);
        if (_io.ledOutput) t.ledOutput = _io.ledOutput();
        t.fw = _game->fwBuild();
        t.number = _game->number();
        t.chargerFound = _managed();
        if (t.chargerFound) {
            t.chargerRev = _power->revision();
            t.fault = _power->status().fault;
        }
        t.charge = _charge;
        t.adcValid = _managed() && _power->adcAgeMs() < 10000;
        if (t.adcValid) {
            const Bq25628::Adc& a = _power->adc();
            t.vbatMv = a.vbatMv;
            t.vbusMv = a.vbusMv;
            t.ibusMa = a.ibusMa;
            t.ibatValid = a.ibatValid;
            t.ibatMa = a.ibatMa;
            t.tsValid = _power->tsAdcOn();
            t.tsPermille = a.tsPermille;
            t.tsTempValid = _power->tsDeciC(t.tsDeciC);
            t.tdieDeciC = a.tdieDeciC;
        }
        auto& c = Config::get();
        if (c.i2cSdaPin != PIN_UNUSED && c.i2cSclPin != PIN_UNUSED) {
            fleet::ImuReading r = fleet::Imu::read();
            t.imuFound = r.found;
            t.imuId = r.id;
            t.accelValid = r.accelValid;
            for (uint8_t i = 0; i < 3; i++) t.accelG[i] = r.g[i];
        }
    }

    fleet::FleetLink::Io _linkIo() {
        using fleet::FleetLink;
        FleetLink::Io io;
        io.setWifi = [](const FleetLink::WifiNet* nets, uint8_t count) {
            WifiNetwork list[MAX_WIFI_NETWORKS];
            for (uint8_t i = 0; i < count; i++) {
                strlcpy(list[i].ssid, nets[i].ssid, sizeof(list[i].ssid));
                strlcpy(list[i].password, nets[i].pass, sizeof(list[i].password));
            }
            bool ok = Config::replaceWifiNetworks(list, count);
            Logger::i("[fleet] WiFi list replaced over USB: %u network(s)", count);
            return ok;
        };
        io.wifiCount = []() { return Config::wifiCount(); };
        io.setToken = [](const char* token) {
            strlcpy(Config::get().githubToken, token, sizeof(Config::get().githubToken));
            bool ok = Config::save();
            Logger::i("[fleet] GitHub token %s over USB", token[0] ? "set" : "cleared");
            return ok;
        };
        io.hasToken = []() { return Config::get().githubToken[0] != '\0'; };
        io.setTarget = [this](fleet::Target t) { return _setTarget(t); };
        io.target = [this]() { return _target; };
        io.setLook = [this](const fleet::Look& l) { return _setLook(l); };
        io.lookLeds = [this]() { return _look.count; };
        io.setName = [](const char* name) {
            strlcpy(Config::get().deviceName, name, sizeof(Config::get().deviceName));
            bool ok = Config::save();
            Logger::i("[fleet] device name %s over USB", name);
            return ok;
        };
        io.name = []() { return (const char*)Config::get().deviceName; };
        io.openAp = [](uint8_t minutes) {
            return SoftAp::openMaintenance(minutes, millis()) ? FleetLink::ApResult::Ok
                                                              : FleetLink::ApResult::Unsupported;
        };
        io.number = [this]() { return _game->number(); };
        io.setTeacher = [this](bool t) { return _game->storeTeacher(t); };
        io.teacher = [this]() { return _game->teacher(); };
#ifdef BOARD_BUZZERBOARD
        io.setSide = [this](bool fitted) {
            if (!caps::storeEquipment(caps::kEquipSide, fitted)) return false;
            _infoSoon(millis());
            return true;
        };
        io.setAutoUpdate = [this](bool on) { return _storeAutoUpdate(on); };
        io.autoUpdate = [this]() { return _autoUpdate; };
#endif
        io.ident = []() -> const caps::Ident& { return caps::own(); };
        io.fwBuild = [this]() { return _game->fwBuild(); };
        io.radioBusy = [this]() { return _game->radioQuiet(); };
        io.roomTag = [this]() { return _game->roomTag(); };
        io.session = [this](uint16_t& session, uint8_t& channel) {
            return _game->bridgedSession(session, channel);
        };
        io.nonce = []() { return (uint32_t)esp_random(); };
        // A Buzzerboard bridge applies `charge` and `brightness` at once and
        // `update` once the repeats and the channel sweep (_tickSweep) are
        // out; `off` and `ap` are for the other devices. A hub bridge
        // updates itself too, from its own release file
        // (Updater::firmwareAssetName()), so one `update` covers the whole
        // set. The copies the mesh relays back count as seen.
        io.sent = [this](const fleet::FleetCommandMsg& m) {
            _filter.own(m.nonce, millis());
            if ((fleet::Op)m.op == fleet::Op::Update) _sweep.hold(m);
            if ((fleet::Op)m.op == fleet::Op::Update && (_fleetDevice || kHubBuild)) {
                _selfUpdate = true;
                _selfSource = (fleet::Source)m.arg;
                _selfPr = m.pr;
                return;
            }
            if (!_fleetDevice) return;
#if FLEET_TRACE
            if ((fleet::Op)m.op == fleet::Op::Trace)
                for (uint8_t i = 0; i < m.targetCount; i++)
                    if (memcmp(m.targets[i], _mac, 6) == 0)
                        _sendTrace(fleet::kTraceAll, 0, millis());
#endif
            if ((fleet::Op)m.op == fleet::Op::Charge && m.arg <= (uint8_t)fleet::Target::Event)
                _setTarget((fleet::Target)m.arg);
            if ((fleet::Op)m.op == fleet::Op::Brightness) _setBrightness(m.arg);
            if ((fleet::Op)m.op == fleet::Op::Volume && _io.setVolume && m.arg <= 10)
                _io.setVolume(m.arg);
        };
        io.testInfo = [this](FleetLink::TestInfo& t) { _testInfo(t); };
        io.usbPower = [this]() { return _usb(); };
        io.participantBusy = [this]() { return _game->ownsLeds(); };
        io.displayBench = _io.displayBench;
        io.displayScreen = _io.displayScreen;
        io.hallSound = _io.hallSound;
        io.vibration = _io.vibration;
        io.motion.start = [this](bool tap) { return _game->startMotionRecord(tap); };
        io.motion.read = [](float g[3]) { return fleet::Imu::readNew(g); };
        io.motion.knock = []() { return fleet::Imu::tapSeen(); };
        io.motion.stop = [this]() { _game->endMotionRecord(); };
        io.motion.busy = [this]() { return _game->ownsLeds(); };
        io.reboot = []() {
            Logger::i("[fleet] test reboot");
            ESP.restart();
        };
        return io;
    }
};
