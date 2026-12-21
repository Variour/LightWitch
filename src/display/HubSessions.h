#pragma once
#include <Arduino.h>
#include <FS.h>
#include <esp_heap_caps.h>

#include "../logging/Logger.h"
#include "HubGroups.h"

namespace display {

// The session folders of one group level (HubLog writes them), listed at the
// hub (owner, 2026-12-08: see and delete a group's sessions at the hub):
// newest first, each with how many catalog questions it played. Deleting a
// folder frees its questions again (HubQuiz reads the played lists anew).
class HubSessions {
   public:
    static constexpr uint8_t kMax = 64;
    static constexpr uint8_t kNameLen = 112;
    static constexpr size_t kPathLen = HubGroups::kPathLen + kNameLen + 64;

    void begin() {
        size_t n = (size_t)kMax * kNameLen;
        void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!p) p = heap_caps_malloc(n, MALLOC_CAP_8BIT);
        _names = static_cast<decltype(_names)>(p);
        if (!_names) Logger::e("[sessions] out of memory");
    }

    // Lists the folders in `<level folder>/sitzungen` (HubGroups::dirOf);
    // with more than kMax the newest kMax.
    void list(fs::FS& fs, const char* level) {
        _count = 0;
        _total = 0;
        _serial++;
        if (!_names) return;
        HubGroups::dirOf(level, _dir, sizeof(_dir));
        strlcat(_dir, "/sitzungen", sizeof(_dir));
        File d = fs.open(_dir);
        if (!d || !d.isDirectory()) return;
        for (File f = d.openNextFile(); f; f = d.openNextFile()) {
            if (!f.isDirectory()) continue;
            const char* base = _leaf(f.name());
            if (!base[0] || base[0] == '.' || strlen(base) >= kNameLen) continue;
            _total++;
            _keep(base);
        }
        d.close();
        _sort();
        char path[sizeof(_dir) + kNameLen + 16];
        for (uint8_t i = 0; i < _count; i++) {
            snprintf(path, sizeof(path), "%s/%s/gespielt.txt", _dir, _names[_order[i]]);
            File f = fs.open(path, FILE_READ);
            // One line "%08lx\n" per question (HubQuiz).
            _played[_order[i]] = f ? (uint16_t)(f.size() / 9) : 0;
            if (f) f.close();
        }
    }

    uint8_t count() const { return _count; }
    uint16_t total() const { return _total; }
    // Changes with each listing: a delete names the listing it saw.
    uint8_t serial() const { return _serial; }
    // i: newest first.
    const char* name(uint8_t i) const { return i < _count ? _names[_order[i]] : ""; }
    uint16_t played(uint8_t i) const { return i < _count ? _played[_order[i]] : 0; }

    // The path of a file in the folder of session i.
    bool file(uint8_t i, const char* leaf, char* out, size_t len) const {
        if (i >= _count) return false;
        const int n = snprintf(out, len, "%s/%s/%s", _dir, _names[_order[i]], leaf);
        return n > 0 && (size_t)n < len;
    }

    // Deletes session i of listing `serial`, then lists again.
    bool remove(fs::FS& fs, uint8_t serial, uint8_t i) {
        if (serial != _serial || i >= _count) return false;
        char path[sizeof(_dir) + kNameLen + 2];
        snprintf(path, sizeof(path), "%s/%s", _dir, _names[_order[i]]);
        bool ok = HubGroups::removeTree(fs, path);
        Logger::i("[sessions] %s deleted%s", path, ok ? "" : " (not all)");
        char level[sizeof(_dir)];
        _levelOf(level, sizeof(level));
        list(fs, level);
        return ok;
    }

   private:
    char (*_names)[kNameLen] = nullptr;
    uint16_t _played[kMax] = {};
    uint8_t _order[kMax] = {};
    uint8_t _count = 0;
    uint16_t _total = 0;
    uint8_t _serial = 0;
    char _dir[HubGroups::kPathLen + 32] = "";

    static const char* _leaf(const char* path) {
        const char* s = strrchr(path, '/');
        return s ? s + 1 : path;
    }

    // Newer first: dated names ("2026-12-06 1432 …") by date, then the ones
    // without a date ("Ohne Datum 0007 …") by their number.
    static bool _newer(const char* a, const char* b) {
        bool da = a[0] >= '0' && a[0] <= '9', db = b[0] >= '0' && b[0] <= '9';
        if (da != db) return da;
        return strcmp(a, b) > 0;
    }

    void _keep(const char* name) {
        uint8_t at = _count;
        if (_count >= kMax) {
            // Full: the oldest one makes room for a newer one.
            at = 0;
            for (uint8_t i = 1; i < _count; i++)
                if (_newer(_names[at], _names[i])) at = i;
            if (!_newer(name, _names[at])) return;
        } else {
            _count++;
        }
        strlcpy(_names[at], name, kNameLen);
    }

    void _sort() {
        for (uint8_t i = 0; i < _count; i++) _order[i] = i;
        for (uint8_t i = 1; i < _count; i++) {
            uint8_t o = _order[i];
            int j = i - 1;
            while (j >= 0 && _newer(_names[o], _names[_order[j]])) {
                _order[j + 1] = _order[j];
                j--;
            }
            _order[j + 1] = o;
        }
    }

    // The level of _dir: "/gruppen/Schule/5A/sitzungen" is "Schule/5A",
    // "/sitzungen" the top level.
    void _levelOf(char* out, size_t len) const {
        size_t root = strlen(HubGroups::kRoot);
        const char* end = strrchr(_dir, '/');
        if (strncmp(_dir, HubGroups::kRoot, root) != 0 || _dir[root] != '/' || !end ||
            end <= _dir + root) {
            out[0] = 0;
            return;
        }
        snprintf(out, len, "%.*s", (int)(end - (_dir + root + 1)), _dir + root + 1);
    }
};

}  // namespace display
