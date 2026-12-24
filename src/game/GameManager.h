#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_wifi.h>

#include <functional>
#if ARDUINO_USB_MODE
#include <hal/usb_serial_jtag_ll.h>
#endif

#include "../config/BoardProfile.h"
#include "../config/Identity.h"
#include "../config/LightLevel.h"
#include "../fleet/FleetRender.h"
#include "../fleet/Imu.h"
#include "../fleet/Motion.h"
#include "../fleet/Rest.h"
#include "../led/LedDriver.h"
#include "../logging/Logger.h"
#include "Bridge.h"
#include "GameRender.h"
#ifdef BOARD_BUZZERBOARD
#include "GameSounds.h"
#endif
#include "Lage.h"
#include "Link.h"
#include "Participant.h"
#include "RxRing.h"
#include "UsbCdcTx.h"

// Arduino side of the game session module (src/game/): NVS, serial port,
// radio channel, restart and LEDs around the plain-C++ Participant, Bridge
// and Link. main.cpp wires it through callbacks like every other module.
//
// Participant: a device with a buzz key joins a session on a buzz press while
// an invite is visible, then runs as a quiet participant until it is released
// and restarts. Bridge: any device becomes the bridge with the first
// `link hello` on its serial port and stays it until the next restart.
//
// Orientation: on a detected Buzzerboard the LSM6DS3TR-C's accelerometer is
// read every kLagePollMs while the device is in a session as participant and
// turned into an orientation (src/game/Lage.h); an open tilt round also reads
// it every kTiltReadMs for its value (src/game/Tilt.h). The fleet's dimmed
// mode watches the same readings for movements (setMotionWatch), also
// outside a session.
class GameManager {
   public:
    using SendFn = std::function<void(const uint8_t*, size_t)>;
    // participant = true: also take the LEDs and the keys from normal operation.
    using EnterQuietFn = std::function<void(bool participant)>;
    using HealthFn = std::function<game::Participant::Health()>;
    using PowerFn = std::function<energy::Report()>;

    void setSendFn(SendFn f) { _send = f; }
    // Whether frames toward the gateway get a MAC ACK (Participant::Io::upAcked).
    void setUpAckedFn(std::function<bool()> f) { _upAcked = f; }
    void setEnterQuietFn(EnterQuietFn f) { _enterQuiet = f; }
    // The bridge's session ended: the radio goes back to normal operation.
    void setLeaveQuietFn(std::function<void()> f) { _leaveQuiet = f; }
    void setHealthFn(HealthFn f) { _health = f; }
    // The battery's report in each status (energy::Meter); call before begin().
    void setPowerFn(PowerFn f) { _power = f; }
    // Volume and brightness in each status (FleetManager::settingsReport);
    // call before begin().
    void setSettingsFn(std::function<fleet::SettingsReport()> f) { _settings = f; }
    // Rest state and radio counters in each status
    // (FleetManager::diagReport); call before begin().
    void setDiagFn(std::function<fleet::DiagReport()> f) { _diag = f; }

#ifdef BOARD_BUZZERBOARD
    // The piezo (docs/sound.md), only on a board with one. Call before
    // begin(): the participant's own game sounds and the console's sounds.
    using SoundFn = std::function<void(uint8_t cue, const sound::Step* steps, uint8_t count)>;
    void setSounds(const game::GameSounds::Out& own, SoundFn console) {
        _sounds.begin(own);
        _soundsOn = true;
        _consoleSound = console;
    }
#endif

    // The light the session renders on: the first one with the Buzzerboard's
    // game::kLedCount LEDs.
    void setLight(LedDriver* led, uint16_t ledCount) {
        if (!_led && ledCount == game::kLedCount) _led = led;
    }

    // Only devices with a buzz key take invites (round format v0, "Einladung").
    void setHasBuzzKey(bool has) {
        _hasBuzzKey = has;
        _syncCanJoin();
    }
    // Parked from the hub (src/fleet/FleetManager.h): no invite, no join.
    void setJoinBlocked(bool blocked) {
        _joinBlocked = blocked;
        _syncCanJoin();
    }
    // The device's own update runs (src/fleet/): a session would take the
    // radio from the download, so it starts none and joins none.
    void setUpdating(bool on) {
        if (on == _updating) return;
        _updating = on;
        _syncCanJoin();
        if (on) Logger::i("[game] update running: no session starts or joins");
    }
    bool updating() const { return _updating; }

    // Call before WiFi setup: reads the device number and the session entry.
    void loadStored() {
        Preferences p;
        if (p.begin(NVS_NS, /*readOnly=*/true)) {
            _number = p.getUShort(KEY_NUMBER, 0);
            _storedSession = p.getUShort(KEY_SESSION, 0);
            _storedChannel = p.getUChar(KEY_CHANNEL, 0);
            _storedNaming = (game::Participant::Naming)p.getUChar(KEY_NAMING, 0);
            _storedPeople = p.getUChar(KEY_PEOPLE, 1);
            _teacher = p.getBool(KEY_TEACHER, false);
            _teacherRoom = p.getUShort(KEY_TEACHER_ROOM, 0);
            _roomColor = p.getUChar(KEY_ROOM_COLOR, game::room::kNone);
            p.end();
        }
        if (_number > game::kMaxNumber) _number = 0;
    }

    // A stored session entry: boot without softAP, WiFi connection, channel
    // search and LightWitch traffic, and listen for that session's bridge.
    bool quietBoot() const {
        return game::Participant::wantsQuietBoot(_storedSession, _storedChannel);
    }

    // Call after mesh.begin().
    void begin(uint32_t now) {
        WiFi.macAddress(_mac);
        _inviteRx.allocate(2);
        if (quietBoot()) _allocRx(game::kRxQueueParticipant);

        game::Participant::Io pio;
        pio.send = [this](const uint8_t* d, size_t n) { _sendFrame(d, n); };
        pio.upAcked = [this]() { return _upAcked && _upAcked(); };
        pio.setChannel = [this](uint8_t ch) { _setChannel(ch); };
        pio.randomRange = [](uint32_t lo, uint32_t hi) {
            return lo + esp_random() % (hi - lo + 1);
        };
        pio.storeNumber = [this](uint16_t n) { _storeNumber(n); };
        pio.storeSession = [this](uint16_t s, uint8_t ch) { _storeSession(s, ch); };
        pio.storeNaming = [this](game::Participant::Naming n) { _storeNaming(n); };
        pio.storePeople = [this](uint8_t n) { _storePeople(n); };
        pio.enterQuiet = [this]() {
            _allocRx(game::kRxQueueParticipant);
            if (_enterQuiet) _enterQuiet(true);
        };
        pio.restart = []() {
            Logger::i("[game] leaving the session, restarting into normal operation");
            ESP.restart();
        };
        pio.health = [this]() { return _health ? _health() : game::Participant::Health{}; };
        if (_power) pio.power = _power;
        if (_settings) pio.settings = _settings;
        if (_diag) pio.diag = _diag;
        pio.fwBuild = [this]() { return _fwBuild(); };
#ifdef BOARD_BUZZERBOARD
        if (_consoleSound) {
            // A personal cue from the console or a game (who pressed, how it
            // went) stays off in an anonymous round and for a player who
            // plays anonymously, as the device's own game sounds do.
            pio.sound = [this](uint8_t cue, const sound::Step* steps, uint8_t count) {
                bool anon = _participant.round().anonymous ||
                            _participant.naming() == game::Participant::Naming::Anonymous;
                if (anon && count == 0 && sound::validCue(cue) &&
                    sound::cueDef((sound::Cue)cue).personal)
                    return;
                _consoleSound(cue, steps, count);
            };
        }
        pio.ident = []() -> const caps::Ident& { return caps::own(); };
#endif
        _participant.begin(pio, _mac, _number, _storedSession, _storedChannel, _storedNaming, now,
                           _storedPeople);
        _syncCanJoin();
        _participant.setTeacher(_teacher, _teacherRoom);

        game::Bridge::Io bio;
        bio.send = [this](const uint8_t* d, size_t n) { _sendFrame(d, n); };
        bio.setChannel = [this](uint8_t ch) { _setChannel(ch); };
        bio.enterQuiet = [this]() {
            _allocRx(game::kRxQueueBridge);
            if (_enterQuiet) _enterQuiet(false);
        };
        bio.leaveQuiet = [this]() {
            if (_leaveQuiet && !_participant.inSession()) _leaveQuiet();
        };
        bio.randomRange = pio.randomRange;
        _tee.link = &_link;
        _bridge.begin(bio, &_tee);
        if (!game::room::valid(_roomColor)) _roomColor = game::room::factory();
        _bridge.setRoom(_roomColor, game::room::tag(_mac));

        game::Link::Io lio;
        lio.fwBuild = [this]() { return _fwBuild(); };
        lio.ident = []() -> const caps::Ident& { return caps::own(); };
        lio.loadNumber = [this]() { return _number; };
        lio.storeNumber = [this](uint16_t n) { _storeNumber(n); };
        lio.participantBusy = [this]() { return _participant.inSession(); };
        lio.updating = [this]() { return _updating; };
        lio.becameBridge = [this]() {
            _isBridge = true;
            _participant.setCanJoin(false);
#if ARDUINO_USB_CDC_ON_BOOT
            Serial.setTxTimeoutMs(0);  // never block loop() on a host that does not read
#endif
        };
        lio.rxOverflow = [this]() { return _rx.overflow(); };
        lio.hubJoin = [this](const uint8_t* mac) { return _hubJoin && _hubJoin(mac); };
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
        lio.sessionRefusal = [this]() -> const char* {
            return _sessionRefusal ? _sessionRefusal() : nullptr;
        };
        lio.wallTime = [this](uint32_t epoch) {
            if (_wallTime) _wallTime(epoch);
        };
#endif
        _link.begin(&_bridge, &_writer, lio, _mac);
        _link.announceBoot();
        _hasImu = boardHasImu();
        if (_hasImu && !quietBoot()) fleet::Imu::orientationOff();  // only on in a session
        if (quietBoot())
            Logger::i("[game] session %u entry found, listening on ch %u", _storedSession,
                      _storedChannel);
    }

    // ESP-NOW receive callback (WiFi task): copy only, processed in tick().
    void onRadioFrame(const uint8_t* data, int len, int8_t rssi) {
        if (len <= 0) return;
        if (_rx.allocated())
            _rx.push(data, (size_t)len, rssi);
        else if (data[0] == game::kMsgQuizInvite)
            _inviteRx.push(data, (size_t)len, rssi);
    }

    // Raw key edge with its moment (millis()).
    void onKey(game::Key k, bool pressed, uint32_t ms) {
        _participant.onKey(k, pressed, ms, millis());
    }

    // A new help mark (FleetManager, #603): into the session's status.
    void noteHelp(uint8_t seq, uint32_t now) { _participant.noteHelp(seq, now); }

    // Every loop() pass.
    void tick(uint32_t now) {
        for (int budget = 2048; budget > 0 && _link.readyForInput(); budget--) {
            int c = Serial.read();
            if (c < 0) break;
            _link.feedByte((uint8_t)c, now);
        }
        game::RxRing::Frame f;
        while (_inviteRx.pop(f)) _participant.onFrame(f.data, f.len, f.rssi, now);
        while (_rx.pop(f)) {
            _participant.onFrame(f.data, f.len, f.rssi, now);
            _bridge.onFrame(f.data, f.len, f.rssi, now);
        }
        _tickOrientation(now);
        _tickTilt(now);
        _participant.tick(now);
#ifdef BOARD_BUZZERBOARD
        if (_soundsOn) _sounds.tick(_participant, now);
#endif
        _tickChanges();
        if (_participant.lage() != _lageLogged) {
            _lageLogged = _participant.lage();
            Logger::i("[game] orientation %s", game::lageName((uint8_t)_lageLogged));
        }
        _bridge.tick(now);
        _link.tick(now);
        _writer.pump(_link.active(), now);
        _holdChannel(now);
    }

    // More USB namespaces (src/fleet/FleetLink.h). Call before begin().
    void setLinkExtension(game::Link::Extension* ext) { _link.setExtension(ext); }
    game::Link* link() { return &_link; }
    // The USB link is open: `link hello`, or a device-scope namespace, within
    // the last kLinkTimeoutMs.
    bool linkActive() const { return _link.active(); }
    // This device is the console's gateway: it became the bridge and its link
    // is open with `link hello`.
    bool gatewayActive() const { return _isBridge && _link.helloDone(); }
    uint16_t number() const { return _number; }
    // Hub display: the bridge side and whether this device is the bridge.
    bool isBridge() const { return _isBridge; }
    const game::Bridge& bridge() const { return _bridge; }
    // Teacher device (USB `config role`, fleet op `role`); applies at once,
    // in a session from the next status on.
    bool teacher() const { return _teacher; }
    // room: the room tag of the hub that makes it the teacher, 0 = none
    // (USB `config role`): it joins that hub's session without a press
    // (owner, 2026-12-10; Participant::setTeacher).
    bool storeTeacher(bool t, uint16_t room = 0) {
        if (!t) room = 0;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return false;
        bool ok = p.putBool(KEY_TEACHER, t) > 0;
        if (ok && (room || p.isKey(KEY_TEACHER_ROOM))) ok = p.putUShort(KEY_TEACHER_ROOM, room) > 0;
        p.end();
        if (!ok) return false;
        _teacher = t;
        _teacherRoom = room;
        _participant.setTeacher(t, room);
        return true;
    }

    // The room colour of this device's sessions (src/game/RoomColor.h):
    // stored, else from the factory; the room tag names this device.
    uint8_t roomColor() const { return _roomColor; }
    uint16_t roomTag() const { return game::room::tag(_mac); }
    bool storeRoomColor(uint8_t c) {
        if (!game::room::valid(c)) return false;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return false;
        bool ok = p.putUChar(KEY_ROOM_COLOR, c) > 0;
        p.end();
        if (!ok) return false;
        _roomColor = c;
        _bridge.setRoom(c, game::room::tag(_mac));
        _link.roomChanged();
        return true;
    }
    // The invites this device hears in normal operation (the hub: other
    // sessions in reach).
    const game::Participant& participant() const { return _participant; }

    // ── For the hub's fleet ops (src/fleet/FleetManager.h) ──────────────────
    // In a session as participant (joined or joining).
    bool inSession() const { return _participant.inSession(); }
    // The session this device bridges or plays in, 0 = none: the mesh takes
    // a route to that session's bridge only (meshnet::Router::Self).
    uint16_t routeSession() const {
        if (_isBridge && _bridge.active()) return _bridge.sessionId();
        return _participant.inSession() ? _participant.session() : 0;
    }
    // The session this device bridges and its channel (fleet ops join and
    // move from the USB link); false without one.
    bool bridgedSession(uint16_t& session, uint8_t& channel) const {
        if (!_isBridge || !_bridge.active()) return false;
        session = _bridge.sessionId();
        channel = _bridge.channel();
        return true;
    }
    // A member with a round announced or open.
    bool roundRunning() const {
        const game::Participant::Round& r = _participant.round();
        return _participant.state() == game::Participant::State::Member && r.known &&
               r.type != game::RoundType::Idle && r.phase != game::Phase::Closed;
    }
    // The running round uses a side key (L1, L2, R2), or the device is in
    // direct mode: R2 stays the game's key there (fleet::BrightKey).
    bool sideInRound() const {
        if (_participant.direct()) return true;
        const game::Participant::Round& r = _participant.round();
        const uint16_t side =
            (uint16_t)((1u << (uint8_t)game::Key::L1) | (1u << (uint8_t)game::Key::L2) |
                       (1u << (uint8_t)game::Key::R2));
        return r.known && r.type != game::RoundType::Idle && r.phase != game::Phase::Closed &&
               (r.keyMask & side);
    }
    bool playsAnonymously() const {
        return _participant.naming() == game::Participant::Naming::Anonymous;
    }
    void makeAnonymous(uint32_t now) { _participant.makeAnonymous(now); }
    // A member says goodbye before it goes off (Participant::sayBye).
    void sayBye(bool off) { _participant.sayBye(off); }
    void joinFromHub(uint16_t session, uint8_t channel, uint32_t now) {
        _participant.joinFromHub(session, channel, now);
    }
    void moveFromHub(uint16_t session, uint8_t channel, uint32_t now) {
        _participant.moveFromHub(session, channel, now);
    }
    // A member says goodbye and the device restarts outside its session
    // (fleet op Forget).
    void leaveForRestart() {
        _participant.sayBye(false);
        _storeSession(0, 0);
    }
    // The device leaves its network (fleet op Forget, core::move): what the
    // hubs there gave it goes, its number and the Presenter role with it.
    void leaveNetwork() {
        _storeSession(0, 0);
        _storeNaming(game::Participant::Naming::None);
        _storePeople(1);
        _storeNumber(0);
        if ((_teacher || _teacherRoom) && !storeTeacher(false))
            Logger::e("[game] the Presenter role could not be deleted");
    }
    void setLageOverride(game::Lage l) { _participant.setLageOverride(l); }
    game::Lage lageOverride() const { return _participant.lageOverride(); }
    // The orientation the device stands in, and the key mapping in use.
    game::Lage lage() const { return _participant.lage(); }
    game::Lage inputLage() const { return _participant.inputLage(); }

    // ── For the hub (src/display/HubGame.h) ──────────────────────────────────
    // The hub runs a session without a console: it becomes the bridge as
    // with a `link hello`, and a console that says hello later takes over.
    void becomeBridge() {
        if (_isBridge) return;
        _isBridge = true;
        _participant.setCanJoin(false);
    }
    game::Bridge& bridgeMut() { return _bridge; }
    // Sees every bridge event the link sees, also without a console.
    void setBridgeObserver(game::Bridge::Listener* l) { _tee.observer = l; }
    // `game join` carries "hub":true for a device the hub asked to join.
    void setHubJoinFn(std::function<bool(const uint8_t* mac)> f) {
        _hubJoin = f;
        _link.setHub(true);
    }
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
    // Hub: why it takes no console session now (`game session` answers
    // hub_role), nullptr = it takes one.
    void setSessionRefusalFn(std::function<const char*()> f) { _sessionRefusal = f; }
    // Hub: the time the program on the cable tells with its `link hello`.
    void setWallTimeFn(std::function<void(uint32_t)> f) { _wallTime = f; }
#endif
    // An invite ring shows (normal operation, device with a buzz key).
    bool inviteVisible(uint32_t now) const {
        return _participant.state() == game::Participant::State::Normal &&
               _participant.inviteVisible(now);
    }

    // The radio belongs to the game: no softAP, WiFi, channel search, or
    // LightWitch mesh traffic.
    bool radioQuiet() const { return _participant.inSession() || _bridge.quiet(); }
    // The session renders the light exclusively; patterns and button actions pause.
    bool ownsLeds() const { return _participant.inSession(); }

    // The fleet's dimmed mode (src/fleet/FleetConfig.h kDimMs).
    // Motion watch: the accelerometer also runs outside a session.
    void setMotionWatch(bool on) { _motionWatch = on; }
    // Movements seen (MotionDetect), a counter that wraps.
    uint16_t motions() const { return _motions; }
    // How the device lies or is held (fleet::RestDetect, provisional), from
    // the same readings; Unknown while the accelerometer rests.
    const fleet::RestDetect& restDetect() const { return _restDetect; }
    // The motion recording over USB takes the accelerometer (MotionRecord.h),
    // outside a session. False without the sensor.
    bool startMotionRecord(bool tap) {
        if (!_hasImu) return false;
        _recording = tap ? fleet::Imu::tapOn() : fleet::Imu::orientationOn();
        return _recording;
    }
    // The next pass starts the sensor again if it is wanted.
    void endMotionRecord() {
        if (!_recording) return;
        _recording = false;
        fleet::Imu::orientationOff();
        _imuOn = false;
        _restDetect.reset();
    }
    // Changes of what the session shows: joining, admitted, a new round
    // state from the bridge. A counter that wraps.
    uint16_t sessionChanges() const { return _sessionChanges; }
    // The session holds the brightness: joining, a round announced or open,
    // or the named-or-anonymous question (namingOpen).
    bool sessionWantsLight(uint32_t now) const {
        using S = game::Participant::State;
        if (_participant.state() == S::Joining) return true;
        if (_participant.state() != S::Member) return false;
        const game::Participant::Round& r = _participant.round();
        if (r.known && r.type != game::RoundType::Idle && r.phase != game::Phase::Closed)
            return true;
        return _participant.namingOpen(now);
    }
    // Log lines stay off the serial port while the bridge link is open.
    bool logMuted() const { return _link.active(); }

    // The device's calm breath as a fine frame (FleetManager::calmFrame),
    // under the session's light between rounds without an avatar.
    using CalmFn = std::function<void(uint32_t now, fleet::RgbFine* px)>;
    void setCalmFn(CalmFn fn) { _calmFn = std::move(fn); }

    // Full frame while ownsLeds().
    void render(uint32_t now) {
        if (!_led) return;
        game::Rgb px[game::kLedCount];
        bool calm = false, look = false;
        game::renderParticipant(_participant, now, px, &calm, &look);
        fleet::RgbFine under[game::kLedCount];
        calm = calm && _calmFn;
        if (calm) _calmFn(now, under);
        brightness::Ladder ladders[game::kLightZones];
        zoneLadders(showLevel(), ladders);
        for (uint16_t i = 0; i < game::kLedCount; i++) {
            const game::Rgb& c = px[i];
            if (calm && c.r == 0 && c.g == 0 && c.b == 0) {
                fleet::RgbFine u = under[i];
                brightness::gainFine(u.r, u.g, u.b, game::ledGain(i));
                _led->setPixelFine(i, u.r, u.g, u.b);
            } else {
                uint16_t q[3];
                stagedFine(i, c, ladders, q);
                if (look && game::lightZone(i) == game::LightZone::Column)
                    _led->setPixelFine(i, q[0], q[1], q[2]);
                else
                    _led->setPixelHue(i, q[0], q[1], q[2]);
            }
        }
        _led->show();
    }

    enum class Overlay : uint8_t { None, Drawn, Ended };

    // Invite ring over the normal pattern. Ended: the caller re-applies the
    // light's config so the pattern repaints the ring.
    Overlay renderOverlay(uint32_t now) {
        if (!_led) return Overlay::None;
        game::Rgb ring[game::kRingCount];
        if (game::renderInviteOverlay(_participant, now, ring)) {
            brightness::Ladder ladders[game::kLightZones];
            zoneLadders(showLevel(), ladders);
            for (uint8_t i = 0; i < game::kRingCount; i++) {
                uint16_t q[3];
                stagedFine(game::kRingLeds[i], ring[i], ladders, q);
                _led->setPixelHue(game::kRingLeds[i], q[0], q[1], q[2]);
            }
            _led->show();
            _overlayOn = true;
            return Overlay::Drawn;
        }
        if (!_overlayOn) return Overlay::None;
        _overlayOn = false;
        return Overlay::Ended;
    }

   private:
    static constexpr const char* NVS_NS = "game";
    static constexpr const char* KEY_NUMBER = "num";
    static constexpr const char* KEY_SESSION = "sess";
    static constexpr const char* KEY_CHANNEL = "sch";
    static constexpr const char* KEY_NAMING = "named";
    static constexpr const char* KEY_PEOPLE = "people";
    static constexpr const char* KEY_TEACHER = "teacher";
    static constexpr const char* KEY_TEACHER_ROOM = "troom";
    static constexpr const char* KEY_ROOM_COLOR = "rcolor";

#if !ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
    // TinyUSB (S3 hub): through a send queue, see UsbCdcTx.h.
    struct SerialWriter : game::Link::Writer {
        int availableForWrite() override { return _tx.availableForWrite(); }
        void write(const char* d, size_t n) override { _tx.write(d, n); }
        void pump(bool, uint32_t) { _tx.pump(); }
        game::UsbCdcTx _tx;
    };
#elif ARDUINO_USB_MODE
    // USB Serial/JTAG (C5): its driver moves the send buffer into the USB
    // FIFO from an interrupt that write() and flush() arm, and the link
    // writes only into free room. While the link is open and the buffer has
    // had no room for a line for kKickMs, send what the FIFO holds and arm
    // that interrupt, once per kKickMs: the first step of HWCDC::flush(),
    // keeping what waits in the buffer.
    struct SerialWriter : game::Link::Writer {
        int availableForWrite() override { return Serial.availableForWrite(); }
        void write(const char* d, size_t n) override { Serial.write((const uint8_t*)d, n); }
        void pump(bool linkOpen, uint32_t now) {
            if (!linkOpen || Serial.availableForWrite() >= (int)game::kEventLineMax) {
                _fullSince = 0;
                return;
            }
            if (_fullSince == 0) {
                _fullSince = now | 1;
                return;
            }
            if (now - _fullSince < kKickMs) return;
            _fullSince = now | 1;
            portENTER_CRITICAL(&_kickMux);  // the USB interrupt runs on this core
            usb_serial_jtag_ll_txfifo_flush();
            usb_serial_jtag_ll_ena_intr_mask(USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY);
            portEXIT_CRITICAL(&_kickMux);
        }
        static constexpr uint32_t kKickMs = 1000;
        uint32_t _fullSince = 0;  // 0: room for a line
        portMUX_TYPE _kickMux = portMUX_INITIALIZER_UNLOCKED;
    };
#else
    struct SerialWriter : game::Link::Writer {
        int availableForWrite() override { return Serial.availableForWrite(); }
        void write(const char* d, size_t n) override { Serial.write((const uint8_t*)d, n); }
        void pump(bool, uint32_t) {}
    };
#endif

    // The bridge's events go to the link and to the hub's observer.
    struct ListenerTee : game::Bridge::Listener {
        game::Bridge::Listener* link = nullptr;
        game::Bridge::Listener* observer = nullptr;
        void onJoin(const game::Bridge::JoinInfo& j) override {
            link->onJoin(j);
            if (observer) observer->onJoin(j);
        }
        void onAdmitted(const game::ReqId& id, const uint8_t* mac, uint16_t n) override {
            link->onAdmitted(id, mac, n);
            if (observer) observer->onAdmitted(id, mac, n);
        }
        void onAdmitTimeout(const game::ReqId& id, const uint8_t* mac, uint16_t n) override {
            link->onAdmitTimeout(id, mac, n);
            if (observer) observer->onAdmitTimeout(id, mac, n);
        }
        void onSessionEnded(const game::ReqId& id) override {
            link->onSessionEnded(id);
            if (observer) observer->onSessionEnded(id);
        }
        void onTeacher(uint16_t n, const uint8_t* mac, uint8_t key, bool hold) override {
            link->onTeacher(n, mac, key, hold);
            if (observer) observer->onTeacher(n, mac, key, hold);
        }
        void onBye(uint16_t n, const uint8_t* mac, bool off) override {
            link->onBye(n, mac, off);
            if (observer) observer->onBye(n, mac, off);
        }
        void onHelp(uint16_t n, const uint8_t* mac, uint8_t seq) override {
            link->onHelp(n, mac, seq);
            if (observer) observer->onHelp(n, mac, seq);
        }
    };

    game::Participant _participant;
#ifdef BOARD_BUZZERBOARD
    game::GameSounds _sounds;
    bool _soundsOn = false;
    SoundFn _consoleSound;
#endif
    game::Bridge _bridge;
    game::Link _link;
    ListenerTee _tee;
    std::function<bool(const uint8_t* mac)> _hubJoin;
    CalmFn _calmFn;
#if defined(FEATURE_DISPLAY) && FEATURE_DISPLAY
    std::function<const char*()> _sessionRefusal;
    std::function<void(uint32_t)> _wallTime;
#endif
    game::RxRing _rx;        // all quiz frames, once in a session or bridging one
    game::RxRing _inviteRx;  // invites in normal operation
    SerialWriter _writer;
    SendFn _send;
    std::function<bool()> _upAcked;
    EnterQuietFn _enterQuiet;
    std::function<void()> _leaveQuiet;
    HealthFn _health;
    PowerFn _power;
    std::function<fleet::SettingsReport()> _settings;
    std::function<fleet::DiagReport()> _diag;
    LedDriver* _led = nullptr;
    uint8_t _mac[6] = {};
    bool _hasBuzzKey = false;
    bool _joinBlocked = false;
    bool _updating = false;
    bool _isBridge = false;
    bool _teacher = false;
    uint16_t _teacherRoom = 0;
    uint8_t _roomColor = game::room::kNone;
    bool _overlayOn = false;
    bool _hasImu = false;  // the board has the orientation sensor
    bool _imuOn = false;
    bool _imuFailed = false;
    bool _recording = false;  // the motion recording reads the sensor
    uint32_t _lagePollAt = 0;
    bool _motionWatch = false;
    fleet::MotionDetect _motion;
    uint16_t _motions = 0;
    fleet::RestDetect _restDetect;
    uint16_t _sessionChanges = 0;
    game::Participant::State _seenState = game::Participant::State::Normal;
    bool _seenRound = false;
    uint16_t _seenRoundId = 0;
    uint16_t _seenSeq = 0;
    game::Lage _lageRaw = game::Lage::Unknown;
    uint32_t _tiltReadMs = 0;
    game::Lage _lageLogged = game::Lage::Unknown;
    uint16_t _number = 0;
    uint16_t _storedSession = 0;
    uint8_t _storedChannel = 0;
    game::Participant::Naming _storedNaming = game::Participant::Naming::None;
    uint8_t _storedPeople = 1;
    bool _fwKnown = false;
    uint32_t _fw = 0;
    uint8_t _wantChannel = 0;  // the channel the session tuned last, 0 = none
    uint32_t _channelCheckMs = 0;
    bool _channelOff = false;

    static constexpr uint32_t kChannelCheckMs = 200;

    // Sensor on while in a session as participant (until leaving), or while
    // the fleet watches for movements, read every kLagePollMs. The
    // orientation counts only in the session.
    void _tickOrientation(uint32_t now) {
        if (!_hasImu || _imuFailed || _recording) return;
        bool session =
            _participant.inSession() && _participant.state() != game::Participant::State::Leaving;
        bool want = session || _motionWatch;
        if (want && !_imuOn) {
            _imuOn = fleet::Imu::orientationOn();
            if (!_imuOn) {
                _imuFailed = true;
                Logger::w(
                    "[game] orientation sensor does not answer, keys stay as hochkant, no "
                    "motion wake");
                return;
            }
            _motion.reset();
            _restDetect.reset();
        } else if (!want && _imuOn) {
            fleet::Imu::orientationOff();
            _imuOn = false;
            _restDetect.reset();
        }
        if (!_imuOn || now - _lagePollAt < game::kLagePollMs) return;
        _lagePollAt = now;
        float g[3];
        if (!fleet::Imu::readAccel(g)) return;
        if (_motion.feed(g, now)) _motions++;
        _restDetect.feed(g, now);
        if (!session) return;
        game::Lage raw = game::lageFromAccel(g[0], g[1], g[2]);
        if (raw != _lageRaw) {
            _lageRaw = raw;
            Logger::d("[game] tilt x %d y %d z %d mg: %s", (int)(g[0] * 1000), (int)(g[1] * 1000),
                      (int)(g[2] * 1000),
                      raw == game::Lage::Unknown ? "none" : game::lageName((uint8_t)raw));
        }
        _participant.onRawLage(raw, now);
    }

    // See sessionChanges(): the participant's state, or the round state the
    // bridge sent (a new round, or its stateSeq moved).
    void _tickChanges() {
        game::Participant::State st = _participant.state();
        const game::Participant::Round& r = _participant.round();
        if (st == _seenState && r.known == _seenRound && r.id == _seenRoundId && r.seq == _seenSeq)
            return;
        _seenState = st;
        _seenRound = r.known;
        _seenRoundId = r.id;
        _seenSeq = r.seq;
        _sessionChanges++;
    }

    // An open tilt round, or direct mode with tilt: the accelerometer every
    // kTiltReadMs, from the sensor the orientation detection already runs.
    void _tickTilt(uint32_t now) {
        if (!_imuOn || now - _tiltReadMs < game::kTiltReadMs) return;
        bool round = _participant.tiltOpen(now);
#ifdef BOARD_BUZZERBOARD
        bool direct = _participant.directTiltOn();
#else
        constexpr bool direct = false;
#endif
        if (!round && !direct) return;
        _tiltReadMs = now;
        float g[3];
        if (!fleet::Imu::readAccel(g)) return;
        if (round) _participant.onTilt(g[0], g[1], now);
#ifdef BOARD_BUZZERBOARD
        if (direct) _participant.onDirectTilt(g[0], g[1], g[2], now);
#endif
    }

    void _syncCanJoin() {
        _participant.setCanJoin(_hasBuzzKey && !_isBridge && !_joinBlocked && !_updating);
    }

    void _allocRx(uint8_t capacity) {
        if (!_rx.allocate(capacity)) Logger::e("[game] out of memory for the receive queue");
    }

    void _sendFrame(const uint8_t* d, size_t n) {
        if (_send) _send(d, n);
    }

    void _setChannel(uint8_t ch) {
        _wantChannel = ch;
        esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    }

    // While the session owns the radio, keep it on the channel the session
    // tuned last: end a WiFi connection still being set up when the session
    // took the radio (a device joining from a WiFi network, a gateway just out
    // of charging mode) and tune again.
    void _holdChannel(uint32_t now) {
        if (!_wantChannel || !radioQuiet() || now - _channelCheckMs < kChannelCheckMs) return;
        _channelCheckMs = now;
        uint8_t primary = 0;
        wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
        if (esp_wifi_get_channel(&primary, &second) != ESP_OK) return;
        if (primary == _wantChannel) {
            if (_channelOff) Logger::i("[game] radio back on ch %u", _wantChannel);
            _channelOff = false;
            return;
        }
        if (!_channelOff)
            Logger::w("[game] radio on ch %u, tuning to ch %u", primary, _wantChannel);
        _channelOff = true;
        esp_wifi_disconnect();
        esp_wifi_set_channel(_wantChannel, WIFI_SECOND_CHAN_NONE);
    }

   public:
    // Firmware build: the first 4 bytes of the running app image's SHA-256,
    // the same for every device flashed with the same binary.
    uint32_t fwBuild() { return _fwBuild(); }

   private:
    uint32_t _fwBuild() {
        if (!_fwKnown) {
            _fwKnown = true;
            uint8_t sha[32];
            const esp_partition_t* part = esp_ota_get_running_partition();
            if (part && esp_partition_get_sha256(part, sha) == ESP_OK)
                _fw = (uint32_t)sha[0] << 24 | (uint32_t)sha[1] << 16 | (uint32_t)sha[2] << 8 |
                      sha[3];
        }
        return _fw;
    }

    // Flash writes: only the number, the session entry and its naming
    // choice, only on change.
    void _storeNumber(uint16_t n) {
        if (n == _number) return;
        _number = n;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return;
        if (n == 0)
            p.remove(KEY_NUMBER);
        else
            p.putUShort(KEY_NUMBER, n);
        p.end();
    }

    // Buzzer teilen: the people at this buzzer in the session, only on
    // change; 1 removes it.
    void _storePeople(uint8_t n) {
        if (n == _storedPeople) return;
        _storedPeople = n;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return;
        if (n <= 1)
            p.remove(KEY_PEOPLE);
        else
            p.putUChar(KEY_PEOPLE, n);
        p.end();
    }

    // The session's naming choice, only on change; None removes it.
    void _storeNaming(game::Participant::Naming n) {
        if (n == _storedNaming) return;
        _storedNaming = n;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return;
        if (n == game::Participant::Naming::None)
            p.remove(KEY_NAMING);
        else
            p.putUChar(KEY_NAMING, (uint8_t)n);
        p.end();
    }

    void _storeSession(uint16_t session, uint8_t channel) {
        if (session == _storedSession && channel == _storedChannel) return;
        _storedSession = session;
        _storedChannel = channel;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return;
        if (session == 0) {
            p.remove(KEY_SESSION);
            p.remove(KEY_CHANNEL);
        } else {
            p.putUShort(KEY_SESSION, session);
            p.putUChar(KEY_CHANNEL, channel);
        }
        p.end();
    }
};
