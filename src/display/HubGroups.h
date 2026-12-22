#pragma once
#include <Arduino.h>
#include <FS.h>
#include <Preferences.h>

#include "../logging/Logger.h"
#include "HubStore.h"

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
//   /gruppen/Schule/5A/gespielt.txt         what the class played in
//                                           sessions deleted since (HubWipe)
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
    static constexpr const char* kRoot = store::kGroups;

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

    // The card's folders changed outside this class (HubWipe): the levels
    // anew, the pick stays when it is still there.
    void reload() {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs) return;
        char cur[kPathLen];
        strlcpy(cur, _cur, sizeof(cur));
        _rescanAndPick(*fs, cur);
    }

    bool cardPresent() const { return _present; }
    // The card's file system, nullptr without a card.
    fs::FS* fs() const { return _fs ? _fs() : nullptr; }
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

    // The index of level `path` in the list, -1 when it is not there or
    // "" (the top level).
    int16_t indexOf(const char* path) const {
        for (uint8_t i = 0; path[0] && i < _count; i++)
            if (strcmp(_levels[i], path) == 0) return i;
        return -1;
    }

    // A new level `name` (owner, 2026-12-08: named at the hub) at the top
    // (parent 0xFF) or inside level `parent`, picked at once. false: no
    // card, a name not allowed (validName) or taken, the list full, too
    // deep.
    bool create(const char* name, uint8_t parent) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (parent != 0xFF && parent >= _count) return false;
        const char* in = parent == 0xFF ? "" : _levels[parent];
        if (!fs || _count >= kMax || !validName(name)) return false;
        if (in[0] && _depthOf(in) + 1 >= kDepth) return false;
        char rel[kPathLen + 40], dir[kPathLen + 56];
        int len = in[0] ? snprintf(rel, sizeof(rel), "%s/%s", in, name)
                        : snprintf(rel, sizeof(rel), "%s", name);
        if (len <= 0 || len >= kPathLen) return false;
        snprintf(dir, sizeof(dir), "%s/%s", kRoot, rel);
        if (_taken(in, name, nullptr) || fs->exists(dir)) return false;
        makeDirs(*fs, dir);
        if (!fs->mkdir(dir)) return false;
        _rescanAndPick(*fs, rel);
        Logger::i("[group] new %s", rel);
        return true;
    }

    // Renames level i; its sessions, its questions and the levels inside it
    // move along, and so does the pick. `to` gets the new path.
    bool rename(uint8_t i, const char* name, char* to, size_t toLen) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs || i >= _count || !validName(name)) return false;
        char old[kPathLen], rel[kPathLen + 40], from[kPathLen + 16], dst[kPathLen + 56];
        strlcpy(old, _levels[i], sizeof(old));
        const char* slash = strrchr(old, '/');
        size_t pl = slash ? (size_t)(slash - old) : 0;
        int len = pl ? snprintf(rel, sizeof(rel), "%.*s/%s", (int)pl, old, name)
                     : snprintf(rel, sizeof(rel), "%s", name);
        if (len <= 0 || len >= kPathLen) return false;
        strlcpy(to, rel, toLen);
        if (strcmp(rel, old) == 0) return true;
        // The deepest level inside it still fits kPathLen.
        size_t on = strlen(old);
        for (uint8_t k = 0; k < _count; k++)
            if (_inside(_levels[k], old) && strlen(_levels[k]) - on + (size_t)len >= kPathLen)
                return false;
        char parent[kPathLen];
        snprintf(parent, sizeof(parent), "%.*s", (int)pl, old);
        if (_taken(parent, name, old)) return false;
        snprintf(from, sizeof(from), "%s/%s", kRoot, old);
        snprintf(dst, sizeof(dst), "%s/%s", kRoot, rel);
        // FAT ignores case: "5a" to "5A" is the same folder.
        if (strcasecmp(from, dst) != 0 && fs->exists(dst)) return false;
        if (!fs->rename(from, dst)) return false;
        Logger::i("[group] %s renamed to %s", old, rel);
        char cur[kPathLen];
        if (strcmp(_cur, old) == 0 || _inside(_cur, old))
            snprintf(cur, sizeof(cur), "%s%s", rel, _cur + on);
        else
            strlcpy(cur, _cur, sizeof(cur));
        _rescanAndPick(*fs, cur);
        return true;
    }

    // Deletes level i with its sessions; the level above it is picked when
    // it was. Not with levels inside it or files in its own fragen folder
    // (those come from a computer).
    bool remove(uint8_t i) {
        fs::FS* fs = _fs ? _fs() : nullptr;
        if (!fs || i >= _count || subLevels(i) || ownFiles(*fs, i)) return false;
        char rel[kPathLen], dir[kPathLen + 16], path[kPathLen + 32];
        strlcpy(rel, _levels[i], sizeof(rel));
        snprintf(dir, sizeof(dir), "%s/%s", kRoot, rel);
        snprintf(path, sizeof(path), "%s/sitzungen", dir);
        removeTree(*fs, path);
        for (const char* list : {store::kPlayed, store::kFreed}) {
            snprintf(path, sizeof(path), "%s/%s", dir, list);
            if (fs->exists(path)) fs->remove(path);
        }
        snprintf(path, sizeof(path), "%s/fragen", dir);
        if (fs->exists(path)) fs->rmdir(path);
        if (!fs->rmdir(dir)) {
            Logger::w("[group] %s: folder not empty", rel);
            return false;
        }
        Logger::i("[group] %s deleted", rel);
        char cur[kPathLen];
        const char* slash = strrchr(rel, '/');
        if (strcmp(_cur, rel) == 0)
            snprintf(cur, sizeof(cur), "%.*s", slash ? (int)(slash - rel) : 0, rel);
        else
            strlcpy(cur, _cur, sizeof(cur));
        _rescanAndPick(*fs, cur);
        return true;
    }

    // Levels inside level i.
    uint8_t subLevels(uint8_t i) const {
        uint8_t n = 0;
        for (uint8_t k = 0; i < _count && k < _count; k++) n += _inside(_levels[k], _levels[i]);
        return n;
    }

    // Files in level i's own fragen folder.
    uint16_t ownFiles(fs::FS& fs, uint8_t i) const {
        if (i >= _count) return 0;
        char path[kPathLen + 24];
        snprintf(path, sizeof(path), "%s/%s/fragen", kRoot, _levels[i]);
        File d = fs.open(path);
        if (!d || !d.isDirectory()) return 0;
        uint16_t n = 0;
        for (File f = d.openNextFile(); f; f = d.openNextFile())
            if (!f.isDirectory() && _leaf(f.name())[0] != '.') n++;
        return n;
    }

    // A level's name as typed at the hub: 1-31 bytes, not only spaces, no
    // character FAT refuses, not a folder name a level uses itself.
    static bool validName(const char* name) {
        size_t len = strlen(name);
        if (!len || len > kNameMax || name[0] == '.' || name[0] == ' ' || name[len - 1] == ' ')
            return false;
        for (const char* p = name; *p; p++)
            if ((uint8_t)*p < 0x20 || strchr("/\\:*?\"<>|", *p)) return false;
        return !reserved(name) && strcasecmp(name, "fragen") != 0 &&
               strcasecmp(name, "sitzungen") != 0;
    }
    static constexpr uint8_t kNameMax = 31;

    // Deletes a folder with everything in it (at most four levels down).
    static bool removeTree(fs::FS& fs, const char* path, uint8_t depth = 0) {
        File d = fs.open(path);
        if (!d) return true;
        if (!d.isDirectory()) {
            d.close();
            return fs.remove(path);
        }
        char sub[256];
        bool ok = true;
        for (File f = d.openNextFile(); f; f = d.openNextFile()) {
            snprintf(sub, sizeof(sub), "%s/%s", path, _leaf(f.name()));
            bool dir = f.isDirectory();
            f.close();
            if (dir)
                ok = depth < 4 && removeTree(fs, sub, depth + 1) && ok;
            else
                ok = fs.remove(sub) && ok;
        }
        d.close();
        return fs.rmdir(path) && ok;
    }

    // The folder of a level: "" for the top level, else "/gruppen/<level>".
    static void dirOf(const char* level, char* out, size_t len) {
        if (level[0])
            snprintf(out, len, "%s/%s", kRoot, level);
        else
            out[0] = 0;
    }

    // The level whose session folders lie in `dir`: "/gruppen/Schule/5A/sitzungen"
    // is "Schule/5A", "/sitzungen" the top level.
    static void levelOf(const char* dir, char* out, size_t len) {
        const size_t root = strlen(kRoot);
        const char* end = strrchr(dir, '/');
        out[0] = 0;
        if (strncmp(dir, kRoot, root) != 0 || dir[root] != '/' || !end || end <= dir + root) return;
        snprintf(out, len, "%.*s", (int)(end - (dir + root + 1)), dir + root + 1);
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
        for (uint8_t i = 0; i < _count; i++)
            if (!_cur[0] || _inside(_levels[i], _cur)) fn(_levels[i]);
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
    // `path` is a level inside `level` (at any depth).
    static bool _inside(const char* path, const char* level) {
        size_t n = strlen(level);
        return n && strncmp(path, level, n) == 0 && path[n] == '/';
    }
    static uint8_t _depthOf(const char* path) {
        uint8_t d = 0;
        for (; *path; path++) d += *path == '/';
        return d;
    }

    // A level right inside `parent` ("" = the top) is named `name`, case
    // ignored as on FAT; `except` (a path) does not count.
    bool _taken(const char* parent, const char* name, const char* except) const {
        size_t pl = strlen(parent);
        for (uint8_t i = 0; i < _count; i++) {
            const char* l = _levels[i];
            if (except && strcmp(l, except) == 0) continue;
            const char* leaf = _leaf(l);
            size_t at = (size_t)(leaf - l);
            bool inside = pl ? at == pl + 1 && strncmp(l, parent, pl) == 0 : at == 0;
            if (inside && strcasecmp(leaf, name) == 0) return true;
        }
        return false;
    }

    // Lists the levels again and picks `rel` ("" = the top level, also when
    // `rel` is gone). Counts the generation up also when the pick stays:
    // folders of the played lists may have moved.
    void _rescanAndPick(fs::FS& fs, const char* rel) {
        _count = 0;
        _scanAll(fs);
        bool found = !rel[0];
        for (uint8_t i = 0; i < _count && !found; i++) found = strcmp(_levels[i], rel) == 0;
        strlcpy(_cur, found ? rel : "", sizeof(_cur));
        _gen++;
        _save();
        Logger::i("[group] %s", _cur[0] ? _cur : "top level");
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
