#pragma once
#include <Arduino.h>
#include <FS.h>
#include <Preferences.h>

#include "../logging/Logger.h"

namespace display {

// Groups on the SD card as levels (owner, 2026-12-07), for example a school
// with its classes, picked at the hub before a session:
//
//   /fragen/                                the top level's questions: the
//                                           shared catalog (the console's)
//   /sitzungen/<Sitzung>/                   sessions without a group
//   /gruppen/Schule/fragen/                 the school's own questions
//   /gruppen/Schule/sitzungen/<Sitzung>/    sessions at the school level
//   /gruppen/Schule/5A/fragen/              the class's own questions
//   /gruppen/Schule/5A/sitzungen/<Sitzung>/ the class's sessions
//
// Each session folder holds protokoll.csv and gespielt.txt (HubLog). A level
// plays the questions of its own folder and of every level above it. A
// question counts as played at a level when a session at that level, at a
// level below it or at a level above it asked it: a school meeting gets no
// question any class has seen, and a class gets none the school asked.
// Deleting a session folder frees its questions again.
class HubGroups {
   public:
    using FsFn = fs::FS* (*)();
    static constexpr uint8_t kMax = 48;
    static constexpr uint8_t kPathLen = 64;  // level path below /gruppen
    static constexpr uint8_t kDepth = 4;
    static constexpr const char* kRoot = "/gruppen";

    void begin(FsFn fs) {
        _fs = fs;
        Preferences p;
        if (p.begin(kNvs, true)) {
            p.getString("name", _cur, sizeof(_cur));
            p.end();
        }
    }

    // Every loop: lists the levels again when the card comes or goes.
    void tick() {
        fs::FS* fs = _fs ? _fs() : nullptr;
        bool present = fs != nullptr;
        if (present == _present) return;
        _present = present;
        _count = 0;
        if (present) _scanAll(*fs);
    }

    bool cardPresent() const { return _present; }
    // Every level on the card, parents before their children.
    uint8_t count() const { return _count; }
    const char* path(uint8_t i) const { return i < _count ? _levels[i] : ""; }
    // Last part of the path ("5A") and its depth (0 = directly in /gruppen).
    const char* name(uint8_t i) const { return _leaf(path(i)); }
    uint8_t depth(uint8_t i) const { return _depthOf(path(i)); }
    // The level played at ("Schule/5A"), "" = the top level (no group).
    const char* current() const { return _cur; }
    const char* currentName() const { return _leaf(_cur); }
    // Changes with every pick: the quiz reads its questions and the played
    // lists again.
    uint16_t generation() const { return _gen; }

    // i: index in the list, 0xFF = the top level.
    void select(uint8_t i) {
        const char* n = i < _count ? _levels[i] : "";
        if (strcmp(n, _cur) == 0) return;
        strlcpy(_cur, n, sizeof(_cur));
        _gen++;
        _save();
        Logger::i("[group] %s", _cur[0] ? _cur : "top level");
    }

    // A new level "Gruppe N" (the lowest free N) inside the current level,
    // picked at once.
    bool create() {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs || _count >= kMax || _depthOf(_cur) + 1 >= kDepth) return false;
        char rel[kPathLen + 16], dir[kPathLen + 32];
        for (uint8_t n = 1; n < 100; n++) {
            int len = _cur[0] ? snprintf(rel, sizeof(rel), "%s/Gruppe %u", _cur, n)
                              : snprintf(rel, sizeof(rel), "Gruppe %u", n);
            if (len <= 0 || len >= kPathLen) return false;
            snprintf(dir, sizeof(dir), "%s/%s", kRoot, rel);
            if (fs->exists(dir)) continue;
            makeDirs(*fs, dir);
            if (!fs->mkdir(dir)) return false;
            _count = 0;
            _scanAll(*fs);
            for (uint8_t i = 0; i < _count; i++)
                if (strcmp(_levels[i], rel) == 0) select(i);
            return true;
        }
        return false;
    }

    // The folder of a level: "" for the top level, else "/gruppen/<level>".
    static void dirOf(const char* level, char* out, size_t len) {
        if (level[0])
            snprintf(out, len, "%s/%s", kRoot, level);
        else
            out[0] = 0;
    }

    // Calls fn(level) for the current level and every level above it, top
    // level first.
    template <typename Fn>
    void eachAncestorOrSelf(Fn fn) const {
        fn("");
        char part[kPathLen];
        for (const char* p = _cur; *p; p++) {
            if (*p != '/') continue;
            size_t n = (size_t)(p - _cur);
            if (n >= sizeof(part)) break;
            memcpy(part, _cur, n);
            part[n] = 0;
            fn(part);
        }
        if (_cur[0]) fn(_cur);
    }

    // Calls fn(level) for every level below the current one.
    template <typename Fn>
    void eachDescendant(Fn fn) const {
        size_t n = strlen(_cur);
        for (uint8_t i = 0; i < _count; i++) {
            const char* l = _levels[i];
            if (n == 0 || (strncmp(l, _cur, n) == 0 && l[n] == '/')) fn(l);
        }
    }

    // Creates the folders of `path` up to its last part.
    static void makeDirs(fs::FS& fs, const char* path) {
        char dir[192];
        strlcpy(dir, path, sizeof(dir));
        for (char* p = dir + 1; *p; p++) {
            if (*p != '/') continue;
            *p = 0;
            if (!fs.exists(dir)) fs.mkdir(dir);
            *p = '/';
        }
    }

    // Folder names inside a level that are not levels.
    static bool reserved(const char* name) {
        return strcmp(name, "fragen") == 0 || strcmp(name, "sitzungen") == 0 || name[0] == '.';
    }

   private:
    static constexpr const char* kNvs = "hubgrp";

    FsFn _fs = nullptr;
    bool _present = false;
    char _levels[kMax][kPathLen] = {};
    uint8_t _count = 0;
    char _cur[kPathLen] = "";
    uint16_t _gen = 0;

    static const char* _leaf(const char* path) {
        const char* s = strrchr(path, '/');
        return s ? s + 1 : path;
    }
    static uint8_t _depthOf(const char* path) {
        uint8_t d = 0;
        for (; *path; path++) d += *path == '/';
        return d;
    }

    void _save() {
        Preferences p;
        if (!p.begin(kNvs, false)) return;
        p.putString("name", _cur);
        p.end();
    }

    // Every level below /gruppen, breadth first, then sorted so that each
    // level comes right before the levels inside it.
    void _scanAll(fs::FS& fs) {
        _list(fs, "");
        for (uint8_t i = 0; i < _count; i++)
            if (_depthOf(_levels[i]) + 1 < kDepth) _list(fs, _levels[i]);
        for (uint8_t i = 1; i < _count; i++) {
            char tmp[kPathLen];
            strlcpy(tmp, _levels[i], kPathLen);
            int j = i - 1;
            while (j >= 0 && _cmp(_levels[j], tmp) > 0) {
                strlcpy(_levels[j + 1], _levels[j], kPathLen);
                j--;
            }
            strlcpy(_levels[j + 1], tmp, kPathLen);
        }
    }

    // By path parts: "/" sorts before every other character.
    static int _cmp(const char* a, const char* b) {
        for (;; a++, b++) {
            uint8_t x = *a == '/' ? 1 : (uint8_t)*a, y = *b == '/' ? 1 : (uint8_t)*b;
            if (x != y || !x) return (int)x - (int)y;
        }
    }

    void _list(fs::FS& fs, const char* rel) {
        char dirPath[kPathLen + 16];
        if (rel[0])
            snprintf(dirPath, sizeof(dirPath), "%s/%s", kRoot, rel);
        else
            strlcpy(dirPath, kRoot, sizeof(dirPath));
        File dir = fs.open(dirPath);
        if (!dir || !dir.isDirectory()) return;
        for (File f = dir.openNextFile(); f && _count < kMax; f = dir.openNextFile()) {
            if (!f.isDirectory()) continue;
            const char* base = _leaf(f.name());
            if (!base[0] || reserved(base)) continue;
            int len = rel[0] ? snprintf(_levels[_count], kPathLen, "%s/%s", rel, base)
                             : snprintf(_levels[_count], kPathLen, "%s", base);
            if (len > 0 && len < kPathLen) _count++;
        }
    }
};

}  // namespace display
