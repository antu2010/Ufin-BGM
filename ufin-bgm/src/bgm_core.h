// bgm_core.h -- the plugin's decision logic, free of wut/FFmpeg/network so it can be tested on a PC:
//   * where a session starts from (Ufin's hand-off, the plugin's own saved session, the music library, a playlist);
//   * building the play queue from a saved list (reusing Ufin's PlayQueue for order, shuffle and repeat);
//   * retry/backoff timing for flaky networks;
//   * "the song actually changed" detection, so a toast appears when the new track is HEARD, not when it was fetched
//     into the buffer a second earlier;
//   * toast text.
#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>

#include "bgm_config.h"
#include "bgm_handoff.h"
#include "play_queue.h"

namespace bgm {

// The plugin's queue holds compact tracks (5 fields) rather than JellyfinItems (about 20 strings each): thousands of
// queued songs would otherwise cost megabytes of the plugin's memory.
using Queue = BasicPlayQueue<HandoffTrack>;

// ---- where does this session start? ----
enum class StartKind { None, OwnSession, UfinQueue, LibraryMix, Playlist };

struct StartInputs {
    Settings settings;
    std::string accountUserId;
    bool haveUfinQueue = false;      // bgmusic_queue.json exists and parsed
    std::string ufinQueueUser;
    long long ufinQueueTime = 0;     // file modification time (seconds)
    bool haveOwnSession = false;     // bgmusic_state.json exists and parsed
    std::string ownSessionUser;
    long long ownSessionTime = 0;
};
// A queue that belongs to another Jellyfin user than the signed-in account is never used (the user switched
// profiles in Ufin); an empty user id in the file (an older hand-off) is accepted.
StartKind chooseStart(const StartInputs& in);

// Builds the queue for a saved list. The list is already in play order; `settings.shuffle` re-shuffles from the
// current track on, `settings.repeat` applies. Returns nullptr when there is nothing playable.
std::unique_ptr<Queue> buildQueue(const Handoff& h, const Settings& settings, uint32_t seed);
// Queue from a freshly fetched list of tracks (library mix / playlist): starts at the first.
std::unique_ptr<Queue> buildQueueFromItems(const std::vector<JellyfinItem>& items, const Settings& settings, uint32_t seed);

// The queue as a session file: at most kMaxHandoffTracks tracks around the current one (that is all fromJson() reads
// back), built without copying the whole queue. `index` points at the current track inside `tracks`.
Handoff windowHandoff(const Queue& q, const std::string& userId);

// ---- network trouble ----
// Waiting time before retry number `failures` (1 = the first retry): 1, 2, 4, 8, 16, then 30 seconds.
uint32_t backoffMs(int failures);

// ---- "now playing" bookkeeping ----
struct TrackInfo {
    std::string id, name, artist, album;
    int64_t runTimeTicks = 0;
    int64_t startOffsetMs = 0;   // the stream began this far into the track (resume / reconnect)
};

class NowPlaying {
public:
    // The first sample of `t` was just handed to the audio module as sample number `submittedFrames` overall.
    void trackQueued(uint64_t submittedFrames, const TrackInfo& t);
    // `playedFrames` = how many frames the audio module has played so far. Returns true (and the track) once per
    // track, when the first sample of a newly queued track has been played.
    bool poll(uint64_t playedFrames, TrackInfo& nowAudible);
    // Milliseconds into the current (audible) track; 0 if none yet.
    int64_t positionMs(uint64_t playedFrames) const;
    bool hasCurrent() const { return haveCurrent_; }
    const TrackInfo& current() const { return current_; }
    void reset();

private:
    struct Pending { uint64_t at; TrackInfo track; };
    std::deque<Pending> pending_;
    TrackInfo current_;
    uint64_t currentStart_ = 0;
    bool haveCurrent_ = false;
};

// "Now playing: Title - Artist", cut to at most `maxBytes` bytes on a UTF-8 character boundary.
std::string toastText(const TrackInfo& t, size_t maxBytes = 60);

} // namespace bgm
