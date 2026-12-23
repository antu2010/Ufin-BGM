// bgm_library.h -- what the "Pick music" menu asks the Jellyfin server: the list of albums, the most played songs, and
// the songs of one album. The plugin's player keeps its own sign-in on its own thread; these requests sign in separately
// (the same account Ufin uses, read-only from Ufin's config.json) so they never touch the player's connection.
//
// All calls BLOCK until the answer is there (the menu waits on its loading screen), and run the network work on a short
// helper thread (the plugin menu's own thread has little stack; the player's thread is known to be fine for HTTPS).
// They never throw and never log a token, a password or a request path.
#pragma once

#include <string>
#include <vector>

#include "bgm_picker.h"

namespace bgm {
namespace musiclib {

struct Overview {
    std::vector<picker::Album> albums;   // every album of every music library, sorted by title
    std::vector<picker::Song> top;       // the most played songs (at most picker::kTopCount, each played at least once)
    bool albumsFromCache = false;        // the album list was reused from an earlier call (it does not change often)
};

// Albums (cached for 15 minutes) and the most played songs (always fresh). false + `error` (one short line) on failure.
bool loadOverview(Overview& out, std::string& error);

// The songs of one album in track order (cached per album for the rest of the session).
bool loadAlbumSongs(const std::string& albumId, const std::string& albumName, std::vector<picker::Song>& out, std::string& error);

// Gives back what the picker remembers (song lists, and the album list unless it is kept on purpose). Called when the
// menu closes, so a long game session does not hold the library in memory.
void releaseCache();

} // namespace musiclib
} // namespace bgm
