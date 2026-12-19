#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>

#include <atomic>
#include <vector>

#include "../config/Config.h"
#include "../logging/Logger.h"
#include "../scenes/SceneManager.h"
#include "../sound/PlaylistManager.h"
#include "../version.h"
#include "BodyRead.h"
#include "Version.h"

// GitHub API-based OTA updater.
//
// Checks the latest release in the configured repo, then flashes firmware
// and filesystem images if a newer version is available. A PAT is optional
// (Config::githubToken) — requests are sent unauthenticated if it's empty,
// which works fine against a public repo but is subject to GitHub's lower
// per-IP rate limit for unauthenticated API calls (60 per hour, shared by
// every device behind the same router). Without a PAT the files therefore
// come from the release's public download URLs, which do not count, so an
// update costs one API call per device. If Config::prOtaEnabled
// is set and Config::prTrack names a PR
// (see applyPrAsync), the same check/apply flow instead follows that PR's
// prerelease (tag "pr-<n>") so a device already running a PR build keeps
// picking up newer pushes to that PR through the ordinary "Check"/"Install
// update" UI, without needing to reopen the PR picker each time.
//
// Every GitHub request gets kGetAttempts tries while the connection fails,
// GitHub answers 5xx or a lookup's answer stops for kStallMs. A download
// that breaks off goes on where it broke off (Range), until kGetAttempts
// tries in a row bring no new bytes. Each failed try is logged with the
// HTTPClient and TLS error and the free internal RAM. Before a retry, and
// before a fleet update's first request, WiFi has to be up for
// kWifiSettleMs (_waitForWifi()). main.cpp puts mbedTLS's memory in PSRAM
// where the board has it.

class Updater {
   public:
    enum class State { Idle, Checking, Downloading, Error, Done };
    enum class PrListState { Idle, Loading, Done, Error };
    // What an update that ended in State::Error failed at: the release
    // lookup, a release without this build's file, or the download.
    enum class Fail : uint8_t { None, Lookup, NoFile, Download };

    struct Status {
        State state = State::Idle;
        String currentVersion = FW_VERSION;
        String latestVersion;
        bool hasUpdate = false;
        int progress = 0;  // 0-100
        const char* error = nullptr;
        Fail fail = Fail::None;
    };

    struct PrBuild {
        int number = 0;
        String title;
        String tag;
    };

    struct PrListStatus {
        PrListState state = PrListState::Idle;
        std::vector<PrBuild> builds;
        const char* error = nullptr;
    };

    static Status& status() { return _status; }
    static PrListStatus& prListStatus() { return _prListStatus; }

    // Returns why an update must not start now, or nullptr; applyAsync() and
    // applyPrAsync() end in State::Error with that reason (see main.cpp).
    using StartGuard = const char* (*)();
    static void setStartGuard(StartGuard guard) { _startGuard = guard; }

    // This build's firmware file: the release asset name the CI gives it
    // (firmware-<env>.bin, .github/workflows/firmware.yml), also the file
    // the hub installs from its SD card (src/update/SdUpdate.h). The hubs
    // share their chip with a buzzer build and get their own file.
    static const char* firmwareAssetName() {
#if defined(BOARD_HUB_C5_LCD35)
        return "firmware-esp32c5-hub.bin";
#elif defined(BOARD_HUB_S3_LCD35)
        return "firmware-esp32s3-hub.bin";
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
        return "firmware-esp32c3.bin";
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
        return "firmware-esp32s3.bin";
#elif defined(CONFIG_IDF_TARGET_ESP32C5)
        return "firmware-esp32c5.bin";
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
        return "firmware-esp32c6.bin";
#else
        return "firmware-esp32dev.bin";
#endif
    }

    // Why an update must not start now (low battery, see main.cpp), or nullptr.
    static const char* startBlockReason() { return _startGuard ? _startGuard() : nullptr; }

    // True for the board families CI publishes PR prerelease builds for
    // (esp32dev, esp32s3, esp32c5, esp32c6 and both hubs — see
    // .github/workflows/firmware.yml).
    // esp32c3 PR builds are only checked, not published, so it stays excluded.
    static constexpr bool supportsPrOta() {
#if defined(CONFIG_IDF_TARGET_ESP32C3)
        return false;
#else
        return true;
#endif
    }

    // Non-blocking check: spawns a task. Safe to call from web handler.
    static void checkAsync() {
        if (_status.state == State::Checking || _status.state == State::Downloading) return;
        if (WiFi.status() != WL_CONNECTED) {
            _status = Status{};
            _status.state = State::Error;
            _status.error = "not connected to WiFi";
            return;
        }
        _status = Status{};
        _status.state = State::Checking;
        if (!_spawn<_checkRun>("fw_check")) _noTask();
    }

    // Non-blocking update: spawns a task. Safe to call from web handler.
    // Installs whatever the last successful lookup found — the latest
    // tagged release, the tracked PR's latest build if Config::prTrack
    // is set (see class comment), or the build a fleet update looked up.
    static void applyAsync() {
        if (_status.state == State::Downloading) return;
        if (!_status.hasUpdate) return;
        if (WiFi.status() != WL_CONNECTED) {
            _status.state = State::Error;
            _status.error = "not connected to WiFi";
            return;
        }
        if (const char* why = _startGuard ? _startGuard() : nullptr) {
            _status.state = State::Error;
            _status.error = why;
            return;
        }
        _status.state = State::Downloading;
        _status.progress = 0;
        if (!_spawn<_applyRun>("fw_apply")) _noTask();
    }

    // Trigger: applies immediately if update already known, otherwise checks first
    // and auto-applies once the check completes. Safe to call from web/mesh handler.
    static void triggerAsync() {
        if (_status.state == State::Downloading) return;
        if (WiFi.status() != WL_CONNECTED) {
            _status.state = State::Error;
            _status.error = "not connected to WiFi";
            return;
        }
        if (_status.hasUpdate) {
            applyAsync();
        } else {
            _triggerPending = true;
            if (_status.state != State::Checking) checkAsync();
        }
    }

    // Non-blocking: lists open PRs that currently have a published firmware
    // prerelease (tag "pr-<n>"). Only ever runs when explicitly requested —
    // gated on Config::prOtaEnabled so it costs nothing unless the user has
    // both opted in to the feature and pressed "Load open PRs".
    static void listPrBuildsAsync() {
        if (!Config::get().prOtaEnabled) {
            _prListStatus.state = PrListState::Error;
            _prListStatus.error = "PR installs are disabled";
            return;
        }
        if (_prListStatus.state == PrListState::Loading) return;
        if (WiFi.status() != WL_CONNECTED) {
            _prListStatus.state = PrListState::Error;
            _prListStatus.error = "not connected to WiFi";
            return;
        }
        _prListStatus.state = PrListState::Loading;
        _prListStatus.error = nullptr;
        if (!_spawn<_listPrBuildsRun>("fw_prlist")) {
            _prListStatus.state = PrListState::Error;
            _prListStatus.error = kNoTaskError;
        }
    }

    // Non-blocking: installs a specific build directly (no hasUpdate gate —
    // this is an explicit "install this" action, not a check-then-apply).
    // tag == "" installs the latest tagged release and clears the PR track;
    // tag == "pr-<n>" installs that PR's current build and starts tracking
    // it, so the ordinary check/apply flow follows it from then on. Gated
    // on Config::prOtaEnabled, same as listPrBuildsAsync().
    static void applyPrAsync(const String& tag) {
        if (!Config::get().prOtaEnabled) {
            _status.state = State::Error;
            _status.error = "PR installs are disabled";
            return;
        }
        if (_status.state == State::Downloading) return;
        if (WiFi.status() != WL_CONNECTED) {
            _status.state = State::Error;
            _status.error = "not connected to WiFi";
            return;
        }
        if (const char* why = _startGuard ? _startGuard() : nullptr) {
            _status.state = State::Error;
            _status.error = why;
            return;
        }
        _pendingTag = tag;
        _status = Status{};
        _status.state = State::Downloading;
        _status.progress = 0;
        if (!_spawn<_applyPrRun>("fw_applypr")) _noTask();
    }

    // Fleet "update all" (src/fleet/): installs the latest release (tag "")
    // or one PR build (tag "pr-<n>") unless this device runs it already, and
    // ends Idle then. An explicit operator command naming its source, so it
    // does not need Config::prOtaEnabled; the start guard (battery) applies.
    // Checking while it looks up the release, Downloading once it flashes.
    // onlyNewer (auto-update, Buzzerboard builds): the latest release only
    // when it is newer than this firmware and has the same major version;
    // otherwise it ends Idle.
    static void installSourceAsync(const String& tag, bool onlyNewer = false) {
        if (_status.state == State::Checking || _status.state == State::Downloading) return;
        _status = Status{};
        if (WiFi.status() != WL_CONNECTED) {
            _status.state = State::Error;
            _status.error = "not connected to WiFi";
            return;
        }
        if (const char* why = _startGuard ? _startGuard() : nullptr) {
            _status.state = State::Error;
            _status.error = why;
            return;
        }
        _pendingTag = tag;
        _pendingOnlyNewer = onlyNewer && tag.isEmpty();
        _status.state = State::Checking;
        if (!_spawn<_installSourceRun>("fw_source")) _noTask();
    }

   private:
    static Status _status;
    static PrListStatus _prListStatus;
    static std::atomic<bool> _triggerPending;
    static String _pendingTag;
    static bool _pendingOnlyNewer;
    static StartGuard _startGuard;

    static constexpr const char* kNoTaskError = "no memory for the update task";

    // Runs Run() on its own task; false if there is no memory for the task.
    template <void (*Run)()>
    static bool _spawn(const char* name) {
        if (xTaskCreate(_task<Run>, name, kTaskStack, nullptr, 1, nullptr) == pdPASS) return true;
        char ram[112];
        _ramText(ram, sizeof(ram));
        Logger::e("[upd] no memory for task %s (%s)", name, ram);
        return false;
    }

    // Run() returns before the task ends, so its locals are destroyed.
    template <void (*Run)()>
    static void _task(void*) {
        Run();
        vTaskDelete(nullptr);
    }

    static void _noTask() {
        _triggerPending = false;
        _status.state = State::Error;
        _status.error = kNoTaskError;
    }

    // Opens a GET request and returns the HTTP status code, or an HTTPClient
    // error (< 0) once kGetAttempts tries have failed to connect or got a
    // 5xx. Against the GitHub API (api = true) it authenticates with the
    // configured PAT if one is set, otherwise sends the request
    // unauthenticated (fine for a public repo, just a lower rate limit). A
    // release download URL (api = false) goes out without either. from > 0
    // asks for the file from that byte on (Range). label names the request
    // in the log. With `body`, a 200 answer is read into it (HTTP/1.0, so it
    // ends at Content-Length or the close); a body that stops for kStallMs or
    // ends early counts as a failed try (HTTPC_ERROR_READ_TIMEOUT).
    // tls/http are owned by the caller and must stay alive while the response body/stream is read.
    static int _httpGet(WiFiClientSecure& tls, HTTPClient& http, const String& url,
                        const char* accept, const char* label, bool api = true, int from = 0,
                        String* body = nullptr) {
        // The built-in bundle is src/update/CaBundle.S (certifi roots, see
        // scripts/gen_ca_bundle.py).
        tls.useBuiltinCACertBundle();
        tls.setHandshakeTimeout(kHandshakeS);
        for (uint8_t attempt = 1;; attempt++) {
            http.useHTTP10(body != nullptr);
            http.begin(tls, url);
            if (api && strlen(Config::get().githubToken) > 0) {
                http.addHeader("Authorization", String("Bearer ") + Config::get().githubToken);
            }
            http.addHeader("Accept", accept);
            if (api) http.addHeader("X-GitHub-Api-Version", "2022-11-28");
            if (from > 0) http.addHeader("Range", String("bytes=") + from + "-");
            http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
            http.setTimeout(15000);
            int code = http.GET();
            if (code > 0 && code < 500) {
                if (code != HTTP_CODE_OK || !body || _readBody(http, *body, label)) return code;
                code = HTTPC_ERROR_READ_TIMEOUT;
            }
            char tlsText[64] = "";
            int tlsErr = tls.lastError(tlsText, sizeof(tlsText));
            char ram[112];
            _ramText(ram, sizeof(ram));
            Logger::w("[upd] %s, try %u/%u: %d %s, TLS %s0x%04x %s, %s", label, attempt,
                      kGetAttempts, code, code < 0 ? HTTPClient::errorToString(code).c_str() : "",
                      tlsErr < 0 ? "-" : "", (unsigned)abs(tlsErr), tlsText, ram);
            if (attempt >= kGetAttempts) return code;
            http.end();
            delay(kGetRetryMs);
            _waitForWifi();
        }
    }

    // Free internal RAM and the part of it DMA reaches (TLS's AES runs over
    // DMA), each with its largest block, and the least DMA RAM free since boot.
    static void _ramText(char* buf, size_t len) {
        const uint32_t dma = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA;
        snprintf(buf, len, "internal RAM %u free, %u block, DMA %u free, %u block, %u least",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(dma),
                 (unsigned)heap_caps_get_largest_free_block(dma),
                 (unsigned)heap_caps_get_minimum_free_size(dma));
    }

    // The body of a 200 answer into `out`: false once it stops for kStallMs or
    // ends before Content-Length.
    static bool _readBody(HTTPClient& http, String& out, const char* label) {
        out = String();
        WiFiClient* stream = http.getStreamPtr();
        if (!stream) return false;
        int length = http.getSize();
        if (length > 0) out.reserve(length);
        upd::BodyRead r = upd::readBody(
            *stream, length, [&out](const char* d, size_t n) { out.concat(d, n); }, kStallMs,
            []() { return (uint32_t)millis(); }, []() { delay(10); });
        if (r == upd::BodyRead::Done) return true;
        Logger::w("[upd] %s: answer %s after %u of %d bytes", label,
                  r == upd::BodyRead::Stalled ? "stalled" : "cut off", (unsigned)out.length(),
                  length);
        return false;
    }

    // Returns once WiFi has been connected for kWifiSettleMs, or after
    // kWifiWaitMs; while it is down, asks the driver every kWifiKickMs to
    // connect again (the same network). True if connected at the end.
    static bool _waitForWifi() {
        uint32_t start = millis();
        uint32_t lastKick = start;
        uint32_t upSince = start;
        bool up = false;
        while (millis() - start < kWifiWaitMs) {
            uint32_t now = millis();
            if (WiFi.status() == WL_CONNECTED) {
                if (!up) upSince = now;
                up = true;
                if (now - upSince >= kWifiSettleMs) return true;
            } else {
                up = false;
                if (now - lastKick >= kWifiKickMs) {
                    lastKick = now;
                    Logger::w("[upd] WiFi down, connecting again");
                    WiFi.reconnect();
                }
            }
            delay(100);
        }
        Logger::w("[upd] WiFi %s after %lu s", up ? "not settled" : "still down",
                  (unsigned long)(kWifiWaitMs / 1000));
        return WiFi.status() == WL_CONNECTED;
    }

    // A request of the update failed with `code` from _httpGet(): the error
    // the web UI shows, and what the fleet status reports (Status::fail).
    static void _getFailed(const char* what, int code, WiFiClientSecure& tls, Fail fail) {
        char tlsText[64];
        int tlsErr = tls.lastError(tlsText, sizeof(tlsText));
        if (code > 0)
            snprintf(_errorBuf, sizeof(_errorBuf), "%s: HTTP %d", what, code);
        else if (tlsErr < -1)  // -1: no connection (DNS, socket)
            snprintf(_errorBuf, sizeof(_errorBuf), "%s: TLS -0x%04x", what, (unsigned)-tlsErr);
        else
            snprintf(_errorBuf, sizeof(_errorBuf), "%s: %s", what,
                     HTTPClient::errorToString(code).c_str());
        _status.error = _errorBuf;
        _status.fail = fail;
    }

    // Fetches release metadata for `tag` ("" = /releases/latest, else
    // /releases/tags/<tag>). On success fills _firmwareAssetId/_fsAssetId
    // and outTagName, and returns true. Does not touch _status.hasUpdate/
    // latestVersion — callers interpret the result themselves, since a
    // normal release and a PR prerelease need different comparison logic
    // (see _checkForUpdate).
    static bool _fetchRelease(const String& tag, String& outTagName) {
        auto& c = Config::get();
        String url = "https://api.github.com/repos/";
        url += c.githubRepo;
        url += tag.isEmpty() ? "/releases/latest" : ("/releases/tags/" + tag);

        char ram[112];
        _ramText(ram, sizeof(ram));
        Logger::i("[upd] release lookup: %s (%s)", tag.isEmpty() ? "latest" : tag.c_str(), ram);
        WiFiClientSecure tls;
        HTTPClient http;
        String body;
        int code = _httpGet(tls, http, url, "application/vnd.github+json", "release lookup", true,
                            0, &body);
        if (code != 200) {
            Logger::e("[upd] releases API returned %d", code);
            _getFailed("GitHub lookup", code, tls, Fail::Lookup);
            http.end();
            return false;
        }
        http.end();

        // Keep only what is read below: a PR release lists many files.
        JsonDocument filter;
        filter["tag_name"] = true;
        filter["assets"][0]["name"] = true;
        filter["assets"][0]["id"] = true;
        JsonDocument doc;
        DeserializationError err =
            deserializeJson(doc, body, DeserializationOption::Filter(filter));
        if (err) {
            Logger::e("[upd] JSON parse error: %s", err.c_str());
            snprintf(_errorBuf, sizeof(_errorBuf), "JSON parse error: %s", err.c_str());
            _status.error = _errorBuf;
            _status.fail = Fail::Lookup;
            return false;
        }

        const char* tagName = doc["tag_name"] | "";
        if (!tagName[0]) {
            _status.error = "no tag_name in release";
            _status.fail = Fail::Lookup;
            return false;
        }
        outTagName = tagName;

        // Find asset IDs for firmware and filesystem
        _firmwareAssetId = 0;
        _fsAssetId = 0;
        _assetTag = tag;
        for (JsonVariant asset : doc["assets"].as<JsonArray>()) {
            const char* name = asset["name"] | "";
            uint32_t id = asset["id"] | (uint32_t)0;
            if (!_firmwareAssetId && _isFirmwareAsset(name)) _firmwareAssetId = id;
            if (!_fsAssetId && strcmp(name, kFsAssetName) == 0) _fsAssetId = id;
        }

        return true;
    }

    // Used by the normal check/apply/trigger flow. Follows Config::prTrack
    // (the currently-tracked PR) when prOtaEnabled is on and a track is
    // set, otherwise behaves exactly as before: compares against the
    // latest tagged release.
    // Whether a release version is newer than this firmware (semantic
    // versions, src/update/Version.h); text that does not parse counts as
    // newer when it differs.
    static bool _newer(const String& version) {
        fwver::Version own, other;
        if (fwver::parse(FW_VERSION, own) && fwver::parse(version.c_str(), other))
            return fwver::compare(other, own) > 0;
        return version != FW_VERSION;
    }

    static bool _checkForUpdate() {
        auto& c = Config::get();
        bool tracking = c.prOtaEnabled && strlen(c.prTrack) > 0;
        String tag = tracking ? String(c.prTrack) : String();
        String tagName;
        if (!_fetchRelease(tag, tagName)) return false;

        if (!tracking) {
            // Strip leading 'v'
            _status.latestVersion = (tagName[0] == 'v') ? tagName.substring(1) : tagName;
            // Only with this build's firmware in the release: a release
            // without it is not for this device.
            _status.hasUpdate = _newer(_status.latestVersion) && _firmwareAssetId != 0;
            if (_newer(_status.latestVersion) && !_firmwareAssetId)
                Logger::w("[upd] release %s has no %s", tagName.c_str(), firmwareAssetName());
        } else {
            // Prerelease tags are stable ("pr-<n>") across pushes to the
            // same PR, so the tag itself can't signal "is there a newer
            // build" — compare the firmware asset's id instead, which
            // changes every time CI republishes the release.
            _status.latestVersion = tag;
            _status.hasUpdate = _firmwareAssetId != 0 && _firmwareAssetId != c.prTrackAssetId;
        }

        Logger::i("[upd] current=%s latest=%s hasUpdate=%d", FW_VERSION,
                  _status.latestVersion.c_str(), _status.hasUpdate);

        if (_status.hasUpdate && !tracking && !_fsAssetId)
            Logger::w("[upd] no littlefs asset found in release");

        return true;
    }

    // Returns true if the asset name matches this device's firmware binary.
    static bool _isFirmwareAsset(const char* name) {
        return strcmp(name, firmwareAssetName()) == 0;
    }

    // A file on its way into the Update library. The Update session stays
    // open across tries, so a try after a break asks for the rest.
    struct Partial {
        bool open = false;  // Update.begin() succeeded
        int total = -1;     // file size, -1 while unknown
        int written = 0;
    };

    // Download a release asset and feed it to the Update library. With a PAT
    // through the API by ID (also works for a private repo), otherwise as
    // file `name` of release `tag` ("" = the latest release) from the
    // public download URL (see class comment). type is U_FLASH or U_SPIFFS.
    // Only a complete file is installed. A try that stalls for kStallMs or
    // ends short of the file's size, and a failed request once bytes have
    // arrived, set broke and keep what arrived in part; the next try asks
    // for the rest and starts over if the server sends the whole file.
    static bool _downloadAndFlash(uint32_t assetId, const String& tag, const char* name, int type,
                                  const char* label, Partial& part, bool& broke) {
        broke = false;
        auto& c = Config::get();
        bool api = strlen(c.githubToken) > 0;
        String url = api ? "https://api.github.com/repos/" : "https://github.com/";
        url += c.githubRepo;
        if (api) {
            url += "/releases/assets/";
            url += assetId;
        } else if (tag.isEmpty()) {
            url += "/releases/latest/download/";
            url += name;
        } else {
            url += "/releases/download/";
            url += tag;
            url += "/";
            url += name;
        }

        WiFiClientSecure tls;
        HTTPClient http;
        static const char* kRangeHeader[] = {"Content-Range"};
        http.collectHeaders(kRangeHeader, 1);
        int from = part.open ? part.written : 0;
        int code = _httpGet(tls, http, url, "application/octet-stream", label, api, from);
        bool rest = from > 0 && code == 206 &&
                    _rangeStart(http.header("Content-Range"), part.total) == from;
        if (!rest && code != 200) {
            Logger::e("[upd] %s GET returned %d", label, code);
            _getFailed("download", code, tls, Fail::Download);
            http.end();
            broke = part.open;  // a download under way tries again
            return false;
        }

        if (rest) {
            Logger::i("[upd] %s: going on at %d of %d bytes", label, from, part.total);
        } else {
            if (part.open) {
                Logger::w("[upd] %s: whole file again, starting over", label);
                Update.abort();
                part = Partial{};
                _status.progress = 0;
            }
            int total = http.getSize();
            Logger::i("[upd] flashing %s: %d bytes", label, total);
            if (!Update.begin(total > 0 ? total : UPDATE_SIZE_UNKNOWN, type)) {
                Logger::e("[upd] Update.begin failed: %s", Update.errorString());
                _status.error = "Update.begin failed";
                _status.fail = Fail::Download;
                http.end();
                return false;
            }
            part.open = true;
            part.total = total;
        }

        WiFiClient* stream = http.getStreamPtr();
        uint8_t buf[512];
        int total = part.total;
        uint32_t lastDataMs = millis();

        while (http.connected() && (total < 0 || part.written < total)) {
            int avail = stream->available();
            if (!avail) {
                if (millis() - lastDataMs > kStallMs) {
                    Logger::e("[upd] %s download stalled at %d bytes", label, part.written);
                    broke = true;
                    _status.error = "download stalled";
                    _status.fail = Fail::Download;
                    http.end();
                    return false;
                }
                delay(1);
                continue;
            }
            int chunk = stream->readBytes(buf, min((int)sizeof(buf), avail));
            if (chunk <= 0) break;
            if (Update.write(buf, chunk) != (size_t)chunk) {
                Logger::e("[upd] Update.write mismatch at %d", part.written);
                _status.error = "flash write error";
                _status.fail = Fail::Download;
                http.end();
                return false;
            }
            part.written += chunk;
            lastDataMs = millis();
            if (total > 0) _status.progress = part.written * 100 / total;
        }
        http.end();

        if (total > 0 && part.written != total) {
            char ram[112];
            _ramText(ram, sizeof(ram));
            Logger::e("[upd] %s download incomplete: %d of %d bytes (%s)", label, part.written,
                      total, ram);
            broke = true;
            _status.error = "download incomplete";
            _status.fail = Fail::Download;
            return false;
        }
        // Without a Content-Length the end of the stream is the end of the file.
        part.open = false;
        if (!Update.end(total <= 0)) {
            Logger::e("[upd] Update.end failed: %s", Update.errorString());
            _status.error = "Update.end failed";
            _status.fail = Fail::Download;
            return false;
        }

        Logger::i("[upd] %s flash OK (%d bytes)", label, part.written);
        return true;
    }

    // Start of a "bytes <start>-<end>/<size>" range that runs to the end of
    // a file of `total` bytes, otherwise -1.
    static int _rangeStart(const String& range, int total) {
        long start, end, size;
        if (total <= 0 || sscanf(range.c_str(), "bytes %ld-%ld/%ld", &start, &end, &size) != 3)
            return -1;
        if (size != total || end != total - 1) return -1;
        return (int)start;
    }

    static void _checkRun() {
        bool ok = _checkForUpdate();
        if (!ok && !_status.error) _status.error = "check failed";
        _status.state = ok ? State::Idle : State::Error;
        if (_triggerPending && _status.hasUpdate) {
            _triggerPending = false;
            applyAsync();
        } else {
            _triggerPending = false;
        }
    }

    // Read all scene files from LittleFS into memory before the FS image overwrites them.
    static std::vector<String> _backupScenes() {
        std::vector<String> result;
        File dir = LittleFS.open("/sc");
        if (!dir || !dir.isDirectory()) {
            dir.close();
            return result;
        }
        File f = dir.openNextFile();
        while (f) {
            if (!f.isDirectory()) {
                String data = f.readString();
                if (data.length() > 0) result.push_back(std::move(data));
            }
            f.close();
            f = dir.openNextFile();
        }
        dir.close();
        Logger::i("[upd] backed up %u scene(s)", (unsigned)result.size());
        return result;
    }

    // Remounts LittleFS after the new filesystem image has been flashed, so scene/
    // playlist restoration below sees the freshly-flashed filesystem instead of a
    // stale pre-flash mount. Shared by _restoreScenes/_restorePlaylists — call once
    // before either, only when there's actually something to restore.
    static bool _remountLittleFsAfterFlash() {
        LittleFS.end();
        if (!LittleFS.begin(true, "/littlefs", 10, "littlefs")) {
            Logger::e("[upd] failed to remount LittleFS — restore skipped");
            return false;
        }
        return true;
    }

    static void _restoreScenes(const std::vector<String>& scenes) {
        SceneManager::init();
        unsigned restored = 0;
        for (const String& json : scenes) {
            if (SceneManager::save(json.c_str(), json.length())) restored++;
        }
        Logger::i("[upd] restored %u/%u scene(s)", restored, (unsigned)scenes.size());
    }

    // Read all playlist files from LittleFS into memory before the FS image
    // overwrites them — mirrors _backupScenes()/_restoreScenes(), see there.
    static std::vector<String> _backupPlaylists() {
        std::vector<String> result;
        File dir = LittleFS.open("/pl");
        if (!dir || !dir.isDirectory()) {
            dir.close();
            return result;
        }
        File f = dir.openNextFile();
        while (f) {
            if (!f.isDirectory()) {
                String data = f.readString();
                if (data.length() > 0) result.push_back(std::move(data));
            }
            f.close();
            f = dir.openNextFile();
        }
        dir.close();
        Logger::i("[upd] backed up %u playlist(s)", (unsigned)result.size());
        return result;
    }

    static void _restorePlaylists(const std::vector<String>& playlists) {
        PlaylistManager::init();
        unsigned restored = 0;
        for (const String& json : playlists) {
            if (PlaylistManager::save(json.c_str(), json.length())) restored++;
        }
        Logger::i("[upd] restored %u/%u playlist(s)", restored, (unsigned)playlists.size());
    }

    // _downloadAndFlash() until the file is in. A try that breaks off keeps
    // what arrived, and the next one goes on from there; kGetAttempts tries
    // in a row without new bytes end the download. Without a known size a
    // break starts the file over.
    static bool _download(uint32_t assetId, const String& tag, const char* name, int type,
                          const char* label) {
        Partial part;
        uint8_t idle = 0;  // tries in a row without new bytes
        for (;;) {
            bool broke = false;
            int before = part.written;
            if (_downloadAndFlash(assetId, tag, name, type, label, part, broke)) return true;
            idle = part.total > 0 && part.written > before ? 0 : idle + 1;
            bool again = broke && idle < kGetAttempts;
            if (again)
                Logger::w("[upd] %s broke off at %d of %d bytes, %u/%u tries without progress",
                          label, part.written, part.total, idle, kGetAttempts);
            if (part.open && (!again || part.total <= 0)) {
                Update.abort();
                part = Partial{};
                _status.progress = 0;
            }
            if (!again) return false;
            _waitForWifi();
        }
    }

    // Flashes whatever _firmwareAssetId/_fsAssetId currently point at, from
    // release `tag` ("" = the latest release). Shared by the normal apply
    // flow and explicit PR installs.
    static bool _flashAndMaybeReboot(const String& tag) {
        bool ok = true;
        if (_firmwareAssetId) {
            ok = _download(_firmwareAssetId, tag, firmwareAssetName(), U_FLASH, "firmware");
        }
        if (ok && _fsAssetId) {
            _status.progress = 0;
            std::vector<String> scenes = _backupScenes();
            std::vector<String> playlists = _backupPlaylists();
            ok = _download(_fsAssetId, tag, kFsAssetName, U_SPIFFS, "filesystem");
            if (ok && (!scenes.empty() || !playlists.empty()) && _remountLittleFsAfterFlash()) {
                if (!scenes.empty()) _restoreScenes(scenes);
                if (!playlists.empty()) _restorePlaylists(playlists);
            }
            // Update.end() made the new firmware the one to boot: a failed
            // update keeps the running one, also across the next restart.
            if (!ok && _firmwareAssetId) {
                esp_err_t err = esp_ota_set_boot_partition(esp_ota_get_running_partition());
                Logger::w("[upd] filesystem failed, the running firmware stays: %s",
                          esp_err_to_name(err));
            }
        }
        return ok;
    }

    static void _applyRun() {
        // Re-fetch to get asset IDs if needed
        if (!_firmwareAssetId && !_fsAssetId) {
            if (!_checkForUpdate()) {
                _status.state = State::Error;
                return;
            }
        }

        // From the release the last lookup found the files in: the tracked
        // PR's, or the one a fleet update looked up.
        String tag = _assetTag;
        bool ok = _flashAndMaybeReboot(tag);

        if (ok) {
            // A PR build: remember which build we just installed so the next
            // check doesn't immediately re-offer it.
            if (!tag.isEmpty()) {
                auto& c = Config::get();
                strlcpy(c.prTrack, tag.c_str(), sizeof(c.prTrack));
                c.prTrackAssetId = _firmwareAssetId;
                Config::save();
            }
            Logger::i("[upd] update complete — rebooting");
            _status.state = State::Done;
            delay(500);
            ESP.restart();
        } else {
            _status.state = State::Error;
        }
    }

    static void _applyPrRun() {
        String tag = _pendingTag;
        String tagName;
        if (!_fetchRelease(tag, tagName)) {
            _status.state = State::Error;
            return;
        }
        if (!_firmwareAssetId) {
            _status.error = "no firmware asset found for that build";
            _status.fail = Fail::NoFile;
            _status.state = State::Error;
            return;
        }

        bool ok = _flashAndMaybeReboot(tag);

        if (ok) {
            auto& c = Config::get();
            strlcpy(c.prTrack, tag.c_str(), sizeof(c.prTrack));
            c.prTrackAssetId = tag.isEmpty() ? 0 : _firmwareAssetId;
            Config::save();
            Logger::i("[upd] PR install complete (tag=%s) — rebooting",
                      tag.isEmpty() ? "latest" : tag.c_str());
            _status.state = State::Done;
            delay(500);
            ESP.restart();
        } else {
            _status.state = State::Error;
        }
    }

    static void _installSourceRun() {
        // A fleet update starts as soon as WiFi connects, on the bridge right
        // after the channel sweep: let the connection settle first.
        _waitForWifi();
        String tag = _pendingTag;
        String tagName;
        if (!_fetchRelease(tag, tagName)) {
            _status.state = State::Error;
            return;
        }
        auto& c = Config::get();
        String version = tagName[0] == 'v' ? tagName.substring(1) : tagName;
        bool installed = tag.isEmpty() ? strlen(c.prTrack) == 0 && version == FW_VERSION
                                       : tag == c.prTrack && _firmwareAssetId != 0 &&
                                             _firmwareAssetId == c.prTrackAssetId;
#ifdef BOARD_BUZZERBOARD
        if (_pendingOnlyNewer && !installed) {
            fwver::Version own, latest;
            bool newer = fwver::parse(FW_VERSION, own) && fwver::parse(version.c_str(), latest) &&
                         fwver::channelOf(latest) == fwver::Channel::Release &&
                         latest.major == own.major && fwver::compare(latest, own) > 0;
            if (!newer) {
                Logger::i("[upd] release %s is not newer than %s", version.c_str(), FW_VERSION);
                installed = true;
            }
        }
#endif
        _status.latestVersion = tag.isEmpty() ? version : tag;
        if (installed) {
            Logger::i("[upd] %s already installed", tag.isEmpty() ? "latest release" : tag.c_str());
            _status.state = State::Idle;
            return;
        }
        if (!_firmwareAssetId) {
            Logger::e("[upd] %s has no %s", tagName.c_str(), firmwareAssetName());
            _status.error = "no firmware asset found for that build";
            _status.fail = Fail::NoFile;
            _status.state = State::Error;
            return;
        }
        _status.hasUpdate = true;
        _status.state = State::Downloading;
        _status.progress = 0;

        bool ok = _flashAndMaybeReboot(tag);

        if (ok) {
            strlcpy(c.prTrack, tag.c_str(), sizeof(c.prTrack));
            c.prTrackAssetId = tag.isEmpty() ? 0 : _firmwareAssetId;
            Config::save();
            Logger::i("[upd] fleet install complete (%s) — rebooting",
                      tag.isEmpty() ? "latest release" : tag.c_str());
            _status.state = State::Done;
            delay(500);
            ESP.restart();
        } else {
            _status.state = State::Error;
        }
    }

    // Fetches the numbers of currently open pull requests. Returns false
    // (and sets _prListStatus.error) only if the request itself failed —
    // zero open PRs is not an error.
    static bool _fetchOpenPrNumbers(std::vector<int>& outNumbers) {
        auto& c = Config::get();
        String url = "https://api.github.com/repos/";
        url += c.githubRepo;
        url += "/pulls?state=open&per_page=100";

        WiFiClientSecure tls;
        HTTPClient http;
        int code = _httpGet(tls, http, url, "application/vnd.github+json", "PR list");
        if (code != 200) {
            Logger::e("[upd] pulls list API returned %d", code);
            snprintf(_prListErrorBuf, sizeof(_prListErrorBuf), "GitHub API error (HTTP %d)", code);
            _prListStatus.error = _prListErrorBuf;
            http.end();
            return false;
        }

        // Each PR object also carries its body, labels, user, head/base repo
        // info, etc. — far more JSON than the device can buffer for up to
        // 100 open PRs, even before parsing. Filter down to the one field we
        // need and stream straight from the response instead of buffering
        // the whole body into a String first.
        JsonDocument filter;
        filter[0]["number"] = true;

        JsonDocument doc;
        DeserializationError err =
            deserializeJson(doc, *http.getStreamPtr(), DeserializationOption::Filter(filter));
        http.end();
        if (err) {
            Logger::e("[upd] JSON parse error: %s", err.c_str());
            snprintf(_prListErrorBuf, sizeof(_prListErrorBuf), "JSON parse error: %s", err.c_str());
            _prListStatus.error = _prListErrorBuf;
            return false;
        }

        for (JsonVariant pr : doc.as<JsonArray>()) {
            int number = pr["number"] | 0;
            if (number > 0) outNumbers.push_back(number);
        }
        return true;
    }

    // Looks up the release for one PR's tag (pr-<n>). A 404 just means that
    // PR has no published build yet (e.g. CI hasn't touched firmware-relevant
    // paths) and is not treated as an error; other failures are logged but
    // likewise just skip this PR rather than aborting the whole list.
    static bool _fetchPrRelease(const String& tag, int number, PrBuild& out) {
        auto& c = Config::get();
        String url = "https://api.github.com/repos/";
        url += c.githubRepo;
        url += "/releases/tags/";
        url += tag;

        WiFiClientSecure tls;
        HTTPClient http;
        String body;
        int code =
            _httpGet(tls, http, url, "application/vnd.github+json", "PR release", true, 0, &body);
        if (code == 404) {
            http.end();
            return false;
        }
        if (code != 200) {
            Logger::w("[upd] release lookup for %s returned %d", tag.c_str(), code);
            http.end();
            return false;
        }
        http.end();

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, body);
        if (err) {
            Logger::w("[upd] JSON parse error for %s: %s", tag.c_str(), err.c_str());
            return false;
        }

        out.number = number;
        out.tag = tag;
        out.title = doc["name"] | tag.c_str();
        return true;
    }

    // Lists open PRs that currently have a published firmware prerelease.
    // Queries open PR numbers first, then looks up each one's release by its
    // exact tag — small, targeted requests instead of paging through every
    // release this repo has ever published (whose bodies/assets can add up
    // to more JSON than the device can reliably buffer and parse).
    static void _listPrBuildsRun() {
        std::vector<int> prNumbers;
        if (!_fetchOpenPrNumbers(prNumbers)) {
            _prListStatus.state = PrListState::Error;
            return;
        }

        std::vector<PrBuild> builds;
        for (int number : prNumbers) {
            PrBuild b;
            if (_fetchPrRelease("pr-" + String(number), number, b)) builds.push_back(std::move(b));
        }

        _prListStatus.builds = std::move(builds);
        _prListStatus.state = PrListState::Done;
        Logger::i("[upd] found %u open PR build(s)", (unsigned)_prListStatus.builds.size());
    }

    // A download that delivers no data for this long is dropped.
    static constexpr uint32_t kStallMs = 30000;
    // Tries per GitHub request while the connection fails or GitHub answers
    // 5xx, kGetRetryMs apart.
    static constexpr uint8_t kGetAttempts = 3;
    static constexpr uint32_t kGetRetryMs = 2000;
    // _waitForWifi(): connected this long counts as settled; wait at most
    // kWifiWaitMs, reconnect every kWifiKickMs while down.
    static constexpr uint32_t kWifiSettleMs = 3000;
    static constexpr uint32_t kWifiWaitMs = 25000;
    static constexpr uint32_t kWifiKickMs = 8000;
    // TLS handshake of one try, in s (NetworkClientSecure's own default is 120).
    static constexpr unsigned long kHandshakeS = 30;
    static constexpr uint32_t kTaskStack = 8192;

    static constexpr const char* kFsAssetName = "littlefs.bin";

    static uint32_t _firmwareAssetId;
    static uint32_t _fsAssetId;
    static String _assetTag;  // the release of both ids ("" = the latest release)
    static char _errorBuf[48];
    static char _prListErrorBuf[48];
};

inline Updater::Status Updater::_status;
inline Updater::PrListStatus Updater::_prListStatus;
inline std::atomic<bool> Updater::_triggerPending{false};
inline String Updater::_pendingTag;
inline bool Updater::_pendingOnlyNewer = false;
inline Updater::StartGuard Updater::_startGuard = nullptr;
inline uint32_t Updater::_firmwareAssetId = 0;
inline uint32_t Updater::_fsAssetId = 0;
inline String Updater::_assetTag;
inline char Updater::_errorBuf[48] = {};
inline char Updater::_prListErrorBuf[48] = {};
