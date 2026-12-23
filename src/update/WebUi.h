#pragma once
#include <string.h>

#include "Version.h"

// Whether the filesystem (littlefs.bin, the web interface) of this firmware
// is still to come. The image carries the version it was built with in the
// file /version (.github/workflows/firmware.yml). Plain C++ for the host
// tests.
namespace upd {

// fw: this firmware's version. fs: the text of /version, "" without the file.
// page: the web interface's page is there. An image without the file is one
// from before it existed and counts as complete.
inline bool webUiMissing(const char* fw, const char* fs, bool page) {
    fwver::Version v;
    if (!fwver::parse(fw, v)) return false;
    const fwver::Channel c = fwver::channelOf(v);
    if (c != fwver::Channel::Release && c != fwver::Channel::Pr) return false;
    if (!fs[0]) return !page;
    const size_t n = strcspn(fs, " \r\n");
    return n != strlen(fw) || strncmp(fs, fw, n) != 0;
}

}  // namespace upd
