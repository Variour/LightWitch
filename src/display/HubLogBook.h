#pragma once
#include <Arduino.h>
#include <FS.h>
#include <time.h>

#include "../logging/Logger.h"
#include "../timesync/TimeSync.h"
#include "HubLogRows.h"
#include "HubRounds.h"

namespace display {

// protokoll.csv read back from the card (#589): the rounds of a saved session
// for Protokoll, and the row a correction appends, in the running session
// (HubLog) as after it. Made with makeLarge (PSRAM); runs in the loop.
class HubLogBook {
   public:
    static constexpr uint8_t kMax = 64;

    enum class Done : uint8_t {
        Written,
        No,      // the file has no such round, or nothing changes
        Failed,  // the card did not take it
    };

    // ── The saved session opened in Protokoll ────────────────────────────────
    // Reads the rounds of the session i of listing serial (HubSessions); of a
    // longer one the last kMax.
    void open(fs::FS& fs, const char* path, uint8_t serial, uint8_t i) {
        strlcpy(_path, path, sizeof(_path));
        _serial = serial;
        _at = i;
        _read(fs);
    }
    void close() {
        _at = -1;
        _count = 0;
        _gen++;
    }
    int16_t at() const { return _at; }
    uint8_t serial() const { return _serial; }
    const PastRound* rounds() const { return _r; }
    uint8_t count() const { return _count; }
    bool more() const { return _more; }
    uint16_t gen() const { return _gen; }

    bool correct(fs::FS& fs, uint16_t i, uint8_t rights) {
        LogFix f{LogFix::What::Right, rights, "", "", ""};
        return _saved(fs, i, f);
    }
    bool strike(fs::FS& fs, uint16_t i, bool on) {
        LogFix f{on ? LogFix::What::Strike : LogFix::What::Unstrike, 0, "", "", ""};
        return _saved(fs, i, f);
    }

    // Appends the correction of round no to the file at path.
    Done fix(fs::FS& fs, const char* path, uint16_t no, const LogFix& f) {
        File in = fs.open(path, FILE_READ);
        if (!in) return Done::Failed;
        bool found = false;
        _start();
        while (_line(in)) {
            // The number alone tells the row: keep the line as it is.
            strlcpy(_out, _in, sizeof(_out));
            if (!_row.parse(_out) || _row.no() != no) continue;
            strlcpy(_last, _in, sizeof(_last));
            found = true;
        }
        in.close();
        if (!found || !_row.parse(_last)) return Done::No;
        const size_t len = logFixRow(_row, f, _tmp, sizeof(_tmp), _out, sizeof(_out));
        if (!len) return Done::No;
        File out = fs.open(path, FILE_APPEND);
        if (!out) return Done::Failed;
        const size_t wrote = out.write((const uint8_t*)_out, len);
        out.close();
        if (wrote != len) return Done::Failed;
        Logger::i("[log] %s: round %u, %s", path, no, _row.get(LogCol::Entry));
        return Done::Written;
    }

   private:
    static constexpr size_t kLine = 2400;  // HubLog's rows

    PastRound _r[kMax] = {};
    uint8_t _count = 0;
    bool _more = false;
    uint16_t _gen = 0;
    int16_t _at = -1;
    uint8_t _serial = 0;
    char _path[256] = "";
    LogRow _row;
    char _in[kLine] = {}, _last[kLine] = {}, _out[kLine + 256] = {};
    char _tmp[400] = {};
    uint8_t _buf[512] = {};
    size_t _bufLen = 0, _bufAt = 0;

    void _start() { _bufLen = _bufAt = 0; }

    // The next line of f in _in, without its line break; false at the end.
    bool _line(File& f) {
        size_t n = 0;
        bool any = false;
        for (;;) {
            if (_bufAt == _bufLen) {
                _bufLen = f.read(_buf, sizeof(_buf));
                _bufAt = 0;
                if (!_bufLen || _bufLen > sizeof(_buf)) {
                    _bufLen = 0;
                    break;
                }
            }
            any = true;
            const char c = (char)_buf[_bufAt++];
            if (c == '\n') break;
            if (c != '\r' && n + 1 < sizeof(_in)) _in[n++] = c;
        }
        _in[n] = 0;
        return any;
    }

    void _read(fs::FS& fs) {
        _count = 0;
        _more = false;
        _gen++;
        File f = fs.open(_path, FILE_READ);
        if (!f) return;
        _start();
        while (_line(f)) {
            if (!_row.parse(_in)) continue;
            const uint16_t no = _row.no();
            // A later row of a round comes soon after it, or much later as a
            // correction.
            uint8_t i = _count;
            while (i > 0 && _r[i - 1].no != no) i--;
            if (i == 0) {
                if (_count == kMax) {
                    memmove(_r, _r + 1, sizeof(PastRound) * (kMax - 1));
                    _count--;
                    _more = true;
                }
                _r[_count] = {};
                i = ++_count;
            }
            roundFromRow(_row, _r[i - 1]);
        }
        f.close();
    }

    bool _saved(fs::FS& fs, uint16_t i, LogFix& f) {
        if (_at < 0 || i >= _count) return false;
        // After the session: the day with the time.
        char when[24] = "nach der Sitzung";
        struct tm t;
        if (TimeSync::getLocalTime(t)) strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &t);
        f.changed = when;
        f.source = "hub";
        const Done d = fix(fs, _path, _r[i].no, f);
        if (d == Done::Failed) Logger::w("[log] %s not writable", _path);
        if (d == Done::Written) _read(fs);
        return d == Done::Written;
    }
};

}  // namespace display
