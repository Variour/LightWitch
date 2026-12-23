#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <esp_wifi.h>

#include "../game/GameManager.h"
#include "../mesh/MeshRoute.h"
#include "HubClock.h"
#include "HubDevices.h"
#include "HubFlow.h"
#include "HubFlowSync.h"
#include "HubGroups.h"
#include "HubLogBook.h"
#include "HubMeet.h"
#include "HubQuiz.h"
#include "HubRounds.h"
#include "HubSessions.h"
#include "HubView.h"
#include "PresenterKeys.h"

namespace display {

// The hub's round module (owner, 2026-12-07): the hub runs a session and its
// rounds itself, without a laptop, and picks the session up again after a
// restart. The touch screen and a connected console drive the same bridge.
// Without a console the hub leads: it admits devices, runs the rounds of its
// presets and takes the teacher device as its remote. With a console the
// console leads; the hub's own actions go straight to the bridge and are
// reported as `game hub` lines (`did`), next and back as wishes (`do`).
class HubGame : public game::Bridge::Listener {
   public:
    void begin(GameManager* game, HubDevices* devs, meshnet::Router* mesh, HubQuiz* quiz,
               HubGroups* groups) {
        _groups = groups;
        _game = game;
        _devs = devs;
        _mesh = mesh;
        _quiz = quiz;
        game->setBridgeObserver(this);
        game->setHubJoinFn([this](const uint8_t* mac) { return _devs->hubJoin(mac, millis()); });
        _sessions.begin();
        _load();
        _game->link()->setEndedSession(_endedSession);
    }

    // The name typed at the hub for GroupNew and GroupRename (HubUi::takeText).
    using TextFn = bool (*)(char* out, size_t len);
    void setTextFn(TextFn fn) { _text = fn; }

    // The session's rounds that are over and the log's corrections (#589).
    // logged: an earlier round was corrected; the session log writes it.
    using FixFn = void (*)(const PastRound& r, LogFix::What what, HubSrc src);
    void setRounds(HubRounds* rounds, HubLogBook* book, FixFn logged) {
        _rounds = rounds;
        _book = book;
        _logged = logged;
    }
    HubRounds* rounds() const { return _rounds; }
    // The running session's protokoll.csv (HubLog::logPath).
    void setLogPath(TextFn fn) { _logPath = fn; }
    // The Kennenlernfragen on the card.
    void setMeet(HubMeet* meet) {
        _meet = meet;
        if (_meet) _meet->choose(_meetWhen, HubView::kQuizAll);
    }

    // An earlier round of the session as the program on the cable corrects
    // it (`hub correct`, `hub strike`). False: the hub has no such round, or
    // it is one of another kind.
    bool programCorrect(uint16_t round, uint8_t rights, uint32_t now) {
        _src = HubSrc::Program;
        const PastRound* p = _pastRound(round);
        if (!p || p->struck || p->type != game::RoundType::Choice || (rights & ~p->keys))
            return false;
        _pastCorrect(round, rights, now);
        return true;
    }
    bool programVerdict(uint16_t round, uint16_t n, Verdict verdict, uint32_t now) {
        _src = HubSrc::Program;
        const PastRound* p = _pastRound(round);
        if (!p || p->struck || !p->race()) return false;
        bool there = false;
        for (uint8_t i = 0; i < p->orderCount; i++) there |= p->order[i] == n;
        if (there) _pastVerdict(round, n, verdict, now);
        return there;
    }
    bool programStrike(uint16_t round, bool on, uint32_t now) {
        _src = HubSrc::Program;
        if (!_pastRound(round)) return false;
        _pastStrike(round, on, now);
        return true;
    }

    void tick(uint32_t now) {
        _src = HubSrc::Hub;  // a time limit, a pending start
        // During the hub's own update the session waits for its end.
        if (_restore && !_game->updating()) {
            _restore = false;
            _resume(now);
        }
        _tickResumed(now);
        _tickLaptopGone(now);
        // Pause: the round's time limit stands still.
        if (_closeAt && _game->bridge().paused()) {
            _closeAt += now - _tickAt;
            if (_closeAt == 0) _closeAt = 1;
        }
        _tickAt = now;
        _tickPendingStart(now);
        _tickTimeLimit(now);
        _tickAllAnswered(now);
        _tickVerdicts();
        _tickScore();
        _tickQuiz(now);
        _tickOperate(now);
        _syncTones(now);
        if (now - _savedCheckAt >= kSaveCheckMs) {
            _savedCheckAt = now;
            _saveSession();
            _saveAvatars();
            // A session of the console's runs: an earlier end is history.
            if (_endedSession && _session() && !_local) _markEnded(0);
        }
    }

    // No console, or a session started at the hub: the hub leads.
    bool leads() const { return _local || !_game->gatewayActive(); }
    // The session started at the hub (owner, 2026-12-08): a console on the
    // cable waits until it ends at the hub.
    bool local() const { return _local; }

    // The figures players pick from in a pick round (owner, 2026-12-08):
    // figures 1-count on a grid of cols columns, as the screen shows them;
    // count 0 = none (no pick round).
    void setFigures(uint8_t count, uint8_t cols) {
        _pickCount = count > game::kPickMaxCount ? game::kPickMaxCount : count;
        _pickCols = cols < 1 ? 1 : cols > game::kPickMaxCols ? game::kPickMaxCols : cols;
    }

    // Fields of the view that only the hub knows.
    void fillView(HubView& v) const {
        const game::Bridge& b = _game->bridge();
        v.secret = _game->link()->secret();
        v.ask = v.session && b.login() && (b.asking() || b.askingAnon());
        v.roundSeconds = _closeAt && b.roundModel().id == _timedRound ? _timedSeconds : 0;
        v.marks = _marksShown(b.roundModel());
        // A result the hub set and nobody changed since; else the program's.
        const game::Bridge::RoundModel& r = b.roundModel();
        v.resultSrc = r.id && r.id == _resRound && _resultSig(r) == _resSig ? (uint8_t)_resSrc : 0;
        v.withdrawn = _withdrawn;
        v.readFirst = _readFirst;
        v.clockWait = r.phase == game::Phase::Open ? _wait.seconds(r.id) : 0;
        v.closesIn = _allIn.secondsLeft(millis());
        v.practice = _practising();
        if (v.practice) v.roundNo = 0;
        v.operate = _operate;
        v.operating = _opCount != 0;
        v.operatedBy = _opLast && millis() - _opLastAt < kOpShowMs ? _opLast : 0;
        if (v.round && v.round == _roundId) v.roundNo = _roundNo;
        if (r.type == game::RoundType::Race && !r.raise && r.id == _judgedRound) {
            for (uint8_t i = 0; i < v.orderCount; i++)
                v.verdicts[i] = (uint8_t)_judged.of(v.order[i]);
            v.judged = _judged.count() != 0;
        }
        _fillSettings(v, r);
        v.presenter = _presenterCtx();
        const bool pressed = _pressAt && millis() - _pressAt < kPressShowMs;
        v.presenterPress = pressed ? (uint8_t)(_pressKey + 1) : 0;
        v.presenterPressHold = pressed && _pressHold;
        v.avatarsPick = _avatarsPick;
        v.pickReady = _pickCount != 0;
        v.laptopGoneS = _goneS;
        v.local = _local && _session();
        if (v.local) {
            // The console waits; the hub's screen works as without one.
            v.consoleWaits = v.console;
            v.console = false;
            v.leads = true;
        }
        if (_rounds) _rounds->fillFix(v, millis());
        v.savedAt = -1;
        if (_book) {
            v.saved = _book->rounds();
            v.savedCount = _book->count();
            v.savedGen = _book->gen();
            v.savedMore = _book->more();
            v.detail = _book->detail();
            v.detailGen = _book->detailGen();
            if (_book->serial() == _sessions.serial()) v.savedAt = _book->at();
        }
        _fillQuiz(v);
        _fillMeet(v);
        if (v.practice) v.roundQ = &kPracticeQ;
        if (!v.sessListed) v.savedAt = -1;
    }

    void handle(const HubCmd& c, uint32_t now) {
        _src = c.tutor ? HubSrc::Tutor : HubSrc::Hub;
        game::Bridge& b = _game->bridgeMut();
        switch (c.kind) {
            case HubCmd::Kind::SessionStart:
                return _startSession(now);
            case HubCmd::Kind::SessionEnd:
                return _end(now);
            case HubCmd::Kind::KeepOpen:
                if (_gone) Logger::i("[hub] session %u kept open", _game->bridge().sessionId());
                _gone = false;
                _goneS = 0;
                return;
            case HubCmd::Kind::Login:
                return _setLogin(c.a != 0, now);
            case HubCmd::Kind::RoundStart:
                // A round of the hub's own in the quiz mode (owner,
                // 2026-12-15: Zufallsfragen and own rounds mixed).
                _quizPause(now);
                return _queueRound((HubPreset)(c.a & kHubPresetMask), c.a & kHubAnonymous,
                                   (uint8_t)c.b, now, c.a & kHubQuiz, c.a & kHubMulti,
                                   c.a & kHubVotes);
            case HubCmd::Kind::RoundClose:
                if (_practising()) return _toReady(now, true);
                // Also once the time or everybody's answer closed it.
                if (_quizAsking() && !_resolved(b.roundModel())) return _quizResolve(now);
                // Melden ends with every hand down and the devices blank.
                if (leads() && b.roundModel().raise) return _toReady(now, false);
                return _close(now);
            case HubCmd::Kind::Correct:
                return _setCorrect(c.a, now);
            case HubCmd::Kind::RoundSet:
                return _roundSet(c.a, c.b, now);
            case HubCmd::Kind::RoundClock:
                if (c.a == 0) return _startTime(now);
                if (c.a == 1) _allIn.keep();
                return;
            case HubCmd::Kind::Practice:
                if (c.a) return _practiceStart(now);
                if (_practising()) _toReady(now, true);
                return;
            case HubCmd::Kind::MeetPick:
                return _meetPick(c.a, (uint8_t)c.b);
            case HubCmd::Kind::MeetOther:
                if (_meet) _meet->propose(true);
                return;
            case HubCmd::Kind::MeetAsk:
                return _meetAsk(c.a != 0, now);
            case HubCmd::Kind::Ready: {
                // Weiter after a round: the devices go blank.
                const game::Bridge::RoundModel& r = b.roundModel();
                if (!_session() || !leads() || _pending || r.type == game::RoundType::Idle ||
                    r.phase != game::Phase::Closed)
                    return;
                _toReady(now, false);
                // A single Zufallsfrage of the flow: the quiz ends with it.
                if (_quizOnce) _quizStop(now);
                return;
            }
            case HubCmd::Kind::Verdict:
                return _verdict(c.a != 0, c.b, now);
            case HubCmd::Kind::VerdictBack:
                return _verdictBack(now);
            case HubCmd::Kind::PastCorrect:
                return _pastCorrect(c.b, c.a, now);
            case HubCmd::Kind::PastVerdict:
                if (c.a <= (uint8_t)Verdict::Wrong)
                    _pastVerdict(c.b, (uint16_t)(c.mac[0] | c.mac[1] << 8), (Verdict)c.a, now);
                return;
            case HubCmd::Kind::PastStrike:
                return _pastStrike(c.b, c.a != 0, now);
            case HubCmd::Kind::LogOpen:
                return _logOpen(c.a, (uint8_t)c.b);
            case HubCmd::Kind::LogCorrect:
            case HubCmd::Kind::LogStrike:
                return _logFix(c);
            case HubCmd::Kind::LogRound:
                return _logRound(c.a != 0, c.b);
            case HubCmd::Kind::Next:
                if (_quizOn) return _quizNext(now);
                if (!leads()) {
                    _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"do\":\"next\"}\n");
                    return;
                }
                return _again(now);
            case HubCmd::Kind::Back:
                if (!leads()) _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"do\":\"back\"}\n");
                return;
            case HubCmd::Kind::Device:
                // Parked: out of the session as well.
                if ((HubDevOp)c.a == HubDevOp::Park && c.b) _release(c.mac, now);
                _devs->op(c.mac, (HubDevOp)c.a, c.b, now);
                return;
            case HubCmd::Kind::Remove:
                return _release(c.mac, now);
            case HubCmd::Kind::PlayerRole:
                return _playerRole(c.mac, c.a, now);
            case HubCmd::Kind::Kid: {
                uint16_t n = _numberOf(c.mac);
                if (n) b.setRole(n, -1, c.a ? 1 : 0);
                return;
            }
            case HubCmd::Kind::Operate:
                if (!leads() || c.a > (uint8_t)HubOperate::All) return;
                _operate = c.a;
                Logger::i("[hub] Bedienen %u", _operate);
                return;
            case HubCmd::Kind::Add:
                if (_session()) _devs->join(c.mac, b.sessionId(), b.channel(), now, c.b == 1);
                return;
            case HubCmd::Kind::Mesh:
                if (_mesh) _mesh->startTest((meshnet::TestMode)c.a, c.a ? kMeshTestS : 0, now);
                return;
            case HubCmd::Kind::PairStart:
                return _devs->pairStart(now);
            case HubCmd::Kind::PairStop:
                return _devs->pairStop(now);
            case HubCmd::Kind::AllLight:
                _devs->all(fleet::Op::Light, c.a ? 1 : 0, now);
                return;
            case HubCmd::Kind::AllOff:
                if (!_session()) _devs->all(fleet::Op::Off, 0, now);
                return;
            case HubCmd::Kind::Need:
                _devs->setNeed(c.b, now);
                return;
            case HubCmd::Kind::Mode:
                return _setSecret(c.a != 0);
            case HubCmd::Kind::Ask:
                return _askAnon(now);
            case HubCmd::Kind::QuizStart:
                return _quizStart(c.a, now);
            case HubCmd::Kind::QuizNext:
                return _quizNext(now);
            case HubCmd::Kind::QuizStop:
                return _quizStop(now);
            case HubCmd::Kind::QuizLevel:
                if (c.a < kQuizLevels) _setQuizLevel(c.a);
                return;
            case HubCmd::Kind::QuizTime:
                return _setQuizSeconds(c.a);
            case HubCmd::Kind::QuizSkip:
                // Regie (owner, 2026-12-12): Überspringen offers the next one.
                if (_offerNow() && !_pending &&
                    PlanDo::skips(c, _offered ? &_quiz->offer() : nullptr))
                    _quizOffer(1);
                return;
            case HubCmd::Kind::QuizCat:
                // Regie: the categories change for the questions to come.
                if (_session() && !leads()) return;
                _quizCat = c.a;
                _quizEmpty = false;
                _offerDirty = true;
                return;
            case HubCmd::Kind::QuizBonus:
                return _setBonus(c.a, c.b != 0);
            case HubCmd::Kind::CallOn:
                return _callOn(c.b, now);
            case HubCmd::Kind::HelpOk:
                _devs->helpOk(c.mac);
                return;
            case HubCmd::Kind::GroupPick:
                // A session belongs to one group: picked before the session,
                // or in the hub's own session, whose folder moves to it
                // (HubLog; owner, 2026-12-15).
                if (_groups && (!_session() || leads())) _groups->select(c.a);
                return;
            case HubCmd::Kind::GroupNew:
            case HubCmd::Kind::GroupRename: {
                // Names typed at the hub (owner, 2026-12-08: everything made
                // at the hub can be changed there).
                char name[HubGroups::kNameMax + 1], to[HubGroups::kPathLen];
                bool ok = _groups && !_session() && _text && _text(name, sizeof(name));
                if (ok && c.kind == HubCmd::Kind::GroupNew) {
                    ok = _groups->create(name, c.a);
                } else if (ok) {
                    ok = _groups->rename(c.a, name, to, sizeof(to));
                    // The edit sheet stays on the renamed level.
                    if (ok) _listSessions(to);
                }
                if (!ok) _groupFail++;
                return;
            }
            case HubCmd::Kind::GroupDelete:
                if (!_groups || _session() || !_groups->remove(c.a)) _groupFail++;
                return;
            case HubCmd::Kind::Sessions:
                if (_groups && (c.a == 0xFF || c.a < _groups->count()))
                    _listSessions(c.a == 0xFF ? "" : _groups->path(c.a));
                return;
            case HubCmd::Kind::SessionDelete: {
                fs::FS* fs = _groups ? _groups->fs() : nullptr;
                if (!fs || _session() || !_sessListed ||
                    !_sessions.remove(*fs, c.a, (uint8_t)c.b)) {
                    _groupFail++;
                    return;
                }
                if (_quiz) _quiz->reloadPlayed();
                return;
            }
            case HubCmd::Kind::SessionRelease: {
                fs::FS* fs = _groups ? _groups->fs() : nullptr;
                if (!fs || _session() || !_sessListed ||
                    !_sessions.release(*fs, c.a, (uint8_t)c.b, !(c.b & kHubTakeBack)))
                    _groupFail++;
                return;
            }
            case HubCmd::Kind::QuizReset:
                if (_quiz) _quiz->resetPlayed(c.a, _quizLevel);
                _quizEmpty = false;
                _offerDirty = true;
                return;
            case HubCmd::Kind::Avatars:
                return _setAvatarsPick(c.a != 0);
            case HubCmd::Kind::PickStart:
                _quizStop(now);
                return _queuePick(now);
            case HubCmd::Kind::Equip:
                _devs->equip(c.mac, c.a, c.b, now);
                return;
            case HubCmd::Kind::UpdateAll:  // main.cpp: HubUpdateJob
            case HubCmd::Kind::UpdLook:
            case HubCmd::Kind::UpdAgain:
            case HubCmd::Kind::UpdStop:
            case HubCmd::Kind::Wlan:  // main.cpp: HubWlanJob
            case HubCmd::Kind::ShowWeakest:
            case HubCmd::Kind::ChargeAll:  // a standard (HubDevices::setStandard)
            case HubCmd::Kind::AllSet:
            case HubCmd::Kind::DevSet:
            case HubCmd::Kind::JoinStart:  // main.cpp: the radio core
            case HubCmd::Kind::JoinStop:
            case HubCmd::Kind::Role:  // main.cpp: it goes to HubSync
            case HubCmd::Kind::RoomColor:
            case HubCmd::Kind::OwnRoom:
            case HubCmd::Kind::Reset:
            case HubCmd::Kind::NetGiveAll:
            case HubCmd::Kind::None:
                return;
            case HubCmd::Kind::PlanAdd:
                return _planAdd(c);
            case HubCmd::Kind::PlanMove:
                return _planMove(c);
            case HubCmd::Kind::PlanGo:
                if (PlanDo::goes(_flow, c)) _planGo(now);
                return;
            case HubCmd::Kind::PlanEdit:
                return _planEdit(c);
            case HubCmd::Kind::Pause:
                b.pause(c.a != 0, game::Bridge::PauseBy::Hub, now);
                return;
            case HubCmd::Kind::Share:
                if (!_session() || c.a >= game::share::kModeCount) return;
                if (b.setShare((game::share::Mode)c.a, now) == game::Bridge::Err::None) {
                    Logger::i("[hub] Buzzer teilen %u", c.a);
                    _saveSession();
                }
                return;
        }
    }

    // ── Bridge::Listener ─────────────────────────────────────────────────────
    // Without a console the hub admits: a device back after its restart with
    // its number, any device while login is open, and a device the hub asked
    // to join. The number it had, else the lowest free one.
    void onJoin(const game::Bridge::JoinInfo& j) override {
        if (!leads() || !_session()) return;
        game::Bridge& b = _game->bridgeMut();
        uint32_t now = millis();
        if (!(j.rejoin || b.login() || _devs->hubJoin(j.mac, now))) return;
        uint16_t n = j.n;
        if (!n || _taken(n, j.mac)) n = _freeNumber(j.mac);
        if (!n) return;
        b.admit(j.mac, n, game::ReqId{}, now);
    }
    void onAdmitted(const game::ReqId&, const uint8_t*, uint16_t) override {}
    void onAdmitTimeout(const game::ReqId&, const uint8_t*, uint16_t) override {}
    void onSessionEnded(const game::ReqId&) override {
        _bonusOff();
        _operate = 0;
        _opCount = 0;  // the bridge ends direct mode with the session
        _opLast = 0;
        memset(_opPendingMac, 0, sizeof(_opPendingMac));
        _closeAt = 0;
        _wait.clear();
        _practiceRound = 0;
        _meetRound = 0;
        _preRound = 0;
        _preMarks = 0;
        _pending = false;
        _pendingIdle = false;
        _withdrawn = 0;
        _clearSession();
        _setLocal(false);
    }
    // The teacher device as the hub's remote without a console (owner,
    // 2026-12-08, variant A; hub.md "Presenter-Buzzer"): a short press acts at
    // once, holds are the console's. Buzz leads through the stages of a
    // question: ready (devices blank, the next question or kind of round at
    // the hub), open, closed, resolved, ready again. The centre key goes one
    // stage back. While ready with a flow in Ablauf (owner, 2026-12-17) Buzz
    // starts "Als Nächstes", Right skips it to the end of the flow, Left
    // brings back the last one skipped; without a flow Left and Right pick
    // another question or kind of round. In a choice a direction marks that
    // answer right while open, sets it once closed and changes it once
    // resolved; the same direction again takes it out (#589).
    void onTeacher(uint16_t, const uint8_t*, uint8_t key, bool hold) override {
        // Every press shows in the Presenter-Zeile for a moment (owner,
        // 2026-12-17: which buzzer is in my hand?).
        _pressKey = key;
        _pressHold = hold;
        _pressAt = millis();
        if (!_pressAt) _pressAt = 1;
        if (hold || !leads() || !_session()) return;
        _src = HubSrc::Teacher;
        _teacherAt = millis();
        uint32_t now = millis();
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        game::Key k = (game::Key)key;
        const uint8_t v = _choiceValue(k);
        // What each key does: PresenterKeys.h, the same the Presenter-Zeile
        // shows.
        const PresenterDo d = presenterDo(_presenterCtx(), k);
        switch (d) {
            case PresenterDo::None:
            case PresenterDo::Next:
            case PresenterDo::Back:
            case PresenterDo::Pause:  // the bridge takes both (Bridge::_pauseKey)
            case PresenterDo::Resume:
                return;
            case PresenterDo::StartTime:
                return _startTime(now);
            case PresenterDo::PlanGo:
                return _planGo(now);
            case PresenterDo::PlanSkip:
                return _planTurn(true);
            case PresenterDo::PlanBack:
                return _planTurn(false);
            case PresenterDo::Offer:
                return _openOffer(now);
            case PresenterDo::OfferStep:
                return _stepOffer(k == game::Key::Right ? 1 : -1);
            case PresenterDo::CallOn:
                return _callOn(_nextInRace(0), now);
            case PresenterDo::Close:
                // As "Runde schließen" (handle, RoundClose).
                if (_quizRoundOpen()) return _quizResolve(now);
                if (r.raise) return _toReady(now, false);
                return _close(now);
            case PresenterDo::Withdraw:
                return _toReady(now, true);
            case PresenterDo::Mark:
                return _mark(v);
            case PresenterDo::Reopen:
                return _reopen(now);
            case PresenterDo::SetRight:
                return _correct(v, now);
            case PresenterDo::Resolve:
                return _quizResolve(now);
            case PresenterDo::Weiter:
                return _teacherWeiter(now);
            case PresenterDo::RateRight:
            case PresenterDo::RateWrong:
                return _verdict(d == PresenterDo::RateRight, r.answering, now);
            case PresenterDo::RateBack:
                return _verdictBack(now);
            case PresenterDo::Unresolve:
                return _unresolve(now);
            case PresenterDo::Change:
                // The right answer again takes the Auflösung back; with
                // mehrere richtige each direction turns its answer on and off.
                return _setCorrect(v, now);
        }
    }

   private:
    static constexpr const char* NVS_NS = "hub";
    static constexpr uint32_t kSaveCheckMs = 1000;
    static constexpr uint32_t kResumeWaitMs = 60000;  // _tickResumed
    static constexpr uint32_t kLaptopGoneMs = HubView::kLaptopGoneS * 1000UL;
    static constexpr uint16_t kMeshTestS = 600;
    // A new round waits at most this long for the values of the last one to
    // go out to the console.
    static constexpr uint32_t kFlushWaitMs = 500;

    GameManager* _game = nullptr;
    HubDevices* _devs = nullptr;
    meshnet::Router* _mesh = nullptr;
    HubQuiz* _quiz = nullptr;
    HubGroups* _groups = nullptr;
    TextFn _text = nullptr;
    TextFn _logPath = nullptr;
    // A level's sessions, listed on request (HubCmd Sessions).
    HubSessions _sessions;
    bool _sessListed = false;
    char _sessPath[HubGroups::kPathLen] = "";  // the level listed, "" = top
    uint16_t _sessGen = 0;                     // HubGroups::generation() of the listing
    uint16_t _groupOwn = 0;
    uint8_t _groupFail = 0;

    // Quiz mode: questions from the card until stopped (HubQuiz).
    bool _quizOn = false;
    bool _quizOnce = false;  // HubView::quizOnce
    bool _local = false;     // local()
    uint8_t _quizCat = HubView::kQuizAll;
    HubQuiz::Level _quizLevel = HubQuiz::Level::Normal;
    uint16_t _quizNo = 0;
    uint16_t _quizRound = 0;   // round id of the asked question, 0 = none
    bool _quizPlayed = false;  // the asked question is noted as played
    bool _quizEmpty = false;
    uint8_t _quizSeconds = 0;  // time per question, 0 = none
    // The question offered while ready (HubQuiz::propose): loaded, or to be
    // loaded anew (another category or level, played, a new read).
    bool _offered = false, _offerDirty = true;
    uint16_t _offerScans = 0;
    // Regie's flow (HubView::plan).
    Flow<HubView::kPlanMax> _flow;
    using PlanDo = FlowDo<HubView::kPlanMax>;
    // The settings line fields the card of the running round set
    // (PlanSet::kAnon ...), for the highlight; with the round they belong to.
    uint8_t _setHi = 0;
    uint16_t _setHiFrom = 0, _setHiRound = 0;

    // The hub's own rounds are counted 1, 2, 3 in the session (their ids are
    // random); stored with the session.
    uint16_t _roundNo = 0;
    uint16_t _roundId = 0;

    void _countRound(uint16_t id) {
        if (id == _roundId) return;
        _roundNo++;
        _roundId = id;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putUShort("rno", _roundNo);
            p.putUShort("rid", _roundId);
            p.end();
        }
    }

    // Stored session (NVS): picked up again after a restart.
    bool _restore = false;
    bool _resumed = false;  // _tickResumed: resumed, nobody back yet
    uint32_t _resumedAt = 0;
    uint32_t _resumedCmds = 0;   // Link::sessionCmds() at the resume
    uint16_t _endedSession = 0;  // _markEnded
    // _tickLaptopGone: the console's link was open at the last tick; the
    // laptop left at _goneAt, _goneS seconds to the end.
    bool _linkSeen = false;
    bool _gone = false;
    uint32_t _goneAt = 0;
    uint8_t _goneS = 0;
    uint16_t _storedSession = 0;
    uint8_t _storedChannel = 0;
    bool _storedLogin = false;
    game::share::Mode _storedShare = game::share::Mode::Off;
    bool _secret = false;  // anonymity mode secret, else hidden
    uint32_t _savedCheckAt = 0;

    // The teacher device's stages (onTeacher). The pending round counts as
    // running.
    enum class Stage : uint8_t { Ready, Open, Closed, Resolved };
    Stage _stage() const {
        if (_pending) return _pendingIdle ? Stage::Ready : Stage::Open;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type == game::RoundType::Idle) return Stage::Ready;
        if (r.phase != game::Phase::Closed) return Stage::Open;
        bool result = (r.type == game::RoundType::Choice && _resolved(r)) ||
                      (r.type == game::RoundType::Race && r.winner && !r.winnerWrong);
        return result ? Stage::Resolved : Stage::Closed;
    }
    // The hub's state as the Presenter-Buzzer's keys see it (PresenterKeys.h).
    PresenterCtx _presenterCtx() const {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        PresenterCtx c;
        switch (_stage()) {
            case Stage::Ready:
                c.stage = PresenterStage::Ready;
                break;
            case Stage::Open:
                c.stage = PresenterStage::Open;
                break;
            case Stage::Closed:
                c.stage = PresenterStage::Closed;
                break;
            case Stage::Resolved:
                c.stage = PresenterStage::Resolved;
                break;
        }
        const bool flow = _flow.count && !(_quizOn && !_quizOnce);
        c.ready = flow      ? PresenterReady::Flow
                  : _quizOn ? PresenterReady::Quiz
                            : PresenterReady::Offer;
        c.offer = (uint8_t)_offerPreset;
        c.paused = _game->bridge().paused();
        c.flowMore = _flow.count > 1;
        c.pending = _pending;
        if (_pending || r.type == game::RoundType::Idle) return c;
        c.practice = _practising();
        c.waits = r.phase == game::Phase::Open && _wait.seconds(r.id);
        c.raise = r.raise;
        c.choice = r.type == game::RoundType::Choice && !r.raise;
        // An Abstimmung of the hub's own (Aktion wählen) has no right answer.
        c.vote = c.choice && r.id == _presetRound && !_roundQuiz;
        c.multi = c.choice && _multiRound(r);
        c.marked = game::marksResolve(_marked(r));
        c.catalog = _quizAsking();
        c.keyMask = r.keyMask;
        // Schnellrunde: the one answering waits for Ja or Nein (_verdict).
        const bool race = r.type == game::RoundType::Race && !r.raise;
        c.judge = race && c.stage == PresenterStage::Closed && r.answering;
        c.judged =
            race && r.phase == game::Phase::Closed && r.id == _judgedRound && _judged.count();
        return c;
    }

    // Ready without the quiz: the kind of round Buzz starts.
    HubPreset _offerPreset = HubPreset::Choice4;
    uint16_t _withdrawn = 0;  // HubView::withdrawn

    // The last round the hub started, for "next".
    bool _hasLast = false;
    HubPreset _lastPreset = HubPreset::Choice4;
    bool _lastAnon = false;
    uint8_t _lastSeconds = 0;
    bool _lastQuiz = false;
    bool _lastMulti = false;
    bool _lastVotes = false;  // Stimmen verteilen

    // The settings line (owner, 2026-12-15; HubView anonLevel, timeIdx,
    // share), for the session's rounds; the round itself keeps how it
    // started. _anonRounds with _secret makes the anonLevel.
    bool _anonRounds = false;
    uint8_t _timeIdx = 0;
    bool _share = true;
    // Töne (owner, 2026-12-16): the bridge carries them while the hub leads
    // its session; a console's session keeps all.
    game::Tones _tones = game::Tones::Winners;
    // A visible round made anonymous while it runs: the hub shows it as one.
    uint16_t _anonRound = 0;
    // The hub's round (HubView roundPreset, roundQuiz, multi).
    uint16_t _presetRound = 0;
    HubPreset _roundPreset = HubPreset::Choice4;
    bool _roundQuiz = false;
    bool _roundMulti = false;  // a Quizfrage with mehrere richtige
    // Auflösung nur am Hub: round _hubRound resolved with the answers
    // _hubRights (a mask, game::rightMask) at the hub only; the buzzers have
    // no correct. Also a Quizfrage with mehrere richtige while devices of an
    // older firmware play (_oldForMulti).
    uint16_t _hubRound = 0;
    uint8_t _hubRights = 0;
    // The right answers of each number in the session (HubDev::score) and
    // which numbers count one for round _scoreRound (_tickScore).
    uint8_t _score[game::kMaxNumber + 1] = {};
    uint8_t _scoreGot[(game::kMaxNumber + 8) / 8] = {};
    uint16_t _scoreRound = 0;

    // The verdicts of the Schnellrunde _judgedRound, and the round's winner
    // as seen last (_tickVerdicts).
    RaceVerdicts _judged;
    uint16_t _judgedRound = 0;
    uint16_t _seenWinner = 0;
    bool _seenWrong = false;
    HubRounds* _rounds = nullptr;
    HubLogBook* _book = nullptr;
    FixFn _logged = nullptr;

    // A round waiting for the old round's values (kFlushWaitMs).
    bool _pending = false;
    uint32_t _pendingSince = 0;
    game::Bridge::RoundCmd _pendingCmd;
    HubPreset _pendingPreset = HubPreset::Choice4;
    uint8_t _pendingSeconds = 0;
    bool _pendingQuiz = false;   // a Quizfrage (HubView::roundQuiz)
    bool _pendingMulti = false;  // with mehrere richtige
    bool _pendingVotes = false;  // Stimmen verteilen

    bool _pendingPick = false;  // the waiting round is a pick round
    bool _pendingIdle = false;  // the waiting round is idle (ready)

    // Avatars (owner, 2026-12-08): "wählen" starts a pick round with the
    // session; the figures come from the card (setFigures).
    bool _avatarsPick = false;
    uint8_t _pickCount = 0, _pickCols = 0;
    uint32_t _avatarsHash = 0;  // of the avatars stored with the session

    // The hub's time limit of its round.
    uint32_t _closeAt = 0;  // 0 = none
    uint32_t _tickAt = 0;   // the last tick()
    // The right answers marked while the round _preRound is open (_mark), a
    // mask (game::rightMask); with mehrere richtige also once it is closed
    // without a result.
    uint16_t _preRound = 0;
    uint8_t _preMarks = 0;
    // Who acts now (handle, onTeacher, tick) and who set the result of
    // round _resRound as it stood then (_noteResult).
    HubSrc _src = HubSrc::Hub;
    HubSrc _resSrc = HubSrc::Hub;
    uint16_t _resRound = 0;
    uint32_t _resSig = 0;

    // Bedienen (#573): HubOperate of the session; the devices this hub put
    // in direct mode to operate while ready; who acted last; a device made
    // Bediener while it is still the teacher device (its status first).
    static constexpr uint8_t kOpMax = 32;
    static constexpr uint32_t kOpCheckMs = 250;
    static constexpr uint32_t kOpGripMs = 1000;  // Griff-Sekunde
    static constexpr uint32_t kOpShowMs = 2000;  // "WEITER: NAME" in the header
    uint8_t _operate = 0;
    uint16_t _opOn[kOpMax] = {};
    uint8_t _opCount = 0;
    uint32_t _opCheckAt = 0;
    uint16_t _opLast = 0;
    uint32_t _opLastAt = 0;
    uint32_t _teacherAt = 0;
    // The Presenter-Buzzer's last press (HubView::presenterPress).
    static constexpr uint32_t kPressShowMs = 1500;
    uint8_t _pressKey = 0;
    bool _pressHold = false;
    uint32_t _pressAt = 0;
    uint8_t _opPendingMac[6] = {};
    uint16_t _timedRound = 0;
    uint8_t _timedSeconds = 0;
    // The time after reading aloud, and the round everybody has answered
    // (HubClock.h).
    bool _readFirst = false;
    RoundWait _wait;
    AllAnswered _allIn;
    uint16_t _practiceRound = 0;    // the Proberunde's id
    bool _pendingPractice = false;  // the waiting round is the Proberunde
    // Kennenlernfragen (HubMeet): the round that asks one, 0 = none.
    HubMeet* _meet = nullptr;
    uint8_t _meetWhen = 0;  // the Anlass, kept over a restart
    uint16_t _meetRound = 0;
    bool _meetPlayed = false;  // it closed and is noted as played

    bool _session() const {
        const game::Bridge& b = _game->bridge();
        return _game->isBridge() && b.active() && !b.ending();
    }

    // ── Console lines ────────────────────────────────────────────────────────
    void _emit(const char* fmt, ...) {
        if (!_game->gatewayActive() || _local) return;
        char line[game::kEventLineMax];
        va_list ap;
        va_start(ap, fmt);
        int len = vsnprintf(line, sizeof(line), fmt, ap);
        va_end(ap);
        if (len > 0 && len < (int)sizeof(line)) _game->link()->emitLine(line, len);
    }

    // ── Session ──────────────────────────────────────────────────────────────
    void _startSession(uint32_t now) {
        game::Bridge& b = _game->bridgeMut();
        if (b.active()) return;
        if (_game->updating()) {
            Logger::w("[hub] no session while the hub's update runs");
            return;
        }
        _game->becomeBridge();
        uint16_t id = (uint16_t)(1 + esp_random() % 65535);
        uint8_t ch = 0;
        wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
        if (esp_wifi_get_channel(&ch, &second) != ESP_OK || ch < game::kMinChannel ||
            ch > game::kMaxChannel)
            ch = game::kMinChannel;
        if (b.session(id, ch, 0, true, now) != game::Bridge::Err::None) {
            Logger::e("[hub] session could not start");
            return;
        }
        _game->link()->setSecret(_secret);
        Logger::i("[hub] session %u on ch %u, login open", id, ch);
        _roundNo = 0;
        _roundId = 0;
        memset(_score, 0, sizeof(_score));
        memset(_scoreGot, 0, sizeof(_scoreGot));
        _scoreRound = 0;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putUShort("rno", 0);
            p.putUShort("rid", 0);
            p.end();
        }
        _saveSession();
        _setLocal(true);
        if (_avatarsPick) _queuePick(now);
    }

    // Ends the session at the hub. The console's own session stays ended
    // for a console that comes back later (Link::setEndedSession).
    void _end(uint32_t now) {
        if (!_session()) return;
        _quizFinish();
        game::Bridge& b = _game->bridgeMut();
        uint16_t id = b.sessionId();
        _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"end\",\"session\":%u}\n", id);
        if (!_local) _markEnded(id);
        _resumed = false;
        _gone = false;
        _goneS = 0;
        b.end(game::ReqId{}, now);
    }

    // The console's session that ended at the hub (NVS "ended"), 0 = none.
    void _markEnded(uint16_t id) {
        if (id == _endedSession) return;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            if (id)
                p.putUShort("ended", id);
            else
                p.remove("ended");
            p.end();
        }
        _endedSession = id;
        _game->link()->setEndedSession(id);
    }

    // A session the hub resumed after its restart goes on once one of its
    // devices is back or a console sends it (`game session`) within
    // kResumeWaitMs; else the hub ends it (owner, 2026-12-08), so an old
    // session does not run on the next day.
    void _tickResumed(uint32_t now) {
        if (!_resumed) return;
        if (!_session()) {
            _resumed = false;
            return;
        }
        const game::Bridge& b = _game->bridge();
        bool back = _game->link()->sessionCmds() != _resumedCmds;
        for (uint16_t n = 1; !back && n <= b.maxNumber(); n++) {
            const game::Bridge::Device* d = b.device(n);
            back = d && d->macKnown;
        }
        if (back) {
            _resumed = false;
            Logger::i("[hub] session %u goes on", b.sessionId());
            return;
        }
        if (now - _resumedAt < kResumeWaitMs) return;
        Logger::i("[hub] session %u ended: nobody came back within %lu s", b.sessionId(),
                  (unsigned long)(kResumeWaitMs / 1000));
        _end(now);
    }

    // The laptop left a session of the console's (owner, 2026-12-11): its
    // link closed (`link bye`, kLinkTimeoutMs of silence, "Laptop trennen").
    // The hub ends the session after kLaptopGoneMs unless the laptop comes
    // back or "Offen halten" keeps it (HubCmd KeepOpen).
    void _tickLaptopGone(uint32_t now) {
        const bool up = _game->gatewayActive();
        const bool left = _linkSeen && !up;
        _linkSeen = up;
        if (up || _local || !_session()) {
            _gone = false;
            _goneS = 0;
            return;
        }
        const game::Bridge& b = _game->bridge();
        if (left) {
            _gone = true;
            _goneAt = now;
            Logger::i("[hub] laptop left session %u, it ends in %lu s", b.sessionId(),
                      (unsigned long)(kLaptopGoneMs / 1000));
        }
        if (!_gone) return;
        const uint32_t past = now - _goneAt;
        if (past < kLaptopGoneMs) {
            _goneS = (uint8_t)((kLaptopGoneMs - past + 999) / 1000);
            return;
        }
        Logger::i("[hub] session %u ended: the laptop did not come back within %lu s",
                  b.sessionId(), (unsigned long)(kLaptopGoneMs / 1000));
        _end(now);
    }

    // A session started at the hub keeps the console waiting until it ends.
    void _setLocal(bool on) {
        if (_local != on) {
            Preferences p;
            if (p.begin(NVS_NS, false)) {
                if (on)
                    p.putBool("local", true);
                else
                    p.remove("local");
                p.end();
            }
        }
        _local = on;
        _game->link()->setHubLocal(on);
    }

    void _resume(uint32_t now) {
        game::Bridge& b = _game->bridgeMut();
        if (!_storedSession || b.active()) return;
        _game->becomeBridge();
        if (b.session(_storedSession, _storedChannel, 0, _storedLogin, now) !=
            game::Bridge::Err::None) {
            _local = false;
            Logger::e("[hub] session %u could not resume", _storedSession);
            return;
        }
        if (_storedShare != game::share::Mode::Off) b.setShare(_storedShare, now);
        _game->link()->setSecret(_secret);
        _game->link()->setHubLocal(_local);
        Logger::i("[hub] session %u resumed on ch %u%s", _storedSession, _storedChannel,
                  _local ? ", started at the hub" : "");
        _restoreAvatars(now);
        _resumed = true;
        _resumedAt = now;
        _resumedCmds = _game->link()->sessionCmds();
    }

    void _setLogin(bool on, uint32_t now) {
        if (!_session()) return;
        game::Bridge& b = _game->bridgeMut();
        bool asked = b.askingAnon();
        if (b.session(b.sessionId(), b.channel(), b.fleet(), on, now) != game::Bridge::Err::None)
            return;
        if (!on && asked) {
            b.setAskAnon(false);
            _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"ask\",\"on\":false}\n");
        }
        _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"login\",\"on\":%s}\n",
              on ? "true" : "false");
        _game->link()->sendSession();
        _saveSession();
    }

    // Owner, 2026-12-07: making anonymous players visible needs their own
    // press. The devices that play anonymously ask for it while login is
    // open (kInviteAskAnon); Up makes a device visible.
    void _askAnon(uint32_t now) {
        if (!_session()) return;
        game::Bridge& b = _game->bridgeMut();
        if (!b.login() &&
            b.session(b.sessionId(), b.channel(), b.fleet(), true, now) != game::Bridge::Err::None)
            return;
        b.setAskAnon(true);
        _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"ask\",\"on\":true}\n");
        _game->link()->sendSession();
        _saveSession();
    }

    void _setSecret(bool secret) {
        _secret = secret;
        _game->link()->setSecret(secret);
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putBool("secret", secret);
            p.end();
        }
        if (!_session()) return;
        _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"mode\",\"anonymity\":\"%s\"}\n",
              secret ? "secret" : "hidden");
        _game->link()->sendSession();
    }

    void _release(const uint8_t* mac, uint32_t now) {
        if (!_session()) return;
        game::Bridge& b = _game->bridgeMut();
        uint16_t n = 0;
        for (uint16_t i = 1; i <= b.maxNumber() && !n; i++) {
            const game::Bridge::Device* d = b.device(i);
            if (d && d->macKnown && memcmp(d->mac, mac, 6) == 0) n = i;
        }
        if (!n) return;
        b.release(mac, now);
        char m[18];
        game::formatMac(mac, m);
        _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"release\",\"n\":%u,\"mac\":\"%s\"}\n", n,
              m);
    }

    bool _taken(uint16_t n, const uint8_t* mac) const {
        const game::Bridge::Device* d = _game->bridge().device(n);
        return d && d->macKnown && memcmp(d->mac, mac, 6) != 0;
    }

    uint16_t _freeNumber(const uint8_t* mac) const {
        // The numbers above belong to the persons at shared buzzers.
        const bool shared = _game->bridge().shareMode() != game::share::Mode::Off;
        const uint16_t top = shared ? game::share::kPersonBase : game::kMaxNumber;
        for (uint16_t n = 1; n <= top; n++)
            if (!_taken(n, mac)) return n;
        return 0;
    }

    // ── Rounds ───────────────────────────────────────────────────────────────
    static uint16_t _bit(game::Key k) { return (uint16_t)(1u << (uint8_t)k); }

    static uint8_t _choiceValue(game::Key k) {
        switch (k) {
            case game::Key::Up:
                return 1;
            case game::Key::Right:
                return 2;
            case game::Key::Down:
                return 3;
            case game::Key::Left:
                return 4;
            default:
                return 0;
        }
    }

    // votes: Stimmen verteilen over the answers of p.
    static const char* _presetName(HubPreset p, bool votes) {
        if (votes) return "votes";
        switch (p) {
            case HubPreset::Race:
                return "buzz";
            case HubPreset::Raise:
                return "raise";
            case HubPreset::Scale:
            case HubPreset::Scale5:
            case HubPreset::Scale0:
                return "scale";
            default:
                return "choice";
        }
    }

    static uint8_t _answers(HubPreset p) {
        switch (p) {
            case HubPreset::YesNo:
                return 2;
            case HubPreset::Choice3:
                return 3;
            case HubPreset::Choice4:
                return 4;
            default:
                return 0;
        }
    }

    // The answer colours (owner, 2026-11-28): up green, right blue, down
    // red, left yellow.
    static void _key(game::Bridge::RoundCmd& c, game::Key k, game::Color col) {
        c.keyMask |= _bit(k);
        game::setKeyColor(c.keyColor, (uint8_t)k, (uint8_t)col);
    }

    // A Skala of the hub. Owner (2026-11-14): the default colours, the own
    // value marked. Owner (2026-12-21): everybody can tell the own number, so
    // the values stand apart and the middle one is marked.
    static constexpr uint8_t kScaleLook = game::kScaleMark | game::kScaleGaps | game::kScaleMiddle;

    // votes: Stimmen verteilen over the answers of p, kHubVotesEach each.
    game::Bridge::RoundCmd _preset(HubPreset p, bool anon, bool votes = false) const {
        game::Bridge::RoundCmd c;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        do {
            c.round = (uint16_t)(1 + esp_random() % 65535);
        } while (c.round == r.id);
        c.phase = game::Phase::Open;
        switch (p) {
            case HubPreset::Race:
            case HubPreset::Raise:
                c.type = game::RoundType::Race;
                _key(c, game::Key::Buzz, game::Color::White);
                c.raise = p == HubPreset::Raise;
                break;
            case HubPreset::Scale:
            case HubPreset::Scale5:
            case HubPreset::Scale0:
                c.type = game::RoundType::Scale;
                _key(c, game::Key::Up, game::Color::White);
                _key(c, game::Key::Down, game::Color::White);
                c.min = hubScaleMin(p);
                c.max = hubScaleMax(p);
                c.look = kScaleLook;
                break;
            default:
                c.type = game::RoundType::Choice;
                _key(c, game::Key::Up, game::Color::Green);
                if (p != HubPreset::YesNo) _key(c, game::Key::Right, game::Color::Blue);
                _key(c, game::Key::Down, game::Color::Red);
                if (p == HubPreset::Choice4) _key(c, game::Key::Left, game::Color::Yellow);
                if (votes) {
                    c.type = game::RoundType::Votes;
                    c.max = kHubVotesEach;
                }
                break;
        }
        c.anonymous = anon && p != HubPreset::Race && p != HubPreset::Raise;
        return c;
    }

    void _queueRound(HubPreset p, bool anon, uint8_t seconds, uint32_t now, bool quiz = false,
                     bool multi = false, bool votes = false) {
        if (!_session() || (uint8_t)p >= kHubPresetCount) return;
        if (p == HubPreset::Raise) seconds = 0;  // hands stay up until called on
        // Only a choice asks for its right answer; several from 3 answers on.
        quiz = quiz && _answers(p);
        multi = multi && quiz && _answers(p) >= 3;
        // Stimmen verteilen: an Abstimmung with answers.
        votes = votes && !quiz && _answers(p);
        _hasLast = true;
        _lastPreset = p;
        _lastAnon = anon;
        _lastSeconds = seconds;
        _lastQuiz = quiz;
        _lastMulti = multi;
        _lastVotes = votes;
        _pendingQuiz = quiz;
        _pendingMulti = multi;
        _pendingVotes = votes;
        _offerPreset = p;
        _pendingCmd = _preset(p, anon, votes);
        _pendingPreset = p;
        _pendingSeconds = seconds;
        _pendingPick = false;
        _pendingIdle = false;
        _pendingPractice = false;
        _pending = true;
        _pendingSince = now;
        _tickPendingStart(now);
    }

    // Proberunde (owner, 2026-12-21, docs/hub.md): one press each on Ja or
    // Nein shows who can answer. It has no number, no points, no row in the
    // Protokoll, and Nochmal does not repeat it; the next round or "Beenden"
    // ends it. Never anonymous: the hub shows who pressed, not what.
    void _practiceStart(uint32_t now) {
        if (!_session() || !leads() || _pending) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type != game::RoundType::Idle && r.phase != game::Phase::Closed) return;
        _quizPause(now);
        _pendingCmd = _preset(HubPreset::YesNo, false);
        _pendingSeconds = 0;
        _pendingQuiz = _pendingMulti = _pendingVotes = false;
        _pendingPick = _pendingIdle = false;
        _pendingPractice = true;
        _pending = true;
        _pendingSince = now;
        _tickPendingStart(now);
    }
    bool _practising() const {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        return _practiceRound && r.id == _practiceRound && r.type != game::RoundType::Idle;
    }

    // A pick round over the card's figures; it does not count as a round
    // and "next" does not repeat it.
    void _queuePick(uint32_t now) {
        if (!_session() || !_pickCount) return;
        game::Bridge::RoundCmd c;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        do {
            c.round = (uint16_t)(1 + esp_random() % 65535);
        } while (c.round == r.id);
        c.type = game::RoundType::Move;
        c.phase = game::Phase::Open;
        c.pick = true;
        c.pickCount = _pickCount;
        c.pickCols = _pickCols;
        game::Bridge::pickKeys(c);
        _pendingCmd = c;
        _pendingSeconds = 0;
        _pendingPick = true;
        _pendingIdle = false;
        _pendingPractice = false;
        _pending = true;
        _pendingSince = now;
        _tickPendingStart(now);
    }

    void _setAvatarsPick(bool on) {
        _avatarsPick = on;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putBool("avpick", on);
            p.end();
        }
    }

    void _again(uint32_t now) {
        if (_hasLast)
            _queueRound(_lastPreset, _anonRounds, kHubTimes[_timeIdx], now, _lastQuiz, _lastMulti,
                        _lastVotes);
    }

    // ── Teacher device: the stages ───────────────────────────────────────────
    // After a round as the hub's "Weiter" (HubUi::_weiter): the flow's next
    // step, the Zufallsquiz's next question, else back to ready; a single
    // Zufallsfrage of the flow ends the quiz with it.
    void _teacherWeiter(uint32_t now) {
        if (_meetAsking() && _meet->follows()) return _meetAsk(true, now);
        if (_flow.count) return _planGo(now);
        if (_quizOn && !_quizOnce) return _quizNext(now);
        _toReady(now, false);
        if (_quizOnce) _quizStop(now);
    }

    // Ready: Buzz asks the offered question, or starts the offered kind of
    // round as the hub's last round ran (anonymous, time).
    void _openOffer(uint32_t now) {
        if (!_quizOn)
            return _queueRound(_offerPreset, _anonRounds, kHubTimes[_timeIdx], now, _lastQuiz,
                               _lastMulti, _lastVotes);
        if (!_offered || _offerDirty) _quizOffer(0);
        if (_offered) _quizOpen(now);
    }

    // ── Bedienen (#573) ──────────────────────────────────────────────────────
    uint16_t _numberOf(const uint8_t* mac) const {
        const game::Bridge& b = _game->bridge();
        for (uint16_t n = 1; n <= b.maxNumber(); n++) {
            const game::Bridge::Device* d = b.device(n);
            if (d && d->macKnown && memcmp(d->mac, mac, 6) == 0) return n;
        }
        return 0;
    }

    // The role picked at the hub: Teilnehmer, Bediener or Presenter. The
    // teacher device is stored on the device; a teacher device made Bediener
    // becomes a player first and Bediener with its next status.
    void _playerRole(const uint8_t* mac, uint8_t role, uint32_t now) {
        uint16_t n = _numberOf(mac);
        const game::Bridge::Device* d = n ? _game->bridge().device(n) : nullptr;
        bool teacher = d && d->hasStatus && d->teacher;
        memset(_opPendingMac, 0, sizeof(_opPendingMac));
        if (role == 2) {
            if (n) _game->bridgeMut().setRole(n, 0, -1);
            if (!teacher) _devs->op(mac, HubDevOp::Role, 1, now);
            return;
        }
        if (teacher) _devs->op(mac, HubDevOp::Role, 0, now);
        if (!n) return;
        if (role == 1 && teacher)
            memcpy(_opPendingMac, mac, 6);
        else if (_game->bridgeMut().setRole(n, role == 1 ? 1 : 0, -1) != game::Bridge::Err::None)
            Logger::w("[hub] device %u does not operate (anonymous)", n);
    }

    bool _mayOperate(uint16_t n) const {
        const game::Bridge& b = _game->bridge();
        const game::Bridge::Device* d = b.device(n);
        if (!d || !d->macKnown || !d->hasStatus || d->teacher || !d->named || d->off) return false;
        if (b.selfAnonymous(n)) return false;
        return _operate == (uint8_t)HubOperate::All || d->operates;
    }

    // Operators act while ready, when the hub leads its own session.
    bool _operating() const {
        return _operate && leads() && _session() && !_pending && !_game->bridge().paused() &&
               _stage() == Stage::Ready &&
               _game->bridge().roundModel().type == game::RoundType::Idle;
    }

    bool _isOp(uint16_t n) const {
        for (uint8_t i = 0; i < _opCount; i++)
            if (_opOn[i] == n) return true;
        return false;
    }

    void _tickOperate(uint32_t now) {
        if (!_session()) return;
        game::Bridge& b = _game->bridgeMut();
        // A teacher device made Bediener: once it plays again.
        if (_opPendingMac[0] | _opPendingMac[1] | _opPendingMac[5]) {
            uint16_t n = _numberOf(_opPendingMac);
            const game::Bridge::Device* d = n ? b.device(n) : nullptr;
            if (d && d->hasStatus && !d->teacher) {
                b.setRole(n, 1, -1);
                memset(_opPendingMac, 0, sizeof(_opPendingMac));
            }
        }
        // The presses of the operators (the link takes them only with a
        // program that leads).
        if (leads() && (_local || !_game->gatewayActive())) {
            while (b.rawCount()) {
                game::Bridge::RawEvent e = b.rawFront();
                b.popRaw();
                if (e.kind == game::RawKind::Key && e.value == 1 && _isOp(e.n))
                    _operatorKey(e.n, (game::Key)e.key, now);
            }
        }
        if (now - _opCheckAt < kOpCheckMs) return;
        _opCheckAt = now;
        _syncOperators(now);
    }

    // Direct mode on for the devices that operate now, off for the rest.
    void _syncOperators(uint32_t now) {
        game::Bridge& b = _game->bridgeMut();
        bool want = _operating();
        for (uint8_t i = 0; i < _opCount;) {
            uint16_t n = _opOn[i];
            if (want && _mayOperate(n)) {
                i++;
                continue;
            }
            b.direct(n, false, now);
            _opOn[i] = _opOn[--_opCount];
        }
        if (!want) return;
        for (uint16_t n = 1; n <= b.maxNumber() && _opCount < kOpMax; n++) {
            if (_isOp(n) || !_mayOperate(n)) continue;
            if (b.direct(n, true, now) != game::Bridge::Err::None) continue;
            b.leds(n, _opPicture());
            _opOn[_opCount++] = n;
        }
    }

    // What an operator's device shows while it may act: Links and Rechts
    // white, the ring faint for Buzz (as on the Presenter-Buzzer).
    static const uint8_t (*_opPicture())[3] {
        static uint8_t px[game::kDirectPixels][3];
        static bool made = false;
        if (made) return px;
        made = true;
        memset(px, 0, sizeof(px));
        game::Rgb key = game::scaleRgb(game::colorRgb(game::Color::White), game::kLevelFree);
        game::Rgb ring = game::scaleRgb(game::colorRgb(game::Color::White), game::kLevelFaint);
        for (uint8_t i = 0; i < game::kDirectRing; i++) {
            uint8_t* p = px[game::kDirectColumn + i];
            p[0] = ring.r, p[1] = ring.g, p[2] = ring.b;
        }
        const uint8_t keys = game::kDirectColumn + game::kDirectRing + 1;
        for (uint8_t i = 0; i < 5; i++) {
            if (game::kLitKeys[i] != game::Key::Left && game::kLitKeys[i] != game::Key::Right)
                continue;
            uint8_t* p = px[keys + i];
            p[0] = key.r, p[1] = key.g, p[2] = key.b;
        }
        return px;
    }

    // An operator's press while ready, as the Presenter-Buzzer's (_readyKey).
    // The Griff-Sekunde: one operator at a time, the Presenter-Buzzer first.
    void _operatorKey(uint16_t n, game::Key k, uint32_t now) {
        if (!_operating()) return;
        if (_teacherAt && now - _teacherAt < kOpGripMs) return;
        if (_opLast && _opLast != n && now - _opLastAt < kOpGripMs) return;
        if (k != game::Key::Buzz && k != game::Key::Left && k != game::Key::Right) return;
        _src = HubSrc::Hub;
        _opLast = n;
        _opLastAt = now;
        Logger::i("[hub] device %u operates: %u", n, (unsigned)k);
        _readyKey(k, now);
        if (k == game::Key::Buzz) _syncOperators(now);  // back into the round at once
    }

    // Ready (owner, 2026-12-17): with a flow in Ablauf Buzz starts "Als
    // Nächstes", Right skips it, Left brings back the last one skipped;
    // without a flow Buzz asks the question offered or starts the kind of
    // round offered, Left and Right offer another.
    void _readyKey(game::Key k, uint32_t now) {
        PresenterCtx c = _presenterCtx();
        c.stage = PresenterStage::Ready;
        switch (presenterDo(c, k)) {
            case PresenterDo::PlanGo:
                return _planGo(now);
            case PresenterDo::PlanSkip:
                return _planTurn(true);
            case PresenterDo::PlanBack:
                return _planTurn(false);
            case PresenterDo::Offer:
                return _openOffer(now);
            case PresenterDo::OfferStep:
                return _stepOffer(k == game::Key::Right ? 1 : -1);
            default:
                return;
        }
    }

    void _stepOffer(int8_t step) {
        if (_quizOn) {
            _quizOffer(step);
            return;
        }
        uint8_t p = (uint8_t)((uint8_t)_offerPreset + kHubPresetCount + step) % kHubPresetCount;
        _offerPreset = (HubPreset)p;
    }

    // To ready: the devices go blank (an idle round). withdraw: the round
    // was open; its answers lapse, the session log leaves it out, a quiz
    // question stays open for later.
    void _toReady(uint32_t now, bool withdraw) {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (withdraw) {
            if (_quizRound && !_quizPlayed && _quizNo) _quizNo--;
            if (!_pending) _withdrawn = r.id;
        } else {
            _quizFinish();
        }
        _quizRound = 0;
        _closeAt = 0;
        _queueIdle(now);
    }

    void _queueIdle(uint32_t now) {
        game::Bridge::RoundCmd c;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        do {
            c.round = (uint16_t)(1 + esp_random() % 65535);
        } while (c.round == r.id);
        c.type = game::RoundType::Idle;
        c.phase = game::Phase::Closed;
        _pendingCmd = c;
        _pendingSeconds = 0;
        _pendingQuiz = false;
        _pendingPick = false;
        _pendingIdle = true;
        _pendingPractice = false;
        _pending = true;
        _pendingSince = now;
        _tickPendingStart(now);
    }

    // Closed to open: the values stay, a time limit runs again from the
    // start.
    void _reopen(uint32_t now) {
        game::Bridge& b = _game->bridgeMut();
        const game::Bridge::RoundModel& r = b.roundModel();
        if (b.reopen(now) != game::Bridge::Err::None) return;
        _noteResult();
        if (r.id != _timedRound || !_timedSeconds) return;
        _closeAt = now + (uint32_t)_timedSeconds * 1000;
        if (_closeAt == 0) _closeAt = 1;
        b.countdown((uint16_t)(_timedSeconds * 1000u), now);
    }

    // Resolved to closed: the result goes.
    void _unresolve(uint32_t now) {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type == game::RoundType::Idle || r.phase != game::Phase::Closed) return;
        game::Bridge::RoundCmd c = _fromModel(r);
        c.correct = 0;
        c.multi = false;
        c.winner = 0;
        c.winnerWrong = false;
        const bool marked = r.correct != 0, rated = r.winner != 0;
        if (r.id == _preRound) _preMarks = 0;
        if (r.id == _hubRound) _hubRound = 0;
        if (!_apply(c, now)) return;
        if (marked)
            _emit(
                "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"correct\",\"round\":%u,"
                "\"correct\":null}\n",
                c.round);
        if (rated)
            _emit(
                "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"verdict\",\"round\":%u,\"n\":0,"
                "\"verdict\":null}\n",
                c.round);
    }

    void _tickPendingStart(uint32_t now) {
        if (!_pending) return;
        if (!_session()) {
            _pending = false;
            return;
        }
        game::Bridge& b = _game->bridgeMut();
        if (_game->gatewayActive() && b.dirtyValueCount() && now - _pendingSince < kFlushWaitMs)
            return;
        _pending = false;
        game::Bridge::RoundCmd& c = _pendingCmd;
        if (!_apply(c, now)) return;
        _closeAt = 0;
        _wait.clear();
        _preRound = 0;
        _preMarks = 0;
        if (_pendingIdle) {
            _pendingIdle = false;
            return;
        }
        if (_pendingPractice) {
            _pendingPractice = false;
            _practiceRound = c.round;
            Logger::i("[hub] practice round %u", c.round);
            return;
        }
        if (_pendingPick) {
            _emit(
                "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"start\",\"round\":%u,"
                "\"preset\":\"pick\",\"count\":%u,\"cols\":%u}\n",
                c.round, c.pickCount, c.pickCols);
            return;
        }
        _countRound(c.round);
        _presetRound = c.round;
        _roundPreset = _pendingPreset;
        _roundQuiz = _pendingQuiz;
        _roundMulti = _pendingMulti;
        // A Skala of a Kennenlernfrage with ends no preset has.
        if (c.type == game::RoundType::Scale &&
            (c.min != hubScaleMin(_pendingPreset) || c.max != hubScaleMax(_pendingPreset)))
            _roundPreset = HubPreset(0xFF);
        char extra[80] = "";
        size_t len = 0;
        if (uint8_t a = _answers(_pendingPreset))
            len += snprintf(extra + len, sizeof(extra) - len, ",\"answers\":%u", a);
        if (hubIsScale(_pendingPreset))
            len +=
                snprintf(extra + len, sizeof(extra) - len, ",\"min\":%u,\"max\":%u", c.min, c.max);
        if (_pendingMulti) len += snprintf(extra + len, sizeof(extra) - len, ",\"multi\":true");
        if (_pendingVotes)
            len += snprintf(extra + len, sizeof(extra) - len, ",\"votes\":%u", kHubVotesEach);
        if (c.anonymous) len += snprintf(extra + len, sizeof(extra) - len, ",\"anonymous\":true");
        if (_pendingSeconds)
            snprintf(extra + len, sizeof(extra) - len, ",\"seconds\":%u", _pendingSeconds);
        _emit(
            "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"start\",\"round\":%u,\"preset\":\"%s\"%s}\n",
            c.round, _presetName(_pendingPreset, _pendingVotes), extra);
        if (_waits(c.type == game::RoundType::Race, _pendingSeconds))
            _wait.begin(c.round, _pendingSeconds);
        else if (_pendingSeconds)
            _runTime(c.round, _pendingSeconds, now);
    }

    // "Nach dem Vorlesen" holds for the hub's own session; a program's
    // rounds keep the time they set.
    bool _waits(bool race, uint8_t seconds) const {
        return leads() && RoundWait::waits(_readFirst, race, seconds);
    }

    // The time of the open round runs from now; the devices without an
    // answer see it run down.
    void _runTime(uint16_t round, uint8_t seconds, uint32_t now) {
        _wait.clear();
        _timedRound = round;
        _timedSeconds = seconds;
        _closeAt = seconds ? now + (uint32_t)seconds * 1000 : 0;
        if (seconds && !_closeAt) _closeAt = 1;
        _game->bridgeMut().countdown((uint16_t)(seconds * 1000u), now);
    }

    // "Zeit starten": the question was read aloud.
    void _startTime(uint32_t now) {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        const uint8_t s = _wait.seconds(r.id);
        if (!s || !_session() || _pending || r.phase != game::Phase::Open) return;
        _runTime(r.id, s, now);
        Logger::i("[hub] round %u: %u s from now", r.id, s);
    }

    // Everybody has answered (owner, 2026-12-21): the round of the hub's own
    // closes by itself, as at the laptop. Not in Melden, not while its time
    // waits for the reading, not in the Pause.
    void _tickAllAnswered(uint32_t now) {
        const game::Bridge& b = _game->bridge();
        const game::Bridge::RoundModel& r = b.roundModel();
        const bool open = r.phase == game::Phase::Open;
        const bool watch = _session() && leads() && !_pending && !b.paused() && !r.raise &&
                           r.type != game::RoundType::Idle && r.id == _presetRound &&
                           !_wait.seconds(r.id);
        RoundTally t;
        for (uint16_t n = watch && open ? b.nextNumber(0) : 0; n; n = b.nextNumber(n)) {
            const game::Bridge::Device* d = b.device(n);
            // The persons 2-4 at a shared buzzer are there as it is, in the
            // rounds where each of them answers.
            const bool person = d && d->person;
            if (person && !game::share::perPerson(r.type, r.tilt)) break;
            const game::Bridge::Device* at = person ? b.device(game::share::deviceOf(n)) : d;
            // As HubView::present counts them.
            if (!d || !at || !at->macKnown || !at->hasStatus || at->teacher || at->off ||
                now - at->seenAt >= HubView::kPresentMs)
                continue;
            t.add(n, _answeredAll(*d, r), d->vseq);
        }
        if (_allIn.tick(r.id, open, watch, t, now)) {
            Logger::i("[hub] round %u closes: everybody has answered", r.id);
            _close(now);
        }
    }
    // Stimmen verteilen: once every Stimme is given.
    static bool _answeredAll(const game::Bridge::Device& d, const game::Bridge::RoundModel& r) {
        if (!d.hasValue || d.value == game::kNoValue) return false;
        if (r.type != game::RoundType::Votes) return true;
        uint8_t c[game::votes::kAnswers];
        if (!game::votes::decode(d.value, c)) return false;
        uint8_t sum = 0;
        for (uint8_t k = 0; k < game::votes::kAnswers; k++) sum = (uint8_t)(sum + c[k]);
        return sum >= r.max;
    }

    void _tickTimeLimit(uint32_t now) {
        if (!_closeAt || (int32_t)(now - _closeAt) < 0) return;
        _closeAt = 0;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (_session() && r.id == _timedRound) _close(now);
    }

    bool _apply(const game::Bridge::RoundCmd& c, uint32_t now) {
        bool changed = false;
        game::Bridge::Err e = _game->bridgeMut().round(c, now, changed);
        if (e != game::Bridge::Err::None) {
            Logger::w("[hub] round %u not taken (%u)", c.round, (unsigned)e);
            return false;
        }
        _noteResult();
        return true;
    }

    // Who set the round's result as it stands now (HubView::resultSrc).
    void _noteResult() {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        _resRound = r.id;
        _resSig = _resultSig(r);
        _resSrc = _src;
    }

    static uint32_t _resultSig(const game::Bridge::RoundModel& r) {
        return (uint32_t)r.correct | (uint32_t)r.winner << 8 | (uint32_t)r.winnerWrong << 24 |
               (uint32_t)r.phase << 25 | (uint32_t)r.multi << 27;
    }

    // The running round as a command, to change its phase or result.
    static game::Bridge::RoundCmd _fromModel(const game::Bridge::RoundModel& r) {
        game::Bridge::RoundCmd c;
        c.round = r.id;
        c.type = r.type;
        c.phase = r.phase;
        c.keyMask = r.keyMask;
        memcpy(c.keyColor, r.keyColor, sizeof(c.keyColor));
        c.min = r.min;
        c.max = r.max;
        c.look = r.look;
        memcpy(c.colors, r.colors, sizeof(c.colors));
        c.winner = r.winner;
        c.correct = r.correct;
        c.multi = r.multi;
        c.hold = r.hold;
        c.allow = r.allow;
        c.firstOnly = r.firstOnly;
        c.winnerWrong = r.winnerWrong;
        c.rainbow = r.rainbow;
        c.anonymous = r.anonymous;
        c.ended = r.ended;
        c.hasInput = r.hasInput;
        if (r.hasInput) game::ruleFromFrame(r.rules, r.keyMask, c.input);
        c.tilt = r.tilt;
        c.hasStart = r.hasStart;
        c.start = r.start;
        c.pick = r.pick;
        c.pickCount = r.pickCount;
        c.pickCols = r.pickCols;
        c.raise = r.raise;
        return c;
    }

    void _close(uint32_t now) {
        if (!_session()) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        // Closed without a result but with marks: Auflösen with them.
        if (r.type == game::RoundType::Choice && r.phase == game::Phase::Closed && !_resolved(r) &&
            game::marksResolve(_marked(r)))
            return _resolveMask(_marked(r), now);
        if (r.type == game::RoundType::Idle || r.phase == game::Phase::Closed) return;
        game::Bridge::RoundCmd c = _fromModel(r);
        c.phase = game::Phase::Closed;
        // The marks resolve as the round closes.
        const uint8_t mark = game::marksResolve(_marked(r)) ? _marked(r) : 0;
        // Nur am Hub: the buzzers get no right answer, the hub keeps it.
        const bool here = mark && _hereOnly(mark);
        c.correct = here ? 0 : game::correctOfMask(mark, c.multi);
        if (!_apply(c, now)) return;
        if (here) _resolveHere(c.round, mark);
        _closeAt = 0;
        _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"close\",\"round\":%u}\n", c.round);
        if (c.correct) _emitCorrect(c.round, mark);
        // Race without a console: the fastest answers now.
        if (r.type == game::RoundType::Race && !r.raise && leads()) {
            uint16_t first = _nextInRace(0);
            if (first) _game->bridgeMut().answering(first, 0, now);
        }
    }

    // A right answer from the screen or the tutor hub: marked while the
    // question is open, the result once it is closed. One or more right
    // answers (owner, 2026-12-19): each tap turns its answer on and off,
    // closed without a result as a mark while there are marks, resolved in
    // the result.
    void _setCorrect(uint8_t value, uint32_t now) {
        if (!_session()) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (!_pending && r.phase == game::Phase::Open) return _mark(value);
        const bool mine = leads() && !_pending && r.type == game::RoundType::Choice;
        if (mine && !_quizAsking() && !_resolved(r) && _marked(r)) return _mark(value);
        const uint8_t bit = value >= 1 && value <= 5 ? (uint8_t)(1u << (value - 1)) : 0;
        // One or more right answers (owner, 2026-12-19): resolved, each tap
        // adds its answer or takes it out, the last one out takes the
        // Auflösung back (#589). A catalog question changes its one.
        if (mine && !_quizAsking() && _resolved(r)) {
            if (!_answerOf(r, value)) return;
            const uint8_t rest = (uint8_t)(_resolved(r) ^ bit);
            return rest ? _resolveMask(rest, now) : _unresolve(now);
        }
        if (mine && _resolved(r) == bit) return _unresolve(now);
        _correct(value, now);
    }

    // Choice, open (owner, 2026-12-12, Direkt: the right answer at any
    // time): only the hubs show the mark; the same answer again takes it
    // out. Closing the round resolves with it. Mehrere richtige: each answer
    // on and off, also closed without a result. A catalog question has its
    // answer already.
    void _mark(uint8_t value) {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (!leads() || _quizAsking() || !_answerOf(r, value)) return;
        const uint8_t was = _marked(r), bit = (uint8_t)(1u << (value - 1));
        _preRound = r.id;
        _preMarks = (uint8_t)(was ^ bit);
        Logger::i("[hub] round %u: right answers marked 0x%02x", r.id, _preMarks);
    }

    uint8_t _marked(const game::Bridge::RoundModel& r) const {
        return leads() && r.id && r.id == _preRound && r.type == game::RoundType::Choice ? _preMarks
                                                                                         : 0;
    }

    // The marks the screen shows: while open, with mehrere richtige also
    // closed until resolved.
    uint8_t _marksShown(const game::Bridge::RoundModel& r) const {
        if (r.phase == game::Phase::Open) return _marked(r);
        return r.phase == game::Phase::Closed && !_resolved(r) ? _marked(r) : 0;
    }

    // The hub's own Quizfrage with mehrere richtige.
    bool _multiRound(const game::Bridge::RoundModel& r) const {
        return leads() && r.id && r.id == _presetRound && _roundMulti;
    }

    // Resolve at the hub only: Auflösung "Nur am Hub", or several right
    // answers while a device of an older firmware plays (owner, 2026-12-19:
    // it would read the mask as one answer).
    bool _hereOnly(uint8_t mask) const {
        if (!leads()) return false;
        return !_share || (game::maskCount(mask) > 1 && _oldForMulti());
    }

    // A member that reported a firmware without kMulti (caps::kMulti).
    bool _oldForMulti() const {
        const game::Bridge& b = _game->bridge();
        const uint16_t top = b.maxNumber() < game::kMaxNumber ? b.maxNumber() : game::kMaxNumber;
        for (uint16_t n = 1; n <= top; n++) {
            const game::Bridge::Device* d = b.device(n);
            if (d && d->macKnown && d->hasStatus && !d->teacher &&
                caps::lacks(d->ident, caps::kMulti))
                return true;
        }
        return false;
    }

    // The result of the running choice as the answers of mask (several
    // right answers: the hub's mehrere richtige).
    void _resolveMask(uint8_t mask, uint32_t now) {
        if (!_session()) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type != game::RoundType::Choice || !mask) return;
        game::Bridge::RoundCmd c = _fromModel(r);
        c.phase = game::Phase::Closed;
        const bool here = _hereOnly(mask);
        c.correct = here ? 0 : game::correctOfMask(mask, c.multi);
        if (here) c.multi = false;
        if (!_apply(c, now)) return;
        _closeAt = 0;
        if (here) return _resolveHere(c.round, mask);
        if (r.id == _hubRound) _hubRound = 0;
        _emitCorrect(c.round, mask);
    }

    // The answer values of mask as "1,3"; returns how many.
    static uint8_t _valueList(uint8_t mask, char* out, size_t len) {
        size_t at = 0;
        out[0] = 0;
        for (uint8_t v = 1; v <= 5; v++)
            if (mask & (1u << (v - 1)))
                at += snprintf(out + at, len - at, "%s%u", at ? "," : "", v);
        return game::maskCount((uint8_t)(mask & 0x1F));
    }

    // `game hub` correct: one right answer as its value, several as a list.
    void _emitCorrect(uint16_t round, uint8_t mask) {
        char list[16];
        const bool several = _valueList(mask, list, sizeof(list)) > 1;
        _emit(several ? "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"correct\",\"round\":%u,"
                        "\"correct\":[%s]}\n"
                      : "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"correct\",\"round\":%u,"
                        "\"correct\":%s}\n",
              round, list);
    }

    static bool _answerOf(const game::Bridge::RoundModel& r, uint8_t value) {
        static const game::Key kKeys[5] = {game::Key::None, game::Key::Up, game::Key::Right,
                                           game::Key::Down, game::Key::Left};
        return r.type == game::RoundType::Choice && value >= 1 && value <= 4 &&
               (r.keyMask & _bit(kKeys[value]));
    }

    // The right answers the round has, as a mask: the buzzers', else the
    // ones set at the hub only (Nur am Hub).
    uint8_t _resolved(const game::Bridge::RoundModel& r) const {
        if (r.correct) return game::rightMask(r.correct, r.multi);
        return r.id && r.id == _hubRound && r.phase == game::Phase::Closed ? _hubRights : 0;
    }

    void _resolveHere(uint16_t round, uint8_t mask) {
        _hubRound = round;
        _hubRights = mask;
        Logger::i("[hub] round %u resolved at the hub only: 0x%02x", round, mask);
    }

    // The settings line (owner, 2026-12-15), in the session and its round.
    void _roundSet(uint8_t field, uint16_t value, uint32_t now) {
        game::Bridge& b = _game->bridgeMut();
        const game::Bridge::RoundModel& r = b.roundModel();
        const bool open = _session() && leads() && !_pending && r.type != game::RoundType::Idle &&
                          r.phase == game::Phase::Open;
        switch (field) {
            case 0:  // Anonym: Sichtbar, Anonym, Hardware-anonym (secret)
                if (value > 2) return;
                _anonRounds = value >= 1;
                if (_anonRounds && _secret != (value == 2)) _setSecret(value == 2);
                // In the running round only on: from now on the hub shows
                // nobody's answer; off counts from the next round.
                if (_anonRounds && open && !r.anonymous &&
                    (r.type == game::RoundType::Choice || r.type == game::RoundType::Scale ||
                     r.type == game::RoundType::Votes))
                    _anonRound = r.id;
                Logger::i("[hub] Anonym %u", (unsigned)value);
                return;
            case 1: {  // Zeit; in the open round from now on
                if (value >= sizeof(kHubTimes)) return;
                _timeIdx = (uint8_t)value;
                if (!open || r.raise) return;
                const uint8_t sec = kHubTimes[value];
                // Nach dem Vorlesen: a time that does not run yet waits.
                if (!_closeAt && _waits(r.type == game::RoundType::Race, sec))
                    _wait.begin(r.id, sec);
                else
                    _runTime(r.id, sec, now);
                return;
            }
            case 2:  // Auflösung: An alle, Nur am Hub
                _share = value != 0;
                // The result of the round in Jetzt follows: to the buzzers,
                // or away from them (they keep their own choice).
                if (leads() && !_pending && r.id && r.type == game::RoundType::Choice &&
                    r.phase == game::Phase::Closed && (_share ? !r.correct : r.correct != 0))
                    _resolveMask(_resolved(r), now);
                return;
            case 3:  // Töne: a game::Tones
                if (value >= game::kTonesCount) return;
                _tones = (game::Tones)value;
                _syncTones(now);
                Logger::i("[hub] Töne %u", (unsigned)value);
                return;
            case 4:  // The time starts with the round, or nach dem Vorlesen
                if (value > 1) return;
                _setReadFirst(value != 0);
                // A time that waits now starts.
                if (!_readFirst) _startTime(now);
                return;
            default:
                return;
        }
    }

    void _setReadFirst(bool on) {
        if (on == _readFirst) return;
        _readFirst = on;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putBool("readfirst", on);
            p.end();
        }
    }

    void _syncTones(uint32_t now) {
        game::Bridge& b = _game->bridgeMut();
        if (b.active()) b.setTones(leads() ? _tones : game::Tones::All, now);
    }

    // The right answers per number (HubDev::score): a resolved choice that
    // the hub shows per device; changed results count again.
    void _tickScore() {
        if (!_session()) return;
        const game::Bridge& b = _game->bridge();
        const game::Bridge::RoundModel& r = b.roundModel();
        if (r.id != _scoreRound) {
            _scoreRound = r.id;
            memset(_scoreGot, 0, sizeof(_scoreGot));
        }
        const uint8_t right =
            r.type == game::RoundType::Choice && r.phase == game::Phase::Closed ? _resolved(r) : 0;
        const bool counts = right && !r.anonymous && r.id != _anonRound;
        auto isRight = [right](uint8_t value) {
            return value >= 1 && value <= 5 && ((right >> (value - 1)) & 1);
        };
        for (uint16_t n = b.nextNumber(0); n; n = b.nextNumber(n)) {
            const game::Bridge::Device* d = b.device(n);
            const bool got = counts && d && d->macKnown && !d->teacher && d->hasValue &&
                             isRight(d->value) && !b.selfAnonymous(n);
            // For a correction of the round once it is an earlier one.
            if (_rounds)
                _rounds->keepValue(r.id, n,
                                   d && d->macKnown && !d->teacher && d->hasValue && !r.anonymous &&
                                           r.id != _anonRound && !b.selfAnonymous(n)
                                       ? d->value
                                       : game::kNoValue);
            const uint8_t bit = (uint8_t)(1u << (n & 7));
            const bool had = (_scoreGot[n >> 3] & bit) != 0;
            if (got == had) continue;
            if (got) {
                if (_score[n] < 255) _score[n]++;
                _scoreGot[n >> 3] |= bit;
            } else {
                if (_score[n]) _score[n]--;
                _scoreGot[n >> 3] &= (uint8_t)~bit;
            }
        }
    }

    // Stimmen verteilen, anonymous and open (owner, 2026-12-19): new counts
    // at most every kVotesShowMs, and only once kVotesShowPersons persons
    // changed their votes since the counts shown, so the counts never show
    // one person's votes. A Tutor-Hub gets the counts shown here.
    static constexpr uint32_t kVotesShowMs = 5000;
    static constexpr uint16_t kVotesShowPersons = 3;
    mutable uint16_t _votesRound = 0;
    mutable uint32_t _votesAt = 0;
    mutable uint16_t _votesCounts[game::votes::kAnswers] = {};
    // Per number its votes (the byte) when the counts were shown.
    mutable uint8_t* _votesSeen = nullptr;
    void _votesShown(HubView& v, const game::Bridge::RoundModel& r, uint32_t now) const {
        const game::Bridge& b = _game->bridge();
        if (!_votesSeen) _votesSeen = new (std::nothrow) uint8_t[game::kMaxNumber + 1];
        if (r.id != _votesRound) {
            _votesRound = r.id;
            _votesAt = now;
            memset(_votesCounts, 0, sizeof(_votesCounts));
            if (_votesSeen) memset(_votesSeen, game::kNoValue, game::kMaxNumber + 1);
        }
        uint16_t changed = 0;
        for (uint16_t n = _votesSeen ? b.nextNumber(0) : 0; n; n = b.nextNumber(n)) {
            const game::Bridge::Device* d = b.device(n);
            if (!d || !d->macKnown || d->teacher) continue;
            if ((d->hasValue ? d->value : game::kNoValue) != _votesSeen[n]) changed++;
        }
        if (changed >= kVotesShowPersons && now - _votesAt >= kVotesShowMs) {
            for (uint8_t k = 0; k < game::votes::kAnswers; k++) _votesCounts[k] = v.counts[k + 1];
            for (uint16_t n = b.nextNumber(0); n; n = b.nextNumber(n)) {
                const game::Bridge::Device* d = b.device(n);
                _votesSeen[n] = d && d->hasValue ? d->value : game::kNoValue;
            }
            _votesAt = now;
        }
        for (uint8_t k = 0; k < game::votes::kAnswers; k++) v.counts[k + 1] = _votesCounts[k];
    }

    // The view's settings line, the hub's round and what only the hub knows
    // of its result and the scores.
    void _fillSettings(HubView& v, const game::Bridge::RoundModel& r) const {
        v.anonLevel = _anonRounds ? (_secret ? 2 : 1) : 0;
        v.timeIdx = _timeIdx;
        v.share = _share;
        v.tones = (uint8_t)_tones;
        v.lastPreset = _hasLast ? (uint8_t)_lastPreset : 0xFF;
        v.lastQuiz = _lastQuiz;
        v.lastMulti = _lastMulti;
        v.lastVotes = _lastVotes;
        const bool mine = leads() && r.id && r.id == _presetRound;
        v.roundPreset = mine ? (uint8_t)_roundPreset : 0xFF;
        v.roundQuiz = mine && _roundQuiz;
        if (mine && _roundMulti) v.multi = true;
        if (!v.session) return;
        if (r.id && r.id == _anonRound) {
            v.anonymous = true;
            for (uint8_t i = 0; i < v.players(); i++) {
                v.dev[i].answered = false;
                v.dev[i].value = 0;
                v.dev[i].outcome = 0;
            }
        }
        if (v.anonymous && r.type == game::RoundType::Votes && r.phase == game::Phase::Open)
            _votesShown(v, r, millis());
        const uint8_t here = r.correct ? 0 : _resolved(r);
        if (here) {
            v.rights = here;
            v.hubOnly = true;
            if (game::maskCount(here) > 1) v.multi = true;
            for (uint8_t i = 0; i < v.players() && !v.anonymous; i++) {
                HubDev& d = v.dev[i];
                if (!d.inSession || d.teacher || d.anonymous || d.state != HubDev::State::Playing)
                    continue;
                d.outcome = !d.answered                                                   ? 3
                            : d.value >= 1 && d.value <= 5 && (here >> (d.value - 1)) & 1 ? 1
                                                                                          : 2;
            }
        }
        for (uint8_t i = 0; i < v.players(); i++) {
            HubDev& d = v.dev[i];
            if (d.inSession && d.n && d.n <= game::kMaxNumber) d.score = _score[d.n];
        }
    }

    // One right answer: the result of the running choice. Nur am Hub
    // (owner, 2026-12-15): the buzzers keep their own choice.
    void _correct(uint8_t value, uint32_t now) {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (!_answerOf(r, value)) return;
        _resolveMask((uint8_t)(1u << (value - 1)), now);
    }

    // Race (owner, 2026-12-07: "ist X richtig? ja/nein"): Nein hands the
    // turn to the fastest not rated yet. Any player of the round can be
    // rated again (#589); one of them wins.
    void _verdict(bool right, uint16_t n, uint32_t now) {
        if (!_session() || !n) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type != game::RoundType::Race || r.raise) return;
        _tickVerdicts();
        const RaceVerdicts was = _judged;
        _judged.set(n, right ? Verdict::Right : Verdict::Wrong);
        if (!_applyVerdicts(now)) {
            _judged = was;
            return;
        }
        _emit(
            "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"verdict\",\"round\":%u,\"n\":%u,"
            "\"verdict\":\"%s\"}\n",
            r.id, n, right ? "right" : "wrong");
    }

    // The last Urteil goes, its player is asked again.
    void _verdictBack(uint32_t now) {
        if (!_session()) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type != game::RoundType::Race || r.raise || r.phase != game::Phase::Closed) return;
        _tickVerdicts();
        const RaceVerdicts was = _judged;
        const uint16_t n = _judged.takeBack();
        if (!n) return;
        if (!_applyVerdicts(now)) {
            _judged = was;
            return;
        }
        _emit(
            "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"verdict\",\"round\":%u,\"n\":%u,"
            "\"verdict\":null}\n",
            r.id, n);
    }

    // The round after a change of its verdicts: the winner, else the last
    // one rated wrong, and whose turn it is.
    bool _applyVerdicts(uint32_t now) {
        game::Bridge::RoundCmd c = _fromModel(_game->bridge().roundModel());
        c.phase = game::Phase::Closed;
        const uint16_t won = _judged.winner();
        c.winner = won ? won : _judged.lastWrong();
        c.winnerWrong = !won && c.winner;
        if (!_apply(c, now)) return false;
        _seenWinner = c.winner;
        _seenWrong = c.winnerWrong;
        _closeAt = 0;
        if (leads()) _game->bridgeMut().answering(won ? 0 : _nextInRace(0, true), 0, now);
        return true;
    }

    // The verdicts follow the round: a new one has none, and a program on
    // the cable rates it with its winner.
    void _tickVerdicts() {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.id != _judgedRound) {
            _judgedRound = r.id;
            _judged.clear();
            _seenWinner = 0;
            _seenWrong = false;
        }
        if (r.winner == _seenWinner && r.winnerWrong == _seenWrong) return;
        _seenWinner = r.winner;
        _seenWrong = r.winnerWrong;
        _judged.seen(r.winner, r.winnerWrong);
    }

    // ── Corrections of earlier rounds (#589) ─────────────────────────────────
    // The round in Jetzt has its own ways; the buzzers of an earlier one
    // show nothing.
    const PastRound* _pastRound(uint16_t round) const {
        if (!_session() || !_rounds || !round) return nullptr;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        return round == r.id ? nullptr : _rounds->find(round);
    }

    void _pastCorrect(uint16_t round, uint8_t rights, uint32_t now) {
        _pastChange(round, LogFix::What::Right,
                    [&]() { return _rounds->correct(round, rights, now); });
    }

    void _pastVerdict(uint16_t round, uint16_t n, Verdict verdict, uint32_t now) {
        _pastChange(round, LogFix::What::Result,
                    [&]() { return _rounds->verdict(round, n, verdict, now); });
    }

    void _pastStrike(uint16_t round, bool on, uint32_t now) {
        _pastChange(round, on ? LogFix::What::Strike : LogFix::What::Unstrike,
                    [&]() { return _rounds->strike(round, on, now); });
    }

    // Changes an earlier round: the points count it again, the log gets its
    // row, a program on the cable hears how the round stands now.
    template <typename Change>
    void _pastChange(uint16_t round, LogFix::What what, Change change) {
        if (!_pastRound(round)) return;
        uint8_t had[sizeof(_scoreGot)] = {};
        const game::Bridge& b = _game->bridge();
        for (uint16_t n = b.nextNumber(0); n; n = b.nextNumber(n))
            if (_rounds->point(round, n)) had[n >> 3] |= (uint8_t)(1u << (n & 7));
        if (!change()) return;
        for (uint16_t n = b.nextNumber(0); n; n = b.nextNumber(n)) {
            const bool was = had[n >> 3] & (1u << (n & 7));
            const bool is = _rounds->point(round, n);
            if (is && !was && _score[n] < 255) _score[n]++;
            if (was && !is && _score[n]) _score[n]--;
        }
        const PastRound& p = *_rounds->find(round);
        Logger::i("[hub] round %u corrected: right 0x%02x%s", round, p.rights,
                  p.struck ? ", struck" : "");
        if (_logged) _logged(p, what, _src);
        if (_src != HubSrc::Program) _emitCorrected(p);
    }

    // `game hub` corrected: how an earlier round stands now.
    void _emitCorrected(const PastRound& p) {
        char body[160] = "";
        size_t len = 0;
        if (p.type == game::RoundType::Choice) {
            char list[16];
            const uint8_t n = _valueList(p.rights, list, sizeof(list));
            len = snprintf(body, sizeof(body), n > 1 ? ",\"correct\":[%s]" : ",\"correct\":%s",
                           n ? list : "null");
        } else if (p.race()) {
            len = snprintf(body, sizeof(body), ",\"verdicts\":[");
            bool any = false;
            for (uint8_t i = 0; i < p.orderCount && len < sizeof(body) - 1; i++) {
                if (p.verdict[i] == (uint8_t)Verdict::Open) continue;
                len += snprintf(body + len, sizeof(body) - len, "%s[%u,%u]", any ? "," : "",
                                p.order[i], p.verdict[i] == (uint8_t)Verdict::Right ? 1 : 0);
                any = true;
            }
            if (len < sizeof(body) - 1) snprintf(body + len, sizeof(body) - len, "]");
        }
        const char* src = _src == HubSrc::Teacher ? "teacher"
                          : _src == HubSrc::Tutor ? "tutor"
                                                  : "hub";
        _emit(
            "{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"corrected\",\"round\":%u%s,"
            "\"struck\":%s,\"src\":\"%s\"}\n",
            p.round, body, p.struck ? "true" : "false", src);
    }

    // ── Corrections after the session: its protokoll.csv gets the row ────────
    void _logOpen(uint8_t serial, uint8_t i) {
        fs::FS* fs = _groups ? _groups->fs() : nullptr;
        char path[HubSessions::kPathLen];
        if (!_book) return;
        if (!fs || !_sessListed || serial != _sessions.serial() ||
            !_sessions.file(i, "protokoll.csv", path, sizeof(path)))
            return _book->close();
        _book->open(*fs, path, serial, i);
    }

    void _logFix(const HubCmd& c) {
        fs::FS* fs = _groups ? _groups->fs() : nullptr;
        // The running session writes its own file (HubLog).
        if (!fs || !_book || _session() || _book->serial() != _sessions.serial() ||
            !(c.kind == HubCmd::Kind::LogCorrect ? _book->correct(*fs, c.b, c.a)
                                                 : _book->strike(*fs, c.b, c.a != 0))) {
            _groupFail++;
            return;
        }
        // A released copy lacks the new row: its check turns amber at once.
        _sessions.refreshReleased(*fs);
    }

    // The texts of a round in full, for its result on the screen.
    void _logRound(bool saved, uint16_t at) {
        fs::FS* fs = _groups ? _groups->fs() : nullptr;
        if (!fs || !_book) return;
        if (saved) {
            if (_book->serial() == _sessions.serial()) _book->readDetail(*fs, at);
            return;
        }
        char path[HubSessions::kPathLen];
        const PastRound* p = _rounds ? _rounds->find(at) : nullptr;
        if (p && _logPath && _logPath(path, sizeof(path))) _book->readDetail(*fs, path, at, p->no);
    }

    // Melden: device n has the turn and puts its hand down (green on the
    // device); n 0: nobody has the turn.
    void _callOn(uint16_t n, uint32_t now) {
        if (!_session() || !leads()) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type != game::RoundType::Race || !r.raise || r.phase != game::Phase::Open) return;
        uint16_t round = r.id;
        if (_game->bridgeMut().answering(n, 0, now) != game::Bridge::Err::None) return;
        _emit("{\"ns\":\"game\",\"ev\":\"hub\",\"did\":\"call\",\"round\":%u,\"n\":%u}\n", round,
              n);
    }

    // The race arrival after number after (0: the fastest), teachers left
    // out; 0 = none. open: only players without an Urteil.
    uint16_t _nextInRace(uint16_t after, bool open = false) const {
        const game::Bridge& b = _game->bridge();
        uint16_t afterArr = 0;
        if (after) {
            const game::Bridge::Device* d = b.device(after);
            if (!d || !d->arr) return 0;
            afterArr = d->arr;
        }
        uint16_t best = 0, bestArr = 0;
        for (uint16_t n = 1; n <= b.maxNumber(); n++) {
            const game::Bridge::Device* d = b.device(n);
            if (!d || !d->macKnown || d->teacher || !d->hasValue || !d->arr) continue;
            if (d->arr <= afterArr) continue;
            if (open && _judged.of(n) != Verdict::Open) continue;
            if (!best || d->arr < bestArr) {
                best = n;
                bestArr = d->arr;
            }
        }
        return best;
    }

    // ── Quiz mode ────────────────────────────────────────────────────────────
    // Owner, 2026-12-07: a button "Quizmodus", then a category; questions
    // follow until stopped, the level can change at any time. Only without a
    // console: console quizzes keep their settings in the browser.
    void _quizStart(uint8_t cat, uint32_t now) {
        bool fresh = !_session();
        if (!_quiz || (!fresh && !leads())) return;
        if (fresh) _startSession(now);
        if (!_session()) return;
        _quizFinish();
        _quizOn = true;
        _quizOnce = false;
        _quizCat = cat;
        _quizNo = 0;
        _quizRound = 0;
        _quizEmpty = false;
        _offerDirty = true;
        Logger::i("[hub] quiz mode, category %u, level %u", cat, (unsigned)_quizLevel);
        // A new session first gathers its players; "Erste Frage" starts.
        if (!fresh) _quizNext(now);
    }

    void _quizStop(uint32_t now) {
        if (!_quizOn) return;
        if (_quizRoundOpen()) _close(now);
        _quizFinish();
        _quizOn = false;
        _quizOnce = false;
        _quizRound = 0;
        _offered = false;
        Logger::i("[hub] quiz mode ended after %u questions", _quizNo);
    }

    // A round of the hub's own while the quiz runs: an open question closes
    // and counts; a Zufallsquiz goes on after it, a single Zufallsfrage of
    // the flow ends.
    void _quizPause(uint32_t now) {
        if (!_quizOn) return;
        if (_quizRoundOpen()) _close(now);
        _quizFinish();
        if (_quizOnce) _quizStop(now);
    }

    // The hub offers a question: in the quiz, or for a Zufallsfrage first in
    // the flow; not while the asked one is open.
    bool _wantOffer() const {
        return (_quizOn && !_quizOnce) ||
               (_flow.count && _flow.step[0] == kHubPlanRandom && _session() && leads());
    }
    bool _offerNow() const { return _wantOffer() && (!_quizRound || _quizPlayed); }

    bool _quizAsking() const {
        return _quizOn && _quizRound && _game->bridge().roundModel().id == _quizRound;
    }

    bool _quizRoundOpen() const {
        return _quizAsking() && _game->bridge().roundModel().phase != game::Phase::Closed;
    }

    // Closes the question and shows the catalog's answer.
    void _quizResolve(uint32_t now) {
        if (!_quizAsking()) return;
        const QuizQuestion& q = _quiz->question();
        _correct(quizSlot(q.count, q.correct), now);
    }

    // The hub's "Nächste Frage": the offered question at once (a new one
    // after the asked one).
    void _quizNext(uint32_t now) {
        if (!_quizOn || !_session()) return;
        if (_quizRoundOpen()) return _quizResolve(now);
        _quizFinish();
        _quizRound = 0;
        if (_quizOffer(0)) _quizOpen(now);
    }

    // The question offered while ready; step as HubQuiz::propose.
    bool _quizOffer(int8_t step) {
        if (!_quiz || _quiz->state() != HubQuiz::State::Ready) return false;
        _offerDirty = false;
        _offerScans = _quiz->scans();
        _offered = _quiz->propose(_quizCat, _quizLevel, step);
        _quizEmpty = !_offered;
        return _offered;
    }

    // Asks the offered question; it counts as played once it closed and
    // the hub went on (_quizFinish).
    void _quizOpen(uint32_t now) {
        _quiz->ask();
        const QuizQuestion& q = _quiz->question();
        HubPreset p = q.count == 2   ? HubPreset::YesNo
                      : q.count == 3 ? HubPreset::Choice3
                                     : HubPreset::Choice4;
        // Anonym of the settings line holds for every round of the session,
        // the catalog's too; the quiz keeps its own time.
        _pendingCmd = _preset(p, _anonRounds);
        _pendingPreset = p;
        _pendingSeconds = _quizSeconds;
        _pendingQuiz = true;
        _pendingPick = false;
        _pendingIdle = false;
        _pendingPractice = false;
        _pending = true;
        _pendingSince = now;
        // The question shows once the round runs (now or after the flush).
        _quizRound = _pendingCmd.round;
        _quizPlayed = false;
        _offered = false;
        _quizNo++;
        _tickPendingStart(now);
    }

    // The asked question was answered and the hub goes on: played.
    void _quizFinish() {
        if (!_quiz || !_quizRound || _quizPlayed) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.id != _quizRound || r.phase != game::Phase::Closed) return;
        _quiz->play();
        _quizPlayed = true;
        _offerDirty = true;
    }

    void _setQuizSeconds(uint8_t s) {
        if (s != 0 && s != 15 && s != 30 && s != 60) return;
        _quizSeconds = s;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putUChar("qsec", s);
            p.end();
        }
    }

    void _listSessions(const char* level) {
        fs::FS* fs = _groups ? _groups->fs() : nullptr;
        _sessListed = fs != nullptr;
        if (!fs) return;
        strlcpy(_sessPath, level, sizeof(_sessPath));
        _sessions.list(*fs, _sessPath);
        int16_t i = _groups->indexOf(_sessPath);
        _groupOwn = i >= 0 ? _groups->ownFiles(*fs, (uint8_t)i) : 0;
        _sessGen = _groups->generation();
    }

    // Bonus categories (#592): one by one, not at the levels Kinder and
    // Jugend, all off at the end of a session.
    void _setBonus(uint8_t cat, bool on) {
        if (!_quiz || !_quiz->bonus(cat) || (_session() && !leads())) return;
        if (on && quizLevelYoung((uint8_t)_quizLevel)) return;
        _quiz->setBonus(cat, on);
        if (!on && _quizCat == cat) _quizCat = HubView::kQuizAll;
        _quizEmpty = false;
        _offerDirty = true;
    }

    void _bonusOff() {
        if (!_quiz) return;
        _quiz->bonusOff();
        if (_quiz->bonus(_quizCat)) _quizCat = HubView::kQuizAll;
        _offerDirty = true;
    }

    void _setQuizLevel(uint8_t l) {
        _quizLevel = (HubQuiz::Level)l;
        if (quizLevelYoung(l)) _bonusOff();
        _quizEmpty = false;
        _offerDirty = true;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putUChar("qlevel", l);
            p.end();
        }
    }

    // The highlight belongs to the round the card started, from its first
    // moment until the next round or Weiter.
    void _tickSetHi() {
        if (!_setHi) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (!_setHiRound) {
            if (!_pending && r.id != _setHiFrom && r.type != game::RoundType::Idle)
                _setHiRound = r.id;
            return;
        }
        if (r.id != _setHiRound || r.type == game::RoundType::Idle) _setHi = 0;
    }

    // ── Kennenlernfragen (owner, 2026-12-21, docs/hub.md) ────────────────────
    // The question previewed at the hub is asked as a round of the hub's own:
    // it counts and stands in the Protokoll, has no right answer and no
    // points. Its card entry says Anonym or not, the settings line can only
    // add to it. Nochmal and the offer keep the round before it.
    void _meetPick(uint8_t when, uint8_t cat) {
        if (!_meet || when >= kMeetWhens) return;
        _meet->choose(when, cat);
        _meet->propose(false);
        if (when == _meetWhen) return;
        _meetWhen = when;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.putUChar("meetwhen", when);
            p.end();
        }
    }

    void _meetAsk(bool after, uint32_t now) {
        if (!_meet || !_session() || !leads() || _pending) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type != game::RoundType::Idle && r.phase != game::Phase::Closed && !_practising())
            return;
        _quizPause(now);
        _meetFinish();
        if (!_meet->ask(after)) return;
        const MeetQuestion& m = _meet->question();
        const HubPreset p = m.scale ? (m.min ? (m.max == 5 ? HubPreset::Scale5 : HubPreset::Scale)
                                             : HubPreset::Scale0)
                            : m.q.count == 2 ? HubPreset::YesNo
                            : m.q.count == 3 ? HubPreset::Choice3
                                             : HubPreset::Choice4;
        _pendingCmd = _preset(p, _anonRounds || m.anonymous);
        if (m.scale) {
            _pendingCmd.min = m.min;
            _pendingCmd.max = m.max;
        }
        _pendingPreset = p;
        _pendingSeconds = kHubTimes[_timeIdx];
        _pendingQuiz = _pendingMulti = _pendingVotes = false;
        _pendingPick = _pendingIdle = _pendingPractice = false;
        _pending = true;
        _pendingSince = now;
        _meetRound = _pendingCmd.round;
        _meetPlayed = false;
        _tickPendingStart(now);
    }

    bool _meetAsking() const {
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        return _meet && _meetRound && r.id == _meetRound && r.type != game::RoundType::Idle;
    }

    // Once it closed the question counts as asked in this group.
    void _meetFinish() {
        if (_meetPlayed || !_meetAsking() ||
            _game->bridge().roundModel().phase != game::Phase::Closed)
            return;
        _meetPlayed = true;
        _meet->play();
    }

    void _fillMeet(HubView& v) const {
        if (!_meet) return;
        _meet->fill(v);
        if (!_meetAsking()) return;
        v.meetAsking = true;
        v.roundQ = &_meet->question().q;
        if (_meetPlayed) v.meetNext = _meet->follows();
    }

    void _tickQuiz(uint32_t now) {
        _tickSetHi();
        if (_meet) {
            _meetFinish();
            const game::Bridge::RoundModel& r = _game->bridge().roundModel();
            _meet->tick(_pending || (_session() && r.type != game::RoundType::Idle &&
                                     r.phase != game::Phase::Closed));
        }
        if (_flow.count && (!leads() || !_session())) _flow.count = 0;
        if (!_quiz) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        bool open = _session() && r.type != game::RoundType::Idle && r.phase != game::Phase::Closed;
        _quiz->tick(open);
        // A console takes over, or the session ended: the quiz ends.
        if (_quizOn && (!leads() || !_session())) _quizStop(now);
        // The asked question counts as played once it closed; the next one
        // is offered while it still shows (owner, 2026-12-15).
        if (_quizRound && !_quizPlayed) _quizFinish();
        // The question offered next, loaded anew when it changed.
        if (_offered && _quiz->scans() != _offerScans) _offerDirty = true;
        if (_offerNow() && !_pending && (_offerDirty || (!_offered && !_quizEmpty))) _quizOffer(0);
    }

    // ── Regie's flow (owner, 2026-12-15) ─────────────────────────────────────
    // Zufallsfragen and the hub's own rounds mixed. A Zufallsfrage draws its
    // question once it is first, from the allowed categories.
    // Into the flow with the card's settings (HubFlow.h PlanSet, b as
    // PlanAddArg): at the end, as the next step (the + at the Jetzt-Marke)
    // or back at its place (Rückgängig).
    void _planAdd(const HubCmd& c) {
        const uint8_t step = c.a;
        if (!_session() || !leads()) return;
        if (step != kHubPlanRandom && (step & kHubPresetMask) >= kHubPresetCount) return;
        if (step == kHubPlanRandom && (!_quiz || _quiz->state() != HubQuiz::State::Ready)) return;
        const uint8_t set = PlanAddArg::set(c.b);
        if (!PlanSet::valid(set, sizeof(kHubTimes))) return;
        const uint8_t at = PlanDo::add(_flow, c);
        if (at >= _flow.count) return;
        Logger::i("[hub] flow: +%u (%02x) at %u, %u steps", step, set, at, _flow.count);
    }

    void _planMove(const HubCmd& c) {
        if (leads()) PlanDo::move(_flow, c);
    }

    // Ändern (owner, 2026-12-19): the card takes another step in its place.
    void _planEdit(const HubCmd& c) {
        const uint8_t i = PlanDo::place(_flow, c, (uint8_t)(c.b & 0xFF)), step = c.a;
        const uint8_t set = (uint8_t)(c.b >> 8);
        if (!leads() || i >= _flow.count) return;
        if (step != kHubPlanRandom && (step & kHubPresetMask) >= kHubPresetCount) return;
        if (step == kHubPlanRandom && step != _flow.step[i] &&
            (!_quiz || _quiz->state() != HubQuiz::State::Ready))
            return;
        if (!PlanSet::valid(set, sizeof(kHubTimes))) return;
        // A Zufallsfrage made another step lets go of its question.
        if (i == 0 && _flow.step[0] == kHubPlanRandom && step != kHubPlanRandom) _offerDirty = true;
        _flow.edit(i, step, set);
        _flow.by[i] = PlanDo::by(c);
        Logger::i("[hub] flow: %u is %u (%02x)", i, step, set);
    }

    // Ready (_readyKey): Right moves "Als Nächstes" to the end of the flow,
    // Left brings the last step to the front.
    void _planTurn(bool skip) {
        if (_flow.count < 2 || !leads()) return;
        _flow.turn(skip);
        Logger::i("[hub] flow: %s, next %u", skip ? "skipped" : "back", _flow.step[0]);
    }

    // The card's settings become the settings line's (owner, 2026-12-19):
    // a field it set overrides the line from now on, "wie vorher" keeps it.
    void _planSettings(uint8_t set, uint32_t now) {
        uint8_t level = _anonRounds ? (_secret ? 2 : 1) : 0, time = _timeIdx;
        bool share = _share;
        _setHi = PlanSet::apply(set, level, time, share);
        if (_setHi & PlanSet::kAnon) _roundSet(0, level, now);
        if (_setHi & PlanSet::kTime) _roundSet(1, time, now);
        if (_setHi & PlanSet::kReveal) _roundSet(2, share ? 1 : 0, now);
    }

    // Weiter or Stellen: the first step starts and leaves the flow. Not
    // while a round is open.
    void _planGo(uint32_t now) {
        if (!_flow.count || !_session() || !leads() || _pending) return;
        const game::Bridge::RoundModel& r = _game->bridge().roundModel();
        if (r.type != game::RoundType::Idle && r.phase != game::Phase::Closed && !_practising())
            return;
        const uint8_t step = _flow.step[0];
        if (step == kHubPlanRandom && !_offerNow()) return;
        if (step == kHubPlanRandom && (!_offered || _offerDirty) && !_quizOffer(0)) return;
        uint8_t set = 0, first = 0;
        _flow.pop(first, set);
        _setHiFrom = r.id;
        _setHiRound = 0;
        _planSettings(set, now);
        if (step != kHubPlanRandom) {
            _quizPause(now);
            return _queueRound((HubPreset)(step & kHubPresetMask), _anonRounds, kHubTimes[_timeIdx],
                               now, step & kHubQuiz, step & kHubMulti, step & kHubVotes);
        }
        if (!_quizOn) {
            // The quiz for this one question: back to the session after it.
            _quizOn = true;
            _quizOnce = true;
        }
        _quizFinish();
        _quizRound = 0;
        _quizOpen(now);
    }

    void _fillQuiz(HubView& v) const {
        v.group = _groups ? _groups->current() : "";
        v.groupCard = _groups && _groups->cardPresent();
        v.groupCount = 0;
        v.groupAt = -1;
        if (_groups)
            for (uint8_t i = 0; i < _groups->count() && i < HubView::kGroups; i++) {
                if (strcmp(_groups->path(i), v.group) == 0) v.groupAt = i;
                v.groupDepth[v.groupCount] = _groups->depth(i);
                v.groups[v.groupCount++] = _groups->name(i);
            }
        v.groupFail = _groupFail;
        v.sessListed = _sessListed && v.groupCard && _groups && _sessGen == _groups->generation();
        v.sessLevel = v.sessListed ? _groups->indexOf(_sessPath) : -1;
        if (_sessPath[0] && v.sessLevel < 0) v.sessListed = false;
        v.groupSubs = v.sessLevel >= 0 ? _groups->subLevels((uint8_t)v.sessLevel) : 0;
        v.groupOwn = v.sessLevel >= 0 ? _groupOwn : 0;
        v.sessSerial = _sessions.serial();
        v.sessTotal = v.sessListed ? _sessions.total() : 0;
        v.sessCount = 0;
        for (uint8_t i = 0; v.sessListed && i < _sessions.count() && i < HubView::kSessions; i++) {
            v.sessName[i] = _sessions.name(i);
            v.sessPlayed[i] = _sessions.played(i);
            v.sessReleased[i] = (uint8_t)_sessions.released(i);
            v.sessCount++;
        }
        v.quizOn = _quizOn;
        v.quizOnce = _quizOnce;
        v.planCount = _flow.count;
        memcpy(v.plan, _flow.step, _flow.count);
        memcpy(v.planSet, _flow.set, _flow.count);
        memcpy(v.planId, _flow.id, _flow.count);
        memcpy(v.planBy, _flow.by, _flow.count * sizeof(v.planBy[0]));
        v.setHi = _setHiRound ? _setHi : 0;
        v.quizLevel = (uint8_t)_quizLevel;
        v.quizCat = _quizCat;
        v.quizNo = _quizNo;
        v.quizEmpty = _quizEmpty;
        v.quizAsking = _quizAsking();
        v.quizOffer = _quiz && _offered && _offerNow();
        v.quizSeconds = _quizSeconds;
        v.nextQ = v.quizOffer ? &_quiz->offer() : nullptr;
        v.quizQ = _quiz && v.quizAsking ? &_quiz->question() : v.nextQ;
        v.roundQ = v.quizAsking ? v.quizQ : nullptr;
        v.quizCatCount = 0;
        if (!_quiz) {
            v.quizState = 0;
            return;
        }
        v.quizState = (uint8_t)_quiz->state();
        v.quizFiles = _quiz->fileCount();
        v.quizFilesDone = _quiz->filesDone();
        v.quizAll = {HubView::kQuizAll, _quiz->open(HubView::kQuizAll, _quizLevel),
                     _quiz->total(HubView::kQuizAll, _quizLevel), "Alle Kategorien", 0};
        // The regular categories first, then the Bonus ones (#592).
        uint8_t n = _quiz->categoryCount();
        for (uint8_t pass = 0; pass < 2; pass++) {
            for (uint8_t i = 0; i < n && v.quizCatCount < HubView::kQuizCats; i++) {
                uint8_t id = _quiz->categoryId(i);
                bool bonus = _quiz->bonus(id);
                if (bonus != (pass == 1)) continue;
                uint8_t state = !bonus ? 0 : _quiz->bonusOn(id) ? 2 : 1;
                v.quizCats[v.quizCatCount++] = {id, _quiz->open(id, _quizLevel),
                                                _quiz->total(id, _quizLevel), _quiz->category(i),
                                                state};
            }
        }
    }

    // ── NVS ──────────────────────────────────────────────────────────────────
    void _load() {
        Preferences p;
        if (!p.begin(NVS_NS, /*readOnly=*/true)) return;
        uint8_t ql = p.getUChar("qlevel", (uint8_t)HubQuiz::Level::Normal);
        if (ql < kQuizLevels) _quizLevel = (HubQuiz::Level)ql;
        uint8_t qs = p.getUChar("qsec", 0);
        if (qs == 15 || qs == 30 || qs == 60) _quizSeconds = qs;
        _readFirst = p.getBool("readfirst", false);
        _meetWhen = p.getUChar("meetwhen", 0);
        if (_meetWhen >= kMeetWhens) _meetWhen = 0;
        _storedSession = p.getUShort("sess", 0);
        _storedChannel = p.getUChar("ch", 0);
        _storedLogin = p.getBool("login", false);
        const uint8_t share = p.getUChar("teilen", 0);
        if (share < game::share::kModeCount) _storedShare = (game::share::Mode)share;
        _roundNo = p.getUShort("rno", 0);
        _roundId = p.getUShort("rid", 0);
        _secret = p.getBool("secret", false);
        _avatarsPick = p.getBool("avpick", false);
        bool local = p.getBool("local", false);
        _endedSession = p.getUShort("ended", 0);
        p.end();
        _restore = _storedSession != 0 && _storedChannel >= game::kMinChannel &&
                   _storedChannel <= game::kMaxChannel;
        _local = _restore && local;
    }

    // The bridge's session, whoever leads it, when it changed.
    void _saveSession() {
        if (!_session()) return;
        const game::Bridge& b = _game->bridge();
        if (b.sessionId() == _storedSession && b.channel() == _storedChannel &&
            b.login() == _storedLogin && b.shareMode() == _storedShare)
            return;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return;
        p.putUShort("sess", b.sessionId());
        p.putUChar("ch", b.channel());
        p.putBool("login", b.login());
        p.putUChar("teilen", (uint8_t)b.shareMode());
        p.end();
        _storedSession = b.sessionId();
        _storedChannel = b.channel();
        _storedLogin = b.login();
        _storedShare = b.shareMode();
    }

    // The session's avatars, so a restart of the hub keeps every player's
    // figure: number and avatar of each device that has one.
    struct __attribute__((packed)) StoredAvatar {
        uint16_t n;
        uint8_t avatar;
    };
    static constexpr uint8_t kStoredAvatars = 100;

    void _saveAvatars() {
        if (!_session()) return;
        const game::Bridge& b = _game->bridge();
        StoredAvatar list[kStoredAvatars];
        uint8_t count = 0;
        uint32_t hash = 2166136261u;
        for (uint16_t n = 1; n <= b.maxNumber() && count < kStoredAvatars; n++) {
            const game::Bridge::Device* d = b.device(n);
            if (!d || !d->avatar) continue;
            list[count++] = {n, d->avatar};
            for (uint8_t v : {(uint8_t)n, (uint8_t)(n >> 8), d->avatar})
                hash = (hash ^ v) * 16777619u;
        }
        if (hash == _avatarsHash) return;
        Preferences p;
        if (!p.begin(NVS_NS, false)) return;
        if (count)
            p.putBytes("avat", list, count * sizeof(StoredAvatar));
        else
            p.remove("avat");
        p.end();
        _avatarsHash = hash;
    }

    void _restoreAvatars(uint32_t now) {
        StoredAvatar list[kStoredAvatars];
        size_t len = 0;
        Preferences p;
        if (!p.begin(NVS_NS, /*readOnly=*/true)) return;
        if (p.isKey("avat")) len = p.getBytes("avat", list, sizeof(list));
        p.end();
        game::Bridge& b = _game->bridgeMut();
        for (size_t i = 0; i < len / sizeof(StoredAvatar); i++)
            b.setAvatar(list[i].n, list[i].avatar, now);
        _avatarsHash = 0;  // written again on the next check
    }

    void _clearSession() {
        if (!_storedSession) return;
        Preferences p;
        if (p.begin(NVS_NS, false)) {
            p.remove("sess");
            p.remove("ch");
            p.remove("login");
            p.remove("teilen");
            p.remove("rno");
            p.remove("rid");
            p.remove("avat");
            p.end();
        }
        _avatarsHash = 0;
        _roundNo = _roundId = 0;
        _storedSession = 0;
        _storedChannel = 0;
        _storedLogin = false;
        _storedShare = game::share::Mode::Off;
    }
};

}  // namespace display
