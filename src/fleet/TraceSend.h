#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "FleetFrames.h"
#include "Trace.h"

// The device's side of fetching its event memory (LightWitch #602): cuts it
// into FleetTrace frames, kTraceGapMs apart so a running round keeps the
// radio, every part twice (a frame that goes to every hub in reach gets no
// ACK). While the device is in an anonymous round, only the entries that such
// a round takes go out (traceKindOpen). Plain C++.
namespace fleet {

static constexpr uint32_t kTraceGapMs = 150;
static constexpr uint8_t kTracePasses = 2;
static constexpr uint32_t kTraceHelpDs = 600;          // with a help mark: the last 60 s (#603)
static constexpr uint32_t kTraceAll = kTraceTimeMask;  // every entry

// The last panic for the crash part, from the device's crash record.
struct TraceCrash {
    bool there = false;
    uint32_t at = 0;  // entry time of the start after it
    uint32_t pc = 0;
    const char* reason = "";
    const uint32_t* bt = nullptr;
    uint8_t depth = 0;
};

class TraceSender {
   public:
    // The entries at most ageDs old go out from now + delay on; mark: the
    // help mark they belong to, 0 = the hub fetched them. While an answer
    // runs, the next one waits (takeQueued()); a second fetch is part of the
    // first.
    // Without an entry a help mark sends nothing.
    void start(const TraceRing& ring, uint32_t ageDs, uint8_t mark, const TraceCrash* crash,
               uint32_t now) {
        if (_left) {
            if (mark)
                _queued = mark;
            else if (_mark)
                _queuedFetch = true;
            return;
        }
        _crash = crash && crash->there && traceAge(ring.now(), crash->at) <= ageDs ? *crash
                                                                                   : TraceCrash{};
        _to = ring.to();
        _from = ring.since(ageDs);
        uint32_t n = _to - _from;
        if (n == 0 && !_crash.there && mark) return;
        _parts =
            (uint8_t)((n + kTracePartEntries - 1) / kTracePartEntries + (_crash.there ? 1 : 0));
        if (_parts == 0) _parts = 1;  // an empty memory answers too
        _id = (uint8_t)(_id % 255 + 1);
        _mark = mark;
        _part = 0;
        _left = kTracePasses;
        _due = now + kTraceGapMs;
    }

    bool busy() const { return _left != 0; }

    // Every loop pass: the frame to send now with its length, 0 = none. mac
    // and number are the caller's to fill in. secret: see TraceRecorder.
    size_t tick(const TraceRing& ring, bool secret, uint32_t now, FleetTraceMsg& m) {
        if (!_left || (int32_t)(now - _due) < 0) return 0;
        memset(&m, 0, sizeof(m));
        m.type = kMsgFleetTrace;
        m.proto = kProto;
        m.id = _id;
        m.mark = _mark;
        m.part = _part;
        m.parts = _parts;
        m.now = ring.now();
        uint8_t entryPart = _part;
        if (_crash.there) {
            if (_part == 0) {
                m.flags = kTraceCrash;
                m.crash.at = _crash.at;
                m.crash.pc = _crash.pc;
                strncpy(m.crash.reason, _crash.reason, sizeof(m.crash.reason) - 1);
                m.count = _crash.depth < kTraceCrashDepth ? _crash.depth : kTraceCrashDepth;
                if (_crash.bt) memcpy(m.crash.bt, _crash.bt, m.count * 4u);
            }
            entryPart--;
        }
        if (!(m.flags & kTraceCrash)) {
            uint32_t i = _from + (uint32_t)entryPart * kTracePartEntries;
            uint32_t end = i + kTracePartEntries < _to ? i + kTracePartEntries : _to;
            // Entries overwritten since start() are gone.
            if (i < ring.from()) i = ring.from();
            for (; i < end; i++)
                if (!secret || traceKindOpen(ring.at(i).kind())) m.e[m.count++] = ring.at(i);
        }
        _due = now + kTraceGapMs;
        if (++_part == _parts) {
            _part = 0;
            _left--;
        }
        return traceFrameLen(m);
    }

    // True when an answer waited for the last one to end: start() it with
    // mark, a help mark or 0 for the whole memory.
    bool takeQueued(uint8_t& mark) {
        if (_left || (!_queued && !_queuedFetch)) return false;
        mark = _queued;
        if (_queued)
            _queued = 0;
        else
            _queuedFetch = false;
        return true;
    }

   private:
    TraceCrash _crash;
    uint32_t _from = 0, _to = 0;
    uint8_t _parts = 0, _part = 0;
    uint8_t _left = 0;  // passes left, 0 = nothing to send
    uint8_t _id = 0, _mark = 0, _queued = 0;
    bool _queuedFetch = false;
    uint32_t _due = 0;
};

}  // namespace fleet
