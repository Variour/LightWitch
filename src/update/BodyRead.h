#pragma once
#include <stddef.h>
#include <stdint.h>

// Reads the body of an HTTP answer and ends once no byte came for stallMs,
// so a GitHub lookup ends within its tries (owner, 2026-12-09: a fleet update
// leaves "checking" by itself). Use it in place of HTTPClient::getString(),
// which waits for as long as the connection counts as open.
//
// Plain template, no Arduino types: test/host/body_read_test.cpp.
namespace upd {

enum class BodyRead : uint8_t {
    Done,     // `length` bytes, or with length < 0 everything up to the close
    Stalled,  // no byte for stallMs
    Short,    // the connection ended before `length` bytes
};

// stream: available(), read(uint8_t*, size_t), connected().
// sink(const char*, size_t) takes each piece. now() returns ms, wait() pauses
// the loop while no byte is there.
template <class Stream, class Sink, class Clock, class Wait>
BodyRead readBody(Stream& stream, int length, Sink&& sink, uint32_t stallMs, Clock&& now,
                  Wait&& wait) {
    uint8_t buf[256];
    int left = length;
    uint32_t last = now();
    while (left != 0) {
        int n = stream.available();
        if (n > 0) {
            if (left > 0 && n > left) n = left;
            if (n > (int)sizeof(buf)) n = (int)sizeof(buf);
            int got = stream.read(buf, (size_t)n);
            if (got > 0) {
                sink((const char*)buf, (size_t)got);
                if (left > 0) left -= got;
                last = now();
                continue;
            }
        } else if (!stream.connected()) {
            return left < 0 ? BodyRead::Done : BodyRead::Short;
        }
        if (now() - last >= stallMs) return BodyRead::Stalled;
        wait();
    }
    return BodyRead::Done;
}

}  // namespace upd
