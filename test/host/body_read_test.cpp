// Host test: the body of a GitHub answer ends after a silence of stallMs
// (update/BodyRead.h), with and without Content-Length.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/body_read_test.cpp -o /tmp/brt
//   /tmp/brt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/update/BodyRead.h"

using upd::BodyRead;

// A connection that delivers its pieces at given times (ms) and closes at
// closeAt (never by default).
struct FakeStream {
    struct Piece {
        uint32_t at;
        std::string data;
    };
    std::vector<Piece> pieces;
    uint32_t closeAt = UINT32_MAX;
    const uint32_t* clock = nullptr;
    size_t next = 0;
    size_t pos = 0;  // within pieces[next]

    int available() const {
        int n = 0;
        for (size_t i = next; i < pieces.size() && pieces[i].at <= *clock; i++)
            n += (int)(pieces[i].data.size() - (i == next ? pos : 0));
        return n;
    }
    int read(uint8_t* buf, size_t len) {
        size_t got = 0;
        while (got < len && next < pieces.size() && pieces[next].at <= *clock) {
            const std::string& d = pieces[next].data;
            size_t take = d.size() - pos;
            if (take > len - got) take = len - got;
            memcpy(buf + got, d.data() + pos, take);
            got += take;
            pos += take;
            if (pos == d.size()) {
                next++;
                pos = 0;
            }
        }
        return (int)got;
    }
    bool connected() const { return *clock < closeAt || available() > 0; }
};

struct Run {
    BodyRead result;
    std::string body;
    uint32_t endedAt;
};

static Run run(FakeStream s, int length, uint32_t stallMs = 30000) {
    uint32_t t = 0;
    s.clock = &t;
    Run r;
    r.result = upd::readBody(
        s, length, [&](const char* d, size_t n) { r.body.append(d, n); }, stallMs,
        [&]() { return t; }, [&]() { t += 10; });
    r.endedAt = t;
    return r;
}

static std::string bytes(size_t n, char c) { return std::string(n, c); }

static void lengthKnown() {
    FakeStream s;
    s.pieces = {{0, bytes(300, 'a')}, {50, bytes(700, 'b')}};
    Run r = run(s, 1000);
    assert(r.result == BodyRead::Done);
    assert(r.body.size() == 1000 && r.body[0] == 'a' && r.body[999] == 'b');
    // Stops at Content-Length, also when more is there.
    s.pieces = {{0, bytes(1200, 'c')}};
    r = run(s, 1000);
    assert(r.result == BodyRead::Done && r.body.size() == 1000);
}

static void silentConnection() {
    // Half the answer, then nothing while the connection stays open.
    FakeStream s;
    s.pieces = {{0, bytes(500, 'a')}};
    Run r = run(s, 1000, 30000);
    assert(r.result == BodyRead::Stalled);
    assert(r.body.size() == 500);
    assert(r.endedAt >= 30000 && r.endedAt <= 30020);
    // Nothing at all.
    s.pieces = {};
    r = run(s, 1000, 30000);
    assert(r.result == BodyRead::Stalled && r.body.empty());
    // Slow pieces less than stallMs apart go through.
    s.pieces = {{0, "ab"}, {20000, "cd"}, {40000, "ef"}};
    r = run(s, 6, 30000);
    assert(r.result == BodyRead::Done && r.body == "abcdef");
}

static void cutOff() {
    FakeStream s;
    s.pieces = {{0, bytes(400, 'a')}};
    s.closeAt = 0;
    Run r = run(s, 1000);
    assert(r.result == BodyRead::Short && r.body.size() == 400);
    assert(r.endedAt < 100);
}

static void lengthUnknown() {
    // HTTP/1.0: the answer ends with the close.
    FakeStream s;
    s.pieces = {{0, bytes(300, 'a')}, {30, bytes(200, 'b')}};
    s.closeAt = 40;
    Run r = run(s, -1);
    assert(r.result == BodyRead::Done && r.body.size() == 500);
    // Without length and without a close: the silence ends it.
    s.closeAt = UINT32_MAX;
    r = run(s, -1, 5000);
    assert(r.result == BodyRead::Stalled && r.body.size() == 500);
}

int main() {
    lengthKnown();
    silentConnection();
    cutOff();
    lengthUnknown();
    printf("body_read_test: ok\n");
    return 0;
}
