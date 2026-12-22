#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace display {

// Zurücksetzen (owner, 2026-12-12): three levels of deleting on the hub, each
// with the ones before it.
enum class HubReset : uint8_t {
    None = 0,
    Results = 1,  // session logs of every level, technical log, released results
    Groups = 2,   // also every group with its questions, and what was played
    Factory = 3   // also what the hub itself learned (main.cpp)
};

// What Zurücksetzen would delete, for its sheet.
struct HubStock {
    uint16_t sessions = 0;
    uint16_t released = 0;
    uint16_t techDays = 0;
    uint16_t groups = 0;
    char oldest[11] = "";  // date of the oldest session, "2026-10-03", "" = none has one
};

// Where the hub keeps its files on the SD card (docs/hub.md "SD card"), in
// one place for the session log, the quiz, Protokoll and Zurücksetzen. Which
// part of a card with two parts holds a file: src/storage/CardLayout.h.
// `Fs` is fs::FS, a stand-in in the host tests.
namespace store {

static constexpr const char* kGroups = "/gruppen";
static constexpr const char* kSessions = "sitzungen";  // in the level's folder
static constexpr const char* kTech = "/technik";
static constexpr const char* kReleased = "/ergebnisse";
static constexpr const char* kDiagnosis = "/diagnose.txt";  // Diagnose speichern (HubDiag.h)
static constexpr const char* kLog = "protokoll.csv";        // in the session's folder
static constexpr const char* kPlayed = "gespielt.txt";  // in the session's and the level's folder
static constexpr const char* kFreed = "vonvorn.txt";    // in the level's folder
static constexpr uint8_t kPlayedLine = 9;               // "%08lx\n"

// A file of session `name`; sessions: the level's folder of sessions
// ("/gruppen/Schule/sitzungen").
inline void sessionFile(const char* sessions, const char* name, const char* file, char* out,
                        size_t len) {
    snprintf(out, len, "%s/%s/%s", sessions, name, file);
}

// The released table of session `name`, or its folder without a file.
inline void releasedPath(const char* name, char* out, size_t len, bool file = true) {
    snprintf(out, len, "%s/%s%s%s", kReleased, name, file ? "/" : "", file ? kLog : "");
}

inline const char* leaf(const char* path) {
    const char* s = strrchr(path, '/');
    return s ? s + 1 : path;
}

// Copies `from` to `to`; append: behind what `to` holds. true also without a
// file `from` when it is not needed.
template <class Fs>
bool copy(Fs& src, const char* from, Fs& dst, const char* to, bool append) {
    auto in = src.open(from, "r");
    if (!in || in.isDirectory()) return false;
    auto out = dst.open(to, append ? "a" : "w");
    if (!out) return false;
    uint8_t buf[256];
    bool ok = true;
    for (size_t left = in.size(); ok && left;) {
        const size_t n = in.read(buf, left < sizeof(buf) ? left : sizeof(buf));
        ok = n > 0 && n <= sizeof(buf) && out.write(buf, n) == n;
        left -= ok ? n : 0;
    }
    in.close();
    out.close();
    return ok;
}

}  // namespace store
}  // namespace display
