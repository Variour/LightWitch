#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#include "../logging/Logger.h"
#include "HubGroups.h"
#include "HubView.h"
#include "PsramJson.h"
#include "QuizLevel.h"

namespace display {

// The hub's quiz mode (owner, 2026-12-07): questions from the catalog on the
// SD card, by category and level, one after the other until stopped, none
// twice. The catalog is the console's: the folder /fragen with its
// buzzer-library/0 files. The hub plays the mechanics quiz, wahr-falsch and
// schaetzen of the levels familie and standard (themen as in the console's
// standard group). With a group level (HubGroups) the questions of that level
// and the levels above it come on top. A played question is noted by the
// hash of its round id in the session's gespielt.txt (HubLog) once it was
// asked (owner, 2026-12-08: an offer the teacher browses past or takes back
// stays open); the played
// lists of the level, the levels below and the levels above count, so a new
// copy of the catalog keeps them and deleting a session frees its questions.
// "Ergebnisse löschen" (HubWipe) puts the sessions' lists behind the level's
// own gespielt.txt, which counts the same way (owner, 2026-12-12: what a
// group has played outlives its results).
// "Fragen freigeben" frees the played questions of a category at the current level
// only: vonvorn.txt in the level's folder holds, per question, how many
// plays it forgives; a question asked again after that counts as played.
class HubQuiz {
   public:
    using Level = QuizLevel;
    enum class State : uint8_t { NoCard, Scanning, Ready, Empty };
    static constexpr uint8_t kAll = 0xFF;  // every category
    static constexpr uint16_t kMaxEntries = 8192;
    static constexpr uint8_t kMaxFiles = 64;
    static constexpr uint8_t kMaxCats = 64;
    static constexpr uint16_t kMaxPlayed = 16384;
    static constexpr size_t kMaxFileBytes = 1024 * 1024;

    using Question = QuizQuestion;

    // fs: the card's file system while the firmware may use it, else nullptr.
    using FsFn = fs::FS* (*)();
    // The running session's played file; false without a session.
    using PlayedFn = bool (*)(char* out, size_t len);

    void begin(FsFn fs, const HubGroups* groups, PlayedFn played) {
        _fs = fs;
        _groups = groups;
        _playedFile = played;
        _entries = (Entry*)_big(sizeof(Entry) * kMaxEntries);
        bool lists = _plays.alloc() && _freed.alloc();
        _q = (Question*)_big(sizeof(Question));
        _asked = (Question*)_big(sizeof(Question));
        if (!_entries || !lists || !_q || !_asked) Logger::e("[quiz] out of memory");
    }

    // Reads the catalog again, one file per tick().
    void rescan() {
        _state = State::Scanning;
        _histLen = _histAt = 0;
        _qEntry = -1;
        _fileCount = _filesDone = 0;
        _count = 0;
        _catCount = 0;
        _bonusOn = 0;
        _listed = false;
    }

    // busy: a round is open (the scan stalls the loop for a moment per file).
    void tick(bool busy) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        bool present = fs != nullptr;
        uint16_t gen = _groups ? _groups->generation() : 0;
        if (present != _present || (present && gen != _gen)) {
            _present = present;
            _gen = gen;
            if (present)
                rescan();
            else
                _state = State::NoCard;
        }
        if (_state != State::Scanning || !present || busy || !_entries) return;
        if (!_listed) {
            _listFiles(*fs);
            _loadPlayed(*fs);
            _listed = true;
            return;
        }
        if (_filesDone < _fileCount) {
            _scanFile(*fs, _filesDone);
            _filesDone++;
            return;
        }
        _sortCategories();
        _state = _count ? State::Ready : State::Empty;
        _scans++;
        _counted = false;
        Logger::i("[quiz] %u questions in %u categories from %u files", _count, _catCount,
                  _fileCount);
    }

    State state() const { return _state; }
    // Counts the finished reads of the catalog: offers from before are gone.
    uint16_t scans() const { return _scans; }
    uint8_t filesDone() const { return _filesDone; }
    uint8_t fileCount() const { return _fileCount; }
    uint8_t categoryCount() const { return _catCount; }
    // Categories sorted by name: i is the sorted position.
    const char* category(uint8_t i) const { return i < _catCount ? _cats[_catOrder[i]].name : ""; }
    uint8_t categoryId(uint8_t i) const { return i < _catCount ? _catOrder[i] : 0; }

    // Bonus (owner, 2026-12-12, #592): a category whose questions carry a
    // level other than familie and standard. It never counts in "every
    // category" unless switched on with the level albern, comes only when
    // switched on, and never at the levels Kinder and Jugend. Every Bonus category is
    // off after the hub starts and after each read of the catalog.
    bool bonus(uint8_t id) const { return id < _catCount && _cats[id].bonus; }
    bool bonusOn(uint8_t id) const { return id < _catCount && (_bonusOn >> id) & 1; }
    void setBonus(uint8_t id, bool on) {
        if (!bonus(id) || bonusOn(id) == on) return;
        if (on)
            _bonusOn |= 1ULL << id;
        else
            _bonusOn &= ~(1ULL << id);
        _counted = false;
        Logger::i("[quiz] bonus category %u %s", id, on ? "on" : "off");
    }
    void bonusOff() {
        if (!_bonusOn) return;
        _bonusOn = 0;
        _counted = false;
        Logger::i("[quiz] bonus categories off");
    }

    // Questions of a category (kAll: every one) at a level: all and not yet
    // played.
    uint16_t total(uint8_t cat, Level l) {
        _recount(l);
        return _total[cat == kAll ? kMaxCats : cat];
    }
    uint16_t open(uint8_t cat, Level l) {
        _recount(l);
        return _open[cat == kAll ? kMaxCats : cat];
    }

    // The question offered next, loaded and not played yet (owner,
    // 2026-12-08: the teacher browses before asking). step 1: the one after
    // (one offered before, after a step back; else a new pick), -1: the one
    // before (the first stays), 0: the current offer while it still fits,
    // else a new pick. false: none left (or the card is gone).
    bool propose(uint8_t cat, Level l, int8_t step) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs || _state != State::Ready || !_q || !_asked) return false;
        if (cat != _histCat || l != _histLevel) {
            _histLen = _histAt = 0;
            _histCat = cat;
            _histLevel = l;
        }
        for (uint8_t attempt = 0; attempt < 8; attempt++) {
            // Offers played or out of the pool since leave the list.
            int32_t cur = _histLen ? _hist[_histAt] : -1;
            int16_t curAt = -1;
            uint8_t keep = 0;
            for (uint8_t i = 0; i < _histLen; i++) {
                const Entry& e = _entries[_hist[i]];
                if ((e.flags & kFlagPlayed) || !_fits(e, cat, l)) continue;
                if (_hist[i] == cur) curAt = keep;
                _hist[keep++] = _hist[i];
            }
            _histLen = keep;
            int32_t want = -1;
            if (step < 0 && curAt >= 0)
                want = _hist[curAt > 0 ? curAt - 1 : 0];
            else if (step < 0 && keep)
                want = _hist[keep - 1];
            else if (step == 0 && curAt >= 0)
                want = cur;
            else if (step > 0 && curAt >= 0 && curAt + 1 < keep)
                want = _hist[curAt + 1];
            if (want < 0) want = _pickNew(cat, l);
            // Every open question offered already: round again.
            if (want < 0 && keep) want = _hist[0];
            if (want < 0) return false;
            Entry& e = _entries[want];
            if (want != _qEntry && !_load(*fs, e)) {
                // Unreadable: out of the pool, try another.
                e.flags |= kFlagBad;
                _counted = false;
                _qEntry = -1;
                step = 0;
                continue;
            }
            _qEntry = want;
            int16_t at = -1;
            for (uint8_t i = 0; i < _histLen; i++)
                if (_hist[i] == want) at = i;
            if (at < 0) {
                if (_histLen == kHist) {
                    memmove(&_hist[0], &_hist[1], (kHist - 1) * sizeof(_hist[0]));
                    _histLen--;
                }
                _hist[_histLen] = (uint16_t)want;
                at = _histLen++;
            }
            _histAt = (uint8_t)at;
            return true;
        }
        return false;
    }

    // The offered question is asked: the hub keeps it apart to show and
    // resolve while it offers the next one (owner, 2026-12-15: the next
    // question in sight once this one is resolved).
    void ask() {
        if (_q && _asked) memcpy(_asked, _q, sizeof(Question));
    }
    // The asked question was answered: it and every copy of it count as
    // played.
    void play() {
        if (!_asked || !_asked->id[0]) return;
        markPlayed(_hash(_asked->id));
        _recent[_recentAt++ % 3] = _asked->cat;
    }
    // The asked question, and the one offered next.
    const Question& question() const { return *_asked; }
    const Question& offer() const { return *_q; }

    static uint32_t hashId(const char* id) { return _hash(id); }
    // A question asked elsewhere (the console): played in this group before?
    bool known(uint32_t h) const { return _isPlayed(h); }
    // Notes it as played in this session, also for the hub's own draw.
    void markPlayed(uint32_t h) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs || !_plays.h) return;
        for (uint16_t i = 0; i < _count; i++)
            if (_entries[i].idHash == h) _entries[i].flags |= kFlagPlayed;
        _counted = false;
        _markPlayed(*fs, h);
    }

    // The played questions of a category (kAll: every one) at a level come
    // again at the current group level, also after a restart (vonvorn.txt);
    // the sessions' played lists and logs stay as they are.
    void resetPlayed(uint8_t cat, Level l) {
        _counted = false;
        uint16_t n = 0;
        for (uint16_t i = 0; i < _count; i++) {
            if (!_fits(_entries[i], cat, l)) continue;
            _entries[i].flags &= (uint8_t)~kFlagPlayed;
            uint32_t h = _entries[i].idHash;
            if (!_isPlayed(h)) continue;
            forgive(h);
            n++;
        }
        if (n) storeForgiven();
        Logger::i("[quiz] %u questions again at '%s'", n, _groups ? _groups->current() : "");
    }

    // Every play of a question so far is forgiven, the next one counts;
    // storeForgiven() writes it for the current group level.
    void forgive(uint32_t h) {
        if (_isPlayed(h)) _freed.set(h, _plays.count(h));
    }
    void storeForgiven() {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (fs && _freed.h) _writeFreed(*fs);
    }
    // Changes when the played lists were read anew (HubMeet follows it).
    uint16_t playsGen() const { return _playsGen; }

    // After a session folder was deleted: the played lists anew.
    void reloadPlayed() {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs || !_plays.h) return;
        _loadPlayed(*fs);
        for (uint16_t i = 0; i < _count; i++) {
            if (_isPlayed(_entries[i].idHash))
                _entries[i].flags |= kFlagPlayed;
            else
                _entries[i].flags &= (uint8_t)~kFlagPlayed;
        }
        _counted = false;
    }

   private:
    static constexpr const char* kDir = "/fragen";
    static constexpr uint8_t kFlagBad = 1 << 3;
    static constexpr uint8_t kFlagPlayed = 1 << 4;
    static constexpr uint8_t kFlagBonus = 1 << 5;
    static_assert(((kQuizHardMask | kQuizForKinder | kQuizForJugend) &
                   (kFlagBad | kFlagPlayed | kFlagBonus)) == 0,
                  "one byte of flags per entry");

    struct __attribute__((packed)) Entry {
        uint32_t idHash;
        uint8_t file;
        uint16_t index;  // in the file's entries
        uint8_t cat;
        uint8_t flags;
    };
    struct Cat {
        char name[32];
        bool bonus;  // its questions carry a level other than familie and standard
        bool mixes;  // Bonus with the level albern: joins "every category" when on
    };

    FsFn _fs = nullptr;
    const HubGroups* _groups = nullptr;
    PlayedFn _playedFile = nullptr;
    uint16_t _gen = 0;
    bool _present = false;
    State _state = State::NoCard;
    bool _listed = false;
    char _files[kMaxFiles][112] = {};  // full paths
    uint8_t _fileCount = 0, _filesDone = 0;
    Entry* _entries = nullptr;
    uint16_t _count = 0;
    Cat _cats[kMaxCats] = {};
    uint8_t _catOrder[kMaxCats] = {};
    uint8_t _catCount = 0;
    uint64_t _bonusOn = 0;  // bit per category id
    static_assert(kMaxCats <= 64, "one bit per category in _bonusOn");
    // Hashes sorted, each with a count.
    struct Counts {
        uint32_t* h = nullptr;
        uint8_t* n = nullptr;
        uint16_t size = 0;
        bool alloc() {
            h = (uint32_t*)_big(sizeof(uint32_t) * kMaxPlayed);
            n = (uint8_t*)_big(kMaxPlayed);
            return h && n;
        }
        int32_t find(uint32_t x) const {
            int32_t lo = 0, hi = (int32_t)size - 1;
            while (lo <= hi) {
                int32_t mid = (lo + hi) / 2;
                if (h[mid] == x) return mid;
                if (h[mid] < x)
                    lo = mid + 1;
                else
                    hi = mid - 1;
            }
            return -1;
        }
        uint8_t count(uint32_t x) const {
            int32_t at = h ? find(x) : -1;
            return at < 0 ? 0 : n[at];
        }
        // c = 0: one more (at most 255).
        void set(uint32_t x, uint8_t c = 0) {
            if (!h) return;
            int32_t at = find(x);
            if (at >= 0) {
                n[at] = c ? c : n[at] < 255 ? n[at] + 1 : 255;
                return;
            }
            if (size >= kMaxPlayed) return;
            uint16_t i = size;
            while (i > 0 && h[i - 1] > x) i--;
            memmove(&h[i + 1], &h[i], (size - i) * sizeof(uint32_t));
            memmove(&n[i + 1], &n[i], size - i);
            h[i] = x;
            n[i] = c ? c : 1;
            size++;
        }
    };
    // How often the sessions that count here played each question, and the
    // plays "Fragen freigeben" forgave at this level (vonvorn.txt).
    Counts _plays, _freed;
    uint16_t _playsGen = 0;
    Question* _q = nullptr;      // offered
    Question* _asked = nullptr;  // asked (ask())
    int32_t _qEntry = -1;        // the entry loaded into _q, -1 = none
    // The offers so far (entries), the current one at _histAt.
    static constexpr uint8_t kHist = 16;
    uint16_t _hist[kHist] = {};
    uint8_t _histLen = 0, _histAt = 0;
    uint8_t _histCat = kAll;
    Level _histLevel = Level::Normal;
    uint16_t _scans = 0;
    uint8_t _recent[3] = {0xFF, 0xFF, 0xFF};
    uint8_t _recentAt = 0;
    // Counts per category for one level ([kMaxCats] = every category).
    bool _counted = false;
    Level _countedLevel = Level::Normal;
    uint16_t _open[kMaxCats + 1] = {};
    uint16_t _total[kMaxCats + 1] = {};

    static void* _big(size_t n) {
        void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
    }

    static uint32_t _hash(const char* s) {
        uint32_t h = 2166136261u;
        for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
        return h;
    }

    bool _recentCat(uint8_t c) const {
        return _recent[0] == c || _recent[1] == c || _recent[2] == c;
    }

    bool _fits(const Entry& e, uint8_t cat, Level l) const {
        if (e.flags & kFlagBad) return false;
        if (cat != kAll && e.cat != cat) return false;
        if (cat == kAll && _itFach(e.cat)) return false;
        if (e.flags & kFlagBonus) {
            if (quizLevelYoung((uint8_t)l) || !bonusOn(e.cat)) return false;
            if (cat == kAll && !_cats[e.cat].mixes) return false;
        }
        return quizLevelFits(e.flags, l);
    }

    // The console's standard leaves the IT specialist categories out of a
    // mixed draw; the hub does the same for "every category".
    bool _itFach(uint8_t c) const {
        static const char* const kIt[] = {"Netzwerk",
                                          "IT-Sicherheit",
                                          "Cloud & Rechenzentrum",
                                          "Software & Entwicklung",
                                          "Betrieb & Arbeitsplatz",
                                          "KI & Daten"};
        for (const char* n : kIt)
            if (strcmp(_cats[c].name, n) == 0) return true;
        return false;
    }

    void _recount(Level l) {
        if (_counted && _countedLevel == l) return;
        _counted = true;
        _countedLevel = l;
        memset(_open, 0, sizeof(_open));
        memset(_total, 0, sizeof(_total));
        if (_state != State::Ready) return;
        for (uint16_t i = 0; i < _count; i++) {
            const Entry& e = _entries[i];
            bool open = !(e.flags & kFlagPlayed);
            if (_fits(e, e.cat, l)) {
                _total[e.cat]++;
                if (open) _open[e.cat]++;
            }
            if (_fits(e, kAll, l)) {
                _total[kMaxCats]++;
                if (open) _open[kMaxCats]++;
            }
        }
    }

    // The k-th open question of the pool, -1 = none.
    // A new offer at random, not one offered already; every category: not
    // of the last three categories asked, as in the console's mix. -1: none.
    int32_t _pickNew(uint8_t cat, Level l) {
        uint16_t pool = open(cat, l);
        if (!pool) return -1;
        int32_t pick = -1, other = -1;
        for (uint8_t tries = 0; tries < 24 && pick < 0; tries++) {
            int32_t i = _nth(cat, l, esp_random() % pool);
            if (i < 0) break;
            bool offered = false;
            for (uint8_t k = 0; k < _histLen; k++) offered |= _hist[k] == i;
            if (offered) continue;
            if (other < 0) other = i;
            if (cat != kAll || !_recentCat(_entries[i].cat)) pick = i;
        }
        if (pick < 0) pick = other;
        // Few open ones left: the first not offered yet.
        for (uint16_t i = 0; pick < 0 && i < _count; i++) {
            if (!_fits(_entries[i], cat, l) || (_entries[i].flags & kFlagPlayed)) continue;
            bool offered = false;
            for (uint8_t h = 0; h < _histLen; h++) offered |= _hist[h] == i;
            if (!offered) pick = i;
        }
        return pick;
    }

    int32_t _nth(uint8_t cat, Level l, uint16_t k) const {
        for (uint16_t i = 0; i < _count; i++) {
            if (!_fits(_entries[i], cat, l) || (_entries[i].flags & kFlagPlayed)) continue;
            if (k-- == 0) return i;
        }
        return -1;
    }

    bool _isPlayed(uint32_t h) const { return _plays.count(h) > _freed.count(h); }

    // The current level's vonvorn.txt: "/vonvorn.txt" at the top level.
    void _freedPath(char* out, size_t len) const {
        HubGroups::dirOf(_groups ? _groups->current() : "", out, len);
        strlcat(out, "/vonvorn.txt", len);
    }

    void _markPlayed(fs::FS& fs, uint32_t h) {
        _plays.set(h);
        char path[288];
        if (!_playedFile || !_playedFile(path, sizeof(path))) return;
        File f = fs.open(path, FILE_APPEND);
        if (!f) return;
        char line[12];
        snprintf(line, sizeof(line), "%08lx\n", (unsigned long)h);
        f.write((const uint8_t*)line, 9);
        f.close();
    }

    // The played lists that count at the current level: the sessions of the
    // levels above it (their own folder only), of the level itself and of
    // every level below it.
    void _loadPlayed(fs::FS& fs) {
        _plays.size = 0;
        _playsGen++;
        if (!_plays.h) return;
        if (!_groups) {
            _readLevel(fs, "");
            return;
        }
        // The current level is the last of these.
        _groups->eachAncestorOrSelf([&](const char* level) { _readLevel(fs, level); });
        _groups->eachDescendant([&](const char* level) { _readLevel(fs, level); });
        _loadFreed(fs);
    }

    // What a level played: its sessions, and its own list of the sessions
    // deleted since.
    void _readLevel(fs::FS& fs, const char* level) {
        char path[112];
        HubGroups::dirOf(level, path, sizeof(path));
        const size_t n = strlen(path);
        snprintf(path + n, sizeof(path) - n, "/%s", store::kPlayed);
        _readPlayed(fs, path);
        snprintf(path + n, sizeof(path) - n, "/%s", store::kSessions);
        _readSessions(fs, path);
    }

    // The level's vonvorn.txt: one line "<hash> <plays forgiven>" per
    // question.
    void _loadFreed(fs::FS& fs) {
        _freed.size = 0;
        if (!_freed.h) return;
        char path[112], line[16];
        _freedPath(path, sizeof(path));
        File f = fs.open(path, FILE_READ);
        if (!f) return;
        while (f.available()) {
            size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
            line[n] = 0;
            if (n < 8) continue;
            char* end = nullptr;
            uint32_t h = (uint32_t)strtoul(line, &end, 16);
            unsigned long c = end ? strtoul(end, nullptr, 10) : 0;
            if (c) _freed.set(h, (uint8_t)(c > 255 ? 255 : c));
        }
        f.close();
    }

    void _writeFreed(fs::FS& fs) {
        char path[112];
        _freedPath(path, sizeof(path));
        File f = fs.open(path, FILE_WRITE);
        if (!f) return;
        char line[16];
        for (uint16_t i = 0; i < _freed.size; i++) {
            int len =
                snprintf(line, sizeof(line), "%08lx %u\n", (unsigned long)_freed.h[i], _freed.n[i]);
            f.write((const uint8_t*)line, (size_t)len);
        }
        f.close();
    }

    // gespielt.txt of every session folder in `dir`.
    void _readSessions(fs::FS& fs, const char* dir) {
        File d = fs.open(dir);
        if (!d || !d.isDirectory()) return;
        char path[288];
        for (File s = d.openNextFile(); s; s = d.openNextFile()) {
            if (!s.isDirectory()) continue;
            const char* base = strrchr(s.name(), '/');
            base = base ? base + 1 : s.name();
            if (base[0] == '.') continue;
            store::sessionFile(dir, base, store::kPlayed, path, sizeof(path));
            _readPlayed(fs, path);
        }
    }

    // One gespielt.txt: a line per play.
    void _readPlayed(fs::FS& fs, const char* path) {
        File f = fs.open(path, FILE_READ);
        if (!f) return;
        char line[12];
        while (f.available()) {
            size_t n = f.readBytesUntil('\n', line, sizeof(line) - 1);
            line[n] = 0;
            if (n >= 8) _plays.set((uint32_t)strtoul(line, nullptr, 16));
        }
        f.close();
    }

    // The questions of the current level and of every level above it; the
    // top level's are the shared catalog in /fragen.
    void _listFiles(fs::FS& fs) {
        _fileCount = 0;
        if (!_groups) {
            _listDir(fs, kDir);
            return;
        }
        char dir[96];
        _groups->eachAncestorOrSelf([&](const char* level) {
            HubGroups::dirOf(level, dir, sizeof(dir));
            strlcat(dir, kDir, sizeof(dir));
            _listDir(fs, dir);
        });
    }

    void _listDir(fs::FS& fs, const char* path) {
        File dir = fs.open(path);
        if (!dir || !dir.isDirectory()) return;
        for (File f = dir.openNextFile(); f && _fileCount < kMaxFiles; f = dir.openNextFile()) {
            if (f.isDirectory()) continue;
            const char* name = f.name();
            const char* base = strrchr(name, '/');
            base = base ? base + 1 : name;
            size_t len = strlen(base);
            if (len < 6 || strcmp(base + len - 5, ".json") != 0 || base[0] == '.') continue;
            int n = snprintf(_files[_fileCount], sizeof(_files[0]), "%s/%s", path, base);
            if (n > 0 && n < (int)sizeof(_files[0])) _fileCount++;
        }
    }

    // The whole file into PSRAM; nullptr when it cannot be read.
    char* _read(fs::FS& fs, uint8_t file, size_t& size) {
        File f = fs.open(_files[file], FILE_READ);
        if (!f) return nullptr;
        size = f.size();
        if (size == 0 || size > kMaxFileBytes) return nullptr;
        char* buf = (char*)_big(size);
        if (!buf) return nullptr;
        size_t got = f.read((uint8_t*)buf, size);
        f.close();
        if (got != size) {
            heap_caps_free(buf);
            return nullptr;
        }
        return buf;
    }

    uint8_t _catIndex(const char* name) {
        for (uint8_t i = 0; i < _catCount; i++)
            if (strcmp(_cats[i].name, name) == 0) return i;
        if (_catCount >= kMaxCats) return 0xFF;
        _cats[_catCount] = Cat{};
        strlcpy(_cats[_catCount].name, name, sizeof(_cats[0].name));
        return _catCount++;
    }

    static bool _isMechanic(const char* m) {
        return m && (strcmp(m, "quiz") == 0 || strcmp(m, "wahr-falsch") == 0 ||
                     strcmp(m, "schaetzen") == 0);
    }

    static bool _regular(const char* stufe) {
        return strcmp(stufe, "familie") == 0 || strcmp(stufe, "standard") == 0;
    }

    // The console's standard group: familie and standard, no religion,
    // politik, drogen or sex. A Bonus question brings its themes along, as
    // a level released in the console does.
    static bool _allowed(JsonObjectConst e) {
        // Facts with an end date: the hub does not know today's date.
        if (!e["gueltig_bis"].isNull()) return false;
        if (!_regular(e["stufe"] | "standard")) return true;
        for (JsonVariantConst v : e["themen"].as<JsonArrayConst>()) {
            const char* t = v.as<const char*>();
            if (!t) continue;
            if (strcmp(t, "religion") == 0 || strcmp(t, "politik") == 0 ||
                strcmp(t, "drogen") == 0 || strcmp(t, "sex") == 0)
                return false;
        }
        return true;
    }

    void _scanFile(fs::FS& fs, uint8_t file) {
        size_t size = 0;
        char* buf = _read(fs, file, size);
        if (!buf) {
            Logger::w("[quiz] %s not readable", _files[file]);
            return;
        }
        PsramAllocator alloc;
        JsonDocument filter;
        JsonVariant f = filter["entries"][0].to<JsonObject>();
        f["mechanic"] = true;
        f["category"] = true;
        f["stufe"] = true;
        f["themen"] = true;
        f["schwierigkeit"] = true;
        f["kinder"] = true;
        f["jugend"] = true;
        f["gueltig_bis"] = true;
        f["round"]["id"] = true;
        f["round"]["type"] = true;
        f["round"]["answers"] = true;
        f["round"]["correct"] = true;
        filter["format"] = true;
        JsonDocument doc(&alloc);
        DeserializationError err =
            deserializeJson(doc, buf, size, DeserializationOption::Filter(filter));
        heap_caps_free(buf);
        if (err || strcmp(doc["format"] | "", "buzzer-library/0") != 0) {
            Logger::w("[quiz] %s: %s", _files[file], err ? err.c_str() : "no buzzer-library/0");
            return;
        }
        uint16_t index = 0;
        for (JsonObjectConst e : doc["entries"].as<JsonArrayConst>()) {
            uint16_t at = index++;
            if (_count >= kMaxEntries) break;
            if (!_isMechanic(e["mechanic"]) || !_allowed(e)) continue;
            JsonObjectConst r = e["round"];
            const char* id = r["id"];
            size_t n = r["answers"].size();
            int correct = r["correct"] | 0;
            if (!id || n < 2 || n > 4 || correct < 1 || correct > (int)n) continue;
            uint8_t cat = _catIndex(e["category"] | "Sonstiges");
            if (cat == 0xFF) continue;
            const char* stufe = e["stufe"] | "standard";
            bool isBonus = !_regular(stufe);
            if (isBonus) {
                _cats[cat].bonus = true;
                if (strcmp(stufe, "albern") == 0) _cats[cat].mixes = true;
            }
            const char* sw = e["schwierigkeit"] | "mittel";
            uint8_t level = strcmp(sw, "leicht") == 0 ? 0 : strcmp(sw, "schwer") == 0 ? 2 : 1;
            Entry& x = _entries[_count++];
            x.idHash = _hash(id);
            x.file = file;
            x.index = at;
            x.cat = cat;
            x.flags =
                (uint8_t)(level | ((e["kinder"] | false) ? kQuizForKinder : 0) |
                          ((e["jugend"] | false) ? kQuizForJugend : 0) |
                          (isBonus ? kFlagBonus : 0) | (_isPlayed(x.idHash) ? kFlagPlayed : 0));
        }
    }

    bool _load(fs::FS& fs, const Entry& x) {
        size_t size = 0;
        char* buf = _read(fs, x.file, size);
        if (!buf) return false;
        PsramAllocator alloc;
        JsonDocument filter;
        JsonVariant f = filter["entries"][0].to<JsonObject>();
        f["category"] = true;
        f["solution"] = true;
        f["round"]["id"] = true;
        f["round"]["question"] = true;
        f["round"]["answers"] = true;
        f["round"]["correct"] = true;
        JsonDocument doc(&alloc);
        DeserializationError err =
            deserializeJson(doc, buf, size, DeserializationOption::Filter(filter));
        heap_caps_free(buf);
        if (err) return false;
        JsonObjectConst e = doc["entries"][x.index];
        JsonObjectConst r = e["round"];
        const char* id = r["id"];
        if (!id || _hash(id) != x.idHash) return false;
        Question& q = *_q;
        memset(&q, 0, sizeof(q));
        q.cat = x.cat;
        strlcpy(q.id, id, sizeof(q.id));
        strlcpy(q.category, e["category"] | "", sizeof(q.category));
        strlcpy(q.question, r["question"] | "", sizeof(q.question));
        strlcpy(q.solution, e["solution"] | "", sizeof(q.solution));
        JsonArrayConst a = r["answers"];
        q.count = (uint8_t)a.size();
        if (q.count < 2 || q.count > 4) return false;
        for (uint8_t i = 0; i < q.count; i++)
            strlcpy(q.answers[i], a[i] | "", sizeof(q.answers[0]));
        q.correct = (uint8_t)(r["correct"] | 0);
        return q.correct >= 1 && q.correct <= q.count;
    }

    void _sortCategories() {
        for (uint8_t i = 0; i < _catCount; i++) _catOrder[i] = i;
        for (uint8_t i = 1; i < _catCount; i++) {
            uint8_t x = _catOrder[i];
            int j = i - 1;
            while (j >= 0 && strcmp(_cats[_catOrder[j]].name, _cats[x].name) > 0) {
                _catOrder[j + 1] = _catOrder[j];
                j--;
            }
            _catOrder[j + 1] = x;
        }
    }
};

}  // namespace display
