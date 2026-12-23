// bgm_player.cpp -- see bgm_player.h. Build-time dependencies are the same libraries Ufin itself links:
// FFmpeg (avformat/avcodec/swresample/avutil), Ufin's HttpStreamIO + Decoder, JellyfinClient and net_conn.
#include "bgm_player.h"
#include "bgm_favorites.h"
#include "bgm_playback_ext.h"
#include "bgm_playerview.h"

#include <sys/stat.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/frame.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
}

#include <audiobridge/audiobridge.h>

#include "bgm_account.h"
#include "bgm_core.h"
#include "bgm_log.h"
#include "bgm_paths.h"
#include "jellyfin_client.h"
#include "library_logic.h"
#include "media/decoder.h"
#include "media/http_stream_io.h"
#include "net_conn.h"

namespace bgm {

namespace {

using Clock = std::chrono::steady_clock;
constexpr int kOutRate = 48000;
constexpr uint32_t kStreamBufferMs = 1300;      // AudioBridge rounds the ring up to a power of two (65536 frames = 256 KiB)
constexpr int64_t kEarlyEndSlackMs = 4000;      // a track that stops this much before its length was cut off
constexpr int kPausedDropSeconds = 60;          // drop the HTTP connection after this long paused; reconnect on resume
constexpr unsigned kSaveIntervalSeconds = 20;

enum Bits : unsigned {
    kPlayPause = 1u << 0, kPlay = 1u << 1, kPause = 1u << 2, kNext = 1u << 3, kPrev = 1u << 4, kVolUp = 1u << 5, kVolDown = 1u << 6,
    kPlayRequest = 1u << 7,     // a "Pick music" request is waiting in Player::requestTracks_
    kSeekBack = 1u << 8, kSeekFwd = 1u << 9, kFavorite = 1u << 10,
    kEnqueueRequest = 1u << 11, // Player::requestEnqueue_
    kClearAdded = 1u << 12, kSleepRequest = 1u << 13
};

float volumeToGain(int percent) { const float v = (float)percent / 100.0f; return v * v; } // quadratic: a more usable slider

void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

long long fileTime(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_mtime : 0;
}

bool readWholeFile(const char* path, std::string& out) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    out.clear();
    char buf[2048];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0 && out.size() < 512 * 1024) out.append(buf, n);
    std::fclose(f);
    return true;
}

} // namespace

// Everything the worker thread owns lives here, so no other thread can touch it.
struct Player::Impl {
    enum class End { Finished, Skipped, Previous, Replaced, Seek, Interrupted, Failed, Quit };
    explicit Impl(Player& p) : self(p) {}
    Player& self;
    Settings settings;
    unsigned seenSettingsGen = 0;

    AB_Stream stream = 0;
    bool abOk = false;

    Account account;
    std::unique_ptr<JellyfinClient> client;
    unsigned long long configStampSeen = 0;
    std::unique_ptr<Queue> queue;
    NowPlaying now;
    int64_t resumeMs = 0;                  // where the next stream of the current track starts
    int failures = 0, consecutiveSkips = 0;
    bool wantPlay = false;                 // the user's intent: music on / off
    bool wasEnabled = true;
    bool userPaused = false;
    uint64_t submittedTotal = 0;
    Clock::time_point lastSave = Clock::now();
    End pendingNav = End::Finished;        // a Next / Previous / Replaced request that has not been acted on yet
    std::unique_ptr<Queue> pendingQueue;   // from the "Pick music" menu: becomes `queue` at the top of playLoop
    std::string reportedId;                // the track Jellyfin was told is playing (empty = none)
    int64_t reportedRunTicks = 0;
    bool reportedPaused = false;           // what the server was last told about pause
    Clock::time_point lastProgressTick{};  // status position refresh (twice a second)
    Clock::time_point lastProgressReport{};
    Clock::time_point reportBackoffUntil{};
    std::string shownNotification;         // the permanent notification as it is on screen
    bool notificationShown = false;
    // songs added with "play next" / "add to queue": they play after the current song, before the rest of the queue
    playback::UserQueue userQueue;
    bool playingInjected = false;          // `injected` (one of those) is what plays now; `queue` still points at the song before it
    HandoffTrack injected;
    int64_t seekTargetMs = 0;
    bool seekPending = false;              // the track that becomes audible next is the same one, restarted by a seek
    bool upNextDirty = true;               // the "up next" list must be rebuilt
    playback::SleepTimer sleep;

    // ---- plumbing ----
    bool quit() const { return self.quit_.load(); }
    void status(PlayerStatus::State st, const std::string& msg) { self.setStatus(st, msg); }
    void notify(const std::string& text) { if (self.notifier_) self.notifier_(text.c_str()); }

    void pullSettings() {
        const unsigned gen = self.settingsGen_.load();
        if (gen == seenSettingsGen) return;
        seenSettingsGen = gen;
        const Settings s = self.settings();
        const bool shuffleChanged = s.shuffle != settings.shuffle;
        settings = s;
        applyStreamSettings();
        if (queue) {
            queue->setRepeat((Queue::Repeat)settings.repeat);
            if (shuffleChanged) queue->setShuffle(settings.shuffle, (uint32_t)Clock::now().time_since_epoch().count());
        }
        // Switching the master switch off pauses everything; switching it back on starts the music.
        if (!settings.enabled && wantPlay) wantPlay = false;
        if (settings.enabled && !wasEnabled) { wantPlay = true; userPaused = false; if (abOk && stream) AB_Audio_SetPaused(stream, false); }
        wasEnabled = settings.enabled;
    }

    void applyStreamSettings() {
        if (!abOk || !stream) return;
        AB_Audio_SetVolume(stream, volumeToGain(settings.volume));
        uint32_t route = settings.output == Output::Tv ? AB_ROUTE_TV : (settings.output == Output::GamePad ? AB_ROUTE_GAMEPAD : AB_ROUTE_BOTH);
        AB_Audio_SetRoute(stream, route);
        AB_Audio_SetDucking(stream, settings.duckingEnabled, volumeToGain(settings.duckingVolume));
    }

    bool createStream() {
        AB_StreamConfig cfg;
        AB_StreamConfig_Default(&cfg);
        cfg.sample_rate = kOutRate;
        cfg.channels = 2;
        cfg.kind = AB_STREAM_MUSIC;
        cfg.buffer_ms = kStreamBufferMs;
        cfg.prebuffer_ms = 200;
        cfg.volume = volumeToGain(settings.volume);
        cfg.duck_for_voice = settings.duckingEnabled ? 1 : 0;
        cfg.duck_volume = volumeToGain(settings.duckingVolume);
        cfg.route = settings.output == Output::Tv ? AB_ROUTE_TV : (settings.output == Output::GamePad ? AB_ROUTE_GAMEPAD : AB_ROUTE_BOTH);
        const AB_Result r = AB_Audio_CreateStream(&cfg, &stream);
        if (r < 0) { BGM_LOG("CreateStream failed: %s", AB_ResultToString(r)); stream = 0; return false; }
        return true;
    }

    End takeNav() { const End n = pendingNav; pendingNav = End::Finished; return n; }

    // Handles the mailbox; a Next / Previous press is parked in pendingNav for whoever is streaming.
    void pollCommands() {
        const unsigned bits = self.commandBits_.exchange(0);
        if (bits) BGM_LOG("command bits 0x%x (wantPlay=%d userPaused=%d)", bits, wantPlay ? 1 : 0, userPaused ? 1 : 0);
        if (bits & (kPlayPause | kPlay | kPause)) {
            bool play = (bits & kPlay) || ((bits & kPlayPause) && !(wantPlay && !userPaused));
            if (bits & kPause) play = false;
            if (play) {
                wantPlay = true; userPaused = false;
                if (abOk && stream) AB_Audio_SetPaused(stream, false);
                notify("Music: playing");
            } else {
                userPaused = true;
                if (abOk && stream) AB_Audio_SetPaused(stream, true);
                notify("Music: paused");
            }
            if (play && !wantPlay) wantPlay = true;
        }
        if (bits & (kVolUp | kVolDown)) {
            Settings s = self.settings();
            s.volume += (bits & kVolUp) ? 5 : -5;
            sanitize(s);
            self.updateSettings(s);
            pullSettings();
            notify("Music volume: " + std::to_string(s.volume) + "%");
        }
        if (bits & kNext) pendingNav = End::Skipped;
        if (bits & kPrev) pendingNav = End::Previous;
        if (bits & kPlayRequest) takePlayRequest();
        if (bits & kSeekBack) requestSeek(-(int64_t)settings.seekSeconds * 1000);
        if (bits & kSeekFwd) requestSeek((int64_t)settings.seekSeconds * 1000);
        if (bits & kFavorite) toggleFavorite();
        if (bits & kEnqueueRequest) takeEnqueueRequests();
        if (bits & kClearAdded) { userQueue.clear(); upNextDirty = true; }
        if (bits & kSleepRequest) takeSleepRequest();
    }

    // "Stopped. Press <your play / pause shortcut> to play" (the buttons are the ones you chose)
    std::string stoppedMessage() const {
        if (!settings.shortcuts) return "Stopped. Open the menu to play";
        return "Stopped. Press " + shortcuts::comboName((uint32_t)settings.shortcutComboPlayPause) + " to play";
    }

    std::string newPlaySessionId() {
        static unsigned counter = 0;
        char buf[48];
        std::snprintf(buf, sizeof(buf), "ufinbgm%llx%x", (unsigned long long)steadyMs(), ++counter);
        return buf;
    }

    static int64_t steadyMs() { return (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

    // Seek forward / back by `deltaMs`; past the end of the song it means "next song".
    void requestSeek(int64_t deltaMs) {
        if (!abOk || !stream || !now.hasCurrent() || !wantPlay) return;
        const playback::SeekResult r = playback::seekTarget(currentPositionMs(), now.current().runTimeTicks / 10000, deltaMs);
        if (r.kind == playback::SeekResult::NextTrack) { pendingNav = End::Skipped; return; }
        seekTargetMs = r.ms;
        pendingNav = End::Seek;
    }

    // The plugin's own favourites (kept on the SD card only, never sent to the server).
    void toggleFavorite() {
        if (!now.hasCurrent()) { notify("Nothing is playing"); return; }
        const TrackInfo& t = now.current();
        picker::Song s;
        s.id = t.id; s.name = t.name; s.artist = t.artist; s.album = t.album; s.runTimeTicks = t.runTimeTicks;
        const bool isFavorite = Favorites::instance().toggle(s);
        { std::lock_guard<std::mutex> lock(self.mu_); self.status_.favorite = isFavorite; }
        notify(std::string(isFavorite ? "Added to favorites: " : "Removed from favorites: ") + picker::clip(picker::cleanText(t.name), 48));
    }

    void takeEnqueueRequests() {
        std::vector<Player::EnqueueRequest> reqs;
        { std::lock_guard<std::mutex> lock(self.mu_); reqs.swap(self.requestEnqueue_); }
        if (!settings.enabled) return;
        for (Player::EnqueueRequest& r : reqs) {
            std::vector<HandoffTrack> items;
            for (HandoffTrack& t : r.tracks) if (!t.id.empty()) items.push_back(std::move(t));
            if (items.empty()) continue;
            if (!queue && !pendingQueue) {                      // nothing is queued at all: simply start with these
                Handoff h; h.tracks = items; h.index = 0;
                std::unique_ptr<Queue> q = buildQueue(h, settings, (uint32_t)Clock::now().time_since_epoch().count());
                if (q) adoptRequestedQueue(std::move(q));
                continue;
            }
            if (r.next) userQueue.playNext(items); else userQueue.addToEnd(items);
            notify(std::string(r.next ? "Playing next: " : "Added to queue: ") + picker::clip(picker::joinTitle(items[0].name, items[0].artist), 44) +
                   (items.size() > 1 ? " (+" + std::to_string(items.size() - 1) + ")" : std::string()));
        }
        upNextDirty = true;
    }

    void takeSleepRequest() {
        int mode, minutes;
        { std::lock_guard<std::mutex> lock(self.mu_); mode = self.requestSleepMode_; minutes = self.requestSleepMinutes_; }
        sleep.set((playback::SleepMode)mode, minutes, steadyMs());
        notify("Sleep timer: " + playback::sleepLabel(sleep.mode, sleep.minutes, sleep.remainingMs(steadyMs())));
    }

    // The sleep timer ran out (or the song / album ended): pause, so that pressing play carries on.
    void pauseForSleep() {
        sleep.clear();
        userPaused = true;
        if (abOk && stream) AB_Audio_SetPaused(stream, true);
        notify("Sleep timer: music paused");
    }

    // What plays after a song that ended by itself (or could not be played): an added song, else the queue goes on.
    bool advanceAfterEnd() {
        upNextDirty = true;
        if (popAdded()) return true;
        playingInjected = false;
        return queue->advanceAfterEnd();
    }
    bool advanceAfterSkip() {
        upNextDirty = true;
        if (popAdded()) return true;
        playingInjected = false;
        return queue->next();
    }
    bool popAdded() {
        HandoffTrack next;
        if (!userQueue.popFront(next)) return false;
        injected = std::move(next);
        playingInjected = true;
        return true;
    }

    // The "Pick music" menu asked for a song / album: build its queue now, switch to it at the next safe point.
    void takePlayRequest() {
        Handoff h;
        {
            std::lock_guard<std::mutex> lock(self.mu_);
            h.tracks.swap(self.requestTracks_);
            h.index = (int)self.requestIndex_;
        }
        if (!settings.enabled) { BGM_LOG("pick music: the plugin is switched off, request ignored"); return; }
        std::unique_ptr<Queue> q = buildQueue(h, settings, (uint32_t)Clock::now().time_since_epoch().count());
        if (!q) { BGM_LOG("pick music: nothing playable in the request"); return; }
        BGM_LOG("pick music: %u tracks, starting with '%s'", (unsigned)q->size(), q->current().name.c_str());
        adoptRequestedQueue(std::move(q));
    }

    void adoptRequestedQueue(std::unique_ptr<Queue> q) {
        pendingQueue = std::move(q);
        wantPlay = true; userPaused = false;
        if (abOk && stream) AB_Audio_SetPaused(stream, false);
        pendingNav = End::Replaced;         // makes the track that is streaming now stop
    }

    // ---- telling the server what was played (so that "most played" in the picker grows) ----
    int64_t currentPositionMs() {
        if (!abOk || !stream || !now.hasCurrent()) return 0;
        AB_StreamInfo info; info.struct_size = sizeof(info);
        return AB_Audio_GetInfo(stream, &info) >= 0 ? now.positionMs(info.played_frames) : 0;
    }
    // positionMs < 0: the track was played to its end. Failures are ignored: this must never disturb the music.
    void reportStop(int64_t positionMs) {
        if (reportedId.empty()) return;
        if (client && settings.reportPlays) {
            const int64_t ticks = positionMs < 0 ? reportedRunTicks : positionMs * 10000;
            if (!client->reportPlaybackStopped(reportedId, ticks)) BGM_LOG("could not report the end of a track: %s", redact(client->lastError(), &account).c_str());
        }
        reportedId.clear();
    }
    void reportStart(const TrackInfo& t) {
        if (!client || !settings.reportPlays || t.id.empty()) return;
        if (client->reportPlaybackStart(t.id)) { reportedId = t.id; reportedRunTicks = t.runTimeTicks; reportedPaused = false; lastProgressReport = Clock::now(); }
        else BGM_LOG("could not report the start of a track: %s", redact(client->lastError(), &account).c_str());
    }

    // Called from every wait: keeps the settings fresh, announces songs when they are HEARD, saves the session.
    void tick() {
        pullSettings();
        pollCommands();
        if (abOk && stream) {
            AB_StreamInfo info;
            info.struct_size = sizeof(info);
            if (AB_Audio_GetInfo(stream, &info) >= 0) {
                TrackInfo t;
                if ((info.played_frames > 0 || info.playing) && now.poll(info.played_frames, t)) onAudible(t);   // only once something really plays
                if (Clock::now() - lastSave > std::chrono::seconds(kSaveIntervalSeconds)) { saveSession(info.played_frames); }
            }
        }
        updateProgress();
    }

    // Twice a second: the position for the in-menu player, the "now playing" progress report for Jellyfin (every 10 s and
    // at once when pausing / resuming), and the permanent notification. Never fails: a server that does not answer only
    // stops the reports for a minute.
    void updateProgress() {
        const Clock::time_point t = Clock::now();
        if (t - lastProgressTick < std::chrono::milliseconds(500)) return;
        lastProgressTick = t;
        const int64_t pos = currentPositionMs();
        const bool paused = userPaused || !wantPlay;
        const int64_t clockMs = steadyMs();
        if (sleep.expired(clockMs)) pauseForSleep();
        std::vector<std::string> upNextNow;
        const bool rebuildUpNext = upNextDirty;
        if (rebuildUpNext) {
            upNextDirty = false;
            upNextNow = queue ? playback::upNext(userQueue, queue->size(), [this](size_t i) -> const HandoffTrack& { return queue->at(i); }, queue->position(), 6)
                              : playback::upNext(userQueue, std::vector<HandoffTrack>(), 0, 6);
        }
        const bool favorite = now.hasCurrent() && Favorites::instance().contains(now.current().id);
        {
            std::lock_guard<std::mutex> lock(self.mu_);
            self.status_.positionMs = pos;
            self.status_.durationMs = now.hasCurrent() ? now.current().runTimeTicks / 10000 : 0;
            self.status_.favorite = favorite;
            self.status_.addedCount = userQueue.size();
            self.status_.sleepMode = (int)sleep.mode;
            self.status_.sleepMinutes = sleep.minutes;
            self.status_.sleepRemainingMs = sleep.remainingMs(clockMs);
            if (rebuildUpNext) self.status_.upNext = std::move(upNextNow);
        }
        if (!reportedId.empty() && client && settings.reportPlays && t >= reportBackoffUntil &&
            (t - lastProgressReport >= std::chrono::seconds(10) || paused != reportedPaused)) {
            lastProgressReport = t;
            if (client->reportPlaybackProgress(reportedId, pos * 10000, PlaybackIds(), paused)) reportedPaused = paused;
            else { reportBackoffUntil = t + std::chrono::seconds(60); BGM_LOG("could not report progress: %s", redact(client->lastError(), &account).c_str()); }
        }
        publishNotification();
    }

    void publishNotification() {
        if (!self.statusNotifier_) return;
        const bool want = settings.statusNotification && settings.enabled;
        if (!want) { removeNotification(); return; }
        const std::string text = view::notificationText(self.status(), settings.notificationParts);
        if (!notificationShown || text != shownNotification) {
            self.statusNotifier_(text.c_str());
            notificationShown = true;
            shownNotification = text;
        }
    }
    void removeNotification() {
        if (!notificationShown) return;
        if (self.statusNotifier_) self.statusNotifier_(nullptr);
        notificationShown = false;
        shownNotification.clear();
    }

    void onAudible(const TrackInfo& t) {
        BGM_LOG("now playing (audible): %s", t.name.c_str());
        {
            std::lock_guard<std::mutex> lock(self.mu_);
            self.status_.title = t.name;
            self.status_.artist = t.artist;
            self.status_.album = t.album;
            self.status_.positionMs = 0;
            self.status_.durationMs = t.runTimeTicks / 10000;
            self.status_.state = PlayerStatus::State::Playing;
            self.status_.message = "Playing";
            self.status_.favorite = Favorites::instance().contains(t.id);
        }
        upNextDirty = true;
        // The same track audible again after a reconnect or a seek is not a new song and not a new play.
        const bool sameTrackAgain = t.id == reportedId && (t.startOffsetMs > 0 || seekPending);
        seekPending = false;
        if (settings.trackToast && !sameTrackAgain) notify(toastText(t));
        if (!sameTrackAgain) {
            reportStop(-1);      // the track before this one ran to its end (a skipped one was reported when it was skipped)
            reportStart(t);
        }
        saveSession(0);
    }

    // The plugin's OWN state file (never Ufin's): the queue around the audible track and the position in it.
    void saveSession(uint64_t playedFrames) {
        lastSave = Clock::now();
        if (!queue || account.userId.empty()) return;
        Handoff h = windowHandoff(*queue, account.userId);       // at most 300 tracks around the current one, no copy of the queue
        const size_t cur = (size_t)h.index;
        if (now.hasCurrent()) {
            for (int back = 0; back <= 3 && (int)cur - back >= 0; back++)   // the audible track is at most a few behind the fetched one
                if (h.tracks[cur - (size_t)back].id == now.current().id) { h.index = (int)cur - back; break; }
            AB_StreamInfo info; info.struct_size = sizeof(info);
            uint64_t played = playedFrames;
            if (!played && abOk && stream && AB_Audio_GetInfo(stream, &info) >= 0) played = info.played_frames;
            h.positionMs = now.positionMs(played);
        }
        const std::string json = toJson(h);
        const std::string tmp = std::string(kPluginStatePath) + ".tmp";
        FILE* f = std::fopen(tmp.c_str(), "wb");
        if (!f) return;
        const bool ok = std::fwrite(json.data(), 1, json.size(), f) == json.size();
        std::fclose(f);
        if (!ok) { std::remove(tmp.c_str()); return; }
        std::remove(kPluginStatePath);
        if (std::rename(tmp.c_str(), kPluginStatePath) != 0) std::remove(tmp.c_str());
    }

    // Sleeps `ms` in short slices, staying responsive. Returns false if the thread should stop.
    bool wait(int ms) {
        for (int left = ms; left > 0 && !quit(); left -= 50) {
            sleepMs(left < 50 ? left : 50);
            tick();
        }
        return !quit();
    }

    // ---- account + Jellyfin ----
    bool ensureClient() {
        const unsigned long long stamp = configStamp(kUfinConfigPath);
        if (client && stamp == configStampSeen) return true;
        Account a;
        std::string err;
        const AccountStatus st = loadAccount(kUfinConfigPath, a, err);
        configStampSeen = stamp;
        if (st != AccountStatus::Ok) {
            BGM_LOG("account: %s", describe(st));
            status(PlayerStatus::State::Problem, describe(st));
            client.reset();
            return false;
        }
        const bool sameAccount = client && a.host == account.host && a.port == account.port && a.userId == account.userId && a.token == account.token;
        if (sameAccount) return true;
        account = a;
        BGM_LOG("account: using the profile of '%s' on %s:%d", a.name.c_str(), a.host.c_str(), a.port);   // no token, no password
        client.reset(new JellyfinClient(a.host, a.port));
        net::setServerTls(a.host, a.port, a.https, a.pin);
        if (!a.deviceId.empty()) client->setDeviceId(a.deviceId);
        bool ok;
        if (a.needsLogin) {
            ok = client->authenticate(a.username, a.password);
            if (ok) account.userId = client->userId();
        } else {
            client->useSavedLogin(a.userId, a.token);
            ok = client->validateLogin();
        }
        if (!ok) {
            const std::string why = redact(client->lastError(), &account);
            BGM_LOG("sign-in failed: %s", why.c_str());
            status(PlayerStatus::State::Problem, a.needsLogin ? "Can't sign in: check Ufin's config.json" : "Sign in again in Ufin");
            client.reset();
            queue.reset();
            return false;
        }
        queue.reset();   // a different account: whatever was queued belongs to someone else
        userQueue.clear(); playingInjected = false; upNextDirty = true;
        return true;
    }

    bool loadQueue() {
        StartInputs in;
        in.settings = settings;
        in.accountUserId = account.userId;
        std::string text, err;
        Handoff ufinQ, own;
        if (readWholeFile(kUfinQueuePath, text) && fromJson(text, ufinQ, err)) {
            in.haveUfinQueue = true; in.ufinQueueUser = ufinQ.userId; in.ufinQueueTime = fileTime(kUfinQueuePath);
        }
        if (readWholeFile(kPluginStatePath, text) && fromJson(text, own, err)) {
            in.haveOwnSession = true; in.ownSessionUser = own.userId; in.ownSessionTime = fileTime(kPluginStatePath);
        }
        const uint32_t seed = (uint32_t)Clock::now().time_since_epoch().count();
        const StartKind kind = chooseStart(in);
        BGM_LOG("queue source: %d (ufin queue %d, own session %d)", (int)kind, in.haveUfinQueue ? 1 : 0, in.haveOwnSession ? 1 : 0);
        switch (kind) {
            case StartKind::OwnSession:
                queue = buildQueue(own, settings, seed);
                resumeMs = own.positionMs;
                break;
            case StartKind::UfinQueue:
                queue = buildQueue(ufinQ, settings, seed);
                resumeMs = 0;
                break;
            case StartKind::Playlist: {
                library::Query q;
                q.source = library::Query::Source::Playlist;
                q.parentId = settings.playlistId;
                std::vector<JellyfinItem> items; int total = 0;
                if (client->queryItems(q, items, total)) queue = buildQueueFromItems(items, settings, seed);
                resumeMs = 0;
                break;
            }
            case StartKind::LibraryMix:
            case StartKind::None: {
                std::vector<JellyfinItem> views;
                if (client->getViews(views)) {
                    for (const JellyfinItem& v : views) {
                        if (v.collectionType != "music") continue;
                        library::Query q;
                        q.source = library::Query::Source::Songs;
                        q.parentId = v.id;
                        q.sortBy = "Random";
                        q.limit = 200;
                        std::vector<JellyfinItem> items; int total = 0;
                        if (client->queryItems(q, items, total)) { queue = buildQueueFromItems(items, settings, seed); break; }
                    }
                }
                resumeMs = 0;
                break;
            }
        }
        if (!queue) {
            status(PlayerStatus::State::Problem, "No music found. Play something in Ufin first");
            return false;
        }
        return true;
    }

    // ---- one track ----
    End streamTrack(const TrackInfo& track) {
        BGM_LOG("track: '%s' (start at %lld ms)", track.name.c_str(), (long long)track.startOffsetMs);
        // A fresh PlaySessionId for every stream. Without one, Jellyfin recognises "the same song on the same device" and hands
        // out the transcode it already has running -- from its start, whatever StartTimeTicks says. That made seeking (and
        // resuming after a dropped connection) begin the song again.
        StreamTarget target = client->buildAudioStreamUrl(track.id, track.startOffsetMs * 10000, newPlaySessionId());
        BGM_LOG("opening stream from %s:%d", target.host.c_str(), target.port);
        HttpStreamIO io(target.host, target.port, target.path);   // the path carries the token: never logged
        io.setStartupTimeoutSeconds(15);
        io.setAbortCheck([this] { return quit(); });
        Decoder decoder;
        if (!io.open() || !decoder.open(io.avioContext()) || !decoder.hasAudio()) {
            BGM_LOG("could not open '%s': %s (decoder has audio: %d)", track.name.c_str(), redact(io.lastError(), &account).c_str(), decoder.hasAudio() ? 1 : 0);
            return quit() ? End::Quit : End::Failed;
        }
        BGM_LOG("stream opened: audio %d Hz, %d ch", decoder.audioSampleRate(), decoder.audioChannels());
        SwrContext* swr = swr_alloc_set_opts(nullptr, av_get_default_channel_layout(2), AV_SAMPLE_FMT_S16, kOutRate,
                                             av_get_default_channel_layout(decoder.audioChannels()), decoder.audioSampleFormat(),
                                             decoder.audioSampleRate(), 0, nullptr);
        if (!swr || swr_init(swr) < 0) { if (swr) swr_free(&swr); return End::Failed; }
        const int srcRate = decoder.audioSampleRate();
        uint8_t* out = nullptr;
        int outCap = 0;
        int64_t decodedFrames48 = 0;       // frames produced for this stream (at 48 kHz)
        bool announced = false;
        Clock::time_point pausedSince = Clock::now();
        bool wasPaused = false;
        End result = End::Finished;

        auto elapsedMs = [&]() { return track.startOffsetMs + decodedFrames48 * 1000 / kOutRate; };
        Clock::time_point lastProgress = Clock::now();
        bool loggedFirstFrame = false, loggedFirstSubmit = false;

        for (;;) {
            tick();
            const End c = takeNav();
            if (quit()) { result = End::Quit; break; }
            if (c == End::Skipped || c == End::Previous || c == End::Replaced || c == End::Seek) { result = c; break; }
            if (!wantPlay || userPaused || !settings.enabled) {
                if (!wasPaused) { wasPaused = true; pausedSince = Clock::now(); status(PlayerStatus::State::Paused, "Paused"); }
                if (Clock::now() - pausedSince > std::chrono::seconds(kPausedDropSeconds)) { result = End::Interrupted; resumeMs = elapsedMs(); break; }
                sleepMs(50);
                continue;
            }
            if (wasPaused) { wasPaused = false; status(PlayerStatus::State::Playing, "Playing"); }

            AVFrame* frame = nullptr;
            const DecodedFrameType type = decoder.decodeAudioFrame(&frame);
            if (type == DecodedFrameType::NONE) {
                if (decoder.finished()) break;
                if (!decoder.readPacket()) {
                    if (decoder.finished()) break;
                    if (decoder.demuxFinished()) { sleepMs(5); continue; }   // draining the decoder's last frames
                    result = End::Interrupted; resumeMs = elapsedMs(); break;    // the connection dropped
                }
                continue;
            }
            if (type != DecodedFrameType::AUDIO || !frame) continue;

            const int maxOut = (int)swr_get_delay(swr, srcRate) + frame->nb_samples * kOutRate / srcRate + 256;
            if (maxOut > outCap) {
                av_freep(&out);
                outCap = maxOut + 1024;
                out = (uint8_t*)av_malloc((size_t)outCap * 2 * sizeof(int16_t));
                if (!out) { result = End::Failed; break; }
            }
            const int got = swr_convert(swr, &out, outCap, (const uint8_t**)frame->extended_data, frame->nb_samples);
            if (got <= 0) continue;
            if (!loggedFirstFrame) { loggedFirstFrame = true; BGM_LOG("first audio frame decoded (%d samples -> %d)", frame->nb_samples, got); }

            if (!announced) {                       // the first samples of this track: remember where it starts in the stream of audio
                AB_StreamInfo info; info.struct_size = sizeof(info);
                if (AB_Audio_GetInfo(stream, &info) >= 0) {
                    now.trackQueued(info.played_frames + info.queued_frames, track);
                    announced = true;
                }
            }
            const int16_t* pcm = (const int16_t*)out;
            int left = got;
            while (left > 0 && !quit()) {            // back-pressure: the ring is the buffer, wait for room
                uint32_t took = 0;
                const AB_Result r = AB_Audio_Submit(stream, pcm, (uint32_t)left, &took);
                if (r == AB_ERR_BAD_HANDLE || r == AB_ERR_UNAVAILABLE) { BGM_LOG("audio stream is gone (application ending): stopping"); result = End::Quit; left = 0; break; }
                if (r < 0) { BGM_LOG("Submit failed: %s", AB_ResultToString(r)); result = End::Failed; left = 0; break; }
                pcm += (size_t)took * 2;
                left -= (int)took;
                submittedTotal += took;
                if (!loggedFirstSubmit && took > 0) { loggedFirstSubmit = true; BGM_LOG("first audio handed to AudioBridge (%u frames accepted)", (unsigned)took); }
                if (Clock::now() - lastProgress > std::chrono::seconds(2)) {     // progress line: is the audio actually being consumed?
                    lastProgress = Clock::now();
                    AB_StreamInfo pi; pi.struct_size = sizeof(pi);
                    AB_Status ps; ps.struct_size = sizeof(ps);
                    if (AB_Audio_GetInfo(stream, &pi) >= 0 && AB_GetStatus(&ps) >= 0) {
                        if (ps.output_state != AB_OUTPUT_RUNNING) status(PlayerStatus::State::Waiting, "Waiting for the game's audio");
                        BGM_LOG("progress: decoded %lld ms, ring queued=%u free=%u played=%llu playing=%u underruns=%u | output_state=%u",
                                (long long)elapsedMs(), (unsigned)pi.queued_frames, (unsigned)pi.free_frames,
                                (unsigned long long)pi.played_frames, (unsigned)pi.playing, (unsigned)pi.underruns, (unsigned)ps.output_state);
                    }
                }
                if (left > 0) {
                    tick();
                    const End c2 = takeNav();
                    if (c2 == End::Skipped || c2 == End::Previous || c2 == End::Replaced || c2 == End::Seek) { result = c2; left = 0; break; }
                    sleepMs(15);
                }
            }
            decodedFrames48 += got;
            if (result != End::Finished) break;
        }

        if (out) av_freep(&out);
        swr_free(&swr);
        if (result == End::Finished && track.runTimeTicks > 0) {
            // A stream that ends well before the track's length was cut off (network drop, server restart): reconnect
            // from where it stopped rather than skipping the rest of the song.
            const int64_t expectedMs = track.runTimeTicks / 10000;
            if (elapsedMs() + kEarlyEndSlackMs < expectedMs && !quit()) { resumeMs = elapsedMs(); result = End::Interrupted; }
        }
        return result;
    }

    void flushAudio() {
        if (!abOk || !stream) return;
        AB_Audio_Flush(stream);
        for (int i = 0; i < 20; i++) {              // wait for the mixer to carry it out (it only runs while the game's audio is up)
            AB_StreamInfo info; info.struct_size = sizeof(info);
            if (AB_Audio_GetInfo(stream, &info) >= 0 && info.queued_frames == 0) break;
            sleepMs(10);
        }
        now.reset();
    }

    void playLoop() {
        while (!quit()) {
            tick();
            pullSettings();
            if (!wantPlay) pendingNav = End::Finished;     // Next / Previous only mean something while playing
            if (!settings.enabled || !wantPlay) { status(PlayerStatus::State::Idle, settings.enabled ? stoppedMessage() : std::string("Off")); sleepMs(100); continue; }
            if (!ensureClient()) { if (!wait(15000)) return; continue; }
            if (pendingQueue) {      // after ensureClient(): signing in for the first time resets the queue
                queue = std::move(pendingQueue);
                pendingQueue.reset();
                userQueue.clear(); playingInjected = false; upNextDirty = true;   // "play now" replaces everything
                resumeMs = 0; failures = consecutiveSkips = 0;
                pendingNav = End::Finished;
            }
            if (!queue) {
                status(PlayerStatus::State::Connecting, "Finding your music...");
                if (!loadQueue()) { if (!wait(15000)) return; continue; }
            }
            const HandoffTrack& it = playingInjected ? injected : queue->current();
            const std::string finishedAlbum = it.album;     // (a copy: `it` changes when the queue moves on)
            TrackInfo ti;
            ti.id = it.id; ti.name = it.name; ti.artist = it.artist; ti.album = it.album; ti.runTimeTicks = it.runTimeTicks;
            ti.startOffsetMs = resumeMs;
            status(PlayerStatus::State::Connecting, "Loading " + it.name);
            const End e = streamTrack(ti);
            switch (e) {
                case End::Quit: return;
                case End::Finished:
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    if (!advanceAfterEnd()) {
                        reportStop(-1); wantPlay = false; queue.reset(); sleep.clear();
                        status(PlayerStatus::State::Idle, "End of queue");
                    } else if (sleep.pauseAfterSong(finishedAlbum, playingInjected ? injected.album : queue->current().album, false)) {
                        pauseForSleep();       // the next song is loaded and waits: play carries on from there
                    }
                    break;
                case End::Seek:
                    failures = consecutiveSkips = 0;
                    resumeMs = seekTargetMs;
                    seekPending = true;
                    flushAudio();              // the same song goes on at the new place (not a new play)
                    break;
                case End::Replaced:
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    reportStop(currentPositionMs());
                    flushAudio();      // the picked queue is adopted at the top of the loop
                    break;
                case End::Skipped:
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    reportStop(currentPositionMs());
                    flushAudio();
                    if (!advanceAfterSkip()) { /* last track: restart the queue */ queue.reset(); }
                    break;
                case End::Previous: {
                    int64_t pos = 0;
                    AB_StreamInfo info; info.struct_size = sizeof(info);
                    if (abOk && stream && AB_Audio_GetInfo(stream, &info) >= 0) pos = now.positionMs(info.played_frames);
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    reportStop(pos);
                    flushAudio();
                    if (!playingInjected && pos <= 3000) { queue->previous(); upNextDirty = true; }   // within 3 s: the previous song; later: restart this one
                    break;
                }
                case End::Interrupted:
                    failures++;
                    status(PlayerStatus::State::Waiting, "Reconnecting...");
                    BGM_LOG("stream interrupted at %lld ms (attempt %d)", (long long)resumeMs, failures);
                    if (!wait((int)backoffMs(failures))) return;
                    configStampSeen = 0;                           // re-read Ufin's config: the account may have changed
                    break;
                case End::Failed:
                    failures++;
                    if (failures >= 3 && consecutiveSkips < 5) {   // this track will not play: try the next one
                        failures = 0; consecutiveSkips++; resumeMs = 0;
                        if (!advanceAfterEnd()) queue.reset();
                    } else if (consecutiveSkips >= 5) {            // everything fails: the network or server is down; wait it out
                        status(PlayerStatus::State::Waiting, "Can't reach the server");
                        if (!wait(30000)) return;
                        configStampSeen = 0;
                        consecutiveSkips = 0;
                    } else {
                        status(PlayerStatus::State::Waiting, "Reconnecting...");
                        if (!wait((int)backoffMs(failures))) return;
                    }
                    break;
            }
        }
    }

    void waitForGameAudio() {
        // Do not compete with the game while it is loading: begin only once its audio engine is up (plus a short grace).
        for (int i = 0; !quit() && i < 7200; i++) {
            AB_Status st; st.struct_size = sizeof(st);
            if (AB_GetStatus(&st) >= 0 && st.output_state == AB_OUTPUT_RUNNING) break;
            tick();
            sleepMs(500);
        }
        wait(3000);
    }

    void run() {
        settings = self.settings();
        seenSettingsGen = self.settingsGen_.load();
        // While the plugin is switched off it holds no audio resources at all; switching it on in the menu wakes it up.
        bool wokeFromOff = false;
        while (!quit() && !self.settings().enabled) { status(PlayerStatus::State::Off, "Off"); sleepMs(500); wokeFromOff = true; }
        if (quit()) return;
        settings = self.settings();
        seenSettingsGen = self.settingsGen_.load();
        const AB_Result r = AB_Init("Ufin background music");
        if (r < 0) {
            BGM_LOG("AudioBridge unavailable: %s", AB_ResultToString(r));
            status(PlayerStatus::State::Problem, r == AB_ERR_UNAVAILABLE ? "AudioBridge module not installed" : "AudioBridge: incompatible version");
            return;
        }
        abOk = true;
        BGM_LOG("AudioBridge ok (module %u.%u); plugin enabled=%d volume=%d", AB_VERSION_MAJOR(AB_GetVersion()), AB_VERSION_MINOR(AB_GetVersion()), settings.enabled ? 1 : 0, settings.volume);
        if (!createStream()) { status(PlayerStatus::State::Problem, "Audio stream could not be created"); AB_Shutdown(); return; }
        wasEnabled = settings.enabled;
        wantPlay = settings.enabled && (settings.startOnGameLaunch || wokeFromOff);
        BGM_LOG("ready: autostart=%d, waiting for play or autostart", wantPlay ? 1 : 0);
        status(PlayerStatus::State::Idle, settings.enabled ? stoppedMessage() : std::string("Off"));
        if (wantPlay) waitForGameAudio();
        playLoop();
        reportStop(currentPositionMs());
        removeNotification();
        saveSession(0);
        if (stream) AB_Audio_DestroyStream(stream);
        AB_Shutdown();
    }
};

Player& Player::instance() { static Player p; return p; }

shortcuts::Config Player::shortcutConfig() const {
    std::lock_guard<std::mutex> lock(mu_);
    return shortcuts::makeConfig(settings_);
}

void Player::setStatus(PlayerStatus::State st, const std::string& msg) {
    std::lock_guard<std::mutex> lock(mu_);
    status_.state = st;
    status_.message = msg;
    if (st == PlayerStatus::State::Off || st == PlayerStatus::State::Idle) { /* keep the last title visible */ }
}

void Player::start(const Settings& initial) {
    if (running_.load()) return;
    if (thread_.joinable()) thread_.join();      // a worker that ended by itself (application ended first) must be joined
    { std::lock_guard<std::mutex> lock(mu_); settings_ = initial; status_ = PlayerStatus(); status_.state = PlayerStatus::State::Idle; }
    quit_ = false;
    running_ = true;
    thread_ = std::thread([this] {
        Impl impl(*this);
        impl.run();
        running_ = false;
    });
}

void Player::stop() {
    if (!thread_.joinable()) return;
    quit_ = true;
    thread_.join();
    running_ = false;
}

void Player::updateSettings(const Settings& s) {
    { std::lock_guard<std::mutex> lock(mu_); settings_ = s; }
    settingsGen_++;
}

Settings Player::settings() const { std::lock_guard<std::mutex> lock(mu_); return settings_; }
PlayerStatus Player::status() const { std::lock_guard<std::mutex> lock(mu_); return status_; }

void Player::post(Command c) {
    unsigned bit = 0;
    switch (c) {
        case Command::PlayPause: bit = kPlayPause; break;
        case Command::Play: bit = kPlay; break;
        case Command::Pause: bit = kPause; break;
        case Command::Next: bit = kNext; break;
        case Command::Previous: bit = kPrev; break;
        case Command::VolumeUp: bit = kVolUp; break;
        case Command::VolumeDown: bit = kVolDown; break;
        case Command::SeekBack: bit = kSeekBack; break;
        case Command::SeekForward: bit = kSeekFwd; break;
        case Command::ToggleFavorite: bit = kFavorite; break;
    }
    commandBits_.fetch_or(bit);
}

void Player::enqueue(std::vector<HandoffTrack> tracks, bool playNext) {
    if (!running_.load() || tracks.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        EnqueueRequest r;
        r.tracks = std::move(tracks);
        r.next = playNext;
        requestEnqueue_.push_back(std::move(r));
        if (requestEnqueue_.size() > 20) requestEnqueue_.erase(requestEnqueue_.begin());
    }
    commandBits_.fetch_or(kEnqueueRequest);
}

void Player::clearAdded() {
    if (running_.load()) commandBits_.fetch_or(kClearAdded);
}

void Player::setSleepTimer(playback::SleepMode mode, int minutes) {
    if (!running_.load()) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        requestSleepMode_ = (int)mode;
        requestSleepMinutes_ = minutes;
    }
    commandBits_.fetch_or(kSleepRequest);
}

void Player::playTracks(std::vector<HandoffTrack> tracks, size_t startIndex) {
    if (!running_.load() || tracks.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        requestTracks_ = std::move(tracks);
        requestIndex_ = startIndex;
    }
    commandBits_.fetch_or(kPlayRequest);
}

} // namespace bgm
