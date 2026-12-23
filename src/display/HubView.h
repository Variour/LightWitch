#pragma once
#include <stdint.h>
#include <string.h>

#include "../config/CapWords.h"
#include "../game/Bridge.h"
#include "HubCards.h"
#include "HubMove.h"
#include "HubSettings.h"
#include "HubStore.h"
#include "HubUpdate.h"
#include "HubWlan.h"
#include "MeetQuestion.h"
#include "PresenterKeys.h"

namespace display {

// One device the hub knows, from its FleetStatus (outside a session), its
// FleetInfo (name, role, settings, details) and the bridge's table (in the
// session). Filled by HubDevices (src/display/HubDevices.h).
struct HubDev {
    enum class State : uint8_t {
        Playing,   // in the session and heard
        Away,      // in the session, switched off or not heard for HubView::kPresentMs
        Nearby,    // active, not in the session
        Charging,  // charging mode
        Standby,   // standby (LEDs off, radio low duty)
        Parked,    // offline mode: dark, listens only to the hub
        Updating,  // fleet update running
        Gone,      // not heard for HubDevices::kGoneMs
        // In another main hub's session (owner, 2026-12-10; HubSync, from
        // that hub's member list): room = its index in HubView::rooms.
        Elsewhere,
    };
    uint8_t mac[6];
    uint16_t n;       // number, 0 = none
    uint16_t pseudo;  // shown for an anonymous device in place of its name
    char name[13];    // display name ("Wal"), empty: unknown or anonymous
    uint16_t nameNo;  // number in the device name ("buzzer-12-koi": 12), 0 = none
    // The figure the player picked (owner, 2026-12-08: neutral devices), 0 =
    // none or anonymous. Shown in place of nameNo and n where set.
    uint8_t avatar;
    uint8_t room;    // State::Elsewhere: index in HubView::rooms
    uint8_t pickAt;  // pick round: the figure under its frame, 0 = none
    uint8_t mark;    // pick round: its frame's colour mark (QuizMarks), game::kNoMark = none
    State state;
    bool inSession;
    bool teacher;
    bool operates;    // operates the session between rounds (#573)
    bool kid;         // a kid plays (#573)
    bool anonymous;   // plays anonymously
    bool dark;        // light switched off from the hub
    bool answered;    // the open round has its value
    uint8_t outcome;  // resolved round: 0 none, 1 right, 2 wrong, 3 no answer
    // The answer it gave, like answered only where it plays visibly in a
    // visible round (owner, 2026-12-15: its figure jumps to its answer), 0 =
    // none; score: its right answers in the hub's session, anonymous rounds
    // left out (the participants' list, Rangliste).
    uint8_t value;
    uint8_t score;
    bool usb;
    bool charging;    // on the cable with current into the battery (fleet::charging)
    uint8_t battery;  // percent, game::kNoBattery = unknown
    int8_t rssi;
    uint8_t lage;     // game::Lage it stands in, 0 = unknown
    uint8_t lageSet;  // game::Lage set from the hub, 0 = the round decides
    uint32_t fw;
    // Version, board and capabilities, from the session status or the
    // FleetInfo; reported: one of them came in.
    caps::Ident ident;
    bool reported;
    bool outdated;    // reported and older than HubView::newest
    bool autoUpdate;  // FleetInfo: auto-update on
    // Details (FleetInfo kind details), valid with detailsKnown.
    bool detailsKnown;
    uint32_t detailsAgeS;  // seconds since the details came in
    uint32_t uptimeS;
    uint8_t resetReason;  // esp_reset_reason_t
    uint16_t heapKb;      // free internal heap
    uint8_t hops;         // mesh hops to the root, 0xFF = none
    int8_t txDbm;
    uint8_t channel;
    uint16_t errors;  // fleet::kErr* bits
    // Battery (2026-12-08, docs/techlog.md, HubEnergy): the runtime left in
    // minutes as estimated from the device's reports, 0 = unknown (no
    // report yet, on USB); a computer on its USB data lines
    // (fleet::kFlagUsbData); the mean drain in mA, 0 = unknown; the usable
    // capacity learned from its count, 0 = none yet.
    uint16_t runtimeMin;
    bool usbData;
    uint16_t drainMa;
    uint16_t capMah;
    uint8_t updErr;  // fleet::UpdateError of its last fleet update
    // Its firmware is in, its web interface still to come (docs/usb-link.md,
    // `updErr`); updErr is `download` then.
    bool uiMissing;
    // Charge target (fleet::Target): 0 store (about 80 %), 1 event (full),
    // 0xFF = unknown.
    uint8_t chargeTarget;
    // Minutes a full charge to the store / event target lasts in a session
    // (HubEnergy::fullRuntimeMin), for choosing the target.
    uint16_t fullStoreMin;
    uint16_t fullEventMin;
    // Why the hub marks it with "!" (kWarn* bits, docs/techlog.md): its
    // runtime left is below HubView::needMin, or its learned capacity is
    // well below the others'.
    uint8_t warn;
    static constexpr uint8_t kWarnNeed = 1u << 0;
    static constexpr uint8_t kWarnWeakCell = 1u << 1;
    // Power saving level 0-2 from its report (HubDevOp::Save), and the
    // runtime left estimated for level 1 and 2 (savedRuntimeMin), 0 = unknown.
    uint8_t save;
    uint16_t saveMin[2];
    // The level the hub offers at "!" (saveOffer): 1, or 2 when level 1
    // does not reach the need (owner, 2026-12-08); 0 = none.
    uint8_t saveOffer;
    // Its last help mark (owner, 2026-12-15, #603): the running number
    // 1-255 while the device reports it, 0 = none.
    uint8_t help;
    // Volume 0-10 and light 0's brightness 0-255 as the device reports them
    // (owner, 2026-12-17, fleet::SettingsReport); setFlags fleet::kSet*, 0 =
    // not reported yet, with the vibration level (fleet::vibeLevel).
    uint8_t setFlags;
    uint8_t volume;
    uint8_t bright;
    // Its WiFi list (#585, HubWlanDevs.h) from its FleetStatus: one came in;
    // it has a network stored; its firmware reports which list; the list's
    // tag and fleet::WifiState of its last try.
    bool wlanHeard;
    bool wlanStored;
    bool wlanReported;
    uint8_t wlanTag;
    uint8_t wlanState;
    // Rest state and radio counters from its last status, for the technical
    // log (fleet::DiagReport).
    fleet::DiagReport diag;

    // A hub in HubView::hubs (owner, 2026-12-15): what HubSync heard of it,
    // valid with hubHeard: its role (game::kHubRole*), the session it runs
    // (0 = none) and its room colour (game::room).
    bool hubHeard;
    uint8_t hubRole;
    uint16_t hubSession;
    uint8_t hubColor;

    // Buzzer teilen (game/Share.h): the people at this buzzer, 0 or 1 = one;
    // person 2-4: this entry is one of them (HubView::playCount).
    uint8_t people;
    uint8_t person;

    // Without a session (docs/room-games.md, HubAside): 0 = nothing, else
    // what it does with its colour in the low bits: a Feedback-Buzzer's
    // fleet::AsideFb, its group from 1, its colour in Farben-Crash.
    static constexpr uint8_t kAsideFb = 0x10, kAsideGroup = 0x20, kAsideCrash = 0x30;
    uint8_t aside;
    uint8_t asideNo() const { return aside & 0x0F; }
    bool feedback() const { return (aside & 0xF0) == kAsideFb; }

    // On a cable: USB power, a computer on its data lines or charging mode.
    bool onUsb() const { return usb || usbData || state == State::Charging; }
    // Netz abgeben for every device reaches it: heard, not in an update and
    // not in another main hub's session.
    bool canGiveNet() const {
        return !isHub() && state != State::Gone && state != State::Away &&
               state != State::Updating && state != State::Elsewhere;
    }
    // A hub by its board (FleetInfo).
    bool isHub() const {
        return ident.board == caps::kBoardHubC5 || ident.board == caps::kBoardHubS3;
    }
};

// The keys of the answers of a quiz question (the console's answerSlots):
// two answers on Up and Down, three on Up, Right, Down, four on every
// direction. Returns the slot (1 up, 2 right, 3 down, 4 left) of answer k.
inline uint8_t quizSlot(uint8_t count, uint8_t k) {
    if (count == 2) return k == 1 ? 1 : 3;
    return k;
}

// The modes in the order of HubView::mode (docs/glossary.md "Modes").
enum class HubMode : uint8_t { Direct = 0, Presentation = 1, Showtime = 2, Api = 3 };
// The mode's name on the screen and in the session log.
inline const char* hubModeName(uint8_t m) {
    static const char* const kNames[4] = {"Direkt", "Präsentation", "Showtime", "API"};
    return m < 4 ? kNames[m] : kNames[0];
}

// Bedienen (#573): who operates the hub's session between rounds besides the
// hub and the Presenter-Buzzer.
enum class HubOperate : uint8_t { Teacher = 0, Operators = 1, All = 2 };

// Who changed a round's result (#589, docs/glossary.md "Corrections"): the
// program on the cable, the hub's screen, its Presenter-Buzzer or a Tutor-Hub.
enum class HubSrc : uint8_t { Program = 0, Hub = 1, Teacher = 2, Tutor = 3 };

struct PastRound;    // HubRounds.h
struct RoundDetail;  // HubLogRows.h
struct SessionEnd;   // HubEnd.h

// Buzzers without a session (docs/room-games.md, HubAside), for the hub's
// screen; which buzzer does what: HubDev::aside.
struct HubAsideView {
    static constexpr uint8_t kBuzzers = 3;
    static constexpr uint16_t kAgoUnknown = 0xFFFF;
    enum class Fb : uint8_t {
        None,
        Pick,    // set up: count of want buzzers pressed
        Run,     // they count
        Ending,  // the last counts come in
        Done,    // saved, or not (Saved)
    };
    enum class Saved : uint8_t { No, Yes, Failed };
    struct One {
        uint8_t mac[6];
        uint8_t value;    // fleet::AsideFb
        bool read;        // its counts came in at least once
        bool near;        // in reach
        uint16_t agoMin;  // minutes since its counts came in, kAgoUnknown without a clock
    };
    Fb fb = Fb::None;
    uint8_t want = 0;
    uint8_t count = 0;
    One one[kBuzzers] = {};
    uint16_t counts[3] = {};  // red, yellow, green
    uint8_t colors = 0;       // the ones in use: bit 0 red, 1 yellow, 2 green
    uint32_t start = 0;       // UTC, 0 = unknown
    Saved saved = Saved::No;

    enum class Game : uint8_t {
        None,
        Call,  // the buzzers are called, next: for what
        Few,   // fewer than two answered
        Groups,
        Crash,
        Over,  // Farben-Crash is over
    };
    Game game = Game::None, next = Game::None;
    uint8_t groups = 0;
    uint8_t minutes = 0;
    uint8_t players = 0;
    uint16_t leftS = 0;
    uint16_t total = 0;  // bumps of all together
};

// What the hub display shows, filled each refresh from the bridge, the
// device registry, the hub's game controller and the pairing state.
// Counts and numbers only: no round content (questions, answers as text)
// reaches the hub.
struct HubView {
    static constexpr uint8_t kMaxDevs = 40;
    static constexpr uint8_t kMaxValue = 24;  // scale steps, choice keys 1-5
    static constexpr uint8_t kOrder = 8;      // race: arrivals listed

    // Session
    bool session = false;
    uint16_t sessionId = 0;
    bool console = false;  // console connected over USB (gateway link open)
    bool leads = false;    // the hub leads: no console, it admits and runs rounds
    // The session started at the hub (owner, 2026-12-08): the hub leads, a
    // console on the cable waits until it ends (consoleWaits; console false).
    bool local = false;
    bool consoleWaits = false;
    // The program on the cable, as its `link hello` names it ("" = none named).
    char linkClient[24] = "";
    // How the buzzers are used (owner, 2026-12-12, docs/glossary.md
    // "Modes"): Direkt without a program on the cable, else the mode the
    // program names in its link hello (HubMode).
    uint8_t mode = 0;
    // The hub and that program do not fit (game::LinkFit): which is older.
    uint8_t linkFit = 0;
    uint8_t linkClosedS = 0;  // "Laptop trennen": seconds until a laptop may connect again
    uint8_t sdState = 0;      // the SD card: 0 none, 1 in the hub, 2 a computer has it (S3 drive)
    bool logFail = false;     // a row of the session log could not be written (HubLog::failed)
    // The laptop left a session of the console's (owner, 2026-12-11):
    // seconds until the hub ends it, 0 = no laptop left.
    static constexpr uint8_t kLaptopGoneS = 30;
    uint8_t laptopGoneS = 0;
    uint8_t channel = 0;
    bool login = false;
    bool secret = false;     // anonymity "secret" (only sums); false = "hidden"
    bool ask = false;        // players are asked to choose name or anonymous
    uint32_t sessionMs = 0;  // since this hub saw the session start

    // Devices, sorted: session numbers first, then the rest by number.
    uint8_t devCount = 0;
    HubDev dev[kMaxDevs];
    // Buzzer teilen (owner, 2026-12-21, game/Share.h): behind the devices, up
    // to dev[playCount - 1], the persons 2-4 at shared buzzers as far as they
    // fit, each with its own answer, result and score and the figure and name
    // of its buzzer. What concerns devices loops to devCount, what concerns
    // players to players(); the counts of the round hold every person.
    uint8_t playCount = 0;
    game::share::Mode sharing = game::share::Mode::Off;
    uint8_t players() const { return playCount > devCount ? playCount : devCount; }
    // Calls fn(person's entry) for everyone at the buzzer d, person 1 first.
    template <typename Fn>
    void eachAt(const HubDev& d, Fn fn) const {
        fn(d);
        for (uint8_t i = devCount; d.people > 1 && i < players(); i++)
            if (game::share::deviceOf(dev[i].n) == d.n) fn(dev[i]);
    }
    // The people at the buzzer d, those with an answer, and those right.
    static uint8_t peopleAt(const HubDev& d) { return d.people > 1 ? d.people : 1; }
    uint8_t answeredAt(const HubDev& d) const {
        uint8_t n = 0;
        eachAt(d, [&](const HubDev& p) { n += p.answered || p.outcome == 1 || p.outcome == 2; });
        return n;
    }
    uint8_t rightAt(const HubDev& d) const {
        uint8_t n = 0;
        eachAt(d, [&](const HubDev& p) { n += p.outcome == 1; });
        return n;
    }
    // Every one of them has an answer.
    bool allInAt(const HubDev& d) const {
        uint8_t n = 0;
        eachAt(d, [&](const HubDev&) { n++; });
        return answeredAt(d) >= n;
    }
    uint8_t bestAt(const HubDev& d) const {
        uint8_t best = 0;
        eachAt(d, [&](const HubDev& p) { best = p.score > best ? p.score : best; });
        return best;
    }
    // The device a person sits at, the entry itself for a device.
    const HubDev& deviceOf(const HubDev& d) const {
        const HubDev* at = d.person > 1 ? byNumber(game::share::deviceOf(d.n)) : nullptr;
        return at ? *at : d;
    }
    // The other hubs in reach, apart from the devices (owner, 2026-12-15:
    // the Geräte page lists them first, in a look of their own).
    static constexpr uint8_t kHubs = 4;
    uint8_t hubCount = 0;
    HubDev hubs[kHubs];
    // The newest firmware the hub knows: its own or a newer one a device
    // reports. "Update all" brings the outdated devices to it.
    fwver::Version newest{};
    uint16_t outdated = 0;  // devices marked outdated
    uint16_t members = 0;   // in the session, teachers left out
    uint16_t present = 0;   // members heard within kPresentMs and not switched off
    uint16_t lowBattery = 0;
    uint16_t nearby = 0;  // heard, not in the session
    // The shortest runtime left among the heard devices on battery (in the
    // session, else all), in minutes, 0 = none known; weakest = its index in
    // dev, -1 = none.
    uint16_t weakestMin = 0;
    int16_t weakest = -1;
    // The same devices with less than kWarnMin left: the first page warns.
    uint8_t lowRuntime = 0;
    uint16_t storeTarget = 0;  // heard devices that charge to the store target only
    // The weakest heard device's minutes from a full charge to the store /
    // event target, 0 = no device.
    uint16_t fleetStoreMin = 0;
    uint16_t fleetEventMin = 0;
    // How long the event still runs, in minutes (HubCmd Need), 0 = not set;
    // shortCount = devices whose runtime left is below it.
    uint16_t needMin = 0;
    uint8_t shortCount = 0;

    // Round
    game::RoundType type = game::RoundType::Idle;
    game::Phase phase = game::Phase::Closed;
    uint16_t round = 0;
    uint16_t roundNo = 0;  // shown: the hub counts its own rounds, else the id
    bool opened = false;
    uint32_t countdownMs = 0;  // round or answer time, 0 = no limit
    uint32_t remainingMs = 0;
    uint16_t keyMask = 0;
    bool firstOnly = false;  // the first press counts, no taking back
    bool anonymous = false;
    // Every given answer counts (owner, 2026-12-15): members with a value,
    // also those out of reach since; answeredAway of them out of reach.
    uint16_t answered = 0;
    uint16_t answeredAway = 0;
    // The members that count in the round: those in reach and those that
    // answered before they went out of reach. right + wrong + without an
    // answer add up to it.
    uint16_t inRound() const { return present + answeredAway; }
    uint16_t answering = 0;
    uint16_t winner = 0;
    bool winnerWrong = false;
    bool verdictKnown = false;  // race: winner was rated right
    // Schnellrunde: the Urteil on each arrival in order, a Verdict
    // (HubRounds.h); judged: one can be taken back.
    uint8_t verdicts[kOrder] = {};
    bool judged = false;
    // As the round has it: a choice's right key value 1-5 (a mask with the
    // bridge's multi), a rainbow scale's step 1-21, 0 = none.
    uint8_t correct = 0;
    // Choice: its right answers as a mask, bit v - 1 for the answer value v
    // (game::rightMask), 0 = not resolved; also a result at the hub only.
    uint8_t rights = 0;
    // Choice, open (owner, 2026-12-12, Direkt): the right answers marked at
    // the hub during the question, a mask like rights. Only hubs show them;
    // closing the round resolves with them.
    uint8_t marks = 0;
    // The round takes several right answers (owner, 2026-12-19): the hub's
    // Frage with mehrere richtige, or a result with several.
    bool multi = false;
    // The answers of the round that are right ones, counted.
    uint16_t rightCount() const {
        uint16_t n = 0;
        for (uint8_t v = 1; v <= 5; v++)
            if (rights & (1u << (v - 1))) n += counts[v];
        return n;
    }
    // The settings of the hub's rounds (owner, 2026-12-15, the line under
    // the strip, changeable in the round): anonLevel 0 Sichtbar, 1 Anonym, 2
    // Hardware-anonym (secret); timeIdx 0 ohne, 1 15 s, 2 30 s, 3 60 s
    // (kHubTimes); share: the Auflösung goes to the buzzers (An alle), else
    // only the hubs and the log have it (Nur am Hub).
    uint8_t anonLevel = 0;
    uint8_t timeIdx = 0;
    bool share = true;
    // Töne (owner, 2026-12-16, fourth field of the line): a game::Tones,
    // Nur Sieger from the start.
    uint8_t tones = (uint8_t)game::Tones::Winners;
    // The standards for all devices (owner, 2026-12-16, Alle Geräte,
    // HubStandards): sent to every device in reach and kept there; devices
    // that come later get them too. volume 0-10 (sound::kVolumeMax), bright a
    // step of fleet::kBrightnessSteps, charge 0 80 %, 1 voll, 2 nach
    // Einsatzzeit (needMin), vibe 0 Aus, 1 Leicht, 2 Mittel, 3 Stark
    // (owner, 2026-12-21).
    uint8_t allVolume = 2;
    uint8_t allBright = 2;
    uint8_t allCharge = 0;
    uint8_t allVibe = 2;
    // The hub's running round: its HubPreset (0xFF = not the hub's) and
    // whether it asks for the right answer (Quizfrage; else an Abstimmung).
    // hubOnly: correct is set at the hub only, the buzzers did not get it.
    uint8_t roundPreset = 0xFF;
    bool roundQuiz = false;
    bool hubOnly = false;
    // The console's round is an Abstimmung (`hub round` with poll): closed,
    // it shows Ergebnisbalken as the hub's own.
    bool roundPoll = false;
    // Presenter-Zeile (owner, 2026-12-17): the hub's state as the
    // Presenter-Buzzer's keys see it (PresenterKeys.h); on a Tutor-Hub the
    // main hub's.
    PresenterCtx presenter;
    // Its last press for 1.5 s: the game::Key + 1, 0 = none; held for 1 s.
    uint8_t presenterPress = 0;
    bool presenterPressHold = false;
    // The last round the hub started (Nochmal): HubPreset, 0xFF = none;
    // a Quizfrage, with mehrere richtige.
    uint8_t lastPreset = 0xFF;
    bool lastQuiz = false;
    bool lastMulti = false;
    bool lastVotes = false;  // Stimmen verteilen
    // HubSrc of the round's result as it stands (HubLog).
    uint8_t resultSrc = 0;
    // Bedienen (#573, docs/glossary.md): who operates the hub's session
    // between rounds, HubOperate; operating: operators can act now (Bereit),
    // the hub hides the question offered; operatedBy: the device that acted
    // last, for the header, 0 = none.
    uint8_t operate = 0;
    bool operating = false;
    uint16_t operatedBy = 0;
    uint8_t min = 0, max = 0;
    bool rainbow = false;
    // Pause (owner, 2026-12-21, docs/glossary.md): it runs, and who started
    // it (Bridge::PauseBy). hold and allow: how the round is held, for the
    // Pausenblatt (HubPause.h); direct: a program's game runs, its screen
    // says what the keys do.
    bool paused = false;
    uint8_t pauseBy = 0;
    game::Hold hold = game::Hold::Frei;
    uint8_t allow = 0;
    bool direct = false;
    // index = value; Stimmen verteilen: the votes on answer 1-4
    uint16_t counts[kMaxValue + 1] = {};
    uint32_t valueSum = 0;
    uint16_t valueCount = 0;
    uint16_t order[kOrder] = {};  // race: numbers by arrival
    uint8_t orderCount = 0;
    // Melden (owner, 2026-12-15): a race round where the big button raises
    // the hand; order holds the hands up in line, orderWaitS how long each
    // waits in seconds.
    bool raise = false;
    bool tilt = false;  // a scale set by tilting (the main hub knows it)
    uint16_t orderWaitS[kOrder] = {};
    uint8_t roundSeconds = 0;  // hub round: its time limit, 0 = none
    uint16_t withdrawn = 0;    // round taken back while open: it counts nowhere
    // "Zeit nach dem Vorlesen" (owner, 2026-12-21, docs/glossary.md):
    // readFirst the setting; clockWait: the open round's time waits for
    // "Zeit starten", its seconds, 0 = it does not (HubClock.h).
    bool readFirst = false;
    uint8_t clockWait = 0;
    // Everybody has answered: seconds until the round closes by itself, 0 =
    // it does not.
    uint8_t closesIn = 0;
    // The round is the Proberunde: it counts nowhere.
    bool practice = false;

    // Pick round (owner, 2026-12-08): the figures 1-pickCount on a grid of
    // pickCols columns, a frame per device (HubDev pickAt, mark).
    bool pick = false;
    uint8_t pickCount = 0, pickCols = 0;
    uint16_t picked = 0;  // members with a figure
    // Setting "Avatare": players pick a figure at the start of the hub's
    // session (true) or keep the device's own (false).
    bool avatarsPick = false;
    bool pickReady = false;  // figures known (HubGame::setFigures)

    // Quiz mode (HubQuiz, owner 2026-12-07)
    static constexpr uint8_t kQuizAll = 0xFF;  // every category
    static constexpr uint8_t kQuizCats = 64;
    bool quizOn = false;
    uint8_t quizState = 0;  // HubQuiz::State: 0 no card, 1 reading, 2 ready, 3 no questions
    uint8_t quizFiles = 0, quizFilesDone = 0;
    uint8_t quizLevel = 1;  // a QuizLevel
    uint8_t quizCat = kQuizAll;
    uint16_t quizNo = 0;      // questions asked in this quiz
    bool quizAsking = false;  // the round shows the quiz question quizQ
    // Ready between two questions (owner, 2026-12-08): quizQ is the question
    // offered next, not asked yet. Also once the asked one closed: nextQ.
    bool quizOffer = false;
    // The quiz runs for a Zufallsfrage of the flow only: after it Weiter goes
    // back to the session.
    bool quizOnce = false;
    bool quizEmpty = false;   // no question left for the category and level
    uint8_t quizSeconds = 0;  // time per quiz question, 0 = none
    struct QuizCat {
        uint8_t id;
        uint16_t open, total;  // at quizLevel: not played yet, all
        const char* name;
        // Bonus (#592): 0 a regular category, 1 Bonus switched off, 2 on.
        // quizCats lists the regular ones first.
        uint8_t bonus;
    };
    QuizCat quizAll = {kQuizAll, 0, 0, "", 0};
    QuizCat quizCats[kQuizCats] = {};
    uint8_t quizCatCount = 0;
    const QuizQuestion* quizQ = nullptr;
    // The question offered next, also while the asked one shows resolved
    // (owner, 2026-12-15: in sight before Weiter); only on this hub.
    const QuizQuestion* nextQ = nullptr;
    // Kennenlernfragen (owner, 2026-12-21, HubMeet): its State; the Anlass
    // and Kategorie picked with the Kategorien of that Anlass; meetQ the
    // question previewed; meetAsking: the round asks one (roundQ, a Skala
    // with its poles as answers); meetNext the one that follows it.
    uint8_t meetState = 0;
    uint8_t meetWhen = 0;
    uint8_t meetCat = kQuizAll;
    QuizCat meetAll = {kQuizAll, 0, 0, "", 0};
    QuizCat meetCats[kMeetCats] = {};
    uint8_t meetCatCount = 0;
    const MeetQuestion* meetQ = nullptr;
    const MeetQuestion* meetNext = nullptr;
    bool meetAsking = false;
    // Regie (owner, 2026-12-15): the flow, Zufallsfragen and the hub's own
    // rounds mixed; each kHubPlanRandom or a HubPreset | kHubQuiz | kHubMulti | kHubVotes.
    // Weiter and Stellen start the first one.
    static constexpr uint8_t kPlanMax = 10;
    uint8_t plan[kPlanMax] = {};
    // Each card's Zeit, Anonym and Auflösung (HubFlow.h PlanSet, 0 = all
    // wie vorher; owner, 2026-12-19).
    uint8_t planSet[kPlanMax] = {};
    uint8_t planCount = 0;
    // Each card's id while it is in the flow (HubFlow.h Flow::id) and the
    // hub that changed it last: 0 the main hub, else flowHub, kFlowBySelf
    // for the hub that shows it (#593).
    uint8_t planId[kPlanMax] = {};
    uint16_t planBy[kPlanMax] = {};
    // Tutor-Hub (#593, HubFlowSync.h): the main hub sent its flow, it shows
    // and changes here; a bit per card the main hub has not answered for
    // yet; it did not answer and the change is taken back. offerText: the
    // text of nextQ, 0 on request, 1 asked for, 2 there.
    bool planShared = false;
    uint16_t planGrey = 0;
    bool planLost = false;
    uint8_t offerText = 0;
    // The settings line fields the card of the running round changed
    // (PlanSet::kAnon | kTime | kReveal), marked while the round shows.
    uint8_t setHi = 0;
    // The question the running round asks: the quiz mode's or the one the
    // console sent (`hub question`), nullptr = unknown.
    const QuizQuestion* roundQ = nullptr;
    // The settings the console on the cable shows here (`hub settings`,
    // owner 2026-12-10), nullptr = none.
    const HubSettings* settings = nullptr;
    // The Ablauf the console leads (`hub flow`, #593), nullptr = none: on a
    // Tutor-Hub the one of the main hub's console. cardsGen counts its
    // changes.
    const HubCards* cards = nullptr;
    uint16_t cardsGen = 0;
    // The WiFi for updates (#585, HubWlanJob.h), nullptr = this hub has none.
    const HubWlanView* wlan = nullptr;
    // The look for updates and the queue (HubUpdateJob.h), nullptr = none.
    const HubUpdView* upd = nullptr;

    // Group levels on the card (HubGroups): the path played at ("Schule/5A"),
    // "" = the top level; every level with its last part and depth.
    static constexpr uint8_t kGroups = 48;
    const char* group = "";
    bool groupCard = false;
    bool cardAtLaptop = false;  // S3 hub: a computer has the card as a USB drive
    bool cardOffer = false;     // S3 hub: a computer is connected and can get the card
    // The computer sees session logs on the drive too: the card has one part
    // (SdCardManager::logsVisible).
    bool cardLogs = false;
    uint8_t groupCount = 0;
    const char* groups[kGroups] = {};
    uint8_t groupDepth[kGroups] = {};
    int16_t groupAt = -1;  // index of the current level, -1 = top level
    // A level's sessions (HubSessions), listed on HubCmd Sessions: newest
    // first, with the catalog questions each played.
    static constexpr uint8_t kSessions = 64;
    bool sessListed = false;
    int16_t sessLevel = -1;  // the level listed: index in groups, -1 = top
    uint8_t sessSerial = 0;  // HubCmd SessionDelete names it
    uint8_t sessCount = 0;
    uint16_t sessTotal = 0;  // folders on the card (more than sessCount when cut)
    const char* sessName[kSessions] = {};
    uint16_t sessPlayed[kSessions] = {};
    // The released copy of its result (HubSessions::Released): 0 none, 1 as
    // the log, 2 from before a row came to the log.
    uint8_t sessReleased[kSessions] = {};
    uint8_t groupSubs = 0;  // levels inside sessLevel
    uint16_t groupOwn = 0;  // files in sessLevel's own fragen folder
    uint8_t groupFail = 0;  // counts up when a group change at the hub fails

    // Zurücksetzen (owner, 2026-12-12, HubWipe.h): what the running or the
    // last job does (reset None = it only counted, stock is what it found).
    enum class ResetState : uint8_t { Idle, Counting, Deleting, Done, Failed, Restart };
    HubReset reset = HubReset::None;
    ResetState resetState = ResetState::Idle;
    uint16_t resetDone = 0, resetTotal = 0;
    HubStock stock;
    // A job deletes, or the restart after it is near.
    bool resetting() const {
        return resetState == ResetState::Restart ||
               (reset != HubReset::None &&
                (resetState == ResetState::Counting || resetState == ResetState::Deleting));
    }

    // Pairing a Presenter-Buzzer (Am Buzzer selbst)
    bool pairing = false;
    uint8_t pairSeq[8] = {};  // game::Key values; [0] is the centre key (Mitte)
    uint8_t pairLen = 0;
    uint8_t pairBest = 0;      // keys done by the device furthest along
    int16_t pairBestDev = -1;  // index into dev
    bool pairDone = false;

    // Taking in a device without the network key (core::Manager pairing,
    // docs/protocol.md "Pairing"). main.cpp fills it where the radio core is
    // built in; without it joinAvailable stays false and the hub offers none.
    bool joinAvailable = false;
    bool joinKeyed = false;  // the hub has a network key
    // core::pair::Hub::Phase: 0 idle, 1 searching, 2 showing, 3 done, 4 failed.
    uint8_t joinPhase = 0;
    uint8_t joinDirs[4] = {};  // showing: the directions, 0 up, 1 right, 2 down, 3 left
    char joinName[17] = "";    // showing and done: the device's name
    // Setting up the network at the hub (owner, 2026-12-08; HubCmd NetSetup).
    bool netOffering = false;  // the hub offers its key to devices without one
    bool netOther = false;     // another network was heard in the last minute
    uint8_t netKeyless = 0;    // devices without a key heard in the last 2 min
    uint8_t netRekeyS = 0;     // s until the new key for all takes over, 0 = none (#586)
    uint8_t netId[2] = {};     // the network's id, with joinKeyed
    // This hub joins another hub's network (its "Gerät aufnehmen"): the
    // person taps Mitte, then the directions that hub shows (HubCmd KeyIn).
    uint8_t keyInLen = 0;    // directions asked for, 0 = no input
    uint8_t keyInStep = 0;   // 0 none yet, 1 Mitte, then one per direction
    bool keyInDone = false;  // the whole sequence came just now
    // The buzzers whose hub is gone and that look for a new one (HubMove.h).
    const HubMoveView* move = nullptr;

    // Radio
    uint32_t rxFrames = 0, txFrames = 0;

    // The hub
    uint32_t fw = 0;

    // The rounds of the session that are over, the oldest first, with the
    // one in Jetzt once it closed (HubRounds); pastGen changes with the list.
    const PastRound* past = nullptr;
    uint8_t pastCount = 0;
    uint16_t pastGen = 0;
    // The rounds of the saved session opened in Protokoll (HubLogBook,
    // HubCmd LogOpen): savedAt its index in sessName, -1 = none open;
    // savedMore: it has more rounds than the hub lists.
    const PastRound* saved = nullptr;
    uint8_t savedCount = 0;
    uint16_t savedGen = 0;
    int16_t savedAt = -1;
    bool savedMore = false;
    // The texts of one past or saved round in full (HubCmd LogRound),
    // nullptr = none read.
    const RoundDetail* detail = nullptr;
    uint16_t detailGen = 0;
    // "Sitzung beendet" (owner, 2026-12-21, HubEnd): the session this hub led
    // last, until the next one starts, nullptr = none; endLevel: the index of
    // its group in groups, -1 = top; pastKept: its rounds still in past.
    const SessionEnd* end = nullptr;
    uint16_t endGen = 0;
    int16_t endLevel = -1;
    uint8_t pastKept = 0;
    // Several hubs: one corrected round with how it stands now, each in turn
    // (HubRounds::fillFix); fixGen changes with every correction.
    struct RoundFix {
        uint16_t round = 0;  // 0 = none
        uint8_t rights = 0;
        bool struck = false;
        uint16_t verdicts = 0;  // packVerdicts
    } fix;
    uint8_t fixGen = 0;

    // Several hubs (owner, 2026-12-08; HubSync.h, docs/hub.md "Several hubs")
    char selfName[16] = {};    // this hub's name (display/HubName.h)
    uint8_t role = 0;          // game::kHubRoleMain | game::kHubRoleTutor
    bool mainHeard = false;    // tutor: a main hub is in reach
    char mainName[16] = {};    // tutor: its name
    bool mainConsole = false;  // tutor: a console leads at the main hub
    bool mainEnded = false;    // tutor: the session it showed ended there
    bool otherMain = false;    // main: another main hub is in reach
    char otherName[16] = {};   // its name
    uint8_t tutors = 0;        // main: tutor hubs in reach
    // Rooms (owner, 2026-12-10; docs/hub.md "Rooms"): this hub's room colour
    // (game::room, src/game/RoomColor.h; a tutor hub shows its main hub's),
    // whether it keeps its own room beside other main hubs, and the other
    // main hubs in reach, each a room. otherMain stays for a main hub in
    // reach that is no room of its own while this one is none either.
    struct Room {
        uint8_t mac[6];
        char name[16];
        uint8_t color;     // game::room, 0 = none
        uint16_t session;  // 0 = none running
        bool ownRoom;
        bool followed;  // tutor: the main hub it follows
    };
    static constexpr uint8_t kRooms = 4;
    uint8_t roomColor = 0;
    bool ownRoom = false;
    // The buzzers this hub had in reach before and their boards
    // (HubKnown.h); searching: the hub started just now, those that are on
    // may still report.
    uint8_t known = 0;
    uint8_t knownBoards = 0;
    bool searching = false;
    bool laptop = false;  // a laptop on the USB cable, with or without a program
    uint8_t clock = 0;    // timesync::Source of the date, 0 = none
    // Diagnose speichern: HubDiag::State and its progress in %.
    uint8_t diag = 0;
    uint8_t diagPct = 0;
    uint8_t roomCount = 0;
    Room rooms[kRooms] = {};
    uint8_t roleLock = 0;  // 0: the role may change, 1: a session runs on this hub
    // Main hub: the last call of a tutor hub (owner, 2026-12-10, "Zuruf"),
    // shown until tapped. callNo counts the calls (0 = none yet); call is
    // its HubCmd::Kind::Call value, 0 = none or the session ended.
    uint8_t callNo = 0;
    uint8_t call = 0;
    char callFrom[16] = {};  // the tutor hub's name
    // Help calls (owner, 2026-12-15, #603): a device's help key was pressed;
    // shown over the device strip on every page until tapped
    // (HubCmd::Kind::HelpOk). helpCount open calls, the oldest first:
    // helpMac, helpAgeS seconds ago; helpName its name, "" = unknown.
    uint8_t helpCount = 0;
    uint8_t helpMac[6] = {};
    uint16_t helpAgeS = 0;
    char helpName[16] = {};
    HubAsideView aside;
    // The hub's own update runs (GameManager::updating): no session starts.
    bool updating = false;
    int8_t updatePct = -1;  // download progress 0-100, -1 before the download

    static constexpr uint32_t kPresentMs = 2 * game::kStatusPeriodMs + 2 * game::kStatusJitterMs;
    static constexpr int8_t kWeakRssi = -80;
    static constexpr uint8_t kLowBattery = 20;
    // Owner, 2026-12-11: below 90 min left someone has to act.
    static constexpr uint16_t kWarnMin = 90;

    // A device that runs low: on battery below kLowBattery, and not gone.
    // The header's count, the amber battery in the device list and the
    // tutor hubs' count take this one rule.
    static bool batteryLow(const HubDev& d) {
        return !d.onUsb() && d.state != HubDev::State::Gone && d.battery != game::kNoBattery &&
               d.battery < kLowBattery;
    }

    // Session and round from the bridge; devices come from HubDevices.
    void fillSession(const game::Bridge& b, bool isBridge, bool consoleUp, uint32_t sessionMsIn,
                     uint32_t now) {
        session = false;
        console = consoleUp;
        leads = !consoleUp;
        local = consoleWaits = false;
        type = game::RoundType::Idle;
        phase = game::Phase::Closed;
        round = 0;
        roundNo = 0;
        opened = false;
        countdownMs = remainingMs = 0;
        answered = answeredAway = answering = winner = 0;
        winnerWrong = verdictKnown = false;
        memset(verdicts, 0, sizeof(verdicts));
        judged = false;
        correct = 0;
        rights = marks = 0;
        multi = false;
        hubOnly = false;
        clockWait = closesIn = 0;
        practice = meetAsking = false;
        meetNext = nullptr;
        resultSrc = 0;
        operate = 0;
        operating = false;
        operatedBy = 0;
        orderCount = 0;
        raise = tilt = false;
        paused = direct = false;
        pauseBy = 0;
        sharing = game::share::Mode::Off;
        hold = game::Hold::Frei;
        allow = 0;
        valueSum = 0;
        valueCount = 0;
        memset(counts, 0, sizeof(counts));
        pick = false;
        pickCount = pickCols = 0;
        picked = 0;
        if (!isBridge || !b.active() || b.ending()) return;
        session = true;
        sessionId = b.sessionId();
        channel = b.channel();
        login = b.login();
        sessionMs = sessionMsIn;
        rxFrames = b.rxFrames();
        txFrames = b.txFrames();

        const game::Bridge::RoundModel& r = b.roundModel();
        game::Bridge::StateInfo s = b.stateInfo(now);
        type = r.type;
        phase = r.phase;
        round = r.id;
        roundNo = r.id;
        opened = s.sinceOpenValid;
        answering = r.answering;
        raise = r.raise;
        tilt = r.tilt;
        keyMask = r.keyMask;
        firstOnly = r.firstOnly;
        anonymous = r.anonymous;
        if (r.phase == game::Phase::Open && r.answerMs) {
            countdownMs = r.answerMs;
            uint32_t gone = b.roundClock(now) - r.answerAt;
            remainingMs = gone < r.answerMs ? r.answerMs - gone : 0;
        }
        winner = r.winner;
        winnerWrong = r.winnerWrong;
        correct = r.correct;
        if (r.type == game::RoundType::Choice && r.phase == game::Phase::Closed)
            rights = game::rightMask(r.correct, r.multi);
        multi = r.multi;
        min = r.min;
        max = r.max;
        rainbow = r.rainbow;
        paused = b.paused();
        pauseBy = paused ? (uint8_t)b.pauseBy() : 0;
        hold = r.hold;
        allow = r.allow;
        sharing = b.shareMode();
        direct = consoleUp && b.directRuns();
        // A game in direct mode has no round to ask for the way it is held.
        if (paused && b.pauseHold() != game::Hold::Frei) {
            hold = b.pauseHold();
            allow = 0;
        }
        pick = r.pick;
        pickCount = r.pickCount;
        pickCols = r.pickCols;

        // Values of the members (teachers play along but never count).
        struct Arr {
            uint16_t n, arr;
            int32_t t;
        } arrivals[kOrder];
        uint8_t arrCount = 0;
        for (uint16_t n = b.nextNumber(0); n; n = b.nextNumber(n)) {
            const game::Bridge::Device* d = b.device(n);
            if (!d || !d->macKnown || !d->hasStatus || d->teacher) continue;
            bool here = !d->off && now - d->seenAt < kPresentMs;
            bool value = d->hasValue && d->value != game::kNoValue;
            if (value) answered++;
            if (value && !here) answeredAway++;
            if (d->avatar && !d->person) picked++;
            if (value && r.type == game::RoundType::Votes) {
                // Stimmen verteilen: the votes on each answer.
                uint8_t c[game::votes::kAnswers];
                if (game::votes::decode(d->value, c))
                    for (uint8_t k = 0; k < game::votes::kAnswers; k++) counts[k + 1] += c[k];
            } else if (value && d->value <= kMaxValue) {
                counts[d->value]++;
                valueSum += d->value;
                valueCount++;
            }
            if (value && r.type == game::RoundType::Race && d->arr) {
                // Keep the kOrder earliest, sorted.
                uint8_t at = arrCount;
                while (at > 0 && arrivals[at - 1].arr > d->arr) at--;
                if (at < kOrder) {
                    uint8_t last = arrCount < kOrder ? arrCount : kOrder - 1;
                    for (uint8_t k = last; k > at; k--) arrivals[k] = arrivals[k - 1];
                    arrivals[at] = {n, d->arr, d->t};
                    if (arrCount < kOrder) arrCount++;
                }
            }
        }
        for (uint8_t i = 0; i < arrCount; i++) {
            order[i] = arrivals[i].n;
            int32_t wait = s.sinceOpenMs - arrivals[i].t;
            orderWaitS[i] = raise && wait > 0 ? (uint16_t)(wait / 1000) : 0;
        }
        orderCount = arrCount;

        // Race, closed: winner is the one to rate now ("Ist X richtig?").
        if (type == game::RoundType::Race && phase == game::Phase::Closed && !raise) {
            uint16_t ask = 0;
            if (r.winner && !r.winnerWrong) {
                ask = r.winner;
                verdictKnown = true;
            } else if (answering) {
                ask = answering;
            } else if (r.winner) {
                bool past = false;
                for (uint8_t i = 0; i < orderCount && !ask; i++) {
                    if (past) ask = order[i];
                    if (order[i] == r.winner) past = true;
                }
            } else if (orderCount) {
                ask = order[0];
            }
            winner = ask;
            winnerWrong = false;
        }
    }

    const HubDev* byNumber(uint16_t n) const {
        if (!n) return nullptr;
        for (uint8_t i = 0; i < players(); i++)
            if (dev[i].inSession && dev[i].n == n) return &dev[i];
        return nullptr;
    }

    const HubDev* byMac(const uint8_t* mac) const {
        for (uint8_t i = 0; i < devCount; i++)
            if (memcmp(dev[i].mac, mac, 6) == 0) return &dev[i];
        return nullptr;
    }
    const HubDev* hubByMac(const uint8_t* mac) const {
        for (uint8_t i = 0; i < hubCount; i++)
            if (memcmp(hubs[i].mac, mac, 6) == 0) return &hubs[i];
        return nullptr;
    }
    // A device or another hub: HubDevices keeps the hubs apart in hubs.
    const HubDev* anyByMac(const uint8_t* mac) const {
        const HubDev* d = byMac(mac);
        return d ? d : hubByMac(mac);
    }
    // The devices and then the other hubs as one list, i < allCount().
    uint8_t allCount() const { return (uint8_t)(devCount + hubCount); }
    const HubDev& all(uint8_t i) const { return i < devCount ? dev[i] : hubs[i - devCount]; }
};

// What the hub's touch screen asks for; main.cpp hands each one to the
// game controller (HubGame) or the fleet. A tutor hub sends some to the main
// hub (game::HubRequestMsg): the Kind values travel on the radio, so new
// kinds go at the end.
struct HubCmd {
    enum class Kind : uint8_t {
        None,
        SessionStart,
        SessionEnd,
        Login,       // a: 1 open, 0 close
        RoundStart,  // a: HubPreset | kHubAnonymous | kHubQuiz | kHubMulti | kHubVotes, b:
                     // seconds (0 = no limit)
        RoundClose,
        Correct,  // a: value 1-5
        Verdict,  // a: 1 right, 0 wrong; b: number rated
        Next,
        Back,
        Device,  // mac; a: HubDevOp, b: argument
        Remove,  // mac: out of the session
        Add,     // mac: into the session; b: 1 it plays in another main hub's session
        Mesh,    // a: meshnet::TestMode
        PairStart,
        PairStop,
        AllLight,  // a: 1 on, 0 off
        AllOff,
        Mode,       // a: 1 secret, 0 hidden
        Ask,        // anonymous players confirm on their device to play with their name
        QuizStart,  // a: category id (HubView::kQuizAll = every one)
        QuizNext,   // the next question (resolves an open one first)
        QuizStop,
        QuizLevel,  // a: 0 Kinder, 1 Normal, 2 Hardcore, 3 Jugend
        QuizReset,  // a: category id; its played questions come again
        GroupPick,  // a: index in HubView::groups, 0xFF = no group
        GroupNew,   // a: the level it goes in (index), 0xFF = the top; the
                    // name typed (HubUi::takeText); picked at once
        Avatars,    // a: 1 players pick a figure at session start, 0 devices keep their own
        PickStart,  // a pick round now (players pick or change their figure)
        UpdateAll,  // `update` to every outdated device (HubDevices::updateOutdated)
        Equip,      // mac; a: caps::kEquip* entry, b: value
        JoinStart,  // take in a device without the network key (HubView join*)
        JoinStop,
        // a: game::kHubRoleMain | game::kHubRoleTutor (HubSync); mac: for
        // the tutor role the main hub to follow, zero = the one in reach
        Role,
        NetSetup,  // creates the network key if there is none, offers it for 10 s
        NetRekey,  // Neues Netz für alle: a new key for every device in reach (#586)
        // a: fleet::Target, to every device outside a session (devices in a
        // session keep theirs)
        ChargeAll,
        Need,           // b: minutes the event still runs, 0 = not set (HubView::needMin)
        ShowWeakest,    // a: count, b: seconds; the devices with the least runtime blink
        Sessions,       // a: level (index, 0xFF = top); lists its sessions (HubView sess*)
        SessionDelete,  // a: HubView::sessSerial, b: index; frees its questions
        GroupRename,    // a: level (index), to the name typed (HubUi::takeText)
        GroupDelete,    // a: level (index) with its sessions
        HubName,        // this hub's name, to the name typed (HubUi::takeText)
        KeyIn,          // a: 0 Mitte, 1-4 up, right, down, left (HubView keyIn*)
        QuizTime,       // a: seconds per quiz question, 0 = none
        LaptopOff,      // "Laptop trennen": the USB link closes for 60 s
        SdRemount,      // mounts the SD card again (pulled or put in)
        // a: index in HubView::settings, b: the value picked (int16_t), mac[0]
        // and mac[1]: the list's gen (low, high byte)
        Setting,
        // Tutor hub: a call to the main hub's screen (HubSync, HubView::call);
        // a: 1 Zeit!, 2 Pause?, 3 Technik, 4 Komm mal
        Call,
        RoomColor,  // a: game::room colour of this hub's room (main hub)
        // a: 1 this main hub keeps its own room beside other main hubs, 0 not
        OwnRoom,
        KeepOpen,      // the laptop left: the session goes on at the hub (laptopGoneS)
        CardToLaptop,  // S3 hub: the connected computer gets the SD card (HubView cardOffer)
        PowerOff,      // PWR held through the countdown: this hub switches itself off
        // Regie: another question offered in place of the one offered. b from
        // a Tutor-Hub: the one it saw (flowOffer), another one stays.
        QuizSkip,
        QuizCat,    // Regie: a: category id the next questions come from
        QuizBonus,  // a: Bonus category id, b: 1 switch on, 0 off (#592)
        // #573: mac; a: 0 Teilnehmer, 1 Bediener, 2 Presenter (HubDevOp::Role)
        PlayerRole,
        Kid,      // mac; a: 1 a kid plays, 0 not (#573)
        Operate,  // a: HubOperate (#573)
        // Melden: b: the number called on (game::Bridge::answering), 0 = nobody
        CallOn,
        // mac: the help call of this device was seen (HubView helpMac); not
        // sent to the main hub, each hub shows its own
        HelpOk,
        // The settings line (owner, 2026-12-15): a: 0 Anonym (b: anonLevel),
        // 1 Zeit (b: timeIdx; in an open round its time runs from now), 2
        // Auflösung (b: 1 An alle, 0 Nur am Hub), 3 Töne (b: a game::Tones),
        // 4 when the time starts (b: 1 nach dem Vorlesen, 0 with the round).
        RoundSet,
        // After a round: the devices go blank, the hub waits for the next
        // one (Weiter without a flow in Regie).
        Ready,
        // Regie's flow (HubView::plan): a: kHubPlanRandom or HubPreset |
        // kHubQuiz | kHubMulti | kHubVotes; b: bit 0 as the next step (else
        // to the end), bits 1-4 one more than the place to put it back at
        // (Rückgängig), bits 8-15 the card's settings (HubFlow.h PlanSet,
        // PlanAddArg). mac of the flow's commands (#593): mac[0] the id of
        // the card meant (HubView::planId; it wins over the place, 0 = by
        // place), here of the card it goes before; mac[1], mac[2] the
        // Tutor-Hub that sent it (HubFlow.h flowHub).
        PlanAdd,
        // a: index in HubView::plan; b: 0 earlier, 1 later, 2 out of it, 3
        // to the front (Als Nächstes)
        PlanMove,
        // Weiter or Stellen: the flow's first step starts and leaves it.
        PlanGo,
        // A standard of Alle Geräte (HubView all*): a: 0 Lautstärke, 1
        // Helligkeit, 2 Ladeziel, 3 Vibration (HubStandards kinds); b: its
        // value.
        AllSet,
        // The same for one device (Gerät > Mehr): mac; a, b as AllSet
        // (Ladeziel 0 or 1).
        DevSet,
        // Ändern (owner, 2026-12-19): a: the card's new step as in PlanAdd;
        // b: bits 0-7 its index in HubView::plan, bits 8-15 its settings.
        PlanEdit,
        // Pause of the session (owner, 2026-12-21): a: 1 starts it, 0 Weiter.
        Pause,
        // Buzzer teilen (owner, 2026-12-21): a: a game::share::Mode.
        Share,
        // Corrections (#589). Schnellrunde: the last Urteil goes.
        VerdictBack,
        // An earlier round of the session, b: its id. Its right answers: a:
        // the mask as HubView::rights, 0 = none.
        PastCorrect,
        // a: a Verdict; mac[0], mac[1]: the number rated (low, high byte)
        PastVerdict,
        PastStrike,  // a: 1 Streichen, 0 takes it back
        // The open round's time (owner, 2026-12-21): a: 0 Zeit starten (after
        // reading aloud), 1 Offen lassen (it does not close by itself though
        // everybody has answered).
        RoundClock = 77,
        // Tutor-Hub: the text of the Zufallsfrage offered next (#593), b: the
        // one it means (flowOffer).
        FlowAsk = 78,
        // A tap on the Ablauf the console leads (#593): a, b and mac as
        // CardAct packs a CardTap.
        CardDo = 79,
        // From 128: each hub's own, never on the radio.
        // The WiFi for updates (#585): a: WlanAct, b: its argument.
        Wlan = 128,
        // Einstellungen > Zurücksetzen, outside a session: a: HubReset,
        // None = only count what there is (HubView::stock)
        Reset,
        // Protokoll: a: HubView::sessSerial, b: index, | kHubTakeBack takes
        // the released copy back
        SessionRelease,
        NetGiveAll,  // Netz verlassen for every device in reach, outside a session
        // Protokoll: the rounds of a saved session. a: HubView::sessSerial,
        // b: its index.
        LogOpen,
        LogCorrect,  // a: the right answers as a mask; b: index in HubView::saved
        LogStrike,   // a: 1 Streichen, 0 takes it back; b: index in HubView::saved
        // Reads one round's texts from the log (HubView::detail): a: 1 b is
        // an index in HubView::saved, 0 the id of a round in HubView::past.
        LogRound = 136,
        // Updates (HubUpdateJob.h), with UpdateAll outside a session.
        UpdLook = 144,  // Nach Updates suchen
        UpdAgain,       // Noch einmal: the failed devices; or a run that was broken off
        UpdStop,        // Anhalten: nothing more goes out
        // Datum und Uhrzeit by hand: mac[0] to mac[3]: the UTC time in
        // seconds, low byte first
        ClockSet = 152,
        DiagSave,  // Diagnose speichern (HubDiag), outside a session
        // The Proberunde (owner, 2026-12-21): a: 1 starts it, 0 ends it.
        Practice = 160,
        // Kennenlernfragen: a: the Anlass (kMeetWhenName), b: a Kategorie's
        // id, HubView::kQuizAll = every one.
        MeetPick = 161,
        MeetOther = 162,  // another question in place of the one previewed
        MeetAsk = 163,    // a: 0 asks the one previewed, 1 the one that follows
        // Buzzer eines anderen Hubs (HubMoveSheet.h), outside a session.
        // a: 1 takes the one with this mac, 0 every one that asks.
        MoveTake = 176,
        // Buzzers without a session (docs/room-games.md, HubAside).
        AsidePick = 200,    // Feedback is set up: a: 1-3 buzzers, 0 stops
        AsideStart = 201,   // with the ones that pressed
        AsideAsk = 202,     // the counts now
        AsideEnd = 203,     // a: 1 saves them, 0 does not
        AsideGroups = 204,  // Finde deine Gruppe, also mixed anew: a: 2-6 groups
        AsideCrash = 205,   // Farben-Crash: a: 1-3 minutes
        AsideStop = 206,    // the game ends
        AsideSeen = 207,    // its result, or the one of Feedback, was read
    };
    Kind kind = Kind::None;
    uint8_t mac[6] = {};
    uint8_t a = 0;
    uint16_t b = 0;
    bool tutor = false;  // sent by a Tutor-Hub (HubSync::popRequest)
};

// HubCmd SessionRelease, b.
static constexpr uint16_t kHubTakeBack = 0x100;

// Raise: Melden (owner, 2026-12-15), a race round where Buzz raises the hand.
enum class HubPreset : uint8_t {
    YesNo = 0,
    Choice3 = 1,
    Choice4 = 2,
    Race = 3,
    Scale = 4,
    Raise = 5,
    Scale5 = 6,  // Skala 1 bis 5 (owner, 2026-12-15)
    // Skala 0 bis 10 (#587). The last one kHubSet2Offer has room for; a hub
    // before it takes no round with it.
    Scale0 = 7
};
static constexpr uint8_t kHubPresetCount = 8;
static constexpr uint8_t kHubAnonymous = 0x80;  // HubCmd RoundStart: an anonymous round
// HubCmd RoundStart: a Quizfrage, the hub asks for the right answer (else
// an Abstimmung).
static constexpr uint8_t kHubQuiz = 0x40;
// With kHubQuiz: the Quizfrage takes several right answers. The hub's own
// Quizfrage takes one or more anyway (owner, 2026-12-19) and no longer sets
// it; a console or an older main hub still may.
static constexpr uint8_t kHubMulti = 0x20;
// Without kHubQuiz: Stimmen verteilen (owner, 2026-12-19), every player
// spreads kHubVotesEach votes over the answers (row Stimmen of the Frage).
static constexpr uint8_t kHubVotes = 0x10;
static constexpr uint8_t kHubVotesEach = 3;  // the hub's Stimmen verteilen: 3 each
static constexpr uint8_t kHubPresetMask = 0x0F;
// HubView::plan, HubCmd PlanAdd: a Zufallsfrage from the allowed categories.
static constexpr uint8_t kHubPlanRandom = 0xFF;
// The round times of the settings line (HubView::timeIdx), in seconds.
static constexpr uint8_t kHubTimes[4] = {0, 15, 30, 60};

inline bool hubIsScale(HubPreset p) {
    return p == HubPreset::Scale || p == HubPreset::Scale5 || p == HubPreset::Scale0;
}
// The ends of a Skala of the hub.
inline uint8_t hubScaleMin(HubPreset p) { return p == HubPreset::Scale0 ? 0 : 1; }
inline uint8_t hubScaleMax(HubPreset p) { return p == HubPreset::Scale5 ? 5 : 10; }

// Operations on one device (fleet::Op values, src/fleet/FleetFrames.h).
enum class HubDevOp : uint8_t {
    Charge = 2,  // b: fleet::Target (0 store, 1 event); not in a session
    Off = 3,
    Identify = 6,  // b: seconds
    Light = 7,     // b: 1 on, 0 off
    Role = 8,      // b: 1 teacher, 0 player
    Anonymous = 9,
    Lage = 10,  // b: game::Lage, 0 = the round decides
    Park = 11,  // b: 1 park, 0 back
    Reboot = 12,
    Info = 13,
    AutoUpdate = 17,  // b: 1 on, 0 off
    Save = 19,        // b: power saving 0 off, 1 gentle, 2 strong; also in a session
    // From another main hub's session into this hub's (HubDevices::join);
    // the device says goodbye there first.
    Move = 20,
    // The device gives up the network key and restarts without one, for
    // another kit to take it in (owner, 2026-12-10).
    Forget = 21,
    Trace = 22,  // the device sends its event memory (HubTrace)
};

}  // namespace display
