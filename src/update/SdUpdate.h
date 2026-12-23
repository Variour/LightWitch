#pragma once
#include <Arduino.h>
#include <Update.h>

#include <memory>
#include <new>

#include "../logging/Logger.h"
#include "../storage/SdCardManager.h"
#include "Updater.h"

// Firmware update from the hub's SD card. Put this build's firmware file in
// the card's root, named like its release asset (Updater::firmwareAssetName(),
// firmware-esp32c5-hub.bin or firmware-esp32s3-hub.bin). The hub installs it
// at boot and, on the S3 hub, when a computer gives the card back (ejects the
// USB drive or USB power goes away).
//
// The file is renamed to <name>.installing first, so a card the hub cannot
// write to is not installed from and every file is tried once: after a good
// install the hub deletes it and restarts, a file that fails becomes
// <name>.failed. Only the firmware; the web interface's filesystem stays.
// Files whose names start with "._" (macOS metadata) are never installed.
namespace sdupdate {

// percent 0-100 while installing, -1 when the install failed.
using ProgressFn = void (*)(int percent);

// Installs and restarts; returns false when there is nothing to install or
// the install failed.
inline bool installFromCard(SdCardManager& sd, ProgressFn progress) {
    const String name = Updater::firmwareAssetName();
    // macOS writes an AppleDouble file "._<name>" next to every file it
    // copies onto a FAT card. It holds Finder metadata, never firmware: the
    // hub takes only the exact name and says so in the log.
    if (sd.exists("._" + name))
        Logger::i("[upd] ._%s on the SD card is macOS metadata, ignored", name.c_str());
    if (!sd.exists(name)) return false;
    if (const char* why = Updater::startBlockReason()) {
        Logger::w("[upd] %s on the SD card waits: %s", name.c_str(), why);
        return false;
    }
    const String work = name + ".installing";
    if (!sd.renameFile(name, work)) {
        Logger::e("[upd] %s on the SD card: card not writable, not installed", name.c_str());
        return false;
    }
    File f = sd.openForRead(work);
    const size_t total = f ? f.size() : 0;
    Logger::i("[upd] installing %s from the SD card (%u bytes)", name.c_str(), (unsigned)total);
    constexpr size_t kChunk = 4096;
    std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[kChunk]);
    bool ok = buf && total > 0 && Update.begin(total, U_FLASH);
    size_t done = 0;
    int shown = -1;
    if (ok && progress) progress(shown = 0);
    while (ok && done < total) {
        size_t n = f.read(buf.get(), min(kChunk, total - done));
        if (n == 0 || Update.write(buf.get(), n) != n) {
            ok = false;
            break;
        }
        done += n;
        int pct = (int)(done * 100 / total);
        if (progress && pct != shown) progress(shown = pct);
    }
    f.close();
    if (ok) {
        ok = Update.end();
    } else if (Update.isRunning()) {
        Update.abort();
    }
    if (!ok) {
        Logger::e("[upd] SD install of %s failed after %u of %u bytes: %s", name.c_str(),
                  (unsigned)done, (unsigned)total, Update.errorString());
        sd.renameFile(work, name + ".failed");
        if (progress) progress(-1);
        return false;
    }
    sd.deleteFile(work);
    Logger::i("[upd] SD install of %s done, restarting", name.c_str());
    delay(300);
    ESP.restart();
    return true;
}

}  // namespace sdupdate
