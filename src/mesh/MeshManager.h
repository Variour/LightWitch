#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include <functional>
#include <new>

#include "../battery/BatteryMonitor.h"
#include "../config/Config.h"
#include "../logging/Logger.h"
#include "../update/Updater.h"
#include "../version.h"
#include "MeshCrypto.h"
#include "MeshTypes.h"
#include "PeerRegistry.h"
#if FEATURE_GAME
#include "../core/CoreLink.h"
#endif

#ifndef FEATURE_GAME
#error "set FEATURE_GAME to 0 or 1 in the env's build_flags (platformio.ini)"
#endif

class MeshManager {
   public:
    PeerRegistry peers;

    struct MeshPolicyState {
        bool singleClientMode = false;
        uint32_t revision = 0;
        uint8_t originMac[6] = {};
    };

    using LightConfigCb = std::function<void(uint8_t groupId, const LightConfig&)>;
    using PresenceCb = std::function<void(const uint8_t* mac, const char* name, bool isNew)>;
    using SetGroupCb =
        std::function<void(const uint8_t* targetMac, uint8_t lightIndex, uint8_t groupId)>;
    using GroupSyncCb = std::function<void(const GroupConfig&)>;
    using PhaseSyncCb = std::function<void(uint8_t groupId, float phase)>;
    // Returns the current animation phase for the given light index.
    using GetPhaseCb = std::function<float(uint8_t lightIndex)>;
    using SceneManifestCb = std::function<void(const uint8_t* mac, const SceneManifestMsg*)>;
    using SceneRequestCb = std::function<void(const uint8_t* mac, const char* id)>;
    using SceneChunkCb = std::function<void(const SceneChunkMsg*)>;
    using SceneForceSetCb = std::function<void(const char* id, uint32_t hash)>;
    using SceneEditPushCb =
        std::function<void(const uint8_t* mac, const char* id, uint32_t prevHash)>;
    using RequestManifestCb = std::function<void()>;
    using SetSceneSyncCb = std::function<void(bool enabled)>;
    using AudioGroupSyncCb = std::function<void(const AudioGroupConfig&)>;
    using PlaylistManifestCb = std::function<void(const uint8_t* mac, const PlaylistManifestMsg*)>;
    using PlaylistRequestCb = std::function<void(const uint8_t* mac, const char* id)>;
    using PlaylistChunkCb = std::function<void(const PlaylistChunkMsg*)>;
    using PlaylistForceSetCb = std::function<void(const char* id, uint32_t hash)>;
    using PlaylistEditPushCb =
        std::function<void(const uint8_t* mac, const char* id, uint32_t prevHash)>;
    using RequestPlaylistManifestCb = std::function<void()>;
    using SetPlaylistSyncCb = std::function<void(bool enabled)>;
    using PlayAudioCb = std::function<void(const PlayAudioMsg&)>;
    using StopAudioCb = std::function<void(uint8_t audioGroupId)>;
    using SetSoundGroupCb = std::function<void(const uint8_t* targetMac, uint8_t audioGroupId)>;
    using SetVolumeCb =
        std::function<void(const uint8_t* targetMac, uint8_t volume, bool overrideEnabled)>;
    using ConfigChunkCb = std::function<void(const uint8_t* srcMac, const ConfigChunkMsg*)>;
    using TriggerUpdateCb = std::function<void()>;
    // Called when this device is told to check for a firmware update (no auto-install)
    using CheckUpdateCb = std::function<void()>;
    using PeerHeardCb = std::function<void(const uint8_t* mac)>;
    using TimeSyncCb = std::function<void(uint32_t epoch)>;
    // Called when a newer mesh-wide single-WiFi-client policy state is seen.
    // Receiver should persist and apply the full state locally.
    using MeshPolicyCb = std::function<void(const MeshPolicyState& state)>;
    // Polled once per heartbeat to fill PresenceMsg.wifiConnecting — whether
    // this device is right now mid-attempt to join a WiFi network.
    using WifiAttemptingCb = std::function<bool()>;
    // Polled once per heartbeat to fill PresenceMsg.wifiConnected — whether
    // this device should be advertised as the mesh's actual WiFi client
    // (see WifiElection::isAdvertisableConnected). Falls back to the raw
    // WiFi.status() check if unset.
    using WifiConnectedCb = std::function<bool()>;
    // Called when a peer (or this device, echoed back) broadcasts a manual
    // "retry WiFi now" request.
    using WifiRetryCb = std::function<void()>;
    // Called when a peer broadcasts a manual "search devices" request, so
    // this device re-searches too (see ChannelManager::beginSearch).
    using MeshSearchCb = std::function<void()>;
    // Polled once per heartbeat to fill PresenceMsg's battery fields.
    using BatteryStatusCb = std::function<BatteryMonitor::Status()>;
    // Called when a peer (or this device, echoed back) broadcasts a generic
    // event (see GenericEventMsg, issue #438). eventType is opaque to the mesh
    // layer; consumers match on it themselves.
    using GenericEventCb =
        std::function<void(const uint8_t* mac, const char* eventType, uint16_t payload)>;
    // Called when a device is (re-)discovered via HelloMsg — see MeshTypes.h's
    // "Onboarding discovery" section. Purely a UI-refresh hook; the entry
    // itself already lives in peers (PeerInfo::helloOnly).
    using HelloCb =
        std::function<void(const uint8_t* mac, const char* name, const char* fwVersion)>;
#if FEATURE_GAME
    // Called from the receive task with every framed quiz frame (game
    // session, see src/game/GameFrames.h) and its RSSI. The receiver copies
    // it out and processes it in loop().
    using QuizFrameCb = std::function<void(const uint8_t* data, int len, int8_t rssi)>;
    // Quiz frames and mesh routing frames (src/mesh/MeshRoute.h) with the
    // sender and whether the frame was addressed to this device. When set,
    // quiz frames go here instead of to the QuizFrameCb.
    using RouteFrameCb = std::function<void(const uint8_t* mac, bool toMe, const uint8_t* data,
                                            int len, int8_t rssi)>;
    // Result of each unicast (radio task), in send order.
    using SendResultCb = std::function<void(const uint8_t* mac, bool ok)>;
    // The same for fleet frames (src/fleet/FleetFrames.h), with the sender.
    using FleetFrameCb =
        std::function<void(const uint8_t* mac, const uint8_t* data, int len, int8_t rssi)>;
    // A core message (docs/protocol.md, "Core messages") or a frame of a
    // module, major or kind this firmware does not know, from the receive
    // task. The body is valid during the call only.
    using CoreCb =
        std::function<void(const uint8_t* mac, bool toMe, const core::Received& r, int8_t rssi)>;
#endif

    void setOnPeerHeard(PeerHeardCb cb) { _onPeerHeard = cb; }
    void setOnLightConfig(LightConfigCb cb) { _onLightConfig = cb; }
    void setOnPresence(PresenceCb cb) { _onPresence = cb; }
    void setOnSetGroup(SetGroupCb cb) { _onSetGroup = cb; }
    void setOnGroupSync(GroupSyncCb cb) { _onGroupSync = cb; }
    void setOnPhaseSync(PhaseSyncCb cb) { _onPhaseSync = cb; }
    void setGetPhase(GetPhaseCb cb) { _getPhase = cb; }
    void setOnSceneManifest(SceneManifestCb cb) { _onSceneManifest = cb; }
    void setOnSceneRequest(SceneRequestCb cb) { _onSceneRequest = cb; }
    void setOnSceneChunk(SceneChunkCb cb) { _onSceneChunk = cb; }
    void setOnSceneForceSet(SceneForceSetCb cb) { _onSceneForceSet = cb; }
    void setOnSceneEditPush(SceneEditPushCb cb) { _onSceneEditPush = cb; }
    void setOnRequestManifest(RequestManifestCb cb) { _onRequestManifest = cb; }
    void setOnSetSceneSync(SetSceneSyncCb cb) { _onSetSceneSync = cb; }
    void setOnAudioGroupSync(AudioGroupSyncCb cb) { _onAudioGroupSync = cb; }
    void setOnPlaylistManifest(PlaylistManifestCb cb) { _onPlaylistManifest = cb; }
    void setOnPlaylistRequest(PlaylistRequestCb cb) { _onPlaylistRequest = cb; }
    void setOnPlaylistChunk(PlaylistChunkCb cb) { _onPlaylistChunk = cb; }
    void setOnPlaylistForceSet(PlaylistForceSetCb cb) { _onPlaylistForceSet = cb; }
    void setOnPlaylistEditPush(PlaylistEditPushCb cb) { _onPlaylistEditPush = cb; }
    void setOnRequestPlaylistManifest(RequestPlaylistManifestCb cb) {
        _onRequestPlaylistManifest = cb;
    }
    void setOnSetPlaylistSync(SetPlaylistSyncCb cb) { _onSetPlaylistSync = cb; }
    void setOnPlayAudio(PlayAudioCb cb) { _onPlayAudio = cb; }
    void setOnStopAudio(StopAudioCb cb) { _onStopAudio = cb; }
    void setOnSetSoundGroup(SetSoundGroupCb cb) { _onSetSoundGroup = cb; }
    void setOnSetVolume(SetVolumeCb cb) { _onSetVolume = cb; }
    void setOnConfigChunk(ConfigChunkCb cb) { _onConfigChunk = cb; }
    void setOnTriggerUpdate(TriggerUpdateCb cb) { _onTriggerUpdate = cb; }
    void setOnCheckUpdate(CheckUpdateCb cb) { _onCheckUpdate = cb; }
    void setOnTimeSync(TimeSyncCb cb) { _onTimeSync = cb; }
    void setOnMeshPolicy(MeshPolicyCb cb) { _onMeshPolicy = cb; }
    void setWifiAttemptingProvider(WifiAttemptingCb cb) { _wifiAttemptingProvider = cb; }
    void setWifiConnectedProvider(WifiConnectedCb cb) { _wifiConnectedProvider = cb; }
    void setOnWifiRetry(WifiRetryCb cb) { _onWifiRetry = cb; }
    void setOnMeshSearch(MeshSearchCb cb) { _onMeshSearch = cb; }
    void setBatteryStatusProvider(BatteryStatusCb cb) { _batteryStatusProvider = cb; }
    void setOnGenericEvent(GenericEventCb cb) { _onGenericEvent = cb; }
    void setOnHelloPeer(HelloCb cb) { _onHelloPeer = cb; }
#if FEATURE_GAME
    void setOnQuizFrame(QuizFrameCb cb) { _onQuizFrame = cb; }
    void setOnFleetFrame(FleetFrameCb cb) { _onFleetFrame = cb; }
    void setOnRouteFrame(RouteFrameCb cb) { _onRouteFrame = cb; }
    void setOnSendResult(SendResultCb cb) { _onSendResult = cb; }
    // The core link packs and checks every frame of the buzzer family;
    // without it none goes out.
    void setCore(core::Link* link) { _core = link; }
    void setOnCore(CoreCb cb) { _onCore = cb; }
    void setOnPass(CoreCb cb) { _onPass = cb; }
    // Pre-1.0 FleetStatus and FleetInfo frames: devices that still need the
    // update to 1.0, for the device lists only.
    void setOnLegacyFleet(FleetFrameCb cb) { _onLegacyFleet = cb; }

    // Quiet: a game session owns the radio. Only quiz frames and fleet
    // commands (fleet `brightness` reaches a session) are sent and handled;
    // tick() sends nothing (no Presence, Hello, MeshPolicy, GroupSync,
    // AudioGroupSync, PhaseSync, proximity pings) and the proximity sniffer
    // is off. Leaving a session restarts the device.
    void setQuiet(bool quiet) { _quiet = quiet; }
    bool quiet() const { return _quiet; }

    // Fleet-only: charging mode and standby (src/fleet/). Only fleet frames
    // are sent; fleet frames and quiz invites are handled; tick() sends
    // nothing, like quiet. Quiet wins while both are set.
    void setFleetOnly(bool on) { _fleetOnly = on; }
    bool fleetOnly() const { return _fleetOnly; }
#endif

    void begin() {
        _instance = this;
        if (esp_now_init() != ESP_OK) {
            Logger::e("[mesh] esp_now_init failed");
            return;
        }
        _addBroadcastPeer();
        esp_now_register_recv_cb(_onRecv);
        esp_now_register_send_cb(_onSent);
        // Enable sniffer if any existing light is in proximity mode
        _setSnifferEnabled(_anyProximity());
        Logger::i("[mesh] ready, MAC: %s", WiFi.macAddress().c_str());
        _ready = true;
    }

    void tick() {
        if (!_ready) return;
#if FEATURE_GAME
        if (_quiet || _fleetOnly) {
            _setSnifferEnabled(false);
            return;
        }
#endif
        peers.tick();
        uint32_t now = millis();

        if (_outPush.active && now - _outPush.startedAt >= HANDSHAKE_TIMEOUT_MS) {
            Logger::w("[mesh] config push handshake timed out");
            mbedtls_ecdh_free(&_outPush.ctx);
            _outPush.active = false;
            _advancePushQueue();
        }

        if (now - _lastHeartbeat >= 5000) {
            _lastHeartbeat = now;
            _sendPresence();
            _sendHello();
        }
        if (now - _lastMeshPolicySync >= 15000) {
            _lastMeshPolicySync = now;
            broadcastMeshPolicy(_currentMeshPolicyState());
        }
        // Periodically re-advertise every existing group so an already-known
        // peer that missed a GroupSync (dropped packet) self-heals without
        // waiting for an unrelated group mutation.
        if (now - _lastGroupSync >= 15000) {
            _lastGroupSync = now;
            broadcastAllGroups();
        }
        // Same self-healing re-advertisement as light groups above, for audio groups.
        if (now - _lastAudioGroupSync >= 15000) {
            _lastAudioGroupSync = now;
            broadcastAllAudioGroups();
        }

        // Proximity: enable sniffer + ping if any light is in proximity mode
        bool inProximity = _anyProximity();
        _setSnifferEnabled(inProximity);
        if (inProximity && now - _lastProximityPing >= 500) {
            _lastProximityPing = now;
            Config::forEachLight([&](uint8_t, LightHardwareConfig& l) {
                GroupConfig* g = Config::group(l.groupId);
                if (!g || g->light.mode != GroupMode::Proximity) return;
                ProximityPingMsg msg;
                msg.groupId = l.groupId;
                _send(&msg, sizeof(msg));
            });
        }

        // Phase sync: broadcast for each local light group where this device is master
        if (now - _lastPhaseBroadcast >= 2000 && _getPhase) {
            _lastPhaseBroadcast = now;
            Config::forEachLight([&](uint8_t i, LightHardwareConfig& l) {
                if (!_isSyncMaster(l.groupId)) return;
                GroupConfig* g = Config::group(l.groupId);
                if (!g || !g->syncEnabled) return;
                broadcastPhaseSync(l.groupId, _getPhase(i));
            });
        }
    }

    void broadcastLightConfig(uint8_t groupId, const LightConfig& cfg) {
        if (!_ready) return;
        LightConfigMsg msg;
        msg.type = MsgType::LightConfig;
        msg.groupId = groupId;
        msg.config = cfg;
        _lastSentGroup = groupId;
        _lastSentSeq = cfg.seq;
        _send(&msg, sizeof(msg));
    }

    void broadcastSetGroup(const uint8_t* targetMac, uint8_t lightIndex, uint8_t groupId) {
        if (!_ready) return;
        SetGroupMsg msg;
        msg.type = MsgType::SetGroup;
        msg.lightIndex = lightIndex;
        msg.groupId = groupId;
        memcpy(msg.targetMac, targetMac, 6);
        _send(&msg, sizeof(msg));
    }

    void broadcastSetSoundGroup(const uint8_t* targetMac, uint8_t audioGroupId) {
        if (!_ready) return;
        SetSoundGroupMsg msg;
        msg.audioGroupId = audioGroupId;
        memcpy(msg.targetMac, targetMac, 6);
        _send(&msg, sizeof(msg));
    }

    void broadcastSetVolume(const uint8_t* targetMac, uint8_t volume, bool overrideEnabled) {
        if (!_ready) return;
        SetVolumeMsg msg;
        msg.volume = volume;
        msg.overrideEnabled = overrideEnabled ? 1 : 0;
        memcpy(msg.targetMac, targetMac, 6);
        _send(&msg, sizeof(msg));
    }

    void broadcastGroupSync(const GroupConfig& g) {
        if (!_ready) return;
        GroupSyncMsg msg;
        msg.type = MsgType::GroupSync;
        msg.group = g;
        _send(&msg, sizeof(msg));
    }

    void broadcastPhaseSync(uint8_t groupId, float phase) {
        if (!_ready) return;
        PhaseSyncMsg msg;
        msg.type = MsgType::PhaseSync;
        msg.groupId = groupId;
        msg.phase = phase;
        _send(&msg, sizeof(msg));
    }

    void broadcastSceneManifest(const SceneManifestMsg& msg) {
        if (!_ready) return;
        size_t msgSize =
            offsetof(SceneManifestMsg, entries) + msg.count * sizeof(SceneManifestEntry);
        _send(&msg, msgSize);
    }

    void broadcastSceneRequest(const char* id) {
        if (!_ready) return;
        SceneRequestMsg msg;
        msg.type = MsgType::SceneRequest;
        strlcpy(msg.id, id, SCENE_ID_LEN);
        _send(&msg, sizeof(msg));
    }

    void broadcastSceneChunk(const SceneChunkMsg& msg) {
        if (!_ready) return;
        _send(&msg, sizeof(msg));
    }

    void broadcastSceneEditPush(const char* id, uint32_t prevHash) {
        if (!_ready) return;
        SceneEditPushMsg msg;
        strlcpy(msg.id, id, SCENE_ID_LEN);
        msg.prevHash = prevHash;
        _send(&msg, sizeof(msg));
    }

    void broadcastRequestManifest() {
        if (!_ready) return;
        RequestManifestMsg msg;
        _send(&msg, sizeof(msg));
    }

    void broadcastSceneForceSet(const char* id, uint32_t hash) {
        if (!_ready) return;
        SceneForceSetMsg msg;
        msg.type = MsgType::SceneForceSet;
        strlcpy(msg.id, id, SCENE_ID_LEN);
        msg.hash = hash;
        _send(&msg, sizeof(msg));
    }

    // Encrypts `json` under a fresh ECDH-derived key and pushes it to a single
    // peer (issue #252). Fire-and-forget, like the rest of the mesh API: the
    // HTTP request that triggered this has already returned by the time the
    // handshake and send happen.
    void pushConfigSecure(const uint8_t* targetMac, const char* json) {
        if (!_ready) return;
        if (_outPush.active) {
            Logger::w("[mesh] config push already in progress, dropping request");
            return;
        }
        memcpy(_outPush.targetMac, targetMac, 6);
        _outPush.json = json;

        KeyExchangeInitMsg msg;
        memcpy(msg.targetMac, targetMac, 6);
        if (!MeshCrypto::beginExchange(_outPush.ctx, msg.pubKey)) {
            Logger::e("[mesh] ecdh keygen failed");
            _advancePushQueue();
            return;
        }
        _outPush.sessionId = esp_random();
        msg.sessionId = _outPush.sessionId;
        _outPush.active = true;
        _outPush.startedAt = millis();
        _send(&msg, sizeof(msg));
    }

    // Fans out an encrypted push to every currently-online peer, one at a time
    // (issue #252): a single pairwise ECDH key can't be shared across multiple
    // recipients, so "push to all" becomes a separate handshake + separately
    // keyed payload per peer instead of one plaintext broadcast.
    void pushConfigSecureToAll(const char* json) {
        if (!_ready) return;
        _pushQueueCount = 0;
        for (auto& p : peers) {
            if (p.online() && _pushQueueCount < PeerRegistry::MAX_PEERS)
                memcpy(_pushQueueMacs[_pushQueueCount++], p.mac, 6);
        }
        _pushQueueJson = json;
        _pushQueueIdx = 0;
        _advancePushQueue();
    }

    // Decrypts a fully-reassembled config push received from `srcMac`, using the
    // session key established during that push's ECDH handshake (issue #252).
    // Returns false if there's no valid/unexpired session (no handshake happened,
    // it expired, or the data is corrupt/tampered) — caller should drop the message.
    // `outPlain` must be at least `len` bytes.
    bool decryptConfigFromPeer(const uint8_t* srcMac, const uint8_t* data, size_t len,
                               uint8_t* outPlain, size_t& outLen) {
        for (auto& s : _inSessions) {
            if (!s.valid || memcmp(s.mac, srcMac, 6) != 0) continue;
            bool expired = millis() - s.establishedAt >= SESSION_KEY_TTL_MS;
            bool ok = !expired && MeshCrypto::decrypt(s.key, data, len, outPlain, outLen);
            s.valid = false;  // one-shot: never reuse a session key across pushes
            return ok;
        }
        return false;
    }

    void broadcastSetSceneSync(const uint8_t* targetMac, bool enabled) {
        if (!_ready) return;
        SetSceneSyncMsg msg;
        msg.type = MsgType::SetSceneSync;
        msg.enabled = enabled ? 1 : 0;
        memcpy(msg.targetMac, targetMac, 6);
        _send(&msg, sizeof(msg));
    }

    void broadcastAudioGroupSync(const AudioGroupConfig& g) {
        if (!_ready) return;
        AudioGroupSyncMsg msg;
        msg.group = g;
        _send(&msg, sizeof(msg));
    }

    void broadcastAllAudioGroups() {
        for (uint8_t i = 0; i < MAX_AUDIO_GROUPS; i++)
            if (Config::get().audioGroups[i].exists)
                broadcastAudioGroupSync(Config::get().audioGroups[i]);
    }

    void broadcastPlaylistManifest(const PlaylistManifestMsg& msg) {
        if (!_ready) return;
        size_t msgSize =
            offsetof(PlaylistManifestMsg, entries) + msg.count * sizeof(PlaylistManifestEntry);
        _send(&msg, msgSize);
    }

    void broadcastPlaylistRequest(const char* id) {
        if (!_ready) return;
        PlaylistRequestMsg msg;
        strlcpy(msg.id, id, PLAYLIST_ID_LEN);
        _send(&msg, sizeof(msg));
    }

    void broadcastPlaylistChunk(const PlaylistChunkMsg& msg) {
        if (!_ready) return;
        _send(&msg, sizeof(msg));
    }

    void broadcastPlaylistEditPush(const char* id, uint32_t prevHash) {
        if (!_ready) return;
        PlaylistEditPushMsg msg;
        strlcpy(msg.id, id, PLAYLIST_ID_LEN);
        msg.prevHash = prevHash;
        _send(&msg, sizeof(msg));
    }

    void broadcastPlaylistForceSet(const char* id, uint32_t hash) {
        if (!_ready) return;
        PlaylistForceSetMsg msg;
        strlcpy(msg.id, id, PLAYLIST_ID_LEN);
        msg.hash = hash;
        _send(&msg, sizeof(msg));
    }

    void broadcastRequestPlaylistManifest() {
        if (!_ready) return;
        RequestPlaylistManifestMsg msg;
        _send(&msg, sizeof(msg));
    }

    void broadcastSetPlaylistSync(const uint8_t* targetMac, bool enabled) {
        if (!_ready) return;
        SetPlaylistSyncMsg msg;
        msg.enabled = enabled ? 1 : 0;
        memcpy(msg.targetMac, targetMac, 6);
        _send(&msg, sizeof(msg));
    }

    // Triggers synchronized playback across an audio group — see PlayAudioMsg.
    void broadcastPlayAudio(const PlayAudioMsg& msg) {
        if (!_ready) return;
        _send(&msg, sizeof(msg));
    }

    void broadcastStopAudio(uint8_t audioGroupId) {
        if (!_ready) return;
        StopAudioMsg msg;
        msg.audioGroupId = audioGroupId;
        _send(&msg, sizeof(msg));
    }

    void broadcastTriggerUpdate(const uint8_t* targetMac) {
        if (!_ready) return;
        TriggerUpdateMsg msg;
        memcpy(msg.targetMac, targetMac, 6);
        _send(&msg, sizeof(msg));
    }

    void broadcastCheckUpdate(const uint8_t* targetMac) {
        if (!_ready) return;
        CheckUpdateMsg msg;
        memcpy(msg.targetMac, targetMac, 6);
        _send(&msg, sizeof(msg));
    }

    void broadcastTimeSync(uint32_t epoch) {
        if (!_ready) return;
        TimeSyncMsg msg;
        msg.epoch = epoch;
        _send(&msg, sizeof(msg));
    }

    // Broadcasts the current mesh-wide single-WiFi-client policy state so peers
    // can converge even after missed packets, rejoins, or near-simultaneous edits.
    void broadcastMeshPolicy(const MeshPolicyState& state) {
        if (!_ready) return;
        MeshPolicyMsg msg;
        msg.wifiSingleClientMode = state.singleClientMode ? 1 : 0;
        msg.revision = state.revision;
        memcpy(msg.originMac, state.originMac, sizeof(msg.originMac));
        _send(&msg, sizeof(msg));
    }

    // Broadcasts a manual "retry WiFi now" request (see WifiElection::retryNow).
    void broadcastWifiRetry() {
        if (!_ready) return;
        WifiRetryMsg msg;
        _send(&msg, sizeof(msg));
    }

    // Broadcasts a manual "search devices" request (see ChannelManager::beginSearch).
    void broadcastMeshSearch() {
        if (!_ready) return;
        MeshSearchMsg msg;
        _send(&msg, sizeof(msg));
    }

    // Broadcasts a generic "event X happened on this device" (see
    // GenericEventMsg, issue #438). eventType is opaque to the mesh layer.
    void broadcastGenericEvent(const char* eventType, uint16_t payload) {
        if (!_ready) return;
        GenericEventMsg msg;
        strlcpy(msg.eventType, eventType, EVENT_TYPE_LEN);
        msg.payload = payload;
        _send(&msg, sizeof(msg));
    }

#if FEATURE_GAME
    // Sends one quiz frame (game session) after the same framing check the
    // receive path applies.
    void broadcastQuizFrame(const uint8_t* data, size_t len) {
        if (!_ready || !game::quizFrameLenOk(data, len)) return;
        _sendGame(nullptr, data, len);
    }

    // Sends one mesh routing frame (src/mesh/MeshRoute.h), a relayed quiz
    // frame or a relayed fleet command as a broadcast, after the framing check
    // of the receive path.
    void broadcastRouteFrame(const uint8_t* data, size_t len) {
        if (!_ready || !_routeFrameOk(data, len)) return;
        _sendGame(nullptr, data, len);
    }

    // Sends one routing or quiz frame to one peer (added with addUnicastPeer).
    // False if ESP-NOW did not take it; then no send result follows.
    bool unicastRouteFrame(const uint8_t* mac, const uint8_t* data, size_t len) {
        if (!_ready || !_routeFrameOk(data, len)) return false;
        return _sendGame(mac, data, len);
    }

    // The routing parent: an ESP-NOW peer on the current channel, unencrypted.
    void addUnicastPeer(const uint8_t* mac) {
        if (!_ready || esp_now_is_peer_exist(mac)) return;
        esp_now_peer_info_t peer{};
        memcpy(peer.peer_addr, mac, 6);
        peer.channel = 0;
        peer.encrypt = false;
        if (esp_now_add_peer(&peer) != ESP_OK) Logger::w("[mesh] add peer failed");
    }

    void removeUnicastPeer(const uint8_t* mac) {
        if (!_ready || !esp_now_is_peer_exist(mac)) return;
        esp_now_del_peer(mac);
    }

    // Sends one fleet frame after the same framing check the receive path
    // applies. A FleetCommand `update` also goes out as a pre-1.0 frame, so
    // devices before 1.0 update to it (docs/protocol.md, "Migration").
    void broadcastFleetFrame(const uint8_t* data, size_t len) {
        if (!_ready || !fleet::fleetFrameLenOk(data, len)) return;
        _sendGame(nullptr, data, len);
        if (data[0] == fleet::kMsgFleetCommand &&
            data[offsetof(fleet::FleetCommandMsg, op)] == (uint8_t)fleet::Op::Update)
            esp_now_send(_bcast, (uint8_t*)data, len);
    }

    // A core message, sealed when this device has the network key (mac null:
    // broadcast). False when nothing went out.
    bool sendCore(core::Kind kind, uint8_t flags, const uint8_t* body, size_t len,
                  const uint8_t* mac = nullptr) {
        if (!_ready || !_core) return false;
        uint8_t out[core::kFrameMax];
        size_t n = _core->wrapCore(kind, flags, body, len, out);
        return n && esp_now_send(mac ? mac : _bcast, out, n) == ESP_OK;
    }

    // A core message that always goes out unsealed: the key offer, the
    // pairing messages and the hub's beacon.
    bool sendOpen(core::Kind kind, const uint8_t* body, size_t len) {
        if (!_ready || !_core) return false;
        uint8_t out[core::kFrameMax];
        size_t n = _core->wrapOpen(kind, body, len, out);
        return n && esp_now_send(_bcast, out, n) == ESP_OK;
    }

    // Sends on a sealed core frame as it came in, hops + 1 (mac null:
    // broadcast).
    bool sendPass(const core::Header& h, const uint8_t* body, size_t len,
                  const uint8_t* mac = nullptr) {
        if (!_ready || !_core) return false;
        uint8_t out[core::kFrameMax];
        size_t n = _core->wrapPass(h, body, len, out);
        return n && esp_now_send(mac ? mac : _bcast, out, n) == ESP_OK;
    }
#endif

    void broadcastAllGroups() {
        for (uint8_t i = 0; i < MAX_GROUPS; i++)
            if (Config::get().groups[i].exists) broadcastGroupSync(Config::get().groups[i]);
    }

    bool isReady() const { return _ready; }

   private:
    bool _ready = false;
#if FEATURE_GAME
    bool _quiet = false;
    bool _fleetOnly = false;
#endif
    bool _snifferRunning = false;
    uint32_t _lastHeartbeat = 0;
    uint32_t _lastMeshPolicySync = 0;
    uint32_t _lastGroupSync = 0;
    uint32_t _lastAudioGroupSync = 0;
    uint32_t _lastPhaseBroadcast = 0;
    uint32_t _lastProximityPing = 0;
    uint8_t _lastSentGroup = 0xFF;
    uint32_t _lastSentSeq = UINT32_MAX;

    PeerHeardCb _onPeerHeard;
    LightConfigCb _onLightConfig;
    PresenceCb _onPresence;
    SetGroupCb _onSetGroup;
    GroupSyncCb _onGroupSync;
    PhaseSyncCb _onPhaseSync;
    GetPhaseCb _getPhase;
    SceneManifestCb _onSceneManifest;
    SceneRequestCb _onSceneRequest;
    SceneChunkCb _onSceneChunk;
    SceneForceSetCb _onSceneForceSet;
    SceneEditPushCb _onSceneEditPush;
    RequestManifestCb _onRequestManifest;
    SetSceneSyncCb _onSetSceneSync;
    AudioGroupSyncCb _onAudioGroupSync;
    PlaylistManifestCb _onPlaylistManifest;
    PlaylistRequestCb _onPlaylistRequest;
    PlaylistChunkCb _onPlaylistChunk;
    PlaylistForceSetCb _onPlaylistForceSet;
    PlaylistEditPushCb _onPlaylistEditPush;
    RequestPlaylistManifestCb _onRequestPlaylistManifest;
    SetPlaylistSyncCb _onSetPlaylistSync;
    PlayAudioCb _onPlayAudio;
    StopAudioCb _onStopAudio;
    SetSoundGroupCb _onSetSoundGroup;
    SetVolumeCb _onSetVolume;
    ConfigChunkCb _onConfigChunk;
    TriggerUpdateCb _onTriggerUpdate;
    CheckUpdateCb _onCheckUpdate;
    TimeSyncCb _onTimeSync;
    MeshPolicyCb _onMeshPolicy;
    WifiAttemptingCb _wifiAttemptingProvider;
    WifiConnectedCb _wifiConnectedProvider;
    BatteryStatusCb _batteryStatusProvider;
    GenericEventCb _onGenericEvent;
    WifiRetryCb _onWifiRetry;
    MeshSearchCb _onMeshSearch;
    HelloCb _onHelloPeer;
#if FEATURE_GAME
    QuizFrameCb _onQuizFrame;
    FleetFrameCb _onFleetFrame;
    RouteFrameCb _onRouteFrame;
    SendResultCb _onSendResult;
    core::Link* _core = nullptr;
    CoreCb _onCore;
    CoreCb _onPass;
    FleetFrameCb _onLegacyFleet;
#endif

    // ── Config push encryption (issue #252) ───────────────────────────────────
    static constexpr uint32_t HANDSHAKE_TIMEOUT_MS = 3000;
    static constexpr uint32_t SESSION_KEY_TTL_MS = 10000;
    static constexpr uint8_t MAX_INBOUND_SESSIONS = 4;

    // State for the config push we initiated and are waiting on a KeyExchangeResp
    // for. Only one at a time; pushConfigSecureToAll() fans out sequentially.
    struct OutboundPush {
        bool active = false;
        uint8_t targetMac[6] = {};
        uint32_t sessionId = 0;
        mbedtls_ecdh_context ctx;
        uint32_t startedAt = 0;
        String json;
    };
    // A session key derived by responding to a peer's KeyExchangeInit, held until
    // the matching ConfigChunk train arrives (or it expires unused).
    struct InboundSession {
        bool valid = false;
        uint8_t mac[6] = {};
        uint8_t key[MeshCrypto::AES_KEY_LEN] = {};
        uint32_t establishedAt = 0;
    };

    OutboundPush _outPush;
    InboundSession _inSessions[MAX_INBOUND_SESSIONS];
    uint8_t _pushQueueMacs[PeerRegistry::MAX_PEERS][6];
    uint8_t _pushQueueCount = 0;
    uint8_t _pushQueueIdx = 0;
    String _pushQueueJson;

    static MeshManager* _instance;

    static constexpr uint8_t _bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

    // The light mesh's frames, as they are.
    void _send(const void* data, size_t len) {
#if FEATURE_GAME
        if (_quiet || _fleetOnly) return;
#endif
        esp_now_send(_bcast, (uint8_t*)data, len);
    }

#if FEATURE_GAME
    // A frame of the buzzer family as a core frame (mac null: broadcast).
    bool _sendGame(const uint8_t* mac, const uint8_t* data, size_t len) {
        uint8_t type = data[0];
        if (_quiet && !_quietType(type)) return false;
        if (!_quiet && _fleetOnly && !fleet::isFleetFrameType(type)) return false;
        if (!_core) return false;
        uint8_t out[core::kFrameMax];
        size_t n = _core->wrap(data, len, out);
        return n && esp_now_send(mac ? mac : _bcast, out, n) == ESP_OK;
    }

    // What a device in a game session sends and handles.
    static bool _quietType(uint8_t type) {
        return game::isQuizType(type) || type == fleet::kMsgFleetCommand ||
               type == fleet::kMsgFleetInfo || meshnet::isMeshType(type);
    }

    // A type of the buzzer family's pre-1.0 frames.
    static bool _buzzerType(uint8_t type) {
        return game::isQuizType(type) || fleet::isFleetFrameType(type) || meshnet::isMeshType(type);
    }

    static bool _routeFrameOk(const uint8_t* data, size_t len) {
        if (len < 1) return false;
        if (meshnet::isMeshType(data[0])) return meshnet::meshFrameLenOk(data, len);
        if (data[0] == fleet::kMsgFleetCommand) return fleet::fleetFrameLenOk(data, len);
        return game::quizFrameLenOk(data, len);
    }

    // Charging mode and standby leave Presence, Hello and mesh beacons
    // alone, but they still count as "peer heard" for the channel lock: a
    // device that boots on the charger searches the channel too and finds
    // the hub and the active devices that way.
    static void _heardFleetOnly(const uint8_t* mac, uint8_t type) {
        if (_instance->_quiet || !_instance->_fleetOnly || !_instance->_onPeerHeard) return;
        if (type == (uint8_t)MsgType::Presence || type == (uint8_t)MsgType::Hello ||
            type == meshnet::kMsgBeacon)
            _instance->_onPeerHeard(mac);
    }

    // What a device in a game session or in fleet-only mode handles.
    bool _receives(uint8_t type) const {
        if (_quiet) return _quietType(type);
        if (_fleetOnly) return fleet::isFleetFrameType(type) || type == game::kMsgQuizInvite;
        return true;
    }
#endif

    void _addBroadcastPeer() {
        esp_now_peer_info_t peer{};
        memset(peer.peer_addr, 0xFF, 6);
        peer.channel = 0;
        peer.encrypt = false;
        esp_now_add_peer(&peer);
    }

    void _sendConfigChunks(const uint8_t* targetMac, const uint8_t* data, size_t len) {
        uint16_t totalChunks =
            (uint16_t)((len + CONFIG_CHUNK_DATA_SIZE - 1) / CONFIG_CHUNK_DATA_SIZE);
        for (uint16_t i = 0; i < totalChunks; i++) {
            ConfigChunkMsg msg;
            memcpy(msg.targetMac, targetMac, 6);
            msg.chunkIndex = i;
            msg.totalChunks = totalChunks;
            size_t offset = (size_t)i * CONFIG_CHUNK_DATA_SIZE;
            size_t chunkLen = min((size_t)CONFIG_CHUNK_DATA_SIZE, len - offset);
            msg.dataLen = (uint16_t)chunkLen;
            memcpy(msg.data, data + offset, chunkLen);
            _send(&msg, sizeof(msg));
            if (i < totalChunks - 1) delay(20);
        }
        Logger::i("[mesh] config push: %u bytes in %u chunks", (unsigned)len, totalChunks);
    }

    // Advances pushConfigSecureToAll()'s fan-out queue by starting the handshake
    // with the next peer, if any remain.
    void _advancePushQueue() {
        if (_pushQueueIdx >= _pushQueueCount) {
            _pushQueueJson = "";
            return;
        }
        pushConfigSecure(_pushQueueMacs[_pushQueueIdx++], _pushQueueJson.c_str());
    }

    // Finds the inbound session slot for `mac`, reusing an existing entry for
    // that peer, an empty slot, or the oldest expired one, in that order.
    InboundSession* _findInboundSlot(const uint8_t* mac) {
        for (auto& s : _inSessions)
            if (s.valid && memcmp(s.mac, mac, 6) == 0) return &s;
        for (auto& s : _inSessions)
            if (!s.valid) return &s;
        InboundSession* oldest = &_inSessions[0];
        for (auto& s : _inSessions)
            if (s.establishedAt < oldest->establishedAt) oldest = &s;
        return oldest;
    }

    // A peer wants to push us config: derive the session key immediately (we
    // never need to wait, since we already have their public key) and reply
    // with ours so they can derive the same key on their end.
    void _onKeyExchangeInit(const uint8_t* srcMac, const KeyExchangeInitMsg* m) {
        mbedtls_ecdh_context ctx;
        uint8_t myPub[ECDH_PUBKEY_LEN];
        if (!MeshCrypto::beginExchange(ctx, myPub)) {
            Logger::e("[mesh] ecdh keygen failed (responder)");
            return;
        }
        uint8_t key[MeshCrypto::AES_KEY_LEN];
        if (!MeshCrypto::finishExchange(ctx, m->pubKey, key)) {
            Logger::e("[mesh] ecdh exchange failed (responder)");
            return;
        }
        InboundSession* slot = _findInboundSlot(srcMac);
        memcpy(slot->mac, srcMac, 6);
        memcpy(slot->key, key, sizeof(key));
        slot->establishedAt = millis();
        slot->valid = true;
        memset(key, 0, sizeof(key));

        KeyExchangeRespMsg resp;
        memcpy(resp.targetMac, srcMac, 6);
        resp.sessionId = m->sessionId;
        memcpy(resp.pubKey, myPub, ECDH_PUBKEY_LEN);
        _send(&resp, sizeof(resp));
    }

    // The peer we're pushing config to replied with their public key: derive
    // the shared key, encrypt the pending JSON payload, and send it as chunks.
    void _onKeyExchangeResp(const KeyExchangeRespMsg* m) {
        if (!_outPush.active || m->sessionId != _outPush.sessionId) return;
        uint8_t key[MeshCrypto::AES_KEY_LEN];
        bool ok = MeshCrypto::finishExchange(_outPush.ctx, m->pubKey, key);
        _outPush.active = false;  // ctx already freed by finishExchange
        if (!ok) {
            Logger::e("[mesh] ecdh exchange failed (initiator)");
            _advancePushQueue();
            return;
        }
        size_t plainLen = _outPush.json.length();
        size_t encCap = plainLen + MeshCrypto::NONCE_LEN + MeshCrypto::TAG_LEN;
        uint8_t* enc = new (std::nothrow) uint8_t[encCap];
        size_t encLen = 0;
        if (!enc) {
            Logger::e("[mesh] config push: out of memory encrypting %u bytes", (unsigned)plainLen);
        } else if (MeshCrypto::encrypt(key, (const uint8_t*)_outPush.json.c_str(), plainLen, enc,
                                       encLen)) {
            _sendConfigChunks(_outPush.targetMac, enc, encLen);
        } else {
            Logger::e("[mesh] config encrypt failed");
        }
        delete[] enc;
        memset(key, 0, sizeof(key));
        _advancePushQueue();
    }

    bool _anyProximity() {
        bool found = false;
        Config::forEachLightUntil([&](uint8_t, LightHardwareConfig& l) -> bool {
            GroupConfig* g = Config::group(l.groupId);
            if (g && g->light.mode == GroupMode::Proximity) {
                found = true;
                return false;
            }
            return true;
        });
        return found;
    }

    MeshPolicyState _currentMeshPolicyState() const {
        MeshPolicyState state;
        state.singleClientMode = Config::get().wifiSingleClientMode;
        state.revision = Config::get().wifiPolicyRevision;
        memcpy(state.originMac, Config::get().wifiPolicyOriginMac, sizeof(state.originMac));
        return state;
    }

    static MeshPolicyState _stateFromMsg(const MeshPolicyMsg& msg) {
        MeshPolicyState state;
        state.singleClientMode = msg.wifiSingleClientMode != 0;
        state.revision = msg.revision;
        memcpy(state.originMac, msg.originMac, sizeof(state.originMac));
        return state;
    }

    static int _compareMeshPolicyState(const MeshPolicyState& a, const MeshPolicyState& b) {
        if (a.revision != b.revision) return a.revision > b.revision ? 1 : -1;
        int macCmp = memcmp(a.originMac, b.originMac, sizeof(a.originMac));
        if (macCmp != 0) return macCmp > 0 ? 1 : -1;
        if (a.singleClientMode == b.singleClientMode) return 0;
        return a.singleClientMode ? 1 : -1;
    }

    void _reconcileMeshPolicy(const MeshPolicyState& remote) {
        MeshPolicyState local = _currentMeshPolicyState();
        int cmp = _compareMeshPolicyState(remote, local);
        if (cmp > 0) {
            if (_onMeshPolicy) _onMeshPolicy(remote);
        } else if (cmp < 0) {
            broadcastMeshPolicy(local);
        }
    }

    // Merges an incoming GroupSync via Config::applyGroupSync, then — if our
    // revision turned out to be ahead of the sender's — re-broadcasts our
    // (winning) local state so the sender/mesh self-heals immediately instead
    // of waiting for the next periodic re-advertisement.
    //
    // Skips the merge (and its Config::save()) entirely when remote has
    // nothing newer than what we already have — otherwise the 15s periodic
    // re-advertisement from every peer would trigger a flash write here on
    // every tick even when nothing actually changed.
    void _reconcileGroupSync(const GroupConfig& remote) {
        if (remote.id >= MAX_GROUPS || !_onGroupSync) return;
        const GroupConfig& local = Config::get().groups[remote.id];
        bool remoteAhead = !local.exists || Config::compareGroupRevision(remote, local) > 0;
        if (remoteAhead) _onGroupSync(remote);
        if (Config::compareGroupRevision(local, remote) > 0) broadcastGroupSync(local);
    }

    // Mirrors _reconcileGroupSync for AudioGroupConfig.
    void _reconcileAudioGroupSync(const AudioGroupConfig& remote) {
        if (remote.id >= MAX_AUDIO_GROUPS || !_onAudioGroupSync) return;
        const AudioGroupConfig& local = Config::get().audioGroups[remote.id];
        bool remoteAhead = !local.exists || Config::compareAudioGroupRevision(remote, local) > 0;
        if (remoteAhead) _onAudioGroupSync(remote);
        if (Config::compareAudioGroupRevision(local, remote) > 0) broadcastAudioGroupSync(local);
    }

    template <typename T>
    static bool _hasExactLen(int len) {
        return len == (int)sizeof(T);
    }

    static bool _hasVariableArrayLen(int len, size_t headerLen, size_t itemCount, size_t itemSize,
                                     size_t maxCount) {
        return itemCount <= maxCount && (size_t)len >= headerLen + itemCount * itemSize;
    }

    static bool _hasVariablePayloadLen(int len, size_t headerLen, size_t payloadLen,
                                       size_t payloadCap) {
        return payloadLen <= payloadCap && (size_t)len >= headerLen + payloadLen;
    }

    void _sendPresence() {
        PresenceMsg msg;
        msg.type = MsgType::Presence;
        msg.sceneSyncEnabled = Config::get().sceneSyncEnabled ? 1 : 0;
        strlcpy(msg.name, Config::get().deviceName, sizeof(msg.name));
        msg.wifiConnected =
            (_wifiConnectedProvider ? _wifiConnectedProvider() : (WiFi.status() == WL_CONNECTED))
                ? 1
                : 0;
        msg.hasWifiNetworks = (Config::wifiCount() > 0) ? 1 : 0;
        msg.wifiConnecting = (_wifiAttemptingProvider && _wifiAttemptingProvider()) ? 1 : 0;
        BatteryMonitor::Status bs =
            _batteryStatusProvider ? _batteryStatusProvider() : BatteryMonitor::Status{};
        msg.batteryPresent = bs.present ? 1 : 0;
        msg.batteryPercent = bs.percent;
        msg.batteryCharging = (bs.state == BatteryMonitor::State::Charging) ? 1 : 0;
        strlcpy(msg.fwVersion, FW_VERSION, sizeof(msg.fwVersion));
        const auto& us = Updater::status();
        msg.fwState = (uint8_t)(us.state == Updater::State::Checking      ? FwState::Checking
                                : us.state == Updater::State::Downloading ? FwState::Downloading
                                : us.state == Updater::State::Error       ? FwState::Error
                                : us.state == Updater::State::Done        ? FwState::Done
                                                                          : FwState::Idle);

        msg.lightCount = 0;
        for (uint8_t i = 0; i < MAX_LIGHTS; i++) {
            msg.lightGroupIds[i] = 0xFF;
            msg.lightNames[i][0] = '\0';
        }
        Config::forEachLight([&](uint8_t, LightHardwareConfig& l) {
            if (msg.lightCount < MAX_LIGHTS) {
                uint8_t slot = msg.lightCount++;
                msg.lightGroupIds[slot] = l.groupId;
                strlcpy(msg.lightNames[slot], l.name, 20);
            }
        });

        msg.hasSound = 0;
        msg.soundAudioGroupId = 0;
        msg.soundVolume = 0;
        msg.soundVolumeOverrideEnabled = 0;
        msg.soundName[0] = '\0';
        Config::forEachSound([&](uint8_t, SoundHardwareConfig& s) {
            msg.hasSound = 1;
            msg.soundAudioGroupId = s.audioGroupId;
            msg.soundVolume = Config::effectiveSoundVolume(s);
            msg.soundVolumeOverrideEnabled = s.volumeOverrideEnabled ? 1 : 0;
            strlcpy(msg.soundName, s.name, sizeof(msg.soundName));
        });

        _send(&msg, sizeof(msg));
    }

    // Broadcast alongside _sendPresence() every heartbeat, unconditionally,
    // by every device regardless of onboarding state — see HelloMsg's comment
    // in MeshTypes.h. This is what lets a device on incompatible firmware
    // still be discovered, channel-locked onto, and offered a config push /
    // update nudge.
    void _sendHello() {
        HelloMsg msg;
        strlcpy(msg.name, Config::get().deviceName, sizeof(msg.name));
        strlcpy(msg.fwVersion, FW_VERSION, sizeof(msg.fwVersion));
        msg.wifiConnected =
            (_wifiConnectedProvider ? _wifiConnectedProvider() : (WiFi.status() == WL_CONNECTED))
                ? 1
                : 0;
        msg.hasWifiNetworks = (Config::wifiCount() > 0) ? 1 : 0;
        _send(&msg, sizeof(msg));
    }

    // Returns true if this device has the lowest MAC among online peers that also
    // have a light in groupId. The lowest-MAC device acts as the phase-sync master.
    bool _isSyncMaster(uint8_t groupId) {
        uint8_t ownMac[6];
        WiFi.macAddress(ownMac);
        for (const auto& p : peers) {
            if (!p.online()) continue;
            bool inGroup = false;
            for (uint8_t i = 0; i < p.lightCount && i < MAX_LIGHTS; i++)
                if (p.lightGroupIds[i] == groupId) {
                    inGroup = true;
                    break;
                }
            if (!inGroup) continue;
            if (memcmp(p.mac, ownMac, 6) < 0) return false;
        }
        return true;
    }

    void _setSnifferEnabled(bool enable) {
        if (enable == _snifferRunning) return;
        if (enable) {
            wifi_promiscuous_filter_t f = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT};
            esp_wifi_set_promiscuous_filter(&f);
            esp_wifi_set_promiscuous(true);
            esp_wifi_set_promiscuous_rx_cb(_promiscuousRecv);
            Logger::i("[mesh] proximity sniffer started");
        } else {
            esp_wifi_set_promiscuous(false);
            Logger::i("[mesh] proximity sniffer stopped");
        }
        _snifferRunning = enable;
    }

    static void _promiscuousRecv(void* buf, wifi_promiscuous_pkt_type_t type) {
        if (type != WIFI_PKT_MGMT || !_instance) return;
        const auto* pkt = (const wifi_promiscuous_pkt_t*)buf;
        if (pkt->rx_ctrl.sig_len < 16) return;
        if ((pkt->payload[0] & 0xFC) != 0xD0) return;
        _instance->peers.updateRssi(pkt->payload + 10, (int8_t)pkt->rx_ctrl.rssi);
    }

    static void _onRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
        if (len < 1 || !_instance) return;
        const uint8_t* mac = info->src_addr;
        MsgType type = (MsgType)data[0];
#if FEATURE_GAME
        if (data[0] == core::kMagic) {
            _onCoreFrame(info, data, len);
            return;
        }
        if (_buzzerType(data[0])) {
            _onLegacy(info, data, len);
            return;
        }
        if (!_instance->_receives(data[0])) {
            _heardFleetOnly(mac, data[0]);
            return;
        }
#endif

        switch (type) {
            case MsgType::Presence: {
                if (!_hasExactLen<PresenceMsg>(len)) return;
                auto* m = (PresenceMsg*)data;
                if (m->version != PRESENCE_MSG_VERSION) {
                    // Mismatched firmware — same-firmware-only policy (see
                    // docs/mesh-compatibility.md), so this frame is rejected.
                    // The sender is still discoverable via HelloMsg; this is
                    // purely a diagnostic so a mismatch like this is visible
                    // in the log instead of just "peers don't see each other".
                    Logger::w(
                        "[mesh] presence from %02x:%02x:%02x:%02x:%02x:%02x rejected: version %u "
                        "!= %u (mismatched firmware — see docs/mesh-compatibility.md)",
                        mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], m->version,
                        PRESENCE_MSG_VERSION);
                    return;
                }
                bool isNew = _instance->peers.update(
                    mac, m->name, m->lightCount, m->lightGroupIds, m->lightNames,
                    m->sceneSyncEnabled != 0, m->wifiConnected != 0, m->fwVersion,
                    (FwState)m->fwState, m->hasWifiNetworks != 0, m->wifiConnecting != 0,
                    m->batteryPresent != 0, m->batteryPercent, m->batteryCharging != 0,
                    m->hasSound != 0, m->soundAudioGroupId, m->soundVolume,
                    m->soundVolumeOverrideEnabled != 0, m->soundName);
                if (_instance->_onPeerHeard) _instance->_onPeerHeard(mac);
                if (_instance->_onPresence) _instance->_onPresence(mac, m->name, isNew);
                if (isNew) {
                    _instance->broadcastAllGroups();
                    _instance->broadcastAllAudioGroups();
                    _instance->broadcastMeshPolicy(_instance->_currentMeshPolicyState());
                }
                break;
            }
            case MsgType::Hello: {
                // Frozen, cross-firmware discovery frame — see HelloMsg's
                // comment in MeshTypes.h. Exact-size check is safe forever
                // here since this struct is never allowed to change.
                if (!_hasExactLen<HelloMsg>(len)) return;
                auto* m = (HelloMsg*)data;
                // name/fwVersion have no guaranteed wire-level null
                // terminator — an unauthenticated, crafted frame with no
                // zero byte in either field would make the strlcpy() calls
                // inside updateHello() scan past this buffer looking for
                // one. Reject rather than trust the sender; this is the one
                // place that matters since HelloMsg's wire format can never
                // change again.
                if (!memchr(m->name, 0, sizeof(m->name)) ||
                    !memchr(m->fwVersion, 0, sizeof(m->fwVersion)))
                    return;
                bool isNew = _instance->peers.updateHello(
                    mac, m->name, m->fwVersion, m->wifiConnected != 0, m->hasWifiNetworks != 0);
                // Counts as "peer heard" for channel-lock purposes the same
                // as a valid Presence did (see ChannelManager::onPeerHeard) —
                // unlike Presence, this isn't gated on schema compatibility,
                // so channel convergence no longer depends on it either.
                if (_instance->_onPeerHeard) _instance->_onPeerHeard(mac);
                if (isNew && _instance->_onHelloPeer)
                    _instance->_onHelloPeer(mac, m->name, m->fwVersion);
                break;
            }
            case MsgType::LightConfig: {
                if (len < (int)sizeof(LightConfigMsg)) return;
                auto* m = (LightConfigMsg*)data;
                if (m->groupId == _instance->_lastSentGroup &&
                    m->config.seq == _instance->_lastSentSeq)
                    return;
                Logger::d("[mesh] light config rx group %u pattern %u seq %u", m->groupId,
                          (uint8_t)m->config.pattern, m->config.seq);
                if (_instance->_onLightConfig) _instance->_onLightConfig(m->groupId, m->config);
                break;
            }
            case MsgType::SetGroup: {
                if (len < (int)sizeof(SetGroupMsg)) return;
                auto* m = (SetGroupMsg*)data;
                Logger::i(
                    "[mesh] set-group rx: target %02x:%02x:%02x:%02x:%02x:%02x light %u → group %u",
                    m->targetMac[0], m->targetMac[1], m->targetMac[2], m->targetMac[3],
                    m->targetMac[4], m->targetMac[5], m->lightIndex, m->groupId);
                if (_instance->_onSetGroup)
                    _instance->_onSetGroup(m->targetMac, m->lightIndex, m->groupId);
                _instance->peers.updateLightGroup(mac, m->lightIndex, m->groupId);
                break;
            }
            case MsgType::SetSoundGroup: {
                if (len < (int)sizeof(SetSoundGroupMsg)) return;
                auto* m = (SetSoundGroupMsg*)data;
                if (_instance->_onSetSoundGroup)
                    _instance->_onSetSoundGroup(m->targetMac, m->audioGroupId);
                break;
            }
            case MsgType::SetVolume: {
                if (len < (int)sizeof(SetVolumeMsg)) return;
                auto* m = (SetVolumeMsg*)data;
                if (_instance->_onSetVolume)
                    _instance->_onSetVolume(m->targetMac, m->volume, m->overrideEnabled != 0);
                break;
            }
            case MsgType::GroupSync: {
                if (len < (int)sizeof(GroupSyncMsg)) return;
                auto* m = (GroupSyncMsg*)data;
                Logger::v("[mesh] group-sync rx: group %u \"%s\" exists=%d rev=%lu", m->group.id,
                          m->group.name, m->group.exists, (unsigned long)m->group.revision);
                _instance->_reconcileGroupSync(m->group);
                break;
            }
            case MsgType::PhaseSync: {
                if (len < (int)sizeof(PhaseSyncMsg)) return;
                auto* m = (PhaseSyncMsg*)data;
                if (_instance->_onPhaseSync) _instance->_onPhaseSync(m->groupId, m->phase);
                break;
            }
            case MsgType::ProximityPing:
                if (!_hasExactLen<ProximityPingMsg>(len)) return;
                break;
            case MsgType::SceneManifest: {
                if (len < (int)offsetof(SceneManifestMsg, entries)) return;
                auto* m = (SceneManifestMsg*)data;
                if (!_hasVariableArrayLen(len, offsetof(SceneManifestMsg, entries), m->count,
                                          sizeof(SceneManifestEntry), MANIFEST_ENTRIES_PER_MSG))
                    return;
                if (_instance->_onSceneManifest) _instance->_onSceneManifest(mac, m);
                break;
            }
            case MsgType::SceneRequest: {
                if (len < (int)sizeof(SceneRequestMsg)) return;
                auto* m = (SceneRequestMsg*)data;
                if (_instance->_onSceneRequest) _instance->_onSceneRequest(mac, m->id);
                break;
            }
            case MsgType::SceneChunk: {
                if (len < (int)offsetof(SceneChunkMsg, data)) return;
                auto* m = (SceneChunkMsg*)data;
                if (!_hasVariablePayloadLen(len, offsetof(SceneChunkMsg, data), m->dataLen,
                                            CHUNK_DATA_SIZE))
                    return;
                if (_instance->_onSceneChunk) _instance->_onSceneChunk(m);
                break;
            }
            case MsgType::SceneForceSet: {
                if (len < (int)sizeof(SceneForceSetMsg)) return;
                auto* m = (SceneForceSetMsg*)data;
                if (_instance->_onSceneForceSet) _instance->_onSceneForceSet(m->id, m->hash);
                break;
            }
            case MsgType::SceneEditPush: {
                if (len < (int)sizeof(SceneEditPushMsg)) return;
                auto* m = (SceneEditPushMsg*)data;
                if (_instance->_onSceneEditPush)
                    _instance->_onSceneEditPush(mac, m->id, m->prevHash);
                break;
            }
            case MsgType::RequestManifest: {
                if (!_hasExactLen<RequestManifestMsg>(len)) return;
                if (_instance->_onRequestManifest) _instance->_onRequestManifest();
                break;
            }
            case MsgType::SetSceneSync: {
                if (len < (int)sizeof(SetSceneSyncMsg)) return;
                auto* m = (SetSceneSyncMsg*)data;
                uint8_t own[6];
                WiFi.macAddress(own);
                if (memcmp(m->targetMac, own, 6) == 0) {
                    if (_instance->_onSetSceneSync) _instance->_onSetSceneSync(m->enabled != 0);
                }
                break;
            }
            case MsgType::ConfigChunk: {
                if (len < (int)offsetof(ConfigChunkMsg, data)) return;
                auto* m = (ConfigChunkMsg*)data;
                if (!_hasVariablePayloadLen(len, offsetof(ConfigChunkMsg, data), m->dataLen,
                                            CONFIG_CHUNK_DATA_SIZE))
                    return;
                if (_instance->_onConfigChunk) _instance->_onConfigChunk(mac, m);
                break;
            }
            case MsgType::TriggerUpdate: {
                if (len < (int)sizeof(TriggerUpdateMsg)) return;
                auto* m = (TriggerUpdateMsg*)data;
                uint8_t own[6];
                WiFi.macAddress(own);
                if (memcmp(m->targetMac, own, 6) == 0) {
                    Logger::i("[mesh] trigger-update rx");
                    if (_instance->_onTriggerUpdate) _instance->_onTriggerUpdate();
                }
                break;
            }
            case MsgType::CheckUpdate: {
                if (len < (int)sizeof(CheckUpdateMsg)) return;
                auto* m = (CheckUpdateMsg*)data;
                uint8_t own[6];
                WiFi.macAddress(own);
                if (memcmp(m->targetMac, own, 6) == 0) {
                    Logger::i("[mesh] check-update rx");
                    if (_instance->_onCheckUpdate) _instance->_onCheckUpdate();
                }
                break;
            }
            case MsgType::TimeSync: {
                if (len < (int)sizeof(TimeSyncMsg)) return;
                auto* m = (TimeSyncMsg*)data;
                if (_instance->_onTimeSync) _instance->_onTimeSync(m->epoch);
                break;
            }
            case MsgType::KeyExchangeInit: {
                if (len < (int)sizeof(KeyExchangeInitMsg)) return;
                auto* m = (KeyExchangeInitMsg*)data;
                uint8_t own[6];
                WiFi.macAddress(own);
                if (memcmp(m->targetMac, own, 6) == 0) _instance->_onKeyExchangeInit(mac, m);
                break;
            }
            case MsgType::KeyExchangeResp: {
                if (len < (int)sizeof(KeyExchangeRespMsg)) return;
                auto* m = (KeyExchangeRespMsg*)data;
                uint8_t own[6];
                WiFi.macAddress(own);
                if (memcmp(m->targetMac, own, 6) == 0) _instance->_onKeyExchangeResp(m);
                break;
            }
            case MsgType::MeshPolicy: {
                if (len < (int)sizeof(MeshPolicyMsg)) return;
                auto* m = (MeshPolicyMsg*)data;
                _instance->_reconcileMeshPolicy(_stateFromMsg(*m));
                break;
            }
            case MsgType::WifiRetry: {
                if (!_hasExactLen<WifiRetryMsg>(len)) return;
                if (_instance->_onWifiRetry) _instance->_onWifiRetry();
                break;
            }
            case MsgType::MeshSearch: {
                if (!_hasExactLen<MeshSearchMsg>(len)) return;
                if (_instance->_onMeshSearch) _instance->_onMeshSearch();
                break;
            }
            case MsgType::AudioGroupSync: {
                if (len < (int)sizeof(AudioGroupSyncMsg)) return;
                auto* m = (AudioGroupSyncMsg*)data;
                _instance->_reconcileAudioGroupSync(m->group);
                break;
            }
            case MsgType::PlaylistManifest: {
                if (len < (int)offsetof(PlaylistManifestMsg, entries)) return;
                auto* m = (PlaylistManifestMsg*)data;
                if (!_hasVariableArrayLen(len, offsetof(PlaylistManifestMsg, entries), m->count,
                                          sizeof(PlaylistManifestEntry),
                                          PLAYLIST_MANIFEST_ENTRIES_PER_MSG))
                    return;
                if (_instance->_onPlaylistManifest) _instance->_onPlaylistManifest(mac, m);
                break;
            }
            case MsgType::PlaylistRequest: {
                if (len < (int)sizeof(PlaylistRequestMsg)) return;
                auto* m = (PlaylistRequestMsg*)data;
                if (_instance->_onPlaylistRequest) _instance->_onPlaylistRequest(mac, m->id);
                break;
            }
            case MsgType::PlaylistChunk: {
                if (len < (int)offsetof(PlaylistChunkMsg, data)) return;
                auto* m = (PlaylistChunkMsg*)data;
                if (!_hasVariablePayloadLen(len, offsetof(PlaylistChunkMsg, data), m->dataLen,
                                            PLAYLIST_CHUNK_DATA_SIZE))
                    return;
                if (_instance->_onPlaylistChunk) _instance->_onPlaylistChunk(m);
                break;
            }
            case MsgType::PlaylistForceSet: {
                if (len < (int)sizeof(PlaylistForceSetMsg)) return;
                auto* m = (PlaylistForceSetMsg*)data;
                if (_instance->_onPlaylistForceSet) _instance->_onPlaylistForceSet(m->id, m->hash);
                break;
            }
            case MsgType::PlaylistEditPush: {
                if (len < (int)sizeof(PlaylistEditPushMsg)) return;
                auto* m = (PlaylistEditPushMsg*)data;
                if (_instance->_onPlaylistEditPush)
                    _instance->_onPlaylistEditPush(mac, m->id, m->prevHash);
                break;
            }
            case MsgType::RequestPlaylistManifest: {
                if (!_hasExactLen<RequestPlaylistManifestMsg>(len)) return;
                if (_instance->_onRequestPlaylistManifest) _instance->_onRequestPlaylistManifest();
                break;
            }
            case MsgType::SetPlaylistSync: {
                if (len < (int)sizeof(SetPlaylistSyncMsg)) return;
                auto* m = (SetPlaylistSyncMsg*)data;
                uint8_t own[6];
                WiFi.macAddress(own);
                if (memcmp(m->targetMac, own, 6) == 0) {
                    if (_instance->_onSetPlaylistSync)
                        _instance->_onSetPlaylistSync(m->enabled != 0);
                }
                break;
            }
            case MsgType::PlayAudio: {
                if (len < (int)sizeof(PlayAudioMsg)) return;
                auto* m = (PlayAudioMsg*)data;
                if (_instance->_onPlayAudio) _instance->_onPlayAudio(*m);
                break;
            }
            case MsgType::StopAudio: {
                if (len < (int)sizeof(StopAudioMsg)) return;
                auto* m = (StopAudioMsg*)data;
                if (_instance->_onStopAudio) _instance->_onStopAudio(m->audioGroupId);
                break;
            }
            case MsgType::GenericEvent: {
                if (len < (int)sizeof(GenericEventMsg)) return;
                auto* m = (GenericEventMsg*)data;
                if (_instance->_onGenericEvent)
                    _instance->_onGenericEvent(mac, m->eventType, m->payload);
                break;
            }
            default:
                Logger::w("[mesh] unknown msg type %u len %d", (uint8_t)type, len);
                break;
        }
    }

#if FEATURE_GAME
    // A core frame: checked, opened and handed on by kind.
    static void _onCoreFrame(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
        core::Link* link = _instance->_core;
        if (!link || len > (int)core::kFrameMax) return;
        uint8_t buf[core::kFrameMax];
        memcpy(buf, data, (size_t)len);
        core::Received r = link->unwrap(buf, (size_t)len, millis());
        int8_t rssi = info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0;
        bool toMe = _toMe(info);
        switch (r.what) {
            case core::Received::What::Message:
                if (!_instance->_receives(r.body[0])) {
                    _heardFleetOnly(info->src_addr, r.body[0]);
                    return;
                }
                _onGameFrame(info, r.body, (int)r.len);
                return;
            case core::Received::What::Core:
            case core::Received::What::Pass:
                if (_instance->_onCore) _instance->_onCore(info->src_addr, toMe, r, rssi);
                // Sealed frames with up or down go on, whatever their kind.
                if (r.sealed && (r.h.flags & (core::kUp | core::kDown)) && _instance->_onPass)
                    _instance->_onPass(info->src_addr, toMe, r, rssi);
                return;
            default:
                return;
        }
    }

    // A pre-1.0 frame of the buzzer family: only FleetStatus and FleetInfo,
    // for the device lists.
    static void _onLegacy(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
        if (data[0] != fleet::kMsgFleetStatus && data[0] != fleet::kMsgFleetInfo) return;
        if (!fleet::fleetFrameLenOk(data, (size_t)len)) return;
        if (data[0] == fleet::kMsgFleetStatus && _instance->_onPeerHeard)
            _instance->_onPeerHeard(info->src_addr);
        int8_t rssi = info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0;
        if (_instance->_onLegacyFleet) _instance->_onLegacyFleet(info->src_addr, data, len, rssi);
    }

    // A 1.0 module message, in its pre-1.0 layout.
    static void _onGameFrame(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
        const uint8_t* mac = info->src_addr;
        MsgType type = (MsgType)data[0];
        switch (type) {
            case MsgType::QuizInvite:
            case MsgType::QuizState:
            case MsgType::QuizReport:
            case MsgType::QuizStatus:
            case MsgType::QuizAdmit:
            case MsgType::QuizRelease:
            case MsgType::QuizChannel:
            case MsgType::QuizKeys:
            case MsgType::QuizRules:
            case MsgType::QuizTeacher:
            case MsgType::QuizLive:
            case MsgType::QuizShow:
            case MsgType::QuizScene:
            case MsgType::QuizEffect:
            case MsgType::QuizDirect:
            case MsgType::QuizLeds:
            case MsgType::QuizRaw:
            case MsgType::QuizLocal:
            case MsgType::QuizMarks:
            case MsgType::QuizSound:
            case MsgType::QuizLooks:
            case MsgType::QuizTilt:
            case MsgType::QuizPalette:
            case MsgType::QuizKeyColors:
            case MsgType::HubSync: {
                if (!game::quizFrameLenOk(data, (size_t)len)) return;
                int8_t rssi = info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0;
                if (_instance->_onRouteFrame)
                    _instance->_onRouteFrame(mac, _toMe(info), data, len, rssi);
                else if (_instance->_onQuizFrame)
                    _instance->_onQuizFrame(data, len, rssi);
                break;
            }
            case MsgType::MeshBeacon:
            case MsgType::MeshTopo:
            case MsgType::MeshFleetUp:
            case MsgType::MeshTrace: {
                if (!meshnet::meshFrameLenOk(data, (size_t)len)) return;
                int8_t rssi = info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0;
                if (_instance->_onRouteFrame)
                    _instance->_onRouteFrame(mac, _toMe(info), data, len, rssi);
                break;
            }
            case MsgType::FleetStatus:
            case MsgType::FleetCommand:
            case MsgType::FleetInfo: {
                if (!fleet::fleetFrameLenOk(data, (size_t)len)) return;
                // A FleetStatus counts as "peer heard" for the channel lock,
                // like Presence and Hello: devices in charging mode send
                // nothing else.
                if (type == MsgType::FleetStatus && _instance->_onPeerHeard)
                    _instance->_onPeerHeard(mac);
                int8_t rssi = info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0;
                if (_instance->_onFleetFrame) _instance->_onFleetFrame(mac, data, len, rssi);
                break;
            }
            default:
                return;
        }
    }
#endif

    static void _onSent(const esp_now_send_info_t* info, esp_now_send_status_t status) {
#if FEATURE_GAME
        if (_instance && _instance->_onSendResult && info && info->des_addr)
            _instance->_onSendResult(info->des_addr, status == ESP_NOW_SEND_SUCCESS);
#endif
        if (status != ESP_NOW_SEND_SUCCESS) Logger::d("[mesh] send failed");
    }

#if FEATURE_GAME
    static bool _toMe(const esp_now_recv_info_t* info) {
        return info->des_addr && (info->des_addr[0] & 1) == 0;
    }
#endif
};

inline MeshManager* MeshManager::_instance = nullptr;
