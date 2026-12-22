#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../storage/CardLayout.h"
#include "HubStore.h"

namespace display {

// Counts and deletes on the SD card, one step per call: a folder counted, a
// session or a file deleted, so the hub goes on in between. It walks the card
// itself, both parts of a card with two (CardLayout.h), and finds logs that
// the lists at the hub leave out (more than 64 sessions, deep folders).
//
// Ergebnisse löschen keeps what a group has played: the session's
// gespielt.txt goes behind the level's own one before the session goes
// (HubQuiz reads both). Nothing is lost when the power goes in between: the
// next run goes on with what is left.
//
// `Fs` is fs::FS, a stand-in in the host tests.
template <class Fs>
class HubWipe {
   public:
    enum class State : uint8_t { Idle, Counting, Deleting, Done, Failed };

    static constexpr size_t kPath = 200;      // of a level's folder
    static constexpr uint16_t kLevels = 128;  // level folders, both parts together

    struct Level {
        char path[kPath];  // "" = the top level
        uint8_t part;
        bool sessions;  // it has a folder sitzungen
    };
    static constexpr size_t kBytes = sizeof(Level) * kLevels;

    // mem: kBytes that stay (PSRAM on the hub).
    void begin(void* mem) { _levels = static_cast<Level*>(mem); }

    // pub, priv: the card's parts (priv null = one part), valid until the
    // job ends or stop(). level None only counts.
    bool start(Fs* pub, Fs* priv, HubReset level) {
        if (!pub || !_levels) return false;
        _part[0] = pub;
        _part[1] = priv;
        _level = level;
        _state = State::Counting;
        _phase = Phase::Walk;
        _stock = {};
        _count = _at = 0;
        _done = _total = 0;
        _failed = _missed = false;
        _push("", 0);
        if (priv) _push("", 1);
        return true;
    }

    // The card went away, or a count is in the way.
    void stop() {
        if (busy()) _state = _level == HubReset::None ? State::Idle : State::Failed;
    }
    // Not all of the card can be read: nothing is counted or deleted.
    void refuse(HubReset level) {
        _level = level;
        _stock = {};
        _done = _total = 0;
        _state = State::Failed;
    }
    void clear() { _state = State::Idle; }

    State state() const { return _state; }
    bool busy() const { return _state == State::Counting || _state == State::Deleting; }
    HubReset level() const { return _level; }
    const HubStock& stock() const { return _stock; }
    uint16_t done() const { return _done; }
    uint16_t total() const { return _total; }

    // One step; false when nothing is left to do.
    bool step() {
        if (!busy()) return false;
        switch (_phase) {
            case Phase::Walk:
                if (_at < _count) {
                    _walk(_at++);
                    return true;
                }
                _countRest();
                _at = 0;
                _phase = Phase::Sessions;
                if (_level == HubReset::None) return _end();
                _state = State::Deleting;
                return true;
            case Phase::Sessions:
                if (_at < _count) return _sessionStep();
                // Diagnose speichern copied days of the technical log.
                _removeFile(*_part[0], store::kDiagnosis);
                return _next(Phase::Tech);
            case Phase::Tech:
                return _treePhase(store::kTech, Phase::Released);
            case Phase::Released:
                return _treePhase(store::kReleased,
                                  _level >= HubReset::Groups ? Phase::Groups : Phase::End);
            case Phase::Groups:
                return _treePhase(store::kGroups, Phase::Lists);
            case Phase::Lists:
                // Every question counts as new again.
                for (Fs* fs : _part) {
                    if (!fs) continue;
                    _removeFile(*fs, "/gespielt.txt");
                    _removeFile(*fs, "/vonvorn.txt");
                }
                return _next(Phase::End);
            case Phase::End:
                break;
        }
        return _end();
    }

   private:
    enum class Phase : uint8_t { Walk, Sessions, Tech, Released, Groups, Lists, End };
    enum class Tree : uint8_t { More, Gone, Error };
    static constexpr size_t kDeep = 400;  // a file's path
    static constexpr uint8_t kDepth = 12;

    Fs* _part[2] = {};
    Level* _levels = nullptr;
    uint16_t _count = 0, _at = 0;
    uint8_t _treeAt = 0;  // part of _treePhase
    State _state = State::Idle;
    Phase _phase = Phase::Walk;
    HubReset _level = HubReset::None;
    HubStock _stock;
    uint16_t _done = 0, _total = 0;
    bool _failed = false;
    bool _missed = false;  // more level folders than _levels takes

    bool _end() {
        // Gruppen löschen takes the whole tree, listed or not.
        const bool left = _failed || (_missed && _level == HubReset::Results);
        _state = left ? State::Failed : State::Done;
        return false;
    }
    bool _next(Phase p) {
        _phase = p;
        _at = 0;
        _treeAt = 0;
        return true;
    }
    // What cannot be deleted ends the job: the same entry would come again.
    bool _fail() {
        _failed = true;
        return _end();
    }

    void _push(const char* path, uint8_t part) {
        if (_count >= kLevels || strlen(path) >= kPath) {
            _missed = true;
            return;
        }
        Level& l = _levels[_count++];
        strcpy(l.path, path);
        l.part = part;
        l.sessions = false;
    }

    // Calls fn(name, isDir) for every entry of a folder; false without one.
    template <class Fn>
    static bool _each(Fs& fs, const char* path, Fn fn) {
        auto d = fs.open(path, "r");
        if (!d || !d.isDirectory()) return false;
        for (;;) {
            bool dir = false;
            const auto name = d.getNextFileName(&dir);
            const char* n = store::leaf(name.c_str());
            if (!n[0] || !fn(n, dir)) break;
        }
        d.close();
        return true;
    }

    static bool _join(char* out, size_t len, const char* dir, const char* name) {
        const int n = snprintf(out, len, "%s/%s", dir, name);
        return n > 0 && (size_t)n < len;
    }

    // ── Counting ─────────────────────────────────────────────────────────────
    void _walk(uint16_t at) {
        char path[kPath];
        strcpy(path, _levels[at].path);
        const uint8_t part = _levels[at].part;
        Fs& fs = *_part[part];
        if (path[0]) {
            _each(fs, path, [&](const char* n, bool dir) {
                if (!dir || n[0] == '.' || strcasecmp(n, "fragen") == 0 ||
                    strcasecmp(n, store::kSessions) == 0)
                    return true;
                char sub[kPath + 260];
                if (!_join(sub, sizeof(sub), path, n)) return true;
                _push(sub, part);
                // A group stands on the public part, its logs may be on both.
                if (part == 0) _stock.groups++;
                return true;
            });
        } else if (fs.exists(store::kGroups)) {
            _push(store::kGroups, part);
        }
        char dir[kPath + 16];
        _join(dir, sizeof(dir), path, store::kSessions);
        _levels[at].sessions = _each(fs, dir, [&](const char* n, bool isDir) {
            if (!isDir) return true;
            _stock.sessions++;
            const bool dated = n[0] >= '0' && n[0] <= '9' && strlen(n) >= 10;
            if (dated && (!_stock.oldest[0] || strncmp(n, _stock.oldest, 10) < 0))
                snprintf(_stock.oldest, sizeof(_stock.oldest), "%.10s", n);
            return true;
        });
    }

    void _countRest() {
        for (Fs* fs : _part) {
            if (!fs) continue;
            _each(*fs, store::kTech, [&](const char*, bool dir) {
                _stock.techDays += !dir;
                return true;
            });
            _each(*fs, store::kReleased, [&](const char*, bool dir) {
                _stock.released += dir;
                return true;
            });
        }
        _total = _stock.sessions + _stock.techDays + _stock.released;
        if (_level >= HubReset::Groups) _total += _stock.groups;
    }

    // ── Deleting ─────────────────────────────────────────────────────────────
    // One session of level _at, or the level's empty folder.
    bool _sessionStep() {
        const Level& l = _levels[_at];
        if (!l.sessions) {
            _at++;
            return true;
        }
        Fs& fs = *_part[l.part];
        char dir[kPath + 16];
        _join(dir, sizeof(dir), l.path, store::kSessions);
        char path[kDeep];
        bool any = false, isDir = false, fits = false;
        _each(fs, dir, [&](const char* n, bool d) {
            any = true;
            isDir = d;
            fits = _join(path, sizeof(path), dir, n);
            return false;
        });
        if (!any) {
            fs.rmdir(dir);
            _at++;
            return true;
        }
        if (!fits) return _fail();
        if (!isDir) return fs.remove(path) || _fail();
        // The groups go with their lists; else the played questions stay.
        if (_level == HubReset::Results && !_keepPlayed(fs, l.path, path)) return _fail();
        for (;;) {
            const Tree t = _treeStep(fs, path);
            if (t == Tree::Error) return _fail();
            if (t == Tree::Gone) break;
        }
        _done++;
        return true;
    }

    // The session's played list goes behind the level's (on the private part
    // of a card with two) and is gone from the session at once, so a stop in
    // between counts nothing twice.
    bool _keepPlayed(Fs& fs, const char* level, const char* session) {
        char from[kDeep + 16], to[kPath + 16];
        _join(from, sizeof(from), session, store::kPlayed);
        if (!fs.exists(from)) return true;
        _join(to, sizeof(to), level, store::kPlayed);
        Fs& home = _part[1] ? *_part[1] : *_part[0];
        cardlayout::makeParents(home, to);
        return store::copy(fs, from, home, to, true) && fs.remove(from);
    }

    void _removeFile(Fs& fs, const char* path) {
        if (fs.exists(path) && !fs.remove(path)) _failed = true;
    }

    // The tree `root` of both parts, one file or folder per step.
    bool _treePhase(const char* root, Phase next) {
        if (_treeAt >= 2) return _next(next);
        Fs* fs = _part[_treeAt];
        if (!fs || !fs->exists(root)) {
            _treeAt++;
            return true;
        }
        const Tree t = _treeStep(*fs, root);
        if (t == Tree::Error) return _fail();
        if (t == Tree::Gone) _treeAt++;
        return true;
    }

    // Deletes the first file or empty folder found in `root`.
    Tree _treeStep(Fs& fs, const char* root) {
        char path[kDeep];
        if (strlen(root) >= sizeof(path)) return Tree::Error;
        strcpy(path, root);
        for (uint8_t depth = 0; depth < kDepth; depth++) {
            const size_t len = strlen(path);
            bool any = false, isDir = false, fits = false;
            const bool folder = _each(fs, path, [&](const char* n, bool d) {
                any = true;
                isDir = d;
                const int k = snprintf(path + len, sizeof(path) - len, "/%s", n);
                fits = k > 0 && len + (size_t)k < sizeof(path);
                return false;
            });
            if (!folder) return depth ? Tree::Error : Tree::Gone;
            if (!any) {
                if (!fs.rmdir(path)) return Tree::Error;
                _counted(path, true);
                return depth ? Tree::More : Tree::Gone;
            }
            if (!fits) return Tree::Error;
            if (!isDir) {
                if (!fs.remove(path)) return Tree::Error;
                _counted(path, false);
                return Tree::More;
            }
        }
        return Tree::Error;
    }

    // The progress: technical logs by file, released results and groups by
    // folder, as _countRest counts them.
    void _counted(const char* path, bool dir) {
        bool one = false;
        if (_phase == Phase::Tech)
            one = !dir;
        else if (_phase == Phase::Released)
            one = dir && strcmp(path, store::kReleased) != 0;
        else if (_phase == Phase::Groups)
            one = dir && _treeAt == 0 && strcmp(path, store::kGroups) != 0 &&
                  strcasecmp(store::leaf(path), "fragen") != 0 &&
                  strcasecmp(store::leaf(path), store::kSessions) != 0;
        if (one && _done < _total) _done++;
    }
};

}  // namespace display
