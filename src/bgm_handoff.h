// bgm_handoff.h -- the queue Ufin leaves behind for the background-music plugin (ufin-bgm).
//
// The Ufin application keeps its music queue in memory only; once it exits that is gone. So that the companion WUPS
// plugin can carry on playing what the user was listening to -- while a different game runs -- Ufin writes the
// current queue to sd:/wiiu/apps/ufin/bgmusic_queue.json at the start of every track. The file holds ids and display
// names only: NO server address, NO user name, NO token. The plugin gets those from config.json (the one place they
// live) and refuses a hand-off whose user id differs from the signed-in account.
//
// Ufin only ever WRITES this file; the plugin only ever READS it (it keeps its own state in bgm_state.json).
// Pure code (no wut), so it is covered by tests/host/test_bgm_handoff.cpp.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "jellyfin_client.h"
#include "play_queue.h"

namespace bgm {

constexpr const char* kHandoffPath = "/vol/external01/wiiu/apps/ufin/bgmusic_queue.json";
constexpr int kHandoffVersion = 1;
constexpr size_t kMaxHandoffTracks = 300; // keeps the file (and the plugin's RAM use) small

struct HandoffTrack {
    std::string id, name, artist, album;
    int64_t runTimeTicks = 0;
};

struct Handoff {
    int version = kHandoffVersion;
    std::string userId;       // whose queue this is (Jellyfin user id)
    int index = 0;            // the track playing when it was written (index into `tracks`)
    bool shuffle = false;     // informational: `tracks` is already in play order
    int repeat = 0;           // 0 off, 1 all, 2 one (PlayQueue::Repeat)
    int64_t positionMs = 0;   // where in the current track to resume (the plugin's own state file uses it; Ufin writes 0)
    std::vector<HandoffTrack> tracks;
};

// Builds the hand-off for `queue`, trimmed to at most kMaxHandoffTracks around the current track.
Handoff makeHandoff(const std::string& userId, const PlayQueue& queue);
std::string toJson(const Handoff& h);
// Lenient: ignores unknown fields, rejects (false) anything that is not a usable queue.
bool fromJson(const std::string& json, Handoff& out, std::string& error);
// Writes via a temporary file + rename, so a reader never sees half a file. Skips the write if nothing changed
// since the last call. Returns false on an I/O error (never fatal for playback).
bool saveHandoff(const char* path, const std::string& userId, const PlayQueue& queue);

} // namespace bgm
