#pragma once
#include <stdint.h>
#include <string.h>
#include <strings.h>

// How the hub's SD card is laid out (docs/hub.md "SD card with two parts").
// Pure logic, tested on the host (test/host/card_layout_test.cpp).
//
// A card with two parts carries an MBR with two FAT32 partitions: the public
// one first (type 0x0B or 0x0C) with the catalog, the look, the programs and
// the released results, then the private one, marked as hidden (type 0x1B or
// 0x1C), with the session logs, the technical log and the played lists. The
// hub uses both. A computer at the hub's USB drive gets the public one only.
// Every other card has one part, and the drive shows all of it.
namespace cardlayout {

static constexpr uint32_t kSectorBytes = 512;

struct Part {
    uint32_t start = 0;  // first sector
    uint32_t count = 0;
    uint8_t entry = 0;  // place in the MBR's table, 0-3

    uint32_t end() const { return start + count; }
};

struct Layout {
    bool split = false;
    uint32_t sectors = 0;  // of the whole card
    Part pub, priv;        // set with split
};

inline uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static constexpr uint16_t kTable = 446;  // the MBR's partition table
static constexpr uint8_t kEntryBytes = 16;

inline bool isFat(uint8_t type) {
    return type == 0x01 || type == 0x04 || type == 0x06 || type == 0x0B || type == 0x0C ||
           type == 0x0E;
}
inline bool isHiddenFat32(uint8_t type) { return type == 0x1B || type == 0x1C; }

// Reads the card's first sector. split only for exactly the layout above:
// FatFs mounts the first FAT partition of the table, so nothing with a file
// system may come before the public one.
inline Layout parse(const uint8_t* mbr, uint32_t sectors) {
    Layout l;
    l.sectors = sectors;
    if (mbr[510] != 0x55 || mbr[511] != 0xAA) return l;
    bool pub = false, priv = false;
    for (uint8_t i = 0; i < 4; i++) {
        const uint8_t* e = mbr + kTable + i * kEntryBytes;
        const uint8_t type = e[4];
        if (!type) continue;
        Part p;
        p.start = le32(e + 8);
        p.count = le32(e + 12);
        p.entry = i;
        const bool fits = p.start && p.count && p.start < sectors && p.count <= sectors - p.start;
        if (!fits) return l;
        if (isFat(type) && !pub && !priv) {
            l.pub = p;
            pub = true;
        } else if (isHiddenFat32(type) && pub && !priv) {
            l.priv = p;
            priv = true;
        } else {
            return l;
        }
    }
    l.split = pub && priv && (l.pub.end() <= l.priv.start || l.priv.end() <= l.pub.start);
    return l;
}

// ── The USB drive's view of the card ─────────────────────────────────────────
// Sectors keep their numbers, so the public partition stays where its boot
// sector says it is.

enum class DriveSector : uint8_t { Card, Table, Empty };

inline uint32_t driveSectors(const Layout& l) { return l.split ? l.pub.end() : l.sectors; }

// What the drive answers for sector `lba`: the card's own sector, the
// partition table without the private entry (publicTable), or zeros.
inline DriveSector driveSector(const Layout& l, uint32_t lba) {
    if (!l.split) return lba < l.sectors ? DriveSector::Card : DriveSector::Empty;
    if (lba == 0) return DriveSector::Table;
    return lba >= l.pub.start && lba < l.pub.end() ? DriveSector::Card : DriveSector::Empty;
}

// Leaves only the public partition in the table of `mbr`.
inline void publicTable(const Layout& l, uint8_t* mbr) {
    for (uint8_t i = 0; i < 4; i++)
        if (i != l.pub.entry) memset(mbr + kTable + i * kEntryBytes, 0, kEntryBytes);
}

// ── Which part a path belongs to ─────────────────────────────────────────────

// true: the private part. The session logs of every level (sitzungen), the
// technical log (/technik) and the played lists of a level (gespielt.txt,
// vonvorn.txt). FAT ignores case.
inline bool isPrivate(const char* path) {
    const char* p = path;
    bool first = true;
    while (*p) {
        while (*p == '/') p++;
        const char* end = strchr(p, '/');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        auto is = [p, n](const char* name) {
            return n == strlen(name) && strncasecmp(p, name, n) == 0;
        };
        if (is("sitzungen") || (first && is("technik"))) return true;
        if (!end) return is("gespielt.txt") || is("vonvorn.txt");
        p = end;
        first = false;
    }
    return false;
}

// Creates the folders of `path` up to its last part in `fs` (one part of the
// card).
template <class Fs>
void makeParents(Fs& fs, const char* path) {
    char dir[320];
    if (strlen(path) >= sizeof(dir)) return;
    strcpy(dir, path);
    for (char* p = dir + 1; dir[0] && *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (!fs.exists(dir)) fs.mkdir(dir);
        *p = '/';
    }
}

// The file operations of a card with two parts, each on the part its path
// belongs to. A group's folder can be on both: it moves and goes on both.
template <class Fs>
struct Split {
    Fs& pub;
    Fs& priv;

    Fs& at(const char* path) { return isPrivate(path) ? priv : pub; }

    bool exists(const char* path) { return at(path).exists(path); }
    bool remove(const char* path) { return at(path).remove(path); }

    // Folders of the public part are missing on the private one until a log
    // or a list needs them.
    void ready(const char* path) {
        if (isPrivate(path)) makeParents(priv, path);
    }
    bool mkdir(const char* path) {
        ready(path);
        return at(path).mkdir(path);
    }

    bool rename(const char* from, const char* to) {
        if (isPrivate(from) != isPrivate(to)) return false;
        if (isPrivate(from)) {
            ready(to);
            return priv.rename(from, to);
        }
        if (!pub.rename(from, to)) return false;
        if (!priv.exists(from)) return true;
        makeParents(priv, to);
        if (priv.rename(from, to)) return true;
        pub.rename(to, from);
        return false;
    }

    // Private first: what is left there keeps the folder.
    bool rmdir(const char* path) {
        if (isPrivate(path)) return priv.rmdir(path);
        if (priv.exists(path) && !priv.rmdir(path)) return false;
        return pub.rmdir(path);
    }
};

}  // namespace cardlayout
