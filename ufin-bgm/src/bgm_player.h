// bgm_player.h -- the plugin's playback engine: one worker thread that signs in to Jellyfin (using Ufin's saved
// account), builds the queue, streams each track, decodes it with Ufin's own Decoder, converts to 48 kHz stereo and
// hands the PCM to AudioBridge. It never blocks the game's threads, and talks to the rest of the plugin only through
// atomics, a small mutex-protected status block and a command mailbox.
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include <vector>

#include "bgm_config.h"
#include "bgm_handoff.h"
#include "bgm_playback_ext.h"
#include "bgm_shortcuts.h"

namespace bgm {

struct PlayerStatus {
    enum class State { Off, Idle, Connecting, Playing, Paused, Waiting, Problem };
    State state = State::Off;
    std::string message;   // one short line for the menu ("Playing", "Sign in again in Ufin", ...)
    std::string title;
    std::string artist;
    std::string album;
    int64_t positionMs = 0;   // into the audible track (refreshed about twice a second)
    int64_t durationMs = 0;   // 0 = unknown
    std::vector<std::string> upNext;   // "Song - Artist" of what comes next (the songs you added first)
    size_t addedCount = 0;             // songs added with "play next" / "add to queue" that have not played yet
    bool favorite = false;             // the song that is playing is one of the plugin's favourites
    int sleepMode = 0;                 // playback::SleepMode
    int sleepMinutes = 0;
    int64_t sleepRemainingMs = 0;
};

enum class Command { PlayPause, Play, Pause, Next, Previous, VolumeUp, VolumeDown, SeekBack, SeekForward, ToggleFavorite };

class Player {
public:
    static Player& instance();

    void start(const Settings& initial);        // application started
    void stop();                                 // application ending: joins the thread, saves the session
    void updateSettings(const Settings& s);      // from the config menu / shortcuts (thread-safe)
    Settings settings() const;
    shortcuts::Config shortcutConfig() const;     // for the input hook: cheap (a few integers), called every frame
    void post(Command c);                        // from the input hook (thread-safe, never blocks)
    // From the "Pick music" menu: play `tracks` starting at `startIndex`, replacing whatever is queued. Thread-safe, never
    // blocks. The request is picked up by the worker within a few milliseconds. Does nothing while the player is not
    // running (system titles, plugin switched off).
    void playTracks(std::vector<HandoffTrack> tracks, size_t startIndex);
    // "Play next" (they come right after the song that is playing) or "add to queue" (after the songs added before them).
    // With nothing playing they simply start. Thread-safe, never blocks.
    void enqueue(std::vector<HandoffTrack> tracks, bool playNext);
    void clearAdded();                           // forget the songs added with enqueue()
    // The sleep timer (not kept between games): pauses the music after `minutes`, at the end of the song, or at the end of
    // the album. Off = playback::SleepMode::Off.
    void setSleepTimer(playback::SleepMode mode, int minutes);
    PlayerStatus status() const;
    bool running() const { return running_.load(); }

    // Set by the plugin so that shortcut feedback and track changes can be shown (a notification); may be empty.
    void setNotifier(void (*fn)(const char* text)) { notifier_ = fn; }
    // The permanent status notification: called with the text to show (create or update), or with nullptr to remove it.
    void setStatusNotifier(void (*fn)(const char* textOrNull)) { statusNotifier_ = fn; }

private:
    Player() = default;
    void run();
    struct Impl;
    void setStatus(PlayerStatus::State st, const std::string& msg);

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> quit_{false};
    mutable std::mutex mu_;           // guards settings_ and status_
    Settings settings_;
    PlayerStatus status_;
    std::atomic<unsigned> settingsGen_{0};
    std::atomic<unsigned> commandBits_{0};
    std::vector<HandoffTrack> requestTracks_;     // guarded by mu_: the pending playTracks() request
    size_t requestIndex_ = 0;
    struct EnqueueRequest { std::vector<HandoffTrack> tracks; bool next = false; };
    std::vector<EnqueueRequest> requestEnqueue_;  // guarded by mu_
    int requestSleepMode_ = 0, requestSleepMinutes_ = 0;   // guarded by mu_
    void (*notifier_)(const char*) = nullptr;
    void (*statusNotifier_)(const char*) = nullptr;
    friend struct Impl;
};

} // namespace bgm
