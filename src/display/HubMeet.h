#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include "../logging/Logger.h"
#include "HubQuiz.h"
#include "HubView.h"
#include "MeetCatalog.h"
#include "PsramJson.h"

namespace display {

// The Kennenlernfragen on the SD card (owner, 2026-12-21, MeetCatalog.h):
// one file of its own, so the Zufallsquiz never draws one. The hub reads it
// once in slices, keeps each question's place in PSRAM and loads the one it
// offers. What a group was asked stands in the same played lists as the
// quiz's (HubQuiz); once an Anlass and Kategorie is through, its questions
// come again by themselves.
class HubMeet {
   public:
    enum class State : uint8_t { NoCard, Scanning, Ready, Empty };
    static constexpr const char* kFile = "/kennenlernen/workshop-fragen.json";

    using FsFn = fs::FS* (*)();

    void begin(FsFn fs, HubQuiz* quiz) {
        _fs = fs;
        _quiz = quiz;
        _deck.begin((MeetEntry*)_big(sizeof(MeetEntry) * MeetDeck::kMax));
        _offer = (MeetQuestion*)_big(sizeof(MeetQuestion));
        _asked = (MeetQuestion*)_big(sizeof(MeetQuestion));
        _after = (MeetQuestion*)_big(sizeof(MeetQuestion));
        _ok = _deck.ready() && _offer && _asked && _after;
        if (!_ok) Logger::e("[meet] out of memory");
    }

    // busy: a round is open. One slice of the file per tick, after the
    // quiz's catalog.
    void tick(bool busy) {
        if (!_ok) return;
        const bool present = _fs && _fs();
        if (present != _present) {
            _present = present;
            _free();
            _deck.clear();
            _offered = -1;
            _dirty = true;
            _state = present ? State::Scanning : State::NoCard;
        }
        if (!present || !_quiz || _quiz->state() == HubQuiz::State::Scanning) return;
        if (_state == State::Scanning) {
            if (!busy) _scan(*_fs());
            return;
        }
        if (_state != State::Ready || _plays == _quiz->playsGen()) return;
        // The played lists changed: another group, a session deleted.
        _plays = _quiz->playsGen();
        for (uint16_t i = 0; i < _deck.count(); i++)
            _deck.setPlayed(i, _quiz->known(_deck.entry(i).id));
        _dirty = true;
        if (_offered >= 0 && (_deck.entry((uint16_t)_offered).flags & kMeetPlayed)) _offered = -1;
        // The preview waited for the file, or shows one asked elsewhere.
        if (_want) propose(false);
    }

    State state() const { return _state; }

    void choose(uint8_t when, uint8_t cat) {
        if (when >= kMeetWhens || (when == _when && cat == _cat)) return;
        _when = when;
        _cat = cat < _deck.categories() ? cat : MeetDeck::kAll;
        if (!_deck.total(_when, _cat)) _cat = MeetDeck::kAll;
        _dirty = true;
        if (_offered >= 0 && !_deck.fits((uint16_t)_offered, _when, _cat)) _offered = -1;
    }
    uint8_t when() const { return _when; }

    // The question offered; nullptr: none.
    const MeetQuestion* offer() const { return _offered >= 0 ? _offer : nullptr; }
    // Offers one, another: in place of the one offered now.
    bool propose(bool another) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        _want = true;
        if (!fs || _state != State::Ready || _plays != _quiz->playsGen()) return false;
        if (_offered >= 0 && !another) return true;
        for (uint8_t tries = 0; tries < 4; tries++) {
            if (!_deck.open(_when, _cat) && _deck.total(_when, _cat)) _again(*fs);
            const int32_t i = _deck.draw(_when, _cat, _offered, esp_random());
            if (i < 0) break;
            if (_load(*fs, (uint16_t)i, *_offer)) {
                _offered = i;
                return true;
            }
            _deck.setBad((uint16_t)i);
            _dirty = true;
        }
        _offered = -1;
        return false;
    }

    // The question offered is asked, or (after) the one that follows the one
    // asked last.
    bool ask(bool after) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (after ? !_hasAfter : _offered < 0) return false;
        memcpy(_asked, after ? _after : _offer, sizeof(MeetQuestion));
        _hasAfter = false;
        _want = false;
        if (after) return true;
        const int32_t f = _asked->after ? _deck.find(_asked->after) : -1;
        if (fs && f >= 0) _hasAfter = _load(*fs, (uint16_t)f, *_after);
        return true;
    }
    const MeetQuestion& question() const { return *_asked; }
    const MeetQuestion* follows() const { return _hasAfter ? _after : nullptr; }
    // The question asked was answered: played in this group.
    void play() {
        const uint32_t id = meetHash(_asked->q.id);
        _quiz->markPlayed(id);
        const int32_t i = _deck.find(id);
        if (i >= 0) _deck.setPlayed((uint16_t)i, true);
        if (i == _offered) _offered = -1;
        _deck.asked();
        _dirty = true;
    }

    // The Kategorien of the Anlass with their counts, "Alle" apart.
    void fill(HubView& v) {
        if (_dirty) _recount();
        v.meetState = (uint8_t)_state;
        v.meetWhen = _when;
        v.meetCat = _cat == MeetDeck::kAll ? HubView::kQuizAll : _cat;
        v.meetAll = _all;
        v.meetCatCount = _catCount;
        memcpy(v.meetCats, _cats, sizeof(_cats[0]) * _catCount);
        v.meetQ = offer();
    }

   private:
    static constexpr size_t kMaxFileBytes = 1024 * 1024;
    static constexpr size_t kSlice = 64 * 1024;  // of the file per tick
    static constexpr uint8_t kPerTick = 40;      // entries per tick

    FsFn _fs = nullptr;
    HubQuiz* _quiz = nullptr;
    bool _ok = false;
    bool _present = false;
    State _state = State::NoCard;
    MeetDeck _deck;
    uint16_t _plays = 0;  // HubQuiz::playsGen() the flags follow
    uint8_t _when = 0, _cat = MeetDeck::kAll;
    MeetQuestion *_offer = nullptr, *_asked = nullptr, *_after = nullptr;
    int32_t _offered = -1;
    bool _want = false;  // the preview is open
    bool _hasAfter = false;
    // The file while it is read.
    char* _buf = nullptr;
    size_t _size = 0, _have = 0;
    MeetWalk _walk;
    // The counts of the Anlass.
    bool _dirty = true;
    HubView::QuizCat _all = {HubView::kQuizAll, 0, 0, "Alle", 0};
    HubView::QuizCat _cats[kMeetCats] = {};
    uint8_t _catCount = 0;

    static void* _big(size_t n) {
        void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
    }
    void _free() {
        heap_caps_free(_buf);
        _buf = nullptr;
        _size = _have = 0;
    }
    void _stop(State s, const char* why) {
        _free();
        _state = s;
        _dirty = true;
        _plays = (uint16_t)(_quiz->playsGen() - 1);  // the next tick marks the played ones
        if (why) Logger::w("[meet] %s: %s", kFile, why);
    }

    void _scan(fs::FS& fs) {
        if (_have < _size || !_buf) {
            File f = fs.open(kFile, FILE_READ);
            if (!f) return _stop(State::Empty, nullptr);
            if (!_buf) {
                _size = f.size();
                if (!_size || _size > kMaxFileBytes) return _stop(State::Empty, "size");
                _buf = (char*)heap_caps_malloc(_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (!_buf) return _stop(State::Empty, "out of memory");
            }
            if (_have && !f.seek(_have)) return _stop(State::Empty, "not readable");
            const size_t want = _size - _have > kSlice ? kSlice : _size - _have;
            const size_t got = f.read((uint8_t*)_buf + _have, want);
            f.close();
            if (got != want) return _stop(State::Empty, "not readable");
            _have += got;
            if (_have == _size && !_walk.begin(_buf, _size))
                return _stop(State::Empty, "no buzzer-library/0");
            return;
        }
        PsramAllocator alloc;
        JsonDocument doc(&alloc);
        for (uint8_t k = 0; k < kPerTick; k++) {
            size_t at = 0, len = 0;
            if (!_walk.next(at, len)) {
                _deck.finish();
                Logger::i("[meet] %u questions in %u categories", _deck.count(),
                          _deck.categories());
                return _stop(_deck.count() ? State::Ready : State::Empty, nullptr);
            }
            if (deserializeJson(doc, _buf + at, len)) continue;
            JsonObjectConst e = doc.as<JsonObjectConst>();
            // _offer is free until the first question is offered.
            if (meetParse(e, *_offer)) _deck.add(*_offer, meetWhenMask(e["anlass"]), at, len);
        }
    }

    bool _load(fs::FS& fs, uint16_t i, MeetQuestion& q) {
        const MeetEntry& e = _deck.entry(i);
        File f = fs.open(kFile, FILE_READ);
        if (!f || !f.seek(e.at)) return false;
        char* buf = (char*)_big(e.len);
        if (!buf) return false;
        const bool read = f.read((uint8_t*)buf, e.len) == e.len;
        f.close();
        PsramAllocator alloc;
        JsonDocument doc(&alloc);
        const bool ok = read && !deserializeJson(doc, buf, e.len) &&
                        meetParse(doc.as<JsonObjectConst>(), q) && meetHash(q.q.id) == e.id;
        heap_caps_free(buf);
        if (!ok) Logger::w("[meet] question at %lu not readable", (unsigned long)e.at);
        return ok;
    }

    // The choice is through: its questions come again in this group.
    void _again(fs::FS& fs) {
        uint16_t n = 0;
        for (uint16_t i = 0; i < _deck.count(); i++) {
            if (!_deck.fits(i, _when, _cat)) continue;
            _quiz->forgive(_deck.entry(i).id);
            _deck.setPlayed(i, false);
            n++;
        }
        _quiz->storeForgiven();
        _dirty = true;
        Logger::i("[meet] all %u asked, they come again", n);
    }

    void _recount() {
        _dirty = false;
        _all.open = _deck.open(_when, MeetDeck::kAll);
        _all.total = _deck.total(_when, MeetDeck::kAll);
        _catCount = 0;
        for (uint8_t c = 0; c < _deck.categories(); c++) {
            const uint16_t total = _deck.total(_when, c);
            if (total) _cats[_catCount++] = {c, _deck.open(_when, c), total, _deck.category(c), 0};
        }
    }
};

}  // namespace display
