#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_wifi.h>
#include <mbedtls/platform.h>
#include <soc/soc_caps.h>
#if CONFIG_SPIRAM
#include <esp_private/esp_psram_mspi.h>
#endif

#include <new>

#include "actions/ActionExecutor.h"
#include "automations/AutomationManager.h"
#include "battery/BatteryMonitor.h"
#include "buttons/ButtonManager.h"
#ifdef BOARD_BUZZERBOARD
#include "buttons/HallKeys.h"
#endif
#include "config/BoardProfile.h"
#include "config/Config.h"
#include "config/HostName.h"
#include "events/EventLog.h"
#include "lamp/Lamp.h"
#include "led/LampDriver.h"
#include "led/Ws2801Driver.h"
#include "led/Ws2812bDriver.h"
#include "logging/Crash.h"
#include "logging/Logger.h"
#include "mesh/ChannelManager.h"
#include "mesh/HubWifi.h"
#include "mesh/MeshManager.h"
#include "mesh/SoftAp.h"
#include "mesh/WifiElection.h"
#include "mqtt/MqttManager.h"
#include "patterns/PatternRunner.h"
#include "power/PowerManager.h"
#include "scenes/SceneSyncManager.h"
#include "sound/Es8311Driver.h"
#include "sound/PlaylistManager.h"
#include "sound/PlaylistSyncManager.h"
#include "storage/SdCardManager.h"
#include "timesync/TimeSync.h"
#include "version.h"
#include "web/WebServer.h"

#ifndef FEATURE_GAME
#error "set FEATURE_GAME to 0 or 1 in the env's build_flags (platformio.ini)"
#endif
#if FEATURE_GAME
#include "core/CoreManager.h"
#include "fleet/DeepSleep.h"
#include "fleet/FleetManager.h"
#include "fleet/WifiStore.h"
#include "game/GameManager.h"
#include "mesh/MeshLink.h"
#include "mesh/MeshRoute.h"
#include "mesh/MeshTestRender.h"
#include "update/Trial.h"
#ifdef BOARD_BUZZERBOARD
#include "sound/SoundPlayer.h"
#include "vibration/DriverStandby.h"
#include "vibration/VibrationPlayer.h"
#endif
#endif
#ifndef FEATURE_DISPLAY
#define FEATURE_DISPLAY 0
#endif
#if FEATURE_DISPLAY
#if !FEATURE_GAME
#error "FEATURE_DISPLAY needs FEATURE_GAME=1"
#endif
#include "display/HubAside.h"
#include "display/HubDate.h"
#include "display/HubDevices.h"
#include "display/HubDiag.h"
#include "display/HubFactory.h"
#include "display/HubGame.h"
#include "display/HubGroups.h"
#include "display/HubKnown.h"
#include "display/HubLink.h"
#include "display/HubLog.h"
#include "display/HubLook.h"
#include "display/HubName.h"
#include "display/HubQuiz.h"
#include "display/HubSync.h"
#include "display/HubTechLog.h"
#include "display/HubTrace.h"
#include "display/HubUi.h"
#include "display/HubUpdateJob.h"
#include "display/HubView.h"
#include "display/HubWipe.h"
#include "display/HubWlanJob.h"
#include "update/SdUpdate.h"
static display::HubUi hubUi;
static display::HubView hubView;
static display::HubDevices hubDevices;
static display::HubGame hubGame;
static display::HubSync* hubSync = nullptr;         // makeLarge(); several hubs
static display::HubQuiz* hubQuiz = nullptr;         // makeLarge()
static display::HubMeet* hubMeet = nullptr;         // makeLarge(); Kennenlernfragen
static display::HubLog* hubLog = nullptr;           // makeLarge()
static display::HubLogBook* hubLogBook = nullptr;   // makeLarge()
static display::HubRounds* hubRounds = nullptr;     // makeLarge()
static display::HubEnd* hubEnd = nullptr;           // makeLarge()
static display::HubAside* hubAside = nullptr;       // makeLarge(); without a session
static display::HubGroups* hubGroups = nullptr;     // makeLarge()
static display::HubLink* hubLink = nullptr;         // makeLarge()
static display::HubLook* hubLook = nullptr;         // makeLarge()
static display::HubWlanJob* hubWlan = nullptr;      // makeLarge(); the sheet WLAN
static display::HubUpdateJob* hubUpdate = nullptr;  // makeLarge(); updates for the kit
static meshnet::LinkChain hubLinkChain;             // hub, then fleet and mesh
static uint32_t hubSessionAt = 0;
static uint16_t hubSessionId = 0;
static uint16_t hubLookGen = 0xFFFF;  // look whose figures the game has

// The technical log on the SD card (docs/techlog.md), makeLarge().
static display::HubTechLog* hubTechLog = nullptr;
// Zurücksetzen, makeLarge().
using HubWipe = display::HubWipe<fs::FS>;
static HubWipe* hubWipe = nullptr;
static uint32_t hubFactoryAt = 0;                // Werkseinstellung: the restart, 0 = none
static constexpr uint32_t kHubFactoryMs = 2500;  // the screen says so for this long
static constexpr uint32_t kHubWipeSliceMs = 15;  // of a loop for the job's steps
// The buzzers' event memory as they send it (docs/techlog.md), makeLarge().
static display::HubTrace* hubTrace = nullptr;
// The buzzers this hub had in reach (NVS "hub"/"known"), makeLarge().
static display::HubKnown* hubKnown = nullptr;
// The buzzers of other hubs that look for a new one, for the screen, makeLarge().
static display::HubMoveView* hubMoves = nullptr;
static uint32_t hubKnownAt = 0;                    // the list changed, 0 = stored
static constexpr uint32_t kHubKnownMs = 10000;     // stored this long after a change
static timesync::Source hubClockFrom{};            // the source the clock chip was set from
static uint32_t hubClockAt = 0;                    // and when
static constexpr uint32_t kHubClockMs = 86400000;  // set again once a day
// Diagnose speichern, makeLarge().
using HubDiag = display::HubDiag<fs::FS>;
static HubDiag* hubDiag = nullptr;
static display::diag::Crash* hubCrash = nullptr;  // the last panic of the hub, null = none
#endif
#if FEATURE_GAME
// The last panic over the restart (src/logging/Crash.h).
RTC_NOINIT_ATTR crash::Record crash::last;
#endif
#include "storage/UsbDrive.h"
#if FEATURE_USB_DRIVE
#if !FEATURE_DISPLAY
#error "FEATURE_USB_DRIVE needs FEATURE_DISPLAY=1 (the hub board reports USB power)"
#endif
static UsbDrive usbDrive;
#endif

static Ws2812bDriver _ws2812bPool[MAX_LIGHTS];
static Ws2801Driver _ws2801Pool[MAX_LIGHTS];
static LampDriver _lampPool[MAX_LIGHTS];
static LedDriver* _leds[MAX_LIGHTS] = {};
static PatternRunner _runners[MAX_LIGHTS];
static Es8311Driver _sound;
static SdCardManager _sdCard;
static MeshManager mesh;
static ChannelManager channelMgr;
static WifiElection wifiElection;
static BatteryWebServer webServer;
static MqttManager mqtt;

// The large managers below are made at the start of setup(): PSRAM joins
// the heap in initArduino(), after the global constructors, and these go
// there on boards with PSRAM, which keeps internal RAM for WiFi and TLS.
// Elsewhere they go on the heap, out of the ESP32's (esp32dev) static DRAM
// segment. The memory is zeroed first, as for a static object.
template <typename T>
static T* makeLarge() {
    void* p = nullptr;
#if CONFIG_SPIRAM
    if (psramFound()) p = heap_caps_calloc(1, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
    if (!p) p = calloc(1, sizeof(T));
    if (!p) abort();
    return new (p) T();
}

static SceneSyncManager* sceneSync = nullptr;
static PlaylistSyncManager* playlistSync = nullptr;
static ActionExecutor actionExecutor;
static ButtonManager buttonManager;
#ifdef BOARD_BUZZERBOARD
// The shoulder keys L1/L2 of Buzzerboard rev 2 (docs/hall-keys.md); no
// sensor on rev 1.
static HallKeys hallKeys;
#endif
static AutomationManager automationManager;
static EventLog* eventLog = nullptr;
static BatteryMonitor battery;
static PowerManager power;
#if FEATURE_GAME
// Heap-allocated once at startup to keep it out of the ESP32's (esp32dev)
// static DRAM segment.
static GameManager& gameSession = *new GameManager();
static FleetManager fleetManager;
#ifdef BOARD_BUZZERBOARD
// The piezo of Buzzerboard rev 2 (docs/sound.md); silent on every other board.
static sound::SoundPlayer soundPlayer;
// The vibration motor of Buzzerboard rev 2 (docs/vibration.md); still on
// every other board.
static vibration::VibrationPlayer vibrationPlayer;
// VSYS for the motor voltage (VibrationDriver.h): the charger's last
// reading from the past 10 s, 0 without one.
static uint16_t vsysForVibration() {
    if (power.adcAgeMs() > 10000) return 0;
    uint16_t mv = power.adc().vsysMv;
    return mv >= 2500 && mv <= 5500 ? mv : 0;
}
#endif
// Multi-hop forwarding, transmit power and the mesh test (src/mesh/MeshRoute.h).
static meshnet::Router* meshRouter = nullptr;  // makeLarge()
static meshnet::MeshLink meshLink;
static meshnet::LinkChain linkChain;
// Core frames, the network key and pairing (src/core/, docs/protocol.md).
static core::Manager* coreManager = nullptr;  // makeLarge()
static fleet::WifiStore wifiStore;            // the WiFi list from the hub
static meshnet::LinkChain coreLinkChain;      // core, then mesh
static LedDriver* meshTestLed = nullptr;      // the Buzzerboard's game::kLedCount LEDs
static bool meshTestShown = false;
#endif
static bool _otaActive = false;
#if FEATURE_GAME
static constexpr uint32_t HUB_SEEK_TICK_MS = 10;
static uint32_t _lastHubSeekMs = 0;
#if FEATURE_DISPLAY
// The hub's WiFi in the background (src/mesh/HubWifi.h).
static hubwifi::Retry hubWifi;
#endif
#endif

// Last-published battery reading, so mqtt/mesh-telemetry pushes only fire on
// an actual change instead of every slow tick.
static bool _lastBatteryPresent = false;
static uint8_t _lastBatteryPercent = 0xFF;
static BatteryMonitor::State _lastBatteryState = BatteryMonitor::State::OnBattery;

// Caps how often patterns recompute and push to the LED driver. Well above what
// any strip or human eye needs, but far below the unthrottled main-loop rate —
// getPhase()/snapPhase() are time-based, so skipping ticks doesn't affect them.
static constexpr uint32_t PATTERN_TICK_INTERVAL_MS = 1000 / 60;
static uint32_t _lastPatternTickMs = 0;
#if FEATURE_GAME
// A detected Buzzerboard outside a game session ticks its pattern and the
// fleet displays at 100 Hz instead, so their dithered fades (led/Dither.h)
// glide (owner, 2026-11-10). A frame of its 34 or 36 LEDs takes about 1 ms on the
// wire, and the RMT transfer waits without spinning. A session, participant
// or bridge, and standby (LEDs off) stay at PATTERN_TICK_INTERVAL_MS.
static constexpr uint32_t FLEET_TICK_INTERVAL_MS = 10;
#endif

// Caps how often the background subsystems below (OTA polling, web server
// housekeeping, mesh, wifi election, time sync, MQTT, buttons, scene sync)
// are ticked. Unthrottled, loop() spins as fast as the CPU allows and calls
// all of them — GPIO reads, socket polls, WiFi.status() — on every single
// pass. 5 ms (200 Hz) comfortably oversamples the tightest consumers: button
// debounce (30 ms, see ButtonManager::DEBOUNCE_MS) and scene-sync's chunk
// pacing (20 ms, see SYNC_CHUNK_SEND_INTERVAL_MS); every other subsystem's
// own internal timers run in the hundreds/thousands of ms. A live OTA
// transfer bypasses this for ArduinoOTA.handle() so flashing stays full-speed.
static constexpr uint32_t BACKGROUND_TICK_INTERVAL_MS = 5;
static uint32_t _lastBackgroundTickMs = 0;

// Second, slower tier for the subsystems whose own timers are all in the
// hundreds-of-ms-to-seconds range: mesh's tightest is a 500 ms proximity
// ping, wifi election's tightest is a 100 ms pre-connect delay, channel scan
// dwells 7-10 s, MQTT's keepalive is 30 s. 20 Hz oversamples all of them with
// room to spare. Buttons and scene sync stay on the faster tier above since
// their own timers (30 ms debounce, 20 ms chunk pacing) can't tolerate this.
static constexpr uint32_t SLOW_TICK_INTERVAL_MS = 50;
static uint32_t _lastSlowTickMs = 0;

// Tracks the last-rendered firmware-update status so the progress fill is
// only redrawn when it actually changes, not on every loop() iteration.
static Updater::State _lastUpdateState = Updater::State::Idle;
static int _lastUpdateProgress = -1;
static bool _startupUpdateCheckPending = false;

#if FEATURE_DISPLAY
// Firmware file on the hub's SD card (src/update/SdUpdate.h): at boot, and on
// the S3 hub when the computer gives the card back. Not while this hub runs a
// game session; the file waits for the next boot or the next time.
static void installFromSdCard() {
    if (gameSession.isBridge() && gameSession.bridge().active()) {
        Logger::i("[upd] game session running, SD card not checked for an update");
        return;
    }
    sdupdate::installFromCard(_sdCard, [](int percent) { hubUi.showSdUpdate(percent); });
}

// PWR held through the hub's countdown (HubCmd PowerOff, #597): the SD card
// comes off first, then the AXP2101 switches the board off.
static void hubPowerOff() {
    Logger::i("[hub] switching off");
    hubTechLog->flush(millis());
    hubUi.lockLook();  // the UI task leaves the card alone
    _sdCard.end();
    hubUi.powerOff();
    Logger::e("[hub] did not switch off");
    _sdCard.remount();
    hubUi.unlockLook();
}

// Zurücksetzen (owner, 2026-12-12) deletes: no session starts, no other
// command runs and the technical log waits until it is done.
static bool hubResetting() {
    return hubFactoryAt || (hubWipe->busy() && hubWipe->level() != display::HubReset::None);
}

// HubCmd Reset: outside a session, on the main hub (HubSync::allowed).
static void hubResetStart(display::HubReset level, uint32_t now) {
    if (hubView.session || hubResetting() || level > display::HubReset::Factory) return;
    // The settings go without a card as well; a card in the laptop comes back
    // first, its logs would stay.
    if (level == display::HubReset::Factory && !_sdCard.mounted()) {
        hubWipe->clear();
        hubFactoryAt = (now + kHubFactoryMs) | 1;
        return;
    }
    if (_sdCard.privateLost()) return hubWipe->refuse(level);
    if (!hubWipe->start(_sdCard.publicFs(), _sdCard.privateFs(), level)) return hubWipe->clear();
    if (level != display::HubReset::None) {
        Logger::i("[reset] level %u starts", (unsigned)level);
        hubDiag->stop();  // its file goes too
    }
}

// Every loop: the job's next steps, then what the hub knows of the card anew.
static void hubResetTick(uint32_t now) {
    if (hubFactoryAt && (int32_t)(now - hubFactoryAt) >= 0) {
        hubUi.lockLook();
        _sdCard.end();
        display::hubFactoryReset();
    }
    if (!hubWipe->busy()) return;
    // A count alone gives way to a session; a deletion keeps it from starting.
    if (!_sdCard.present() || (hubView.session && !hubResetting())) return hubWipe->stop();
    const uint32_t t0 = millis();
    while (hubWipe->step())
        if (millis() - t0 >= kHubWipeSliceMs) return;
    const display::HubReset level = hubWipe->level();
    if (level == display::HubReset::None) return;
    const bool ok = hubWipe->state() == HubWipe::State::Done;
    Logger::i("[reset] level %u %s, %u of %u", (unsigned)level, ok ? "done" : "NOT complete",
              hubWipe->done(), hubWipe->total());
    hubTechLog->clear();
    _sdCard.lookForLogs();
    // The groups, the played lists and the quiz read the card again.
    hubGroups->reload();
    if (ok && level == display::HubReset::Factory) hubFactoryAt = (now + kHubFactoryMs) | 1;
}

static void hubResetView(display::HubView& v) {
    using S = display::HubView::ResetState;
    v.reset = hubFactoryAt ? display::HubReset::Factory : hubWipe->level();
    v.resetState = hubFactoryAt ? S::Restart : (S)hubWipe->state();
    v.resetDone = hubWipe->done();
    v.resetTotal = hubWipe->total();
    v.stock = hubWipe->stock();
}

// ── The hub in a lent kit (docs/hub.md) ──────────────────────────────────────

// The buzzers in reach, remembered over a restart.
static void hubKnownTick(display::HubView& v, uint32_t now) {
    using S = display::HubDev::State;
    bool any = false;
    for (uint8_t i = 0; i < v.devCount; i++) {
        const display::HubDev& d = v.dev[i];
        const uint8_t board = d.ident.board == caps::kBoardBuzzerRev1   ? display::HubKnown::kRev1
                              : d.ident.board == caps::kBoardBuzzerRev2 ? display::HubKnown::kRev2
                                                                        : 0;
        if (d.state == S::Gone || d.state == S::Away || d.state == S::Elsewhere) continue;
        any = true;
        if (d.reported && !board) continue;  // another kind of device
        if (hubKnown->here(d.mac, board)) hubKnownAt = now | 1;
    }
    v.known = hubKnown->count();
    v.knownBoards = hubKnown->boards();
    v.searching = !any && now < display::hubknown::kSearchMs;
    if (!hubKnownAt || (int32_t)(now - hubKnownAt) < (int32_t)kHubKnownMs) return;
    hubKnownAt = 0;
    Preferences p;
    if (!p.begin("hub", false)) return;
    p.putBytes("known", hubKnown->data(), hubKnown->bytes());
    p.end();
}

// Buzzer eines anderen Hubs: the beacon calls them while the presenter has the
// sheet open, and those that ask go to the screen.
static void hubMovesTick(display::HubView& v) {
    using From = core::move::Hub::State;
    using To = display::HubMoveDev::State;
    coreManager->moveListen(hubUi.takesBuzzers() && !v.session);
    hubMoves->clear();
    const core::move::Hub& hub = coreManager->moves();
    for (uint8_t i = 0; i < core::move::kMax; i++) {
        const core::move::Hub::Entry& e = hub.at(i);
        if (e.state == From::Free) continue;
        display::HubMoveDev d = {};
        memcpy(d.mac, e.mac, sizeof(d.mac));
        d.state = e.state == From::Taking   ? To::Taking
                  : e.state == From::Done   ? To::Done
                  : e.state == From::Failed ? To::Failed
                                            : To::Asks;
        d.nr = display::HubDevices::readName(e.name, d.name, sizeof(d.name));
        hubMoves->add(d);
    }
    v.move = hubMoves;
}

// Netz verlassen: it follows another hub from now on.
static void hubKnownLeaves(const uint8_t* mac, uint32_t now) {
    if (hubKnown->leave(mac)) hubKnownAt = now | 1;
}

// A date from the laptop or by hand: the clock chip takes it at the next
// tick.
static void hubClockSet(uint32_t epoch, timesync::Source from) {
    const time_t before = time(nullptr);
    const bool same = TimeSync::source() == from && llabs((long long)before - epoch) < 5;
    if (!TimeSync::setClock(epoch, from) || same) return;
    hubClockFrom = timesync::Source::None;
    Logger::i("[clock] set %s", from == timesync::Source::Hand ? "by hand" : "from the laptop");
}

// The clock chip follows every better source, and once a day.
static void hubClockTick(uint32_t now) {
    const timesync::Source s = TimeSync::source();
    if (s <= timesync::Source::Chip || (s == hubClockFrom && now - hubClockAt < kHubClockMs))
        return;
    hubClockFrom = s;
    hubClockAt = now;
    if (hubUi.setClock((uint32_t)time(nullptr))) Logger::i("[clock] chip set");
}

// The last panic stays in NVS for Diagnose speichern: the technical log's
// row of it can be older than the days the file takes.
static void hubKeepCrash() {
    static constexpr const char* kKey = "crash";
    using Crash = display::diag::Crash;
    static_assert(Crash::kDepth == crash::Record::kDepth);
    Preferences p;
    if (!p.begin("hubdiag", false)) return;
    const crash::Record* r = crash::take();
    if (r || p.getBytesLength(kKey) == sizeof(Crash)) hubCrash = makeLarge<Crash>();
    if (r) {
        struct tm tm;
        if (TimeSync::getLocalTime(tm))
            strftime(hubCrash->when, sizeof(hubCrash->when), "%Y-%m-%d %H:%M", &tm);
        fwver::format(caps::own().fw, hubCrash->fw, sizeof(hubCrash->fw));
        strlcpy(hubCrash->reason, r->reason, sizeof(hubCrash->reason));
        hubCrash->core = r->core;
        hubCrash->pc = r->pc;
        hubCrash->depth = r->depth;
        memcpy(hubCrash->bt, r->bt, sizeof(hubCrash->bt));
        p.putBytes(kKey, hubCrash, sizeof(Crash));
    } else if (hubCrash) {
        p.getBytes(kKey, hubCrash, sizeof(Crash));
    }
    p.end();
}

// HubDiag::PartFn: the hub, its devices, then an event memory per part.
static bool hubDiagPart(uint8_t part, display::diag::Sink& out) {
    const uint32_t now = millis();
    if (part == 0) {
        display::diag::Facts f;
        struct tm tm;
        if (TimeSync::getLocalTime(tm)) strftime(f.when, sizeof(f.when), "%Y-%m-%d %H:%M:%S", &tm);
        static const char* const kClock[] = {"ohne Zeit", "Uhr-Chip",        "vom Laptop",
                                             "von Hand",  "von einem Gerät", "aus dem WLAN"};
        f.clock = kClock[(uint8_t)TimeSync::source()];
        f.zone = Config::get().timezone;
        fwver::format(caps::own().fw, f.fw, sizeof(f.fw));
        f.board = caps::boardName(caps::own().board);
        esp_read_mac(f.mac, ESP_MAC_WIFI_STA);
        f.uptimeS = now / 1000;
        f.resetReason = (uint8_t)esp_reset_reason();
        f.heapKb = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
        f.heapLowKb = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024;
        f.psramKb = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
        f.battery = hubUi.ownBattery();
        f.cardMb = (uint32_t)(_sdCard.totalBytes() >> 20);
        f.cardFreeMb = (uint32_t)((_sdCard.totalBytes() - _sdCard.usedBytes()) >> 20);
        f.cardSplit = _sdCard.privateFs() != nullptr;
        f.brightness = hubUi.brightness();
        f.landscape = hubUi.landscape();
        f.wlanCount = Config::wifiCount();
        f.autoUpdate = fleetManager.autoUpdateOn();
        f.crash = hubCrash;
        display::diag::hubPart(hubView, f, out);
        return true;
    }
    if (part == 1) {
        display::diag::devicesPart(hubView, out);
        return true;
    }
    if (!hubTrace || part - 2 >= display::HubTrace::kAnswers) return false;
    if (const display::HubTrace::Answer* a = hubTrace->answer(part - 2))
        display::diag::tracePart(*a, now, out);
    return true;
}

// Buzzers without a session (docs/room-games.md). NVS "hubaside": which are
// Feedback-Buzzers and their counts as last read.
static void hubAsideBegin() {
    static constexpr const char* kNvs = "hubaside";
    display::HubAside::Io io;
    io.send = [](const uint8_t* d, size_t n) { fleetManager.sendAside(d, n); };
    io.save = [](uint32_t start, const uint16_t counts[3], uint8_t colors) {
        return hubLog->feedback(start, counts, colors);
    };
    io.store = [](const display::HubAside::Store& s) {
        Preferences p;
        if (!p.begin(kNvs, false)) return;
        p.putBytes("s", &s, sizeof(s));
        p.end();
    };
    io.clock = []() -> uint32_t {
        struct tm t;
        return TimeSync::getLocalTime(t) ? (uint32_t)time(nullptr) : 0;
    };
    io.rnd = [](uint32_t lo, uint32_t hi) { return lo + esp_random() % (hi - lo + 1); };
    display::HubAside::Store s;
    Preferences p;
    bool stored = false;
    if (p.begin(kNvs, true)) {
        stored = p.getBytesLength("s") == sizeof(s) && p.getBytes("s", &s, sizeof(s)) == sizeof(s);
        p.end();
    }
    hubAside = makeLarge<display::HubAside>();
    hubAside->begin(io, stored ? &s : nullptr, millis());
    fleetManager.setAsideListener(
        [](const fleet::FleetAsideUpMsg& m, uint32_t now) { hubAside->onFrame(m, now); });
}

// HubCmd DiagSave: outside a session, the firmware has the card.
static void hubDiagStart(uint32_t now) {
    if (hubView.session || hubDiag->busy() || !_sdCard.present()) return;
    hubTechLog->flush(now);
    fs::FS* priv = _sdCard.privateFs();
    if (hubDiag->start(_sdCard.publicFs(), priv ? priv : _sdCard.publicFs(), hubDiagPart))
        Logger::i("[diag] writing %s", display::store::kDiagnosis);
}
static void hubDiagTick() {
    if (!hubDiag->busy()) return;
    if (!_sdCard.present()) return hubDiag->stop();
    const uint32_t t0 = millis();
    while (hubDiag->step())
        if (millis() - t0 >= kHubWipeSliceMs) return;
    Logger::i("[diag] %s", hubDiag->state() == HubDiag::State::Done ? "written" : "NOT written");
}
#endif

// Reassembly buffer for incoming config push chunks
static String _cfgSyncBuf;
static uint16_t _cfgSyncExpected = 0;

static void serialSink(LogLevel level, const char* msg) {
#if FEATURE_GAME
    if (gameSession.logMuted()) return;  // the NDJSON link owns the port
#endif
    const char* p = level == LogLevel::ERROR     ? "[E]"
                    : level == LogLevel::WARN    ? "[W]"
                    : level == LogLevel::INFO    ? "[I]"
                    : level == LogLevel::VERBOSE ? "[V]"
                                                 : "[D]";
    Serial.printf("%s %s\n", p, msg);
}

// ── Light / group helpers ─────────────────────────────────────────────────────

// Substitutes a light's own brightness override (local to this device, not
// mesh-synced) for its group's brightness, when enabled. Every path that
// applies a group's LightConfig to a light's runner must go through this so
// the override survives group brightness changes, mesh syncs, and reboots.
static LightConfig withBrightnessOverride(const LightConfig& cfg, const LightHardwareConfig& l) {
    if (!l.brightnessOverrideEnabled) return cfg;
    LightConfig c = cfg;
    c.brightness = l.brightnessOverride;
    return c;
}

// PowerManager blanked the LEDs (setOnLedBlank).
static bool _ledsBlanked = false;
#if FEATURE_GAME
// The fleet's dimmed mode (src/fleet/FleetConfig.h kDimMs).
static bool _ledsDimmed = false;
#endif

// A light's hardware brightness clamp (LightHardwareConfig::brightnessLimit/
// brightnessScale): 0 while PowerManager blanks the LEDs, the limit at most
// fleet::kSaveLevel while the device saves power (op save) and
// fleet::kDimLevel in the dimmed mode.
static void applyLedClamp(uint8_t i) {
    if (i >= MAX_LIGHTS || !_leds[i]) return;
    if (_ledsBlanked) {
        _leds[i]->setBrightnessClamp(0, 0);
        return;
    }
    const LightHardwareConfig& l = Config::get().lights[i];
    uint8_t limit = l.brightnessLimit;
#if FEATURE_GAME
    if (fleetManager.saveLevel() && limit > fleet::kSaveLevel) limit = fleet::kSaveLevel;
    if (_ledsDimmed && limit > fleet::kDimLevel) limit = fleet::kDimLevel;
#endif
    _leds[i]->setBrightnessClamp(limit, l.brightnessScale);
}

// Apply each light's group config to its runner
static void applyAllLights() {
    Config::forEachLight([](uint8_t i, LightHardwareConfig& l) {
        if (!_leds[i]) return;
        auto* g = Config::group(l.groupId);
        if (g) _runners[i].applyConfig(withBrightnessOverride(g->light, l));
    });
}

// Pushes mesh peers over the dashboard WebSocket.
static void publishTelemetry() { webServer.pushPeers(); }

// Broadcasts a GroupConfig change over mesh and republishes its MQTT state —
// or, for a tombstone (g.exists == false, i.e. this group was just deleted),
// clears its retained MQTT topics instead of trying to publish content for
// a group Config no longer has.
static void publishGroupSync(const GroupConfig& g) {
    mesh.broadcastGroupSync(g);
    if (g.exists)
        mqtt.publishGroupState(g.id);
    else
        mqtt.clearGroupRetained(g.id);
}

// ── Audio volume ─────────────────────────────────────────────────────────────
// Recomputes this device's sound output's effective volume (own override if
// enabled, else its audio group's shared volume — see
// Config::effectiveSoundVolume) and applies it live. Call after anything that
// could change the outcome: this device's own override/value, its group
// membership, or that group's shared volume.
static void applyEffectiveVolume() {
    Config::forEachSound(
        [](uint8_t, SoundHardwareConfig& s) { _sound.setVolume(Config::effectiveSoundVolume(s)); });
}

// ── Audio playback triggers ─────────────────────────────────────────────────
// Fixed lead time given to every scheduled PlayAudio trigger — see
// PlayAudioMsg's contract in MeshTypes.h. Generous enough to absorb SD-card
// open/parse latency plus ESP-NOW broadcast jitter on every participating
// device; devices that still can't finish preparing in time skip playback
// entirely rather than starting late (see Es8311Driver::_runPlayback).
static constexpr uint16_t AUDIO_PLAY_START_DELAY_MS = 400;

// True if this device has a sound output assigned to audioGroupId — the same
// membership test both the local-trigger path and the mesh receive path use,
// so a device outside the target group is never affected either way.
static bool isAudioGroupMember(uint8_t audioGroupId) {
    bool member = false;
    Config::forEachSound([&](uint8_t, SoundHardwareConfig& s) {
        if (s.audioGroupId == audioGroupId) member = true;
    });
    return member;
}

// Applies an already-built PlayAudioMsg on this device only if it's a member
// of the target group — used both for the originating device (which doesn't
// get its own ESP-NOW broadcast echoed back, so must apply locally too, same
// as applyAndPropagateLightConfig does for light edits) and for mesh.setOnPlayAudio.
static void applyPlayAudioLocally(const PlayAudioMsg& msg) {
    if (!isAudioGroupMember(msg.audioGroupId)) return;
    if (msg.isPlaylist) {
        String files[PlaylistManager::MAX_FILES_PER_PLAYLIST];
        bool loop = false;
        uint8_t count = PlaylistManager::readFiles(msg.id, files,
                                                   PlaylistManager::MAX_FILES_PER_PLAYLIST, loop);
        if (count == 0) {
            Logger::i("[audio] playlist %s unknown/empty locally — not participating", msg.id);
            return;
        }
        _sound.scheduleFiles(files, count, loop, msg.startDelayMs);
    } else {
        String file = msg.filename;
        _sound.scheduleFiles(&file, 1, msg.loop != 0, msg.startDelayMs);
    }
}

static void applyStopAudioLocally(uint8_t audioGroupId) {
    if (!isAudioGroupMember(audioGroupId)) return;
    _sound.stop();
}

// Starts synchronized playback of a single SD-card file across every device
// in audioGroupId (see PlayAudioMsg). Applies locally first (ESP-NOW
// broadcast never loops back to the sender), then broadcasts.
static void triggerPlaySingleFile(uint8_t audioGroupId, const char* filename, bool loop) {
    PlayAudioMsg msg{};
    msg.type = MsgType::PlayAudio;
    msg.audioGroupId = audioGroupId;
    msg.isPlaylist = 0;
    msg.loop = loop ? 1 : 0;
    msg.startDelayMs = AUDIO_PLAY_START_DELAY_MS;
    msg.id[0] = '\0';
    strlcpy(msg.filename, filename, AUDIO_FILENAME_LEN);
    applyPlayAudioLocally(msg);
    mesh.broadcastPlayAudio(msg);
}

// Starts synchronized playback of a saved playlist (its own stored loop flag
// applies — see PlaylistManager) across every device in audioGroupId.
static void triggerPlayPlaylist(uint8_t audioGroupId, const char* playlistId) {
    PlayAudioMsg msg{};
    msg.type = MsgType::PlayAudio;
    msg.audioGroupId = audioGroupId;
    msg.isPlaylist = 1;
    msg.loop = 0;  // ignored for playlists — the playlist's own loop flag wins
    msg.startDelayMs = AUDIO_PLAY_START_DELAY_MS;
    msg.filename[0] = '\0';
    strlcpy(msg.id, playlistId, PLAYLIST_ID_LEN);
    applyPlayAudioLocally(msg);
    mesh.broadcastPlayAudio(msg);
}

static void triggerStopAudio(uint8_t audioGroupId) {
    applyStopAudioLocally(audioGroupId);
    mesh.broadcastStopAudio(audioGroupId);
}

// Re-applies a single light's effective config — its (possibly just
// reassigned) group's config, with its own brightness override layered on
// top if enabled — to its runner and pushes state to the dashboard. Used
// after a light's own brightnessOverride(Enabled) or groupId changes via
// MQTT; group config itself is unaffected, so this doesn't go through
// applyAndPropagateLightConfig/mesh broadcast.
static void applyLightBrightnessOverride(uint8_t lightIndex) {
    if (lightIndex >= MAX_LIGHTS || !_leds[lightIndex]) return;
    auto& l = Config::get().lights[lightIndex];
    GroupConfig* g = Config::group(l.groupId);
    if (!g) return;
    _runners[lightIndex].applyConfig(withBrightnessOverride(g->light, l));
    mqtt.publishLightOverride(lightIndex);
    publishTelemetry();
}

// Applies a new LightConfig to a group and propagates it everywhere: local
// runners, Config save, mesh broadcast, MQTT state. Shared by every trigger
// source (MQTT command, web API, inbound mesh sync) so the sequence — and the
// seq-based staleness check — stays consistent regardless of where the change
// originated.
//
// bumpRevision must be true for genuinely local-origin edits (MQTT/web/button)
// so the edit can win GroupConfig's mesh-wide revision merge (see
// Config::applyGroupSync) on other peers. It must be false for edits arriving
// via the mesh's own LightConfig relay (mesh.setOnLightConfig below) — those
// are just re-applying a peer's already-attributed edit, and bumping here
// would incorrectly re-attribute it to this device and inflate the revision
// on every relay hop.
static void applyAndPropagateLightConfig(uint8_t groupId, const LightConfig& cfg,
                                         bool bumpRevision) {
    GroupConfig* g = Config::group(groupId);
    if (!g) {
        Logger::w("[cfg] light config for unknown group %u — ignored", groupId);
        return;
    }
    if (cfg.seq < g->light.seq) return;  // stale relative to what we already have

    g->light = cfg;
    if (bumpRevision) Config::bumpGroupRevision(*g);
    Config::save();

    Config::forEachLight([&](uint8_t i, LightHardwareConfig& l) {
        if (l.groupId == groupId && _leds[i])
            _runners[i].applyConfig(withBrightnessOverride(cfg, l));
    });

    mesh.broadcastLightConfig(groupId, cfg);
    publishGroupSync(*g);
}

static bool hasWifiPolicyOrigin() {
    for (uint8_t b : Config::get().wifiPolicyOriginMac)
        if (b != 0) return true;
    return false;
}

static MeshManager::MeshPolicyState currentWifiPolicyState() {
    MeshManager::MeshPolicyState state;
    state.singleClientMode = Config::get().wifiSingleClientMode;
    state.revision = Config::get().wifiPolicyRevision;
    memcpy(state.originMac, Config::get().wifiPolicyOriginMac, sizeof(state.originMac));
    return state;
}

static void ensureWifiPolicyStateInitialized() {
    if (hasWifiPolicyOrigin()) return;
    WiFi.macAddress(Config::get().wifiPolicyOriginMac);
    Config::save();
}

static bool applyWifiPolicyState(const MeshManager::MeshPolicyState& state, const char* via) {
    auto& c = Config::get();
    bool policyChanged = c.wifiSingleClientMode != state.singleClientMode;
    bool metaChanged =
        c.wifiPolicyRevision != state.revision ||
        memcmp(c.wifiPolicyOriginMac, state.originMac, sizeof(c.wifiPolicyOriginMac)) != 0;
    if (!policyChanged && !metaChanged) return false;

    c.wifiSingleClientMode = state.singleClientMode;
    c.wifiPolicyRevision = state.revision;
    memcpy(c.wifiPolicyOriginMac, state.originMac, sizeof(c.wifiPolicyOriginMac));
    Config::save();

    Logger::i("[wifi] single-client policy synced via %s: enabled=%d rev=%lu", via,
              state.singleClientMode, (unsigned long)state.revision);
    if (policyChanged) {
        wifiElection.onPolicyChanged(state.singleClientMode);
        publishTelemetry();
    }
    return true;
}

static void setLocalWifiPolicy(bool enabled) {
    if (Config::get().wifiSingleClientMode == enabled) return;
    MeshManager::MeshPolicyState state = currentWifiPolicyState();
    state.singleClientMode = enabled;
    state.revision++;
    WiFi.macAddress(state.originMac);
    applyWifiPolicyState(state, "local");
    mesh.broadcastMeshPolicy(state);
}

// ── WiFi ─────────────────────────────────────────────────────────────────────
// Call right after WiFi.mode().
static void configureWifiRadio() {
    // Channels 1-13 (country DE), so a device without a WiFi connection can
    // follow a mesh on channel 12 or 13 too. ESP-IDF 5 starts in world safe
    // mode, channels 1-11. With 802.11d on, a connected station uses the
    // country of its AP.
    if (esp_err_t err = esp_wifi_set_country_code("DE", true); err != ESP_OK)
        Logger::e("[wifi] country DE failed: %s", esp_err_to_name(err));
#if SOC_WIFI_SUPPORT_5G
    // Dual-band chips (ESP32-C5): stay on 2.4 GHz, where ESP-NOW and the mesh
    // channel scan run, also when a configured network offers 5 GHz. The
    // Arduino core starts the driver in WIFI_BAND_MODE_AUTO (WiFi.mode()),
    // so set the band right after it. The IDF call only needs the driver
    // started; WiFi.setBandMode() also needs the STA/AP start event, which
    // arrives asynchronously.
    if (esp_err_t err = esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY); err != ESP_OK)
        Logger::e("[wifi] 2.4 GHz-only band mode failed: %s", esp_err_to_name(err));
#endif
}

#if !FEATURE_GAME
// Boards without a fallback AP (SoftAp.h) run WiFi as a station only.
static void setupWifi() {
    auto& c = Config::get();

    WiFi.mode(SoftAp::fallbackAllowed() ? WIFI_AP_STA : WIFI_STA);
    configureWifiRadio();
    WiFi.setAutoReconnect(false);
    ensureWifiPolicyStateInitialized();

    Config::loadWifi();
    uint8_t count = Config::wifiCount();

    if (count == 0) {
        if (!SoftAp::fallbackAllowed()) {
            WiFi.setTxPower(WIFI_TX_POWER);
            Logger::i("[wifi] No networks configured, no fallback AP on this board");
            return;
        }
        SoftAp::startFallback();
        Logger::i("[wifi] No networks configured, AP: %s  IP: %s", c.deviceName,
                  WiFi.softAPIP().toString().c_str());
        return;
    }

    // Single-client mode: don't block here trying to join a network — the
    // mesh isn't even up yet, so we have no way to know if a lower-MAC peer
    // should get first shot at the connection. Bring up the local AP for
    // reachability and let WifiElection (ticked once mesh.begin() has run)
    // decide non-blockingly whether/when this device should actually connect.
    if (c.wifiSingleClientMode) {
        SoftAp::startFallback();
        WiFi.setTxPower(WIFI_TX_POWER);
        Logger::i(
            "[wifi] single-client mode: deferring connect decision to WifiElection, AP: %s  IP: %s",
            c.deviceName, WiFi.softAPIP().toString().c_str());
        return;
    }

    uint8_t last = Config::wifiLast();

    // Strict list order, first to last — no "last known good" stickiness.
    // A fleet configured with the same priority order is then more likely to
    // try the same network first and converge on the same channel (#323).
    for (uint8_t ni = 0; ni < count; ni++) {
        const char* ssid = Config::wifiNetworks()[ni].ssid;
        const char* pass = Config::wifiNetworks()[ni].password;
        for (uint8_t attempt = 0; attempt < 3; attempt++) {
            WiFi.disconnect(false);
            delay(attempt == 0 ? 100 : 2000);
            Logger::i("[wifi] Trying %s (attempt %u/3)...", ssid, attempt + 1);
            WiFi.begin(ssid, pass);
            WiFi.setTxPower(WIFI_TX_POWER);
            uint32_t start = millis();
            while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) delay(250);
            if (WiFi.status() == WL_CONNECTED) {
                SoftAp::stopFallback();
                Logger::i("[wifi] Connected to %s, IP: %s  (AP off)", ssid,
                          WiFi.localIP().toString().c_str());
                if (ni != last) {
                    Config::setWifiLast(ni);
                    Config::saveWifi();
                }
                return;
            }
        }
    }

    WiFi.disconnect(false);
    delay(100);
    if (!SoftAp::fallbackAllowed()) {
        WiFi.setTxPower(WIFI_TX_POWER);
        Logger::w("[wifi] All networks failed, no fallback AP on this board");
        return;
    }
    Logger::w("[wifi] All networks failed, falling back to AP");
    SoftAp::startFallback();
    Logger::i("[wifi] AP: %s  IP: %s", c.deviceName, WiFi.softAPIP().toString().c_str());
}
#endif

#if FEATURE_GAME
// Buzzers and hubs start without a WiFi connection (owner, 2026-12-16: the
// hub is enough for them, WiFi only for updates or a device without a hub).
// WiFi connects for an update (WifiElection::requestTemporary), on a
// device that finds no hub (ChannelManager) and on a hub in the background
// (owner, 2026-12-17, HubWifi.h). A board with a fallback AP opens it as
// after a failed connection.
static void setupWifiGame() {
    WiFi.mode(SoftAp::fallbackAllowed() ? WIFI_AP_STA : WIFI_STA);
    configureWifiRadio();
    WiFi.setAutoReconnect(false);
    ensureWifiPolicyStateInitialized();
    Config::loadWifi();
    WiFi.setTxPower(WIFI_TX_POWER);
    SoftAp::startFallback();
    Logger::i("[wifi] no connection at start, %u network(s) stored%s", Config::wifiCount(),
              SoftAp::fallbackAllowed() ? ", AP on" : "");
}

// Boot with a stored game session entry (see GameManager::quietBoot), or on
// USB power without a host (charging mode, src/fleet/): WiFi runs for
// ESP-NOW only, with no softAP and no connection.
static void setupWifiQuiet(const char* why) {
    WiFi.mode(WIFI_STA);
    configureWifiRadio();
    WiFi.setAutoReconnect(false);
    WiFi.setTxPower(WIFI_TX_POWER);
    Logger::i("[wifi] %s: no AP, no WiFi connection", why);
}

// ── Game session ─────────────────────────────────────────────────────────────
// The game session (src/game/) takes the radio: softAP and WiFi off,
// LightWitch mesh traffic off. While gameSession.radioQuiet(), loop() also pauses
// channel search, WiFi election, web, OTA, MQTT, time and scene/playlist
// sync. A participant also hands the LEDs and keys to the session. Leaving a
// session restarts a participant into normal operation; the bridge goes
// back to it at the end of its session (leaveGameQuiet()).
static void enterGameQuiet(bool participant) {
    if (!mesh.quiet()) {
        mesh.setQuiet(true);
        wifiElection.suspend();  // ends a WiFi connection attempt in flight
        SoftAp::off();
        WiFi.disconnect(false, false);
        Logger::i("[game] radio quiet: no AP, no WiFi, no LightWitch mesh traffic");
    }
    if (participant) buttonManager.setExecutor(nullptr);
}

static void leaveGameQuiet() {
    if (!mesh.quiet()) return;
    mesh.setQuiet(false);
    wifiElection.resume();
    Logger::i("[game] session over: WiFi and LightWitch mesh traffic again");
}
#endif

#if FEATURE_GAME
// Finding a hub on any channel (src/mesh/HubSeek.h): what the radio may do now.
static hubseek::Env hubSeekEnv() {
    hubseek::Env e;
    uint8_t ch = 0;
    wifi_second_chan_t second;
    if (esp_wifi_get_channel(&ch, &second) == ESP_OK) e.radio = ch;
    e.wifi = WiFi.status() == WL_CONNECTED;
    e.keyed = coreManager && coreManager->keyed();
    e.stay = gameSession.gatewayActive();
    const Updater::State upd = Updater::status().state;
    const bool apClient = (WiFi.getMode() & WIFI_MODE_AP) && WiFi.softAPgetStationNum() > 0;
    e.free = !wifiElection.isAttempting() && !wifiElection.awaitingApConfirm() &&
             !wifiElection.holding() && !_otaActive &&
#if FEATURE_DISPLAY
             !(hubWlan && hubWlan->scanning()) && !Updater::lookBusy() &&
#endif
             (upd == Updater::State::Idle || upd == Updater::State::Error) &&
             !gameSession.updating() && !fleetManager.updateRunning() &&
             !(meshRouter && meshRouter->testActive()) && !SoftAp::maintenanceOpen() && !apClient;
    return e;
}

// The hub's beacon, naming its channel home.
static void hubBeacon(uint8_t home, uint8_t flags) {
    // The update's TLS download gets the AES unit to itself.
    const Updater::State upd = Updater::status().state;
    if (upd == Updater::State::Checking || upd == Updater::State::Downloading) return;
#if FEATURE_DISPLAY
    if (Updater::lookBusy()) return;
    if (coreManager->moveListening()) flags |= hubseek::kFlagTakes;
#endif
    coreManager->sendHub(home, flags);
}

// What goes when the device leaves its network, for good or to another hub.
static void leaveOldNetwork() {
    wifiStore.leave();
    gameSession.leaveNetwork();
    fleetManager.leaveNetwork();
}

static void setupHubSeek() {
    ChannelManager::GameIo io;
    io.env = hubSeekEnv;
    io.beacon = hubBeacon;
    io.wifiOff = []() { wifiElection.suspend(); };
    io.wifiOn = [](const char* ssid, const uint8_t* bssid, uint8_t ch) {
        wifiElection.resumeAt(ssid, bssid, ch);
    };
    // Not in charging mode or standby: loop() runs the attempt only outside them.
    io.wifiAlone = []() { return !fleetManager.radioInactive() && wifiElection.tryConnect(); };
    channelMgr.setGame(FEATURE_DISPLAY != 0, io);
}

// The WiFi list every device has from the hub (src/fleet/WifiStore.h), and
// how a round over the stored networks ended, for the FleetStatus.
static void setupWifiStore() {
    fleet::WifiStore::Io io;
    io.send = [](uint8_t flags, const uint8_t* body, size_t len) {
        return coreManager->sendWifi(flags, body, len);
    };
    io.session = []() {
#if FEATURE_DISPLAY
        if (hubView.session) return true;  // also the main hub's, on a tutor hub
#endif
        return gameSession.radioQuiet();
    };
    io.busy = []() {
#if FEATURE_DISPLAY
        if ((hubWlan && hubWlan->scanning()) || Updater::lookBusy()) return true;
#endif
        const Updater::State upd = Updater::status().state;
        return wifiElection.isAttempting() || wifiElection.holding() ||
               fleetManager.updateRunning() ||
               (upd != Updater::State::Idle && upd != Updater::State::Error);
    };
    io.hub = FEATURE_DISPLAY != 0;
#if FEATURE_DISPLAY
    io.tagUsed = [](uint8_t tag) { return hubWlan->tagUsed(tag); };
#endif
    wifiStore.begin(io);
    wifiElection.setOnEnd([](WifiConnectAttempt::End end) {
        using End = WifiConnectAttempt::End;
        if (end == End::None) return;
        wifiStore.noteTry(end == End::Connected  ? fleet::WifiState::Connected
                          : end == End::NotFound ? fleet::WifiState::NotFound
                                                 : fleet::WifiState::Refused);
    });
}
#endif

// mDNS under the host name from the device name (src/config/HostName.h).
static void startMdns() {
    char host[sizeof(DeviceConfig::deviceName) * 2];
    hostname::fromName(Config::get().deviceName, host, sizeof(host));
    if (MDNS.begin(host)) Logger::i("[mdns] http://%s.local", host);
}

// ── OTA ──────────────────────────────────────────────────────────────────────
static void setupOta() {
    auto& c = Config::get();
    char host[sizeof(c.deviceName) * 2];
    hostname::fromName(c.deviceName, host, sizeof(host));
    ArduinoOTA.setHostname(host);
    ArduinoOTA.setPort(c.otaPort);
    ArduinoOTA.onStart([]() {
        _otaActive = true;
        const char* what = ArduinoOTA.getCommand() == U_SPIFFS ? "filesystem" : "firmware";
        Logger::i("[ota] %s update starting", what);
    });
    ArduinoOTA.onEnd([]() {
        _otaActive = false;
        Logger::i("[ota] done");
    });
    ArduinoOTA.onError([](ota_error_t e) {
        _otaActive = false;
        Logger::e("[ota] error %u: %s", e, Update.errorString());
    });
    ArduinoOTA.begin();
    Logger::i("[ota] ready at %s:%u", host, c.otaPort);
}

// ── Update trial ──────────────────────────────────────────────────────────────
// A firmware written by an update (GitHub, SD card, ArduinoOTA) runs on trial
// until it has run for UPDATE_TRIAL_MS, in the game builds until the radio,
// the keys and the hub's display work too (src/update/Trial.h); the
// bootloader starts the previous firmware again after a restart during the
// trial (rollback, enabled in the Arduino core's sdkconfig). The core would
// otherwise confirm the new firmware before setup(); verifyRollbackLater()
// leaves that to tickUpdateTrial().
static constexpr uint32_t UPDATE_TRIAL_MS = 20000;
static bool _updateOnTrial = false;
static bool _updateRolledBack = false;  // the last new firmware restarted during its trial
#if FEATURE_GAME
static upd::Trial _updateTrial;
static bool _updateTrialOver = false;
static uint8_t _updateParts = 0xFF;  // NVS "upd"/"parts", 0xFF = not stored yet
static_assert(UPDATE_TRIAL_MS == upd::Trial::kMinMs, "one trial time");
#endif

extern "C" bool verifyRollbackLater() { return true; }

// After Config::load().
static void beginUpdateTrial() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    _updateOnTrial = running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
                     state == ESP_OTA_IMG_PENDING_VERIFY;
    if (_updateOnTrial)
        Logger::i("[upd] new firmware on trial for %lu s", (unsigned long)(UPDATE_TRIAL_MS / 1000));
    // NVS "upd"/"trial": set while a new firmware runs on trial; found set by
    // the previous firmware, the new one restarted during its trial.
    Preferences p;
    if (p.begin("upd", false)) {
        if (_updateOnTrial) {
            p.putUChar("trial", 1);
        } else if (p.getUChar("trial", 0)) {
            _updateRolledBack = true;
            p.remove("trial");
        }
#if FEATURE_GAME
        _updateParts = p.getUChar("parts", 0xFF);
#endif
        p.end();
    }
    // The PR build that was rolled back counts as not installed, so the next
    // update of that PR installs it again (Updater::installSourceAsync()).
    // Only at the boot right after the rollback: the bootloader's mark on
    // the rolled-back partition stays until that partition is written again.
    auto& c = Config::get();
    if (_updateRolledBack && c.prTrackAssetId != 0) {
        Logger::w("[upd] the last update was rolled back; %s counts as not installed", c.prTrack);
        c.prTrackAssetId = 0;
        Config::save();
    }
}

#if CONFIG_SPIRAM
// mbedTLS memory from PSRAM first (the update's TLS connection to GitHub, the
// mesh key exchange): next to WiFi and ESP-NOW the internal RAM is too short
// for a TLS connection.
static void* tlsCalloc(size_t n, size_t size) {
    void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
#endif

static void tlsMemoryInPsram() {
#if CONFIG_SPIRAM
    if (!psramFound()) return;
#if ESP_PSRAM_MSPI_MB_WORKAROUND
    // The ESP32-C5 needs a memory barrier before DMA reads what the CPU wrote
    // to PSRAM (TLS's AES reads its records there). Its setup at boot runs
    // before PSRAM is in the heap, so set it up again now.
    esp_psram_mspi_mb_init();
#endif
    mbedtls_platform_set_calloc_free(tlsCalloc, heap_caps_free);
    Logger::i("[sys] TLS memory in PSRAM");
#endif
}

#if FEATURE_GAME
// The parts of this device that answer now (upd::Part).
static uint8_t updateParts() {
    uint8_t p = 0;
    if (mesh.ready()) p |= upd::kPartRadio;
    // Asks the bus: only until they answered once.
    if (!(_updateTrial.seen() & upd::kPartKeys) && buttonManager.readable()) p |= upd::kPartKeys;
#ifdef BOARD_BUZZERBOARD
    if (hallKeys.count() > 0) p |= upd::kPartHall;
#endif
#if FEATURE_DISPLAY
    if (hubUi.drew()) p |= upd::kPartScreen;
    if (hubUi.touches()) p |= upd::kPartTouch;
#endif
    return p;
}

// Every start notes which parts work, so the next update's trial asks for
// just those. True once a firmware on trial may be confirmed; one that lacks
// a part goes back to the previous firmware here.
static bool updatePartsWork(uint32_t now) {
    if (_updateTrialOver) return true;
    const uint8_t expected = upd::kPartRadio |
                             (FEATURE_DISPLAY ? upd::kPartScreen | upd::kPartTouch : 0) |
                             (boardDetected() ? upd::kPartKeys : 0);
    const uint8_t needs = _updateOnTrial ? upd::Trial::needs(_updateParts, expected) : 0;
    const upd::Trial::End end = _updateTrial.tick(needs, updateParts(), now);
    if (end == upd::Trial::End::Running) return false;
    if (end == upd::Trial::End::Failed) {
        Logger::e("[upd] new firmware lacks parts 0x%02x: back to the previous one",
                  needs & ~_updateTrial.seen());
        delay(200);
        esp_ota_mark_app_invalid_rollback_and_reboot();
        Logger::e("[upd] no previous firmware to go back to");
    }
    _updateTrialOver = true;
    if (_updateTrial.seen() != _updateParts) {
        Preferences p;
        if (p.begin("upd", false)) {
            p.putUChar("parts", _updateTrial.seen());
            p.end();
        }
    }
    return true;
}
#endif

static void tickUpdateTrial(uint32_t now) {
#if FEATURE_GAME
    if (!updatePartsWork(now) || !_updateOnTrial) return;
#else
    if (!_updateOnTrial || now < UPDATE_TRIAL_MS) return;
#endif
    _updateOnTrial = false;
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    Preferences p;
    if (p.begin("upd", false)) {
        p.remove("trial");
        p.end();
    }
    if (err == ESP_OK)
        Logger::i("[upd] new firmware confirmed");
    else
        Logger::e("[upd] confirming the new firmware failed: %s", esp_err_to_name(err));
}

// ── Setup ─────────────────────────────────────────────────────────────────────
void setup() {
#ifdef BOARD_BUZZERBOARD
    // A reset leaves the LEDC running: no tone from before it (PiezoDriver.h).
    sound::PiezoDriver::quietPins(sound::kPiezoPinP, sound::kPiezoPinN);
    // The vibration motor's driver sleeps, held through restarts and deep
    // sleep (DriverStandby.h); the driver lifts the hold only while it plays.
    vibration::holdStandby(vibration::kVioPin, vibration::kUartPin);
#endif
#if FEATURE_GAME
    // A timer wake from sleep (transport protection) decides here, before
    // anything starts, whether to sleep on, enter ship mode or boot.
    fleet::DeepSleep::handleWake();
    // Sized for the game bridge's NDJSON link (gateway protocol v0: ~4 KB send buffer).
    Serial.setRxBufferSize(game::kUsbRxBufferBytes);
#if ARDUINO_USB_MODE || !ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxBufferSize(game::kUsbTxBufferBytes);  // TinyUSB: game::UsbCdcTx instead
#endif
#endif
    Serial.begin(115200);
    Logger::addSink(serialSink);
#if FEATURE_GAME
    crash::begin();
#endif

    if (!LittleFS.begin(true, "/littlefs", 10, "littlefs")) {
        Logger::e("[fs] mount failed");
    } else {
        File root = LittleFS.open("/");
        File f = root.openNextFile();
        while (f) {
            Logger::i("[fs] %s (%u bytes)", f.name(), f.size());
            f = root.openNextFile();
        }
    }
    Config::load();
#if FEATURE_DISPLAY
    // A hub gets a name from display::hubname in place of the default
    // "light-" name (owner, 2026-12-08); a name given by hand stays.
    {
        uint8_t mac[6] = {};
        esp_read_mac(mac, ESP_MAC_BASE);
        char def[sizeof(DeviceConfig::deviceName)];
        snprintf(def, sizeof(def), "light-%02x%02x%02x", mac[3], mac[4], mac[5]);
        if (const char* name = display::hubname::startName(Config::get().deviceName, def, mac)) {
            Logger::i("[hub] name %s in place of %s", name, Config::get().deviceName);
            strlcpy(Config::get().deviceName, name, sizeof(Config::get().deviceName));
            Config::save();
        }
    }
#endif
    lamp::Lamp::load();
    Logger::setLevel((LogLevel)Config::get().logLevel);
    Logger::i("[sys] firmware %s  device: %s", FW_VERSION, Config::get().deviceName);
    beginUpdateTrial();
#if FEATURE_GAME
    Updater::readWebUi();
#endif
    tlsMemoryInPsram();
    sceneSync = makeLarge<SceneSyncManager>();
    playlistSync = makeLarge<PlaylistSyncManager>();
    eventLog = makeLarge<EventLog>();
#if FEATURE_GAME
    meshRouter = makeLarge<meshnet::Router>();
    coreManager = makeLarge<core::Manager>();
#endif

    // Bring up the device-wide I2C bus, if configured — shared by the sound
    // codec's control interface and any TCA9555-backed button (see
    // DeviceConfig::i2cSdaPin/i2cSclPin). Centralized here (rather than each
    // consumer calling Wire.begin() itself) since ESP32 has a single default
    // I2C bus that every consumer must agree on the same pins for.
    if (Config::get().i2cSdaPin != PIN_UNUSED && Config::get().i2cSclPin != PIN_UNUSED) {
        Wire.begin(Config::get().i2cSdaPin, Config::get().i2cSclPin);
        Logger::i("[sys] I2C bus: sda=GPIO%d scl=GPIO%d", Config::get().i2cSdaPin,
                  Config::get().i2cSclPin);
#ifdef BOARD_BUZZERBOARD
        // The Hall keys sit on this bus; ButtonManager reads them as L1/L2.
        if (hall::kBoardHasHall && boardDetected() && hallKeys.begin(Wire))
            buttonManager.setHallReader([](uint8_t key) { return hallKeys.down(key); });
#endif
    }

    // Charger / LED rail / ship mode (boards with a BQ25628), right after the
    // config so the low-battery check runs before anything that can block or
    // crash (Wi-Fi setup). No light exists yet; the LED callbacks skip them.
    // Blanking goes through the brightness clamp so running patterns stay
    // dark too.
    power.setOnLedBlank([](bool blank) {
        _ledsBlanked = blank;
        Config::forEachLight([blank](uint8_t i, LightHardwareConfig&) {
            if (!_leds[i]) return;
            applyLedClamp(i);
            if (blank) _leds[i]->off();
        });
        if (!blank) applyAllLights();
    });
    power.setOnLedRail([](bool up) {
        for (uint8_t i = 0; i < MAX_LIGHTS; i++) {
            if (!_leds[i]) continue;
            _leds[i]->setRailPowered(up);
            if (up) _leds[i]->show();
        }
    });
    // Updates: none starts on a low battery, and ship mode waits for a
    // running one.
    power.setUpdateBusy(
        []() { return _otaActive || Updater::status().state == Updater::State::Downloading; });
    Updater::setStartGuard([]() { return power.updateBlockReason(); });
#if FEATURE_GAME
    // A member switched off says goodbye, so the console knows at once.
    power.setBeforeOff([]() {
        gameSession.sayBye(/*off=*/true);
        fleetManager.beforeOff();
    });
    // The charger starts with the stored charge target (src/fleet/).
    fleetManager.loadStored();
    power.setChargeVoltageMv(fleetManager.vregMv());
#endif
    power.begin(Config::get().chargerEnabled);

#if !FEATURE_DISPLAY
    // Auto-probe the onboard SD card reader, if this build targets a board
    // that has one (see SdCardManager) — no-op/harmless on boards without it.
    // The hubs start it after their display, below.
    _sdCard.begin();
#endif

    if (Config::get().chargerEnabled)
        battery.setChargerSource([]() { return power.batteryReading(); });
    battery.begin(Config::get().batteryMonitoringEnabled);

#if FEATURE_GAME
    gameSession.loadStored();
    const bool gameQuietBoot = gameSession.quietBoot();
    // USB power without a host: charging mode from the start, no WiFi connect.
    const bool fleetChargingBoot = !gameQuietBoot && FleetManager::bootInCharging(power);
    // A hub that restarted for its update starts without web server, mDNS
    // and ArduinoOTA: their memory goes to the download's TLS.
    const bool hubUpdateBoot = FleetManager::hubUpdateBoot();
    if (hubUpdateBoot) Logger::i("[sys] started for the update: no web server, mDNS or OTA");
    if (gameQuietBoot)
        setupWifiQuiet("game session");
    else if (fleetChargingBoot)
        setupWifiQuiet("charging mode");
    else
        setupWifiGame();
#else
    const bool gameQuietBoot = false;
    const bool fleetChargingBoot = false;
    const bool hubUpdateBoot = false;
    setupWifi();
#endif
    TimeSync::begin(Config::get().timezone);
#if FEATURE_GAME
    setupHubSeek();
#endif
    if (!gameQuietBoot) channelMgr.begin(&mesh.peers);

    // Initialise one driver + runner per configured light
    Config::forEachLight([](uint8_t i, LightHardwareConfig& l) {
        uint16_t numLeds = (uint16_t)l.width * l.height;
        if (numLeds == 0) numLeds = 1;
        LedDriver* drv;
        if (l.ledType == LedType::WS2801) {
            _ws2801Pool[i].setup(l.dataPin, l.clockPin, numLeds, l.colorOrder);
            _ws2801Pool[i].begin();
            drv = &_ws2801Pool[i];
            Logger::i("[led] light %u: WS2801 data=GPIO%d clock=GPIO%d leds=%u group=%u", i,
                      l.dataPin, l.clockPin, numLeds, l.groupId);
        } else {
            _ws2812bPool[i].setup(l.dataPin, numLeds, l.colorOrder);
            _ws2812bPool[i].begin();
            drv = &_ws2812bPool[i];
            Logger::i("[led] light %u: WS2812B data=GPIO%d leds=%u group=%u", i, l.dataPin, numLeds,
                      l.groupId);
#ifdef BOARD_BUZZERBOARD
            if (uint8_t ms = boardLedDitherMs()) {
                if (_ws2812bPool[i].startTemporalDither(ms))
                    Logger::i("[led] light %u: temporal dithering, frame every %u ms, output %s", i,
                              ms, _ws2812bPool[i].outputPath());
                else
                    Logger::e("[led] light %u: temporal dithering failed to start", i);
            }
#endif
        }
        // Lamp output on this light (docs/lamp/README.md): the lamp driver
        // goes in front of the real one.
        LampDriver* lampDrv = nullptr;
        if (const lamp::Output* out = lamp::Lamp::outputForLight(i)) {
            if (out->pixels != numLeds)
                Logger::w("[lamp] light %u has %u leds, lamp output %s has %u pixels", i, numLeds,
                          out->id, out->pixels);
            _lampPool[i].setup(drv, out);
            lampDrv = &_lampPool[i];
            drv = lampDrv;
        }
        drv->setBrightnessClamp(l.brightnessLimit, l.brightnessScale);
        drv->setCurrentLimitMa(boardLedCurrentLimitMa(l.currentLimitMa));
        drv->setRefreshMs(boardLedRefreshMs());
        _leds[i] = drv;
#if FEATURE_GAME
        gameSession.setLight(drv, numLeds);
        fleetManager.setLight(drv, numLeds);
        if (!meshTestLed && numLeds == game::kLedCount) meshTestLed = drv;
#endif
        _runners[i].begin(*drv);
        _runners[i].setLamp(lampDrv);
        _runners[i].setDimensions(l.width, l.height);
        _runners[i].setMatrixLayout(l.matrixStart, l.matrixDir, l.matrixSerpentine);
        _runners[i].setWrap(l.wrapWidth, l.wrapHeight);
        _runners[i].setPeerRegistry(&mesh.peers);
        _runners[i].setGroupId(l.groupId);
        auto* g = Config::group(l.groupId);
        if (g) _runners[i].applyConfig(withBrightnessOverride(g->light, l));
    });

    // Initialise the sound output, if configured.
    Config::forEachSound([](uint8_t, SoundHardwareConfig& s) {
        _sound.setup(s, Config::get().i2cSdaPin, Config::get().i2cSclPin,
                     Config::get().expanderAddress);
        _sound.begin();
        _sound.setSdCard(&_sdCard);
    });
    applyEffectiveVolume();

    // Wire MQTT: every group and light gets its own topic (see MqttManager.h) —
    // funnels into the same apply/propagate + mesh-broadcast paths web/buttons use.
    mqtt.setOnGroupLight([](uint8_t groupId, const LightConfig& cfg) {
        applyAndPropagateLightConfig(groupId, cfg, /*bumpRevision=*/true);
    });
    mqtt.setOnGroupSyncToggle([](const GroupConfig& g) { publishGroupSync(g); });
    mqtt.setOnLightOverride([](uint8_t lightIndex) { applyLightBrightnessOverride(lightIndex); });
    mqtt.setOnSceneSyncEnabled([]() { sceneSync->onSyncEnabled(); });
    mqtt.setBatteryStatusProvider([]() { return battery.status(); });
    mqtt.setOnPlayFile([](uint8_t audioGroupId, const char* filename, bool loop) {
        triggerPlaySingleFile(audioGroupId, filename, loop);
    });
    mqtt.setOnPlayPlaylist([](uint8_t audioGroupId, const char* playlistId) {
        triggerPlayPlaylist(audioGroupId, playlistId);
    });
    mqtt.setOnStopAudio([](uint8_t audioGroupId) { triggerStopAudio(audioGroupId); });
    if (!gameQuietBoot) mqtt.begin(Config::get());

    // Wire the action layer: buttons (and, perspectively, other future trigger
    // sources) execute actions through this, which funnels into the same
    // apply/propagate + mesh-broadcast paths as web/MQTT/mesh already use.
    actionExecutor.setApplyFn([](uint8_t groupId, const LightConfig& cfg) {
        applyAndPropagateLightConfig(groupId, cfg, /*bumpRevision=*/true);
    });
    actionExecutor.setBroadcastGroupSyncFn([](const GroupConfig& g) { publishGroupSync(g); });
    actionExecutor.setApplyLightBrightnessFn(
        [](uint8_t lightIndex) { applyLightBrightnessOverride(lightIndex); });
    actionExecutor.setPlaySoundFn([](const char* filename) {
        String file = filename;
        _sound.scheduleFiles(&file, /*fileCount=*/1, /*loop=*/false, /*startDelayMs=*/0);
    });
    actionExecutor.setSendEventFn([](const char* eventType, uint16_t payload) {
        mesh.broadcastGenericEvent(eventType, payload);
    });
    buttonManager.setExecutor(gameQuietBoot || fleetChargingBoot ? nullptr : &actionExecutor);
    // The one raw key-edge consumer slot: fan out from here to every module
    // that needs press/release edges.
    buttonManager.setRawCallback([](uint8_t index, bool pressed, uint32_t ms) {
        power.onButtonRaw(index, pressed, ms);
#if FEATURE_GAME
        if (index >= MAX_BUTTONS) return;
        const char* role = Config::get().buttons[index].role;
        // Charging mode, a standby wake, the key that woke the device and the
        // key test take the key.
        if (fleetManager.onKey(index, role, pressed, ms)) return;
        // The game session finds its keys by role; it ignores "power" and "".
        gameSession.onKey(game::keyFromName(role), pressed, ms);
#endif
    });
    buttonManager.begin();
    automationManager.setExecutor(&actionExecutor);

    if (!gameQuietBoot && !hubUpdateBoot) startMdns();

    if (Config::get().otaEnabled && !gameQuietBoot && !hubUpdateBoot) setupOta();
#if FEATURE_GAME
    mesh.setQuiet(gameQuietBoot);
    mesh.setFleetOnly(fleetChargingBoot);
#endif
    mesh.begin();
    wifiElection.begin(&mesh.peers);
#if FEATURE_GAME
    wifiElection.setTemporaryOnly(true);
#endif
#if FEATURE_DISPLAY
    hubWifi.begin(millis());
#endif
    mesh.setWifiAttemptingProvider([]() { return wifiElection.isAttempting(); });
    mesh.setWifiConnectedProvider([]() { return wifiElection.isAdvertisableConnected(); });
    wifiElection.setOnAttemptingChanged([]() { publishTelemetry(); });
    mesh.setOnPeerHeard([](const uint8_t* mac) { channelMgr.onPeerHeard(mac); });
    // Without this, PeerRegistry's own change-detection (see update()'s
    // graduated/wifiChanged, updateHello()'s wifiChanged) has nowhere to go —
    // the dashboard would only ever learn about those transitions via its
    // REST poll fallback, never promptly over the WebSocket.
    mesh.peers.setOnChange([]() { publishTelemetry(); });
    mesh.setOnMeshPolicy(
        [](const MeshManager::MeshPolicyState& state) { applyWifiPolicyState(state, "mesh"); });
    mesh.setOnWifiRetry([]() { wifiElection.retryNow(); });
    mesh.setOnMeshSearch([]() { channelMgr.beginSearch(); });
    mesh.setOnGenericEvent([](const uint8_t* mac, const char* eventType, uint16_t payload) {
        automationManager.onGenericEvent(mac, eventType, payload);

        // ESP-NOW broadcasts aren't echoed back to their own sender (see
        // applyPlayAudioLocally above), so mac here always identifies a peer.
        const char* name = mesh.peers.nameFor(mac);
        eventLog->record(name ? name : "unknown", eventType, payload);
    });
    mesh.setBatteryStatusProvider([]() { return battery.status(); });

#if FEATURE_GAME
    // Wire the core (src/core/): every buzzer-family frame goes through its
    // link, sealed with the network key from NVS.
    {
        core::Manager::Io cio;
        cio.build = []() { return gameSession.fwBuild(); };
        cio.number = []() { return gameSession.number(); };
        cio.battery = []() -> uint8_t {
            const auto& bs = battery.status();
            return bs.present ? bs.percent : 255;
        };
        cio.flags = []() {
            return (uint8_t)((fleetManager.usbPowered() ? core::kInfoUsb : 0) |
                             (gameSession.teacher() ? core::kInfoTeacher : 0) |
                             (fleetManager.parked() ? core::kInfoParked : 0) |
                             (gameSession.inSession() ? core::kInfoSession : 0) |
                             (fleetManager.autoUpdateOn() ? core::kInfoAutoUpdate : 0));
        };
        cio.name = []() -> const char* { return Config::get().deviceName; };
        cio.pairInput = [](uint16_t bits, uint8_t len) {
            fleetManager.keyPairInput(bits, len, millis());
        };
        cio.pairEntered = []() { return fleetManager.keyPairEntered(); };
        cio.hub = [](uint32_t origin, const core::HubBody& b, bool sealed) {
            channelMgr.onHub(origin, b.channel, b.flags, sealed);
        };
        cio.wifi = [](uint32_t origin, bool up, const uint8_t* body, size_t len) {
            wifiStore.onFrame(origin, up, body, len, millis());
        };
#if FEATURE_DISPLAY
        // A buzzer asks for a hub of its network, also in a session.
        cio.asked = []() {
            const hubseek::Env e = hubSeekEnv();
            hubBeacon(gameSession.radioQuiet() ? e.radio : channelMgr.lockedChannel(),
                      channelMgr.beaconFlags(e));
        };
#else
        // To another hub (src/core/CoreMove.h).
        cio.moveEnv = []() {
            const hubseek::Env e = hubSeekEnv();
            core::move::Device::Env m;
            m.ready = fleetManager.mayMove() && !_otaActive;
            m.free = e.free;
            m.home = channelMgr.lockedChannel();
            m.keyed = e.keyed;
            return m;
        };
        cio.tune = [](uint8_t channel) { channelMgr.tune(channel); };
        cio.moved = [](uint8_t channel) {
            leaveOldNetwork();
            channelMgr.storeChannel(channel);
        };
        cio.restart = []() { fleetManager.restartIn(fleet::kMoveDoneMs, millis()); };
#endif
        uint8_t mac[6];
        WiFi.macAddress(mac);
        coreManager->begin(&mesh, cio, mac, millis());
        setupWifiStore();
    }
    mesh.setOnCore([](const uint8_t* mac, bool toMe, const core::Received& r, int8_t rssi) {
        coreManager->push(mac, toMe, r, rssi);
    });
    mesh.setOnPass([](const uint8_t* mac, bool toMe, const core::Received& r, int8_t rssi) {
        meshRouter->pushPass(mac, toMe, r.h, r.body, r.len, rssi, millis());
    });
    // Wire the fleet package (src/fleet/): device states, fleet frames, USB
    // namespaces config/fleet/test on the game session's link. The mesh
    // router passes fleet frames on (src/mesh/MeshRoute.h).
    mesh.setOnFleetFrame([](const uint8_t* mac, const uint8_t* data, int len, int8_t rssi) {
        fleetManager.onFrame(mac, data, len, rssi);
        // FleetTrace and FleetAside go on as core frames (setOnPass).
        if (!fleet::isFleetPassType(data[0]))
            meshRouter->push(mac, false, data, (size_t)len, rssi, millis());
    });
#ifdef BOARD_BUZZERBOARD
    soundPlayer.begin();
    vibrationPlayer.begin();
    caps::setVibration(vibrationPlayer.found());
#endif
    FleetManager::Io fio;
#ifdef BOARD_BUZZERBOARD
    if (soundPlayer.has() || vibrationPlayer.has()) {
        fio.locate = [](uint32_t ms) {
            soundPlayer.locate(ms, millis());
            vibrationPlayer.locate(ms, millis());
        };
    }
    if (vibrationPlayer.has()) {
        // `test vibration`, `config vibration` (docs/usb-link.md).
        fio.vibration.play = [](uint8_t pattern, uint8_t level, uint8_t motors) {
            return vibrationPlayer.playTest((vibration::Pattern)pattern, level, motors);
        };
        fio.vibration.steps = [](const vibration::RawStep* steps, uint8_t n) {
            return vibrationPlayer.playTestSteps(steps, n);
        };
        fio.vibration.end = []() { vibrationPlayer.endTest(); };
        fio.vibration.status = [](fleet::VibrationTest::Status& s) {
            vibration::VibrationDriver::Status d = vibrationPlayer.status();
            s.found = d.found;
            s.version = d.version;
            s.readsOk = d.readsOk;
            s.ifcnt = d.ifcnt;
            s.mscnt = d.mscnt;
            s.amp = d.amp;
            s.coil = d.coil;
            s.wakes = d.wakes;
            s.vsysMv = vsysForVibration();
        };
        fio.vibration.level = []() { return vibrationPlayer.level(); };
        fio.vibration.setLevel = [](uint8_t level) { return vibrationPlayer.setLevel(level); };
        fio.vibration.motors = []() { return vibrationPlayer.motors(); };
        fio.vibration.setMotors = [](uint8_t m) { return vibrationPlayer.setMotors(m); };
        fio.helpMarked = []() { vibrationPlayer.tap(); };
    }
    if (soundPlayer.has()) {
        fio.setVolume = [](uint8_t v) { soundPlayer.setVolume(v); };
        // `test sound` (docs/usb-link.md).
        fio.hallSound.playTest = [](const sound::Step* steps, uint8_t count, uint8_t volume,
                                    bool eq) {
            return soundPlayer.playTest(steps, count, volume, eq);
        };
        fio.hallSound.endTest = []() { soundPlayer.endTest(); };
        fio.hallSound.volume = []() { return soundPlayer.volume(); };
        fio.volume = []() { return soundPlayer.volume(); };
    }
#endif
#ifdef BOARD_BUZZERBOARD
    // `test hall`, `hall-cal` (docs/usb-link.md, docs/hall-keys.md).
    if (hallKeys.count() > 0) {
        fio.hallSound.hallPresent = [](uint8_t key) { return hallKeys.present(key); };
        fio.hallSound.hallRead = [](uint8_t key, fleet::HallSoundTest::HallReading& r) {
            if (!hallKeys.present(key)) return false;
            const HallKeys::Sample& s = hallKeys.sample(key);
            r.raw[0] = s.raw.x;
            r.raw[1] = s.raw.y;
            r.raw[2] = s.raw.z;
            r.seq = s.seq;
            r.travel = hallKeys.travel(key);
            r.down = hallKeys.down(key);
            return true;
        };
        fio.hallSound.rangeMt = [](uint8_t key) { return hallKeys.rangeMt(key); };
        fio.hallSound.calibration = [](uint8_t key, hall::Calibration& c) {
            if (!hallKeys.calibrated(key)) return false;
            c = hallKeys.calibration(key);
            return true;
        };
        fio.hallSound.storeCal = [](uint8_t key, const hall::Calibration& c) {
            return hallKeys.store(key, c);
        };
        fio.hallSound.clearCal = [](uint8_t key) { return hallKeys.clear(key); };
        fio.beforeDeepSleep = []() { hallKeys.sleep(); };
    }
    if (vibrationPlayer.has()) {
        fio.beforeDeepSleep = [prev = fio.beforeDeepSleep]() {
            if (prev) prev();
            vibration::VibrationDriver::silence();
        };
    }
#endif
    fio.keysEnabled = [](bool enabled) {
        // A participant's keys belong to its session.
        bool on = enabled && !gameSession.ownsLeds();
        buttonManager.setExecutor(on ? &actionExecutor : nullptr);
    };
    fio.mutedKeys = [](uint16_t mask) { buttonManager.setMuted(mask); };
    fio.brightnessKey = [](uint8_t index, bool run) {
        const ButtonAction& a = Config::get().buttons[index].onShortPress;
        if (a.action != ActionId::LightBrightnessOverrideStep) return false;
        if (run) actionExecutor.execute(a);
        return true;
    };
    fio.setBrightness = [](uint8_t level) {
        ButtonAction a;
        a.action = ActionId::LightBrightnessOverrideSet;
        a.lightIndex = 0;
        a.params.numberValue = level;
        actionExecutor.execute(a);
    };
    fio.setDimmed = [](bool dimmed) {
        _ledsDimmed = dimmed;
        for (uint8_t i = 0; i < MAX_LIGHTS; i++) applyLedClamp(i);
        // Patterns that draw only on a new config (a static colour) draw again.
        applyAllLights();
    };
    fio.displayBusy = []() { return meshRouter->testActive(); };
    fio.forgetNetwork = [](uint32_t now) {
        if (!coreManager || !coreManager->forget(now)) return false;
        leaveOldNetwork();
        return true;
    };
#if !FEATURE_DISPLAY
    fio.moveStart = [](uint32_t now) { coreManager->moveStart(now); };
    fio.moveView = [](uint32_t now) {
        using Phase = core::move::Device::Phase;
        const core::move::Device& m = coreManager->moving();
        fleet::MoveView v;
        v.light = m.phase() == Phase::Check  ? fleet::MoveLight::Check
                  : m.phase() == Phase::Open ? fleet::MoveLight::Open
                  : m.phase() == Phase::No   ? fleet::MoveLight::No
                  : m.phase() == Phase::Done ? fleet::MoveLight::Done
                                             : fleet::MoveLight::None;
        v.leftMs = m.leftMs(now);
        v.ofMs = core::move::kOpenMs;
        v.forMs = m.noMs(now);
        return v;
    };
#endif
    fio.meshHops = []() { return meshRouter->hops(); };
    fio.radioFacts = []() {
        FleetManager::Io::RadioFacts f;
        if (const meshnet::Router::Neighbor* p = meshRouter->parent()) {
            f.parent = p->mac;
            f.rssi = p->rssi;
        }
        f.failed = meshRouter->failedCount();
        f.switches = meshRouter->switchCount();
        return f;
    };
    fio.ledOutput = []() -> const char* {
        const LightHardwareConfig& l = Config::get().lights[0];
        if (!_leds[0] || l.ledType == LedType::WS2801) return nullptr;
        return _ws2812bPool[0].outputPath();
    };
    // Light 0's brightness after its hardware clamp (applyLedClamp), without
    // the dimmed mode, which the power report carries as a bit.
    // Light 0's brightness as op brightness and the keys set it.
    fio.brightSet = []() -> uint8_t {
        const LightHardwareConfig& l = Config::get().lights[0];
        auto* g = Config::group(l.groupId);
        return l.brightnessOverrideEnabled ? l.brightnessOverride : g ? g->light.brightness : 0;
    };
    fio.brightness = []() -> uint8_t {
        const LightHardwareConfig& l = Config::get().lights[0];
        auto* g = Config::group(l.groupId);
        uint32_t b = l.brightnessOverrideEnabled ? l.brightnessOverride
                     : g                         ? g->light.brightness
                                                 : 0;
        b = b * l.brightnessScale / 255u;
        return b < l.brightnessLimit ? (uint8_t)b : l.brightnessLimit;
    };
    fio.updateBusy = []() {
        Updater::State s = Updater::status().state;
        return _otaActive || s == Updater::State::Checking || s == Updater::State::Downloading ||
               s == Updater::State::Done;
    };
#if FEATURE_DISPLAY
    // `test display`: the display's bench (HubUi::bench), times in µs.
    fio.displayBench = [](JsonObject r) {
        display::HubUi::Bench b;
        if (!hubUi.bench(b)) return false;
        r["spiHz"] = b.spiHz;
        // Per load: draw, draw max, send, send max, screen, screen max, rows.
        auto put = [&r](const char* key, const display::HubUi::BenchStat& s) {
            JsonArray a = r[key].to<JsonArray>();
            uint16_t n = s.n ? s.n : 1;
            for (uint32_t v : {s.drawSum / n, s.drawMax, s.sendSum / n, s.sendMax, s.screenSum / n,
                               s.screenMax, s.rowsSum / n})
                a.add(v);
        };
        r["n"] = b.full.n;
        put("full", b.full);
        put("small", b.small);
        put("same", b.same);
        return true;
    };
    // `test screen`: per 64 pixels of a row one line {"ns":"test","ev":
    // "screen","y":…,"x":…,"px":"<base64>"}, RGB565 big-endian.
    fio.displayScreen = [](game::Link& link, bool info) {
        return hubUi.screen(info, [&link](uint16_t y, const uint16_t* row) {
            static const char kB64[] =
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            constexpr uint16_t kRun = 64;
            const uint16_t w = (uint16_t)display::HubUi::width();
            for (uint16_t x = 0; x < w; x += kRun) {
                char line[96 + kRun * 8 / 3];
                int n = snprintf(line, sizeof(line),
                                 "{\"ns\":\"test\",\"ev\":\"screen\",\"y\":%u,\"x\":%u,\"px\":\"",
                                 (unsigned)y, (unsigned)x);
                const uint8_t* b = (const uint8_t*)(row + x);
                const uint16_t len = (uint16_t)((w - x < kRun ? w - x : kRun) * 2);
                for (uint16_t i = 0; i < len; i += 3) {
                    uint32_t v = (uint32_t)b[i] << 16 |
                                 (i + 1 < len ? (uint32_t)b[i + 1] << 8 : 0) |
                                 (i + 2 < len ? b[i + 2] : 0);
                    line[n++] = kB64[v >> 18 & 63];
                    line[n++] = kB64[v >> 12 & 63];
                    line[n++] = i + 1 < len ? kB64[v >> 6 & 63] : '=';
                    line[n++] = i + 2 < len ? kB64[v & 63] : '=';
                }
                n += snprintf(line + n, sizeof(line) - n, "\"}\n");
                uint32_t t0 = millis();
                while (!link.writeNow(line, (size_t)n)) {
                    if (millis() - t0 > 1000) return false;
                    delay(1);
                }
            }
            return true;
        });
    };
#endif
    fio.wifiTag = []() { return wifiStore.tag(); };
    fio.wifiState = []() { return wifiStore.state(); };
    fleetManager.begin(fio, &power, &battery, &gameSession, &mesh, &wifiElection, fleetChargingBoot,
                       millis());
    fleetManager.updateAfterRestart(_updateOnTrial, _updateRolledBack, millis());

    // Wire the game session (src/game/): participant, bridge and their radio
    // frames, all through the mesh router (src/mesh/MeshRoute.h).
    {
        meshnet::Router::Io rio;
        rio.broadcast = [](const uint8_t* d, size_t n) { mesh.broadcastRouteFrame(d, n); };
        rio.unicast = [](const uint8_t* mac, const uint8_t* d, size_t n) {
            return mesh.unicastRouteFrame(mac, d, n);
        };
        rio.deliverQuiz = [](const uint8_t* d, size_t n, int8_t rssi) {
#if FEATURE_DISPLAY
            if (d[0] == game::kMsgHubSync) {
                if (hubSync) hubSync->onFrame(d, n, millis());
                return;
            }
#else
            // A hub sends no beacon in a session: its frames, and those of a
            // laptop's gateway, say as well that this network has one here.
            if (d[0] == game::kMsgHubSync || d[0] == game::kMsgQuizState ||
                d[0] == game::kMsgQuizInvite)
                coreManager->ownHubHeard();
#endif
            gameSession.onRadioFrame(d, (int)n, rssi);
        };
        rio.deliverFleet = [](const uint8_t* origin, const uint8_t* d, size_t n, int8_t rssi) {
            fleetManager.onFrame(origin, d, (int)n, rssi);
        };
        rio.setTxPower = [](int8_t dbm) {
            if (esp_err_t err = esp_wifi_set_max_tx_power((int8_t)(dbm * 4)); err != ESP_OK)
                Logger::d("[route] tx power %d dBm: %s", dbm, esp_err_to_name(err));
        };
        rio.randomRange = [](uint32_t lo, uint32_t hi) {
            return lo + esp_random() % (hi - lo + 1);
        };
        rio.pass = [](const core::Header& h, const uint8_t* d, size_t n, const uint8_t* mac) {
            return mesh.sendPass(h, d, n, mac);
        };
        rio.parentChanged = [](const uint8_t* oldMac, const uint8_t* newMac) {
            static const uint8_t zero[6] = {};
            if (memcmp(oldMac, zero, 6) != 0) mesh.removeUnicastPeer(oldMac);
            if (newMac) mesh.addUnicastPeer(newMac);
        };
        uint8_t mac[6];
        WiFi.macAddress(mac);
        meshRouter->begin(rio, mac, (int8_t)((int)WIFI_TX_POWER / 4), millis());
    }
    mesh.setOnRouteFrame(
        [](const uint8_t* mac, bool toMe, const uint8_t* data, int len, int8_t rssi) {
            meshRouter->push(mac, toMe, data, (size_t)len, rssi, millis());
        });
    mesh.setOnSendResult([](const uint8_t* mac, bool ok) { meshRouter->pushSent(mac, ok); });
    gameSession.setSendFn(
        [](const uint8_t* data, size_t len) { meshRouter->sendQuiz(data, len, millis()); });
    gameSession.setUpAckedFn([]() { return meshRouter->upAcked(); });
    gameSession.setEnterQuietFn([](bool participant) { enterGameQuiet(participant); });
    gameSession.setLeaveQuietFn([]() { leaveGameQuiet(); });
    gameSession.setHealthFn([]() {
        const auto& bs = battery.status();
        game::Participant::Health h;
        if (bs.present) h.battery = bs.percent;
        // Charging (fleet::charging); a board whose charger the firmware does
        // not run goes by external power.
        h.charging = bs.present &&
                     (fleetManager.managesCharger() ? fleetManager.charging()
                                                    : bs.state == BatteryMonitor::State::Charging);
        return h;
    });
    gameSession.setPowerFn([]() { return fleetManager.powerReport(millis()); });
    gameSession.setSettingsFn([]() { return fleetManager.settingsReport(); });
    gameSession.setDiagFn([]() { return fleetManager.diagReport(); });
    gameSession.setCalmFn(
        [](uint32_t now, fleet::RgbFine* px) { fleetManager.calmFrame(now, px); });
    // Only a device with a buzz key takes invites; the bridge role needs no keys.
    gameSession.setHasBuzzKey(Config::buttonIndexForRole(ButtonRole::BUZZ) >= 0);
#ifdef BOARD_BUZZERBOARD
    if (soundPlayer.has() || vibrationPlayer.has()) {
        game::GameSounds::Out own;
        GameManager::SoundFn console;
        if (soundPlayer.has()) {
            own.play = [](sound::Cue c, uint32_t holdMs) { soundPlayer.playCue(c, holdMs); };
            own.stop = [](sound::Cue c) { soundPlayer.stopCue(c); };
            console = [](uint8_t cue, const sound::Step* steps, uint8_t count) {
                soundPlayer.playApi(cue, steps, count, millis());
            };
        }
        if (vibrationPlayer.has()) own.feel = [](sound::Cue c) { vibrationPlayer.onCue(c); };
        gameSession.setSounds(own, console);
    }
#endif
    gameSession.begin(millis());
    meshLink.begin(meshRouter);
    coreLinkChain.begin(coreManager, &meshLink);
    linkChain.begin(fleetManager.linkExtension(), &coreLinkChain);
    gameSession.setLinkExtension(&linkChain);
#endif
#if FEATURE_DISPLAY
    {
        uint8_t mac[6];
        WiFi.macAddress(mac);
        hubDevices.begin(&fleetManager, &gameSession, mac);
        hubWlan = makeLarge<display::HubWlanJob>();
        hubWlan->begin(&wifiElection, &channelMgr, &fleetManager, &wifiStore, mac);
        hubUpdate = makeLarge<display::HubUpdateJob>();
        hubUpdate->begin(&wifiElection, &fleetManager, &hubDevices, mac, millis());
        hubGroups = makeLarge<display::HubGroups>();
        hubGroups->begin([]() { return _sdCard.fs(); });
        hubLogBook = makeLarge<display::HubLogBook>();
        hubRounds = makeLarge<display::HubRounds>();
        hubEnd = makeLarge<display::HubEnd>();
        hubLog = makeLarge<display::HubLog>();
        hubLog->begin([]() { return _sdCard.fs(); }, hubGroups, hubLogBook);
        hubAsideBegin();
        hubTechLog = makeLarge<display::HubTechLog>();
        hubTrace = makeLarge<display::HubTrace>();
        if (hubTrace)
            fleetManager.setTraceListener([](const uint8_t* m, const fleet::FleetTraceMsg& t,
                                             uint32_t now) { hubTrace->onPart(m, t, now); });
        hubDevices.setTrace(hubTrace);
        hubTechLog->begin([]() { return _sdCard.fs(); }, meshRouter, hubTrace);
        hubWipe = makeLarge<HubWipe>();
        hubWipe->begin(heap_caps_malloc(HubWipe::kBytes, MALLOC_CAP_SPIRAM));
        // Members' battery reports and press latency for the technical log.
        gameSession.bridgeMut().setTechFns(
            [](const uint8_t* m, const energy::Report& r, uint8_t pct) {
                hubDevices.energy().feed(m, r, pct, millis());
            },
            [](const uint8_t* m, uint32_t ms) { hubDevices.energy().latency(m, ms); });
        gameSession.bridgeMut().setSettingsFn(
            [](const uint8_t* m, const fleet::SettingsReport& r, const fleet::DiagReport& diag) {
                hubDevices.noteSettings(m, r, diag);
            });
        hubQuiz = makeLarge<display::HubQuiz>();
        hubQuiz->begin([]() { return _sdCard.fs(); }, hubGroups,
                       [](char* out, size_t len) { return hubLog->playedPath(out, len); });
        hubGame.begin(&gameSession, &hubDevices, meshRouter, hubQuiz, hubGroups);
        hubMeet = makeLarge<display::HubMeet>();
        hubMeet->begin([]() { return _sdCard.fs(); }, hubQuiz);
        hubGame.setMeet(hubMeet);
        hubGame.setTextFn([](char* out, size_t len) { return hubUi.takeText(out, len); });
        hubGame.setRounds(hubRounds, hubLogBook,
                          [](const display::PastRound& r, display::LogFix::What what,
                             display::HubSrc src) { hubLog->correct(r, what, src, hubView); });
        hubGame.setLogPath([](char* out, size_t len) { return hubLog->logPath(out, len); });
        hubLink = makeLarge<display::HubLink>();
        hubLink->begin(hubQuiz, hubGroups, [](uint8_t seq, const char* label) {
            hubTechLog->mark(seq, label, millis());
        });
        hubLink->setCorrections(
            {[](uint16_t round, uint8_t mask, uint32_t now) {
                 return hubGame.programCorrect(round, mask, now);
             },
             [](uint16_t round, uint16_t n, display::Verdict verdict, uint32_t now) {
                 return hubGame.programVerdict(round, n, verdict, now);
             },
             [](uint16_t round, bool on, uint32_t now) {
                 return hubGame.programStrike(round, on, now);
             }});
        hubLinkChain.begin(hubLink, &linkChain);
        gameSession.setLinkExtension(&hubLinkChain);
        hubLook = makeLarge<display::HubLook>();
        hubLook->begin([]() { return _sdCard.fs(); });
        // Several hubs: the role stays on the hub (NVS "hub"/"role").
        display::HubSync::Io sio;
        sio.sendUp = [](const uint8_t* d, size_t n) { meshRouter->sendQuiz(d, n, millis()); };
        sio.sendDown = [](uint8_t* d, size_t n) {
            return gameSession.isBridge() && gameSession.bridgeMut().sendHubSync(d, n);
        };
        sio.storeRole = [](uint8_t r) {
            Preferences p;
            if (!p.begin("hub", false)) return;
            p.putUChar("role", r);
            p.end();
        };
        // Rooms (owner, 2026-12-10): its own room beside other main hubs, and
        // the main hub a tutor hub follows (NVS "hub"/"ownroom", "follow").
        sio.storeOwnRoom = [](bool on) {
            Preferences p;
            if (!p.begin("hub", false)) return;
            p.putBool("ownroom", on);
            p.end();
        };
        sio.storeFollow = [](const uint8_t* m) {
            Preferences p;
            if (!p.begin("hub", false)) return;
            p.putBytes("follow", m, 6);
            p.end();
        };
        uint8_t role = game::kHubRoleMain;
        bool ownRoom = false;
        uint8_t follow[6] = {};
        {
            Preferences p;
            if (p.begin("hub", true)) {
                role = p.getUChar("role", game::kHubRoleMain);
                ownRoom = p.getBool("ownroom", false);
                if (p.getBytesLength("follow") == 6) p.getBytes("follow", follow, 6);
                p.end();
            }
        }
        hubSync = makeLarge<display::HubSync>();
        hubSync->begin(sio, mac, role, Config::get().deviceName, millis(), ownRoom, follow);
        hubSync->setCards(&hubLink->cards());
        gameSession.setWallTimeFn(
            [](uint32_t epoch) { hubClockSet(epoch, timesync::Source::Laptop); });
        hubDiag = makeLarge<HubDiag>();
        hubKnown = makeLarge<display::HubKnown>();
        hubMoves = makeLarge<display::HubMoveView>();
        {
            Preferences p;
            if (p.begin("hub", true)) {
                uint8_t list[display::HubKnown::kBytes];
                const size_t n = p.getBytesLength("known");
                if (n && n <= sizeof(list) && p.getBytes("known", list, n) == n)
                    hubKnown->load(list, n);
                p.end();
            }
        }
        gameSession.setSessionRefusalFn([]() {
            return hubResetting() ? "the hub deletes its session logs; try again when it is done"
                                  : hubSync->refusal(millis());
        });
        meshLink.setTestRefusal([](bool start) { return hubSync->meshRefusal(start, millis()); });
    }
    hubUi.begin();
    {
        // The date without WiFi: the clock chip's, before any log starts.
        uint32_t epoch = 0;
        if (hubUi.clockTime(epoch)) TimeSync::setClock(epoch, timesync::Source::Chip);
    }
    hubKeepCrash();
    hubUi.setMesh(meshRouter);
    hubUi.setTrace(hubTrace);
    hubUi.setLook(hubLook);
    // The SD card after the display: on the C5 hub both share the SPI bus,
    // and the display's chip select is high from here on. Then a firmware
    // file on the card, with its progress on the display.
    _sdCard.begin();
    installFromSdCard();
    hubUi.start();
#if FEATURE_USB_DRIVE
    usbDrive.begin(&_sdCard, []() { return hubUi.usbPowerLost(); }, []() { installFromSdCard(); });
#endif
#endif

    // Wire SceneSyncManager → MeshManager
    sceneSync->setBroadcastFns(
        [](const char* id, uint32_t hash) { mesh.broadcastSceneForceSet(id, hash); },
        [](const char* id) { mesh.broadcastSceneRequest(id); },
        [](const SceneChunkMsg& msg) { mesh.broadcastSceneChunk(msg); },
        [](const SceneManifestMsg& msg) { mesh.broadcastSceneManifest(msg); });
    sceneSync->setEditPushFn(
        [](const char* id, uint32_t prevHash) { mesh.broadcastSceneEditPush(id, prevHash); });
    sceneSync->setRequestManifestFn([]() { mesh.broadcastRequestManifest(); });

    // Wire PlaylistSyncManager → MeshManager (mirrors SceneSyncManager above)
    playlistSync->setBroadcastFns(
        [](const char* id, uint32_t hash) { mesh.broadcastPlaylistForceSet(id, hash); },
        [](const char* id) { mesh.broadcastPlaylistRequest(id); },
        [](const PlaylistChunkMsg& msg) { mesh.broadcastPlaylistChunk(msg); },
        [](const PlaylistManifestMsg& msg) { mesh.broadcastPlaylistManifest(msg); });
    playlistSync->setEditPushFn(
        [](const char* id, uint32_t prevHash) { mesh.broadcastPlaylistEditPush(id, prevHash); });
    playlistSync->setRequestManifestFn([]() { mesh.broadcastRequestPlaylistManifest(); });

    // ── Mesh callbacks ────────────────────────────────────────────────────────

    mesh.setOnLightConfig([](uint8_t groupId, const LightConfig& cfg) {
        // Relaying a peer's already-attributed edit — don't bump, see
        // applyAndPropagateLightConfig's comment on bumpRevision.
        applyAndPropagateLightConfig(groupId, cfg, /*bumpRevision=*/false);
    });

    mesh.setOnPresence([](const uint8_t* mac, const char*, bool isNew) {
        publishTelemetry();
        if (isNew) {
            sceneSync->onNewPeer(mac);
            playlistSync->onNewPeer(mac);
        }
    });

    // A device seen only via HelloMsg (incompatible firmware — see
    // MeshTypes.h) isn't a real peer yet, just discovered: refresh the
    // dashboard so it shows up for a WiFi-config push / update nudge, same as
    // setOnPresence does for full peers, but without scene/playlist sync
    // (which need a compatible peer).
    mesh.setOnHelloPeer([](const uint8_t*, const char*, const char*) { publishTelemetry(); });

    mesh.setOnSceneManifest(
        [](const uint8_t* mac, const SceneManifestMsg* msg) { sceneSync->onManifest(mac, msg); });
    mesh.setOnSceneRequest(
        [](const uint8_t* mac, const char* id) { sceneSync->onRequest(mac, id); });
    mesh.setOnSceneChunk([](const SceneChunkMsg* msg) { sceneSync->onChunk(msg); });
    mesh.setOnSceneForceSet([](const char* id, uint32_t hash) { sceneSync->onForceSet(id, hash); });
    mesh.setOnSceneEditPush([](const uint8_t* mac, const char* id, uint32_t prevHash) {
        sceneSync->onSceneEditPush(mac, id, prevHash);
    });
    mesh.setOnRequestManifest([]() { sceneSync->onRequestManifest(); });
    mesh.setOnSetSceneSync([](bool enabled) { sceneSync->onSetSceneSync(enabled); });

    mesh.setOnPlaylistManifest([](const uint8_t* mac, const PlaylistManifestMsg* msg) {
        playlistSync->onManifest(mac, msg);
    });
    mesh.setOnPlaylistRequest(
        [](const uint8_t* mac, const char* id) { playlistSync->onRequest(mac, id); });
    mesh.setOnPlaylistChunk([](const PlaylistChunkMsg* msg) { playlistSync->onChunk(msg); });
    mesh.setOnPlaylistForceSet(
        [](const char* id, uint32_t hash) { playlistSync->onForceSet(id, hash); });
    mesh.setOnPlaylistEditPush([](const uint8_t* mac, const char* id, uint32_t prevHash) {
        playlistSync->onPlaylistEditPush(mac, id, prevHash);
    });
    mesh.setOnRequestPlaylistManifest([]() { playlistSync->onRequestManifest(); });
    mesh.setOnSetPlaylistSync([](bool enabled) { playlistSync->onSetPlaylistSync(enabled); });

    mesh.setOnPlayAudio([](const PlayAudioMsg& msg) { applyPlayAudioLocally(msg); });
    mesh.setOnStopAudio([](uint8_t audioGroupId) { applyStopAudioLocally(audioGroupId); });

    mesh.setOnAudioGroupSync([](const AudioGroupConfig& g) {
        bool didApply = Config::applyAudioGroupSync(g);
        AudioGroupConfig* applied = Config::audioGroup(g.id);
        Config::save();
        if (!applied) {
            // Group deleted — move this device's sound output (if it was a member)
            // back to Default, mirroring how light-group deletion moves lights.
            Config::forEachSound([&](uint8_t, SoundHardwareConfig& s) {
                if (s.audioGroupId == g.id) s.audioGroupId = 0;
            });
            Config::save();
            applyEffectiveVolume();
        } else if (didApply) {
            // Adopted (possibly changed) volume — re-apply if this device is a
            // member and isn't overriding it.
            applyEffectiveVolume();
        }
        if (didApply || !applied) webServer.pushAudioGroups();
    });

    mesh.setOnTriggerUpdate(
        []() { wifiElection.requestTemporary([]() { Updater::triggerAsync(); }); });
    mesh.setOnCheckUpdate([]() { wifiElection.requestTemporary([]() { Updater::checkAsync(); }); });
    mesh.setOnTimeSync([](uint32_t epoch) { TimeSync::onPeerTime(epoch); });
    TimeSync::setBroadcastFn([](uint32_t epoch) { mesh.broadcastTimeSync(epoch); });

    mesh.setOnConfigChunk([](const uint8_t* srcMac, const ConfigChunkMsg* msg) {
        uint8_t own[6];
        WiFi.macAddress(own);
        if (memcmp(srcMac, own, 6) == 0) return;
        if (memcmp(msg->targetMac, own, 6) != 0) return;
        if (msg->chunkIndex == 0) {
            _cfgSyncBuf = "";
            _cfgSyncExpected = msg->totalChunks;
        }
        if (msg->totalChunks != _cfgSyncExpected) return;
        _cfgSyncBuf.concat((const char*)msg->data, msg->dataLen);
        if (msg->chunkIndex == _cfgSyncExpected - 1) {
            size_t cipherLen = _cfgSyncBuf.length();
            uint8_t* plain = new (std::nothrow) uint8_t[cipherLen];
            size_t plainLen = 0;
            if (!plain) {
                Logger::e("[cfg] config sync: out of memory decrypting %u bytes",
                          (unsigned)cipherLen);
            } else if (mesh.decryptConfigFromPeer(srcMac, (const uint8_t*)_cfgSyncBuf.c_str(),
                                                  cipherLen, plain, plainLen)) {
                Logger::i("[cfg] config sync received (%u bytes), applying", (unsigned)plainLen);
                Config::applyConfigSync((const char*)plain, plainLen);
            } else {
                Logger::e(
                    "[cfg] config sync decrypt failed (no session key or corrupt data), dropping");
            }
            delete[] plain;
        }
    });

    // Another device told this device (or a peer) to change a light's group
    mesh.setOnSetGroup([](const uint8_t* targetMac, uint8_t lightIndex, uint8_t groupId) {
        uint8_t own[6];
        WiFi.macAddress(own);
        if (memcmp(targetMac, own, 6) == 0) {
            if (lightIndex < MAX_LIGHTS && Config::group(groupId)) {
                Config::get().lights[lightIndex].groupId = groupId;
                Config::save();
                if (_leds[lightIndex]) {
                    _runners[lightIndex].setGroupId(groupId);
                    auto* g = Config::group(groupId);
                    if (g)
                        _runners[lightIndex].applyConfig(
                            withBrightnessOverride(g->light, Config::get().lights[lightIndex]));
                }
                Logger::i("[mesh] light %u moved to group %u", lightIndex, groupId);
            }
        }
        mesh.peers.updateLightGroup(targetMac, lightIndex, groupId);
        publishTelemetry();
    });

    // Another device told this device (or a peer) to move its sound output to
    // a different audio group — mirrors setOnSetGroup above.
    mesh.setOnSetSoundGroup([](const uint8_t* targetMac, uint8_t audioGroupId) {
        uint8_t own[6];
        WiFi.macAddress(own);
        if (memcmp(targetMac, own, 6) == 0 && Config::audioGroup(audioGroupId)) {
            Config::forEachSound(
                [&](uint8_t, SoundHardwareConfig& s) { s.audioGroupId = audioGroupId; });
            Config::save();
            applyEffectiveVolume();  // its shared volume comes from the new group now
            Logger::i("[mesh] sound output moved to audio group %u", audioGroupId);
        }
        mesh.peers.updateSoundGroup(targetMac, audioGroupId);
        publishTelemetry();
    });

    // Another device told this device (or a peer) to change its sound output's
    // volume override — cross-device control from any dashboard, applied live.
    // overrideEnabled=false clears the override (revert to following the
    // audio group's shared volume) — see SetVolumeMsg.
    mesh.setOnSetVolume([](const uint8_t* targetMac, uint8_t volume, bool overrideEnabled) {
        volume = (uint8_t)constrain((int)volume, SOUND_VOLUME_MIN, SOUND_VOLUME_MAX);
        uint8_t own[6];
        WiFi.macAddress(own);
        if (memcmp(targetMac, own, 6) == 0) {
            Config::forEachSound([&](uint8_t, SoundHardwareConfig& s) {
                s.volumeOverrideEnabled = overrideEnabled;
                if (overrideEnabled) s.volume = volume;
            });
            Config::save();
            applyEffectiveVolume();
        }
        mesh.peers.updateSoundVolumeOverride(targetMac, overrideEnabled);
        if (overrideEnabled) mesh.peers.updateSoundVolume(targetMac, volume);
        publishTelemetry();
    });

    mesh.setOnGroupSync([](const GroupConfig& g) {
        bool didApply = Config::applyGroupSync(g);
        // Re-check the actual local state after the merge: a stale tombstone
        // can lose the revision race (group still exists locally), and a
        // stale recreate can equally lose to an already-applied delete.
        GroupConfig* applied = Config::group(g.id);
        Config::save();
        if (!applied) {
            // Group deleted — move any lights in it to Default
            Config::forEachLight([&](uint8_t, LightHardwareConfig& l) {
                if (l.groupId == g.id) l.groupId = 0;
            });
            Config::save();
            applyAllLights();
            mqtt.clearGroupRetained(g.id);
        } else if (didApply) {
            // Merge was adopted — light may or may not actually differ, but
            // reapplying is cheap and name/exists/light always move together
            // now, so there's no cheaper way to tell them apart here.
            Config::forEachLight([&](uint8_t i, LightHardwareConfig& l) {
                if (l.groupId == g.id && _leds[i])
                    _runners[i].applyConfig(withBrightnessOverride(applied->light, l));
            });
        }
        if (applied) mqtt.publishGroupState(applied->id);
        webServer.pushGroups();
    });

    mesh.setOnPhaseSync([](uint8_t groupId, float phase) {
        Config::forEachLight([&](uint8_t i, LightHardwareConfig& l) {
            if (l.groupId != groupId) return;
            GroupConfig* g = Config::group(l.groupId);
            if (!g || !g->syncEnabled) return;
            _runners[i].snapPhase(phase);
        });
    });

    mesh.setGetPhase([](uint8_t lightIndex) -> float { return _runners[lightIndex].getPhase(); });

    // ── Web server callbacks ──────────────────────────────────────────────────

#if CONFIG_SPIRAM
    // The route table is some 15 KB of small blocks: put it in PSRAM, so the
    // web server's 16 KB task stack still fits in internal RAM.
    if (psramFound()) heap_caps_malloc_extmem_enable(16);
#endif
    // A hub started for its update takes no web requests (hubUpdateBoot).
    webServer.setListen(!hubUpdateBoot);
    webServer.begin(
        // onGroupChange: re-apply all lights when group assignment changed via web
        []() { applyAllLights(); },

        [](uint8_t groupId, const LightConfig& cfg) {
            applyAndPropagateLightConfig(groupId, cfg, /*bumpRevision=*/true);
        },

        [](const GroupConfig& g) { publishGroupSync(g); },

        [](const uint8_t* mac, uint8_t lightIndex, uint8_t groupId) {
            mesh.broadcastSetGroup(mac, lightIndex, groupId);
        },

        &mesh.peers, sceneSync,

        [](const uint8_t* mac, bool enabled) { mesh.broadcastSetSceneSync(mac, enabled); },

        [](const char* id, const uint8_t* sourceMac) {
            if (sourceMac == nullptr) {
                sceneSync->resolveWithLocal(id);
            } else {
                sceneSync->setForcedAccept(id);
                mesh.broadcastSceneRequest(id);
            }
        },

        [](const uint8_t* targetMac, const char* json, size_t) {
            static const uint8_t kAllZeros[6] = {};
            if (memcmp(targetMac, kAllZeros, 6) == 0)
                mesh.pushConfigSecureToAll(json);
            else
                mesh.pushConfigSecure(targetMac, json);
        },

        [](const uint8_t* mac) { mesh.broadcastTriggerUpdate(mac); },

        []() {
            // Broadcast first, while still on the current channel -- beginSearch()
            // retunes the radio immediately, and once that's happened this
            // device is no longer on the channel its own former island-mates
            // are still listening on.
            mesh.broadcastMeshSearch();
            channelMgr.beginSearch();
        },

        [](const uint8_t* mac) { mesh.broadcastCheckUpdate(mac); },

        [](std::function<void()> onReady) { wifiElection.requestTemporary(onReady); },

        [](bool enabled) { setLocalWifiPolicy(enabled); },

        []() { return wifiElection.isAttempting(); },

        []() {
            wifiElection.retryNow();
            mesh.broadcastWifiRetry();
        },

        &channelMgr, &_sdCard);
#if CONFIG_SPIRAM
    if (psramFound()) heap_caps_malloc_extmem_enable(CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL);
#endif

    auto notifySceneUpdated = [](const char* id) {
        for (uint8_t i = 0; i < MAX_LIGHTS; i++)
            if (_leds[i]) _runners[i].notifySceneUpdated(id);
        // A save can also be a rename, which changes the scene's display name
        // in every group's MQTT effect_list — resync discovery to match.
        mqtt.resyncGroupDiscovery();
    };
    webServer.setOnSceneSaved(notifySceneUpdated);
    webServer.setOnGroupsChanged([]() { mqtt.resyncGroupDiscovery(); });
    webServer.setOnSceneListChanged([]() { mqtt.resyncGroupDiscovery(); });
    sceneSync->setOnSceneListChanged([]() { mqtt.resyncGroupDiscovery(); });
    webServer.setOnClearMqtt([]() { mqtt.clearRetainedAndDisable(); });
    webServer.setOnSceneSyncChanged([]() { mqtt.publishSceneSyncState(); });

    webServer.setOnTestLight([](uint8_t idx) {
        if (idx < MAX_LIGHTS && _leds[idx]) _runners[idx].showTest(5000);
    });
    webServer.setOnTestColorOrder([](uint8_t idx) {
        if (idx < MAX_LIGHTS && _leds[idx]) _runners[idx].showColorOrderTest();
    });
    webServer.setOnOrientationChange([](uint8_t idx) {
        if (idx < MAX_LIGHTS && _leds[idx]) {
            auto& l = Config::get().lights[idx];
            _runners[idx].setMatrixLayout(l.matrixStart, l.matrixDir, l.matrixSerpentine);
            _runners[idx].setWrap(l.wrapWidth, l.wrapHeight);
        }
    });
    webServer.setOnLightBrightnessChange([](uint8_t idx) { applyLightBrightnessOverride(idx); });
    webServer.setOnLampModeChange([]() { applyAllLights(); });
    webServer.setOnLightClampChange([](uint8_t idx) {
        if (idx < MAX_LIGHTS && _leds[idx]) {
            auto& l = Config::get().lights[idx];
            applyLedClamp(idx);
            _leds[idx]->setCurrentLimitMa(boardLedCurrentLimitMa(l.currentLimitMa));
        }
    });
    webServer.setOnColorOrderChange([](uint8_t idx) {
        if (idx < MAX_LIGHTS && _leds[idx])
            _leds[idx]->setColorOrder(Config::get().lights[idx].colorOrder);
    });
    webServer.setOnButtonsChanged([]() {
        buttonManager.reconfigure();
#if FEATURE_GAME
        gameSession.setHasBuzzKey(Config::buttonIndexForRole(ButtonRole::BUZZ) >= 0);
#endif
    });
    webServer.setBatteryStatusProvider([]() { return battery.status(); });
    webServer.setOnMqttReconfigure([]() { mqtt.reconfigure(Config::get()); });
    webServer.setOnBatteryMonitoringChanged([](bool enabled) {
        battery.setEnabled(enabled);
        mqtt.resyncGroupDiscovery();
        mqtt.publishBatteryState();
    });
    // AP-mode SSID/password only take effect while this device is actually
    // running its own AP (no WiFi networks configured, or all failed, or a
    // maintenance AP) — see SoftAp::passwordChanged(). If it's currently
    // connected as a station, the new password takes effect the next time
    // it falls back to AP.
    webServer.setOnApPasswordChanged([]() { SoftAp::passwordChanged(); });
    webServer.setOnTimezoneChanged([](const char* tz) { TimeSync::begin(tz); });
    webServer.setOnWifiConnectForConfirm([](std::function<void(bool)> onDone) {
        wifiElection.connectForConfirm([onDone](bool ok) {
            if (onDone) onDone(ok);
            publishTelemetry();
        });
    });
    webServer.setOnConfirmApDisable([]() {
        wifiElection.confirmApDisable();
        publishTelemetry();
    });
    webServer.setWifiAwaitingApConfirmProvider([]() { return wifiElection.awaitingApConfirm(); });
    webServer.setOnTestSound([](uint8_t idx) {
        if (idx < MAX_SOUNDS && Config::get().sounds[idx].exists) _sound.playTestMelody();
    });
    sceneSync->setOnSceneSaved(notifySceneUpdated);

    webServer.setEventLog(eventLog);
    eventLog->setOnAppend([](const EventLogEntry& e) { webServer.pushEvent(e); });
    eventLog->setOnClear([]() { webServer.pushEventsCleared(); });

    webServer.setPlaylistSync(playlistSync);
    // idx/volume args no longer directly meaningful (volume now only applies
    // when that sound's volumeOverrideEnabled is set) — just re-resolve.
    webServer.setOnSoundVolumeChange([](uint8_t, uint8_t) { applyEffectiveVolume(); });
    webServer.setOnAudioGroupSync([](const AudioGroupConfig& g) {
        mesh.broadcastAudioGroupSync(g);
        applyEffectiveVolume();  // in case this device is a member and isn't overriding
    });
    webServer.setOnPlayFile([](uint8_t audioGroupId, const char* filename, bool loop) {
        triggerPlaySingleFile(audioGroupId, filename, loop);
    });
    webServer.setOnPlayPlaylist([](uint8_t audioGroupId, const char* playlistId) {
        triggerPlayPlaylist(audioGroupId, playlistId);
    });
    webServer.setOnStopAudio([](uint8_t audioGroupId) { triggerStopAudio(audioGroupId); });
    webServer.setOnSetRemoteAudioGroup([](const uint8_t* mac, uint8_t audioGroupId) {
        mesh.broadcastSetSoundGroup(mac, audioGroupId);
    });
    webServer.setOnSetRemoteVolume([](const uint8_t* mac, uint8_t volume, bool overrideEnabled) {
        mesh.broadcastSetVolume(mac, volume, overrideEnabled);
    });
    // No setOnPlaylistListChanged wiring: unlike scenes, playlists have no MQTT
    // HA-discovery entities to resync (see MqttManager.h — audio groups are
    // command-topic only, no state/discovery) and no PatternRunner-equivalent
    // consumer, so there's nothing for this callback to do yet.

    Logger::i("[sys] ready (internal RAM %u free, %u block, DMA %u free, %u block)",
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
              (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    if (Config::get().checkUpdateOnStartup && !gameQuietBoot && !fleetChargingBoot) {
        if (Config::get().wifiSingleClientMode) {
            _startupUpdateCheckPending = true;
            Logger::i("[upd] startup check armed; waiting for WiFi election");
        } else if (WiFi.status() == WL_CONNECTED) {
            Updater::checkAsync();
        }
    }
}

// ── Loop ──────────────────────────────────────────────────────────────────────
void loop() {
#if FEATURE_DISPLAY
    // Hubs: hand the core to hub_ui for 1 ms each pass. loopTask and hub_ui
    // share priority 1 on the single-core C5, and a loop that never blocks
    // leaves the display only the scheduler's time slices. Updates run flat out.
    if (!_otaActive) vTaskDelay(1);
#endif
    uint32_t now = millis();
    tickUpdateTrial(now);
    bool backgroundTick = now - _lastBackgroundTickMs >= BACKGROUND_TICK_INTERVAL_MS;
    if (backgroundTick) _lastBackgroundTickMs = now;
    bool slowTick = now - _lastSlowTickMs >= SLOW_TICK_INTERVAL_MS;
    if (slowTick) _lastSlowTickMs = now;

    // Ahead of the update early-return below: the charger watchdog reset and
    // the LED rail keep running during an HTTP update download.
    power.tick();
    actionExecutor.tick(now);

#if FEATURE_GAME
    // Every pass, ahead of the game: frames to relay and to hand to the game.
    {
        meshnet::Router::Self self;
        self.number = gameSession.number();
        const auto& bs = battery.status();
        if (bs.present) self.battery = bs.percent;
        self.mobile = gameSession.teacher();
        self.usb = power.online() && power.status().powerGood();
        self.saving = fleetManager.saveLevel() != 0;
        self.session = gameSession.routeSession();
#if FEATURE_DISPLAY
        // A tutor hub belongs to the main hub's session it shows.
        if (hubSync && hubSync->tutor()) self.session = hubSync->followedSession(now);
#endif
        meshRouter->setSelf(self);
        // The root: the gateway, or the hub running its own session; never a
        // tutor hub (docs/hub.md, "Several hubs").
        bool root = gameSession.gatewayActive() ||
                    (gameSession.isBridge() && gameSession.bridge().active());
#if FEATURE_DISPLAY
        if (hubSync && hubSync->tutor()) root = false;
#endif
        meshRouter->setRoot(root);
        // Below full power only while the session holds the radio or the mesh
        // test runs, and never with a WiFi connection.
        meshRouter->setAdaptiveAllowed((gameSession.radioQuiet() || meshRouter->testActive()) &&
                                       WiFi.status() != WL_CONNECTED);
        meshRouter->tick(now);
    }
    // Every pass: the bridge repeats state at 50 ms and hops channels for 30 ms.
    gameSession.tick(now);
    const bool gameQuiet = gameSession.radioQuiet();
#if FEATURE_DISPLAY
    {
        const game::Bridge& b = gameSession.bridge();
        bool on = gameSession.isBridge() && b.active();
        if (on && b.sessionId() != hubSessionId) {
            hubSessionId = b.sessionId();
            hubSessionAt = now;
        }
        if (!on) hubSessionId = 0;
        hubView.fillSession(b, gameSession.isBridge(), gameSession.gatewayActive(),
                            now - hubSessionAt, now);
        hubDevices.fill(hubView, b, now);
        hubGroups->tick();
        if (hubLook->generation() != hubLookGen) {
            // The card's figures (the UI task loads them): the pick round's
            // grid and their LED looks.
            hubUi.lockLook();
            hubLookGen = hubLook->generation();
            uint16_t figures = hubLook->figureCount();
            if (figures > game::kPickMaxCount) figures = game::kPickMaxCount;
            hubGame.setFigures((uint8_t)figures, display::HubUi::pickCols(figures));
            game::Bridge& bm = gameSession.bridgeMut();
            // The card's key colours (stil.json "tasten"): every session of
            // this hub sends them to its devices.
            bm.setKeyColors(hubLook->keyLed());
            for (uint16_t a = 1; a <= hubLook->figureCount() && a <= game::kMaxAvatar; a++) {
                const display::HubLook::Figure* f = hubLook->figure(a);
                if (!f) continue;
                if (!f->hasLook)
                    bm.clearLook((uint8_t)a);
                else if (bm.setLook((uint8_t)a, f->look) != game::Bridge::Err::None) {
                    Logger::w("[look] no memory for the LED looks");
                    break;
                }
            }
            // The card's hub names (owner, 2026-12-15): a hub without a name
            // given by hand takes the one for its MAC; NVS hubname/list keeps
            // which name came from a card, so the next card may replace it.
            if (hubLook->nameCount()) {
                uint8_t mac[6] = {};
                esp_read_mac(mac, ESP_MAC_BASE);
                char def[sizeof(DeviceConfig::deviceName)];
                snprintf(def, sizeof(def), "light-%02x%02x%02x", mac[3], mac[4], mac[5]);
                char last[display::hubname::kMax + 1] = {};
                Preferences p;
                if (p.begin("hubname", true)) {
                    if (p.isKey("list")) p.getString("list", last, sizeof(last));
                    p.end();
                }
                if (const char* name =
                        display::hubname::cardName(Config::get().deviceName, def, mac, last,
                                                   hubLook->names(), hubLook->nameCount())) {
                    Logger::i("[hub] name %s from the card in place of %s", name,
                              Config::get().deviceName);
                    strlcpy(Config::get().deviceName, name, sizeof(Config::get().deviceName));
                    if (!Config::save()) Logger::e("[hub] name could not be stored");
                    hubSync->setName(name);
                    if (p.begin("hubname", false)) {
                        p.putString("list", name);
                        p.end();
                    }
                }
            }
            hubUi.unlockLook();
        }
        hubGame.fillView(hubView);
        if (!hubView.roundQ) hubView.roundQ = hubLink->question(hubView.round);
        hubView.roundPoll = hubView.type == game::RoundType::Choice && !hubView.leads &&
                            hubLink->poll(hubView.round);
        // The console's Abstimmung has no right answer either (Presenter-Zeile).
        if (hubView.roundPoll) hubView.presenter.vote = true;
        // Who is on the cable, the SD card and the session log (Einstellungen,
        // header).
        strlcpy(hubView.linkClient, gameSession.link()->client(), sizeof(hubView.linkClient));
        {
            // The mode (owner, 2026-12-12): Direkt without a program and
            // while the hub leads its own session (the laptop waits); a
            // console from before the field counts as Showtime, any other
            // program without one as API.
            using M = game::Link::Mode;
            const M m = gameSession.link()->mode();
            hubView.mode = (uint8_t)(!hubView.console       ? display::HubMode::Direct
                                     : m == M::Presentation ? display::HubMode::Presentation
                                     : m == M::Showtime     ? display::HubMode::Showtime
                                     : m == M::Api          ? display::HubMode::Api
                                     : strcmp(hubView.linkClient, "game-console") == 0
                                         ? display::HubMode::Showtime
                                         : display::HubMode::Api);
        }
        hubView.linkFit = (uint8_t)gameSession.link()->fit(now);
        uint32_t linkClosed = gameSession.link()->closedMs(now);
        hubView.linkClosedS = linkClosed ? (uint8_t)((linkClosed + 999) / 1000) : 0;
        hubView.sdState = _sdCard.hostOwned() ? 2 : _sdCard.present() ? 1 : 0;
        hubView.logFail = hubLog->failed();
        // The console's settings and its Ablauf on the screen (`hub settings`,
        // `hub flow`).
        hubLink->tick(gameSession.gatewayActive(), now);
        hubView.settings = hubLink->settings();
        hubView.cards = hubView.session && hubView.console ? hubLink->cards().shown() : nullptr;
        hubView.cardsGen = hubLink->cards().gen();
        hubLog->tick(hubView, now);
        // A row failed on the card the hub had: it may be pulled, look again.
        if (hubLog->takeRemount() && _sdCard.remount()) hubLog->retryNow();
        hubResetView(hubView);
        hubKnownTick(hubView, now);
        hubClockTick(now);
        hubView.clock = (uint8_t)TimeSync::source();
        hubView.diag = (uint8_t)hubDiag->state();
        hubView.diagPct = hubDiag->percent();
        hubView.laptop = gameSession.linkActive() || FleetManager::usbHost();
        if (!hubResetting()) hubTechLog->tick(hubView, hubDevices.energy(), now);
        // Several hubs: what this hub shows goes to the tutor hubs; a tutor
        // hub shows the main hub's session instead.
        hubSync->setColor(gameSession.roomColor());
        hubSync->tick(hubView, gameSession.gatewayActive(), now);
        hubSync->fillView(hubView, now);
        // The rounds that are over, on a Tutor-Hub the main hub's.
        hubRounds->track(hubView);
        hubView.past = hubRounds->rounds();
        hubView.pastCount = hubRounds->count();
        hubView.pastGen = hubRounds->gen();
        // The page after the end of the session this hub led.
        if (hubSync->tutor())
            hubEnd->clear();
        else
            hubEnd->track(hubView, *hubRounds, hubLog->ended());
        hubView.end = hubEnd->get();
        hubView.endGen = hubEnd->gen();
        hubView.endLevel = hubView.end ? hubGroups->indexOf(hubView.end->level) : -1;
        hubView.pastKept = hubView.end ? hubRounds->kept() : 0;
        // A session on this hub, its own or the console's, keeps it main hub.
        hubView.roleLock = on && !hubSync->tutor() ? 1 : 0;
        hubAside->tick(hubView.session, !hubSync->tutor(), now);
        hubAside->fill(hubView, now);
        hubView.updating = gameSession.updating();
        hubView.updatePct = Updater::status().state == Updater::State::Downloading
                                ? (int8_t)Updater::status().progress
                                : -1;
        // Geräte > Alle Geräte > Gerät aufnehmen (core::Manager pairing).
        hubView.joinAvailable = coreManager != nullptr;
#if FEATURE_USB_DRIVE
        hubView.cardAtLaptop = usbDrive.hostHasCard();
        hubView.cardOffer = usbDrive.canOffer() && !hubDiag->busy();
        hubView.laptop |= usbDrive.connected();
#endif
        hubView.cardLogs = _sdCard.logsVisible();
        if (coreManager) {
            const core::pair::Hub& join = coreManager->pairing();
            hubView.joinKeyed = coreManager->keyed();
            if (hubView.joinKeyed) coreManager->link().netId(hubView.netId);
            hubView.netOffering = coreManager->offering();
            hubView.netOther = coreManager->otherNet(now);
            hubView.netKeyless = coreManager->keylessCount(now);
            hubView.netRekeyS = (uint8_t)((coreManager->rekeyIn(now) + 999) / 1000);
            hubView.keyInLen = fleetManager.keyPairLen();
            hubView.keyInStep = fleetManager.keyPairStep();
            hubView.keyInDone = fleetManager.keyPairDone(now);
            hubView.joinPhase = (uint8_t)join.phase();
            if (join.phase() == core::pair::Hub::Phase::Showing)
                memcpy(hubView.joinDirs, join.derived().dirs, sizeof(hubView.joinDirs));
            if (const core::Manager::Keyless* k = coreManager->pairTarget())
                strlcpy(hubView.joinName, k->name, sizeof(hubView.joinName));
            else if (join.phase() == core::pair::Hub::Phase::Idle ||
                     join.phase() == core::pair::Hub::Phase::Searching)
                hubView.joinName[0] = '\0';
        }
        hubMovesTick(hubView);
        hubWlan->tick(hubView.session || gameQuiet, now);
        hubView.wlan = &hubWlan->view();
        hubUpdate->tick(hubView, hubView.session || gameQuiet, hubResetting() || hubWlan->busy(),
                        now);
        hubView.upd = &hubUpdate->view();
        hubDevices.tick(hubView, now);
        hubGame.tick(now);
        // The hub's own cell in its FleetStatus: the other hubs list it.
        const display::HubBattery::State ownBat = hubUi.ownBattery();
        fleetManager.setHubBattery(
            ownBat.known && ownBat.r.present ? ownBat.r.percent : fleet::kNoBattery,
            ownBat.known && ownBat.r.usb);
        hubUi.publish(hubView, now);
        hubUi.logStats(now);
        auto run = [now](const display::HubCmd& c) {
            if (hubResetting() && c.kind != display::HubCmd::Kind::PowerOff) return;
            if (c.kind == display::HubCmd::Kind::Device &&
                c.a == (uint8_t)display::HubDevOp::Forget)
                hubKnownLeaves(c.mac, now);
            if (c.kind == display::HubCmd::Kind::Reset)
                hubResetStart((display::HubReset)c.a, now);
            else if (c.kind == display::HubCmd::Kind::NetGiveAll) {
                if (hubView.session) return;
                for (uint8_t i = 0; i < hubView.devCount; i++)
                    if (hubView.dev[i].canGiveNet()) hubKnownLeaves(hubView.dev[i].mac, now);
                hubDevices.giveAll(hubView, now);
            } else if (c.kind == display::HubCmd::Kind::UpdateAll ||
                       c.kind == display::HubCmd::Kind::UpdLook ||
                       c.kind == display::HubCmd::Kind::UpdAgain ||
                       c.kind == display::HubCmd::Kind::UpdStop)
                hubUpdate->command(c.kind, hubView, now);
            else if (c.kind == display::HubCmd::Kind::ShowWeakest)
                hubDevices.showWeakest(hubView, c.a, c.b > 255 ? 255 : (uint8_t)c.b, now);
            // The standards of Alle Geräte and the values of one device.
            else if (c.kind == display::HubCmd::Kind::AllSet)
                hubDevices.setStandard(hubView, c.a, c.b > 255 ? 255 : (uint8_t)c.b, now);
            else if (c.kind == display::HubCmd::Kind::ChargeAll)
                hubDevices.setStandard(hubView, display::HubStandards::kCharge, c.a ? 1 : 0, now);
            else if (c.kind == display::HubCmd::Kind::DevSet)
                hubDevices.setOne(c.mac, c.a, c.b > 255 ? 255 : (uint8_t)c.b, now);
            else if (c.kind == display::HubCmd::Kind::JoinStart)
                coreManager->pairStart(now);
            else if (c.kind == display::HubCmd::Kind::JoinStop)
                coreManager->pairStop();
            else if (c.kind == display::HubCmd::Kind::MoveTake) {
                if (!hubView.session && !coreManager->moveTake(c.a ? c.mac : nullptr, now))
                    Logger::w("[hub] no buzzer taken in: the network key is missing or changes");
            } else if (c.kind == display::HubCmd::Kind::KeyIn)
                fleetManager.keyPairTap(c.a, now);
            else if (c.kind == display::HubCmd::Kind::NetSetup) {
                bool created = false;
                coreManager->offer(now, created);
            } else if (c.kind == display::HubCmd::Kind::NetRekey) {
                // Outside a session: devices in a session would lose it.
                if (!hubView.session) coreManager->rekey(now);
            } else if (c.kind == display::HubCmd::Kind::Wlan) {
                char ssid[33] = "", pass[64] = "";
                if (c.a == (uint8_t)display::WlanAct::Try && !hubUi.takeWlan(ssid, pass)) return;
                hubWlan->command((display::WlanAct)c.a, c.b, ssid, pass, now);
                memset(pass, 0, sizeof(pass));
            } else if (c.kind == display::HubCmd::Kind::Setting) {
                hubLink->pickSetting(c.a, (uint16_t)(c.mac[0] | (c.mac[1] << 8)), (int16_t)c.b,
                                     now);
            } else if (c.kind == display::HubCmd::Kind::CardDo) {
                hubLink->cards().tap(display::CardAct::parse(c.a, c.b, c.mac), 0, 0,
                                     Config::get().deviceName, now);
#if FEATURE_USB_DRIVE
            } else if (c.kind == display::HubCmd::Kind::CardToLaptop) {
                if (!hubDiag->busy()) usbDrive.offer();
#endif
            } else if (c.kind == display::HubCmd::Kind::HubName) {
                // Shown at once here and on the other hubs; the host name
                // follows at the next start.
                char name[sizeof(DeviceConfig::deviceName)];
                if (hubUi.takeText(name, sizeof(name)) && display::hubname::valid(name)) {
                    strlcpy(Config::get().deviceName, name, sizeof(Config::get().deviceName));
                    if (!Config::save()) Logger::e("[hub] name could not be stored");
                    hubSync->setName(name);
                    Logger::i("[hub] name %s", name);
                }
            } else if (c.kind == display::HubCmd::Kind::RoomColor) {
                if (!gameSession.storeRoomColor(c.a))
                    Logger::e("[hub] room colour could not be stored");
            } else if (c.kind == display::HubCmd::Kind::OwnRoom) {
                hubSync->setOwnRoom(c.a != 0);
                // Its own room in a colour no other room in reach has.
                if (c.a) {
                    uint8_t color = gameSession.roomColor();
                    for (uint8_t tries = 0; tries < game::room::kCount; tries++) {
                        bool taken = false;
                        for (uint8_t i = 0; i < hubView.roomCount; i++)
                            if (hubView.rooms[i].color == color) taken = true;
                        if (!taken) break;
                        color = game::room::next(color);
                    }
                    if (color != gameSession.roomColor()) gameSession.storeRoomColor(color);
                }
            } else if (c.kind == display::HubCmd::Kind::LaptopOff)
                gameSession.link()->closeFor(60000, now);
            else if (c.kind == display::HubCmd::Kind::SdRemount) {
                if (_sdCard.remount()) hubLog->retryNow();
            } else if (c.kind == display::HubCmd::Kind::PowerOff) {
                hubPowerOff();
            } else if (c.kind == display::HubCmd::Kind::ClockSet) {
                hubClockSet((uint32_t)c.mac[0] | (uint32_t)c.mac[1] << 8 |
                                (uint32_t)c.mac[2] << 16 | (uint32_t)c.mac[3] << 24,
                            timesync::Source::Hand);
            } else if (c.kind == display::HubCmd::Kind::DiagSave) {
                hubDiagStart(now);
            } else if (display::HubAside::takes(c.kind)) {
                hubAside->handle(c, hubView.session, now);
            } else
                hubGame.handle(c, now);
        };
        display::HubCmd cmd;
        while (hubUi.popCmd(cmd)) {
            if (cmd.kind == display::HubCmd::Kind::Role) {
                static const uint8_t zero[6] = {};
                hubSync->setRole(cmd.a, hubView.roleLock != 0,
                                 memcmp(cmd.mac, zero, 6) != 0 ? cmd.mac : nullptr);
            } else if (hubSync->tutor() && display::HubSync::forwards(cmd.kind)) {
                hubSync->forward(cmd, hubView.round, now);
            } else if (hubSync->allowed(cmd, now)) {
                run(cmd);
            }
        }
        // Actions of tutor hubs, as if tapped here.
        while (hubSync->popRequest(cmd, hubView))
            if (hubSync->allowed(cmd, now)) run(cmd);
        hubResetTick(now);
        hubDiagTick();
#if FEATURE_USB_DRIVE
        usbDrive.tick();
#endif
    }
#endif
    // Device states, fleet frames, update all, factory test (src/fleet/).
    fleetManager.tick(now);
    // Core messages, the key offer and pairing (src/core/).
    coreManager->tick(now);
    wifiStore.tick(now);
#ifdef BOARD_BUZZERBOARD
    soundPlayer.setState(gameSession.isBridge(), fleetManager.dimmed(),
                         fleetManager.chargingMode());
    vibrationPlayer.setState(gameSession.isBridge(), fleetManager.dimmed(),
                             fleetManager.chargingMode(), vsysForVibration());
    // Switched on with the power key on battery (owner, 2026-12-15): the
    // greeting once, on the first pass, and a tap.
    static bool greetChecked = false;
    if (!greetChecked) {
        greetChecked = true;
        if (esp_reset_reason() == ESP_RST_POWERON && power.onBattery()) {
            soundPlayer.greet();
            vibrationPlayer.tap();
        }
    }
#endif
    // Charging mode and standby: no WiFi, AP, web, OTA, MQTT, time or
    // scene/playlist sync; channel search and fleet frames go on.
    const bool fleetInactive = fleetManager.radioInactive();
    const bool fleetUpdate = fleetManager.updateRunning();
    const bool fleetSweep = fleetManager.channelSweep();
    // The channel follows the hubs (src/mesh/HubSeek.h), every 10 ms: a hub's
    // call lasts 60 ms. The bridge's channel sweep (fleet `update`) sets the
    // channel itself.
#if FEATURE_DISPLAY
    const bool moving = false;
#else
    // Nor while a buzzer looks for another hub (src/core/CoreMove.h).
    const bool moving = coreManager->moving().holdsRadio();
#endif
    if (!gameQuiet && !fleetSweep && !moving && !_otaActive &&
        now - _lastHubSeekMs >= HUB_SEEK_TICK_MS) {
        _lastHubSeekMs = now;
        channelMgr.tick();
    }
#else
    const bool gameQuiet = false;
    const bool fleetInactive = false;
    const bool fleetUpdate = false;
    const bool fleetSweep = false;
#endif
    const bool radioIdle = gameQuiet || fleetInactive;

    // Idle OTA polling is throttled with everything else; once a transfer is
    // actually in flight (_otaActive), run every pass so flashing isn't slowed.
    if (Config::get().otaEnabled && !radioIdle && (slowTick || _otaActive) &&
        !power.updateBlockReason())
        ArduinoOTA.handle();
    if (slowTick && !radioIdle) webServer.loop();

    Updater::State updState = Updater::status().state;

    // Hand back a temporary WiFi connection once the OTA op that needed it
    // has actually settled (Idle or Error) — not just once it connected,
    // since Updater's checks/applies run asynchronously on their own task
    // and need the radio for their whole duration. Must run before the
    // Downloading/Done early-return below, which skips wifiElection.tick()
    // (and everything else) entirely while a download is in flight.
    if (updState == Updater::State::Idle || updState == Updater::State::Error)
        wifiElection.releaseTemporary();

    if (updState == Updater::State::Downloading || updState == Updater::State::Done) {
        int progress = Updater::status().progress;
#if FEATURE_GAME
        // The Buzzerboard shows the fleet's update display, animated.
        if (fleetManager.hasLight() && now - _lastPatternTickMs >= PATTERN_TICK_INTERVAL_MS) {
            _lastPatternTickMs = now;
            fleetManager.renderUpdate(now,
                                      updState == Updater::State::Done ? 100 : (uint8_t)progress);
        }
#endif
        if (updState != _lastUpdateState || progress != _lastUpdateProgress) {
            _lastUpdateState = updState;
            _lastUpdateProgress = progress;
            mqtt.publishUpdateState();
#if FEATURE_GAME
            if (fleetManager.hasLight()) return;
#endif
            for (uint8_t i = 0; i < MAX_LIGHTS; i++) {
                if (!_leds[i]) continue;
                if (updState == Updater::State::Done)
                    _runners[i].showUpdateDone();
                else
                    _runners[i].showUpdateProgress((uint8_t)progress);
            }
        }
        return;
    }
    if (updState != _lastUpdateState) mqtt.publishUpdateState();
    _lastUpdateState = updState;

    if (!_otaActive && slowTick) {
#if !FEATURE_GAME
        channelMgr.tick();
#endif
        mesh.tick();
        // A fleet update connects WiFi also from charging mode. WiFi stays off
        // while the channel search keeps it parked, except for an update.
        if (!gameQuiet && !fleetSweep && (!fleetInactive || fleetUpdate) &&
            (!channelMgr.wifiParked() || wifiElection.holding()))
            wifiElection.tick();
#if FEATURE_DISPLAY
        // The hub tries its stored networks in the background (owner,
        // 2026-12-17), outside a session and while it leads its channel.
        {
            hubwifi::Env w;
            w.connected = WiFi.status() == WL_CONNECTED;
            w.trying = wifiElection.isAttempting() || wifiElection.holding();
            w.may = Config::wifiCount() > 0 && !gameQuiet && !fleetSweep && !fleetInactive &&
                    !channelMgr.wifiParked() && !channelMgr.followsHub() && hubSeekEnv().free;
            if (hubWifi.tick(w, now)) wifiElection.tryConnect();
        }
#endif
        if (!radioIdle) {
            if (_startupUpdateCheckPending && wifiElection.isAdvertisableConnected()) {
                _startupUpdateCheckPending = false;
                Logger::i("[upd] WiFi election connected; running deferred startup check");
                Updater::checkAsync();
            }
            TimeSync::tick();
            mqtt.loop();
        }

        battery.tick();
        const auto& bs = battery.status();
        if (bs.present != _lastBatteryPresent || bs.percent != _lastBatteryPercent ||
            bs.state != _lastBatteryState) {
            _lastBatteryPresent = bs.present;
            _lastBatteryPercent = bs.percent;
            _lastBatteryState = bs.state;
            mqtt.publishBatteryState();
            publishTelemetry();
        }
    }
    if (!_otaActive && backgroundTick) {
#ifdef BOARD_BUZZERBOARD
        hallKeys.tick(now);  // the Hall keys before ButtonManager reads them
#endif
        buttonManager.tick();
        if (!radioIdle) {
            sceneSync->tick();
            playlistSync->tick();
        }
    }

#if FEATURE_GAME
    const uint32_t patternTickMs = boardDetected() && !gameQuiet && !fleetManager.standby()
                                       ? FLEET_TICK_INTERVAL_MS
                                       : PATTERN_TICK_INTERVAL_MS;
#else
    const uint32_t patternTickMs = PATTERN_TICK_INTERVAL_MS;
#endif
    if (!_otaActive && now - _lastPatternTickMs >= patternTickMs) {
        _lastPatternTickMs = now;
#if FEATURE_GAME
        if (meshTestLed && meshRouter->testActive() && !fleetManager.standby()) {
            // Mesh test: the device's place in the tree over everything else.
            game::Rgb px[game::kLedCount];
            meshnet::renderMeshTest(*meshRouter, game::kBuzzerboardZones, now, px);
            uint8_t lvl = showLevel();
            for (uint16_t i = 0; i < game::kLedCount; i++)
                meshTestLed->setPixel(i, scaleToLevel(px[i].r, lvl), scaleToLevel(px[i].g, lvl),
                                      scaleToLevel(px[i].b, lvl));
            meshTestLed->show();
            meshTestShown = true;
        } else if (meshTestShown) {
            meshTestShown = false;
            applyAllLights();
        } else if (fleetManager.overridesLeds()) {
            // Identify, pairing, light off and parked: over the session's LEDs.
            fleetManager.render(now);
        } else if (gameSession.ownsLeds()) {
            gameSession.render(now);
        } else if (fleetManager.ownsLeds()) {
            fleetManager.render(now);
        } else {
            // The fleet's display ended: repaint from the config, the pattern
            // from phase 0.
            if (fleetManager.takeLedsReleased()) {
                applyAllLights();
                for (uint8_t i = 0; i < MAX_LIGHTS; i++)
                    if (_leds[i]) _runners[i].resetPhase();
            }
            for (uint8_t i = 0; i < MAX_LIGHTS; i++)
                if (_leds[i]) _runners[i].tick();
            // Invite ring over the pattern; once it ends, repaint from the config.
            if (gameSession.renderOverlay(now) == GameManager::Overlay::Ended) applyAllLights();
            // Maintenance AP open: the status dot pulses blue.
            if (fleetManager.renderOverlay(now) == FleetManager::Overlay::Ended) applyAllLights();
        }
#else
        for (uint8_t i = 0; i < MAX_LIGHTS; i++)
            if (_leds[i]) _runners[i].tick();
#endif
    }
}
