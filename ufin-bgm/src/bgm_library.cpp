// bgm_library.cpp -- see bgm_library.h.
#include "bgm_library.h"

#include <chrono>
#include <map>
#include <memory>
#include <thread>

#include "bgm_account.h"
#include "bgm_log.h"
#include "bgm_paths.h"
#include "jellyfin_client.h"
#include "library_logic.h"
#include "net_conn.h"

namespace bgm {
namespace musiclib {

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kAlbumCacheLife = std::chrono::minutes(15);

// What is remembered between two openings of the menu (only ever touched by the menu's thread, after the helper joined).
struct Cache {
    std::string userId;                          // whose albums these are
    std::vector<picker::Album> albums;
    Clock::time_point albumsAt;
    std::map<std::string, std::vector<picker::Song>> songs;   // album id -> songs
};
Cache g_cache;

// Keep the album list between two openings of the menu (15 minutes)? It saves a reload, but it is a few hundred KB of the
// plugin's memory held for the whole game, on top of the copy the open menu uses. Off: the memory goes back when the menu closes.
constexpr bool kKeepAlbumsBetweenOpenings = false;
constexpr size_t kMaxCachedAlbumSongs = 12;     // albums whose songs are remembered while the menu is open

struct Conn {
    Account account;
    std::unique_ptr<JellyfinClient> client;
};

// Signs in like the player does (Ufin's saved token, or the user name + password of a hand-written config.json).
bool connect(Conn& c, std::string& error) {
    std::string err;
    const AccountStatus st = loadAccount(kUfinConfigPath, c.account, err);
    if (st != AccountStatus::Ok) { error = describe(st); return false; }
    c.client.reset(new JellyfinClient(c.account.host, c.account.port));
    net::setServerTls(c.account.host, c.account.port, c.account.https, c.account.pin);
    if (!c.account.deviceId.empty()) c.client->setDeviceId(c.account.deviceId);
    bool ok;
    if (c.account.needsLogin) {
        ok = c.client->authenticate(c.account.username, c.account.password);
        if (ok) c.account.userId = c.client->userId();
    } else {
        c.client->useSavedLogin(c.account.userId, c.account.token);
        ok = c.client->validateLogin();
    }
    if (!ok) {
        BGM_LOG("picker: sign-in failed: %s", redact(c.client->lastError(), &c.account).c_str());
        error = c.account.needsLogin ? "Can't sign in: check Ufin's config.json" : "Sign in again in Ufin";
        c.client.reset();
        return false;
    }
    return true;
}

picker::Album toAlbum(const JellyfinItem& it) {
    picker::Album a;
    a.id = it.id; a.name = it.name; a.artist = it.artist; a.year = it.productionYear;
    return a;
}

picker::Song toSong(const JellyfinItem& it, const std::string& fallbackAlbum = std::string()) {
    picker::Song s;
    s.id = it.id; s.name = it.name; s.artist = it.artist;
    s.album = it.album.empty() ? fallbackAlbum : it.album;
    s.runTimeTicks = it.runTimeTicks;
    s.index = it.indexNumber; s.disc = it.parentIndexNumber;
    s.playCount = it.playCount > 0 ? it.playCount : 0;
    return s;
}

// All pages of one query (a library can hold thousands of albums), up to library::kMaxLoaded rows.
bool queryAll(JellyfinClient& client, library::Query q, std::vector<JellyfinItem>& out, std::string& error) {
    out.clear();
    q.limit = library::kPageSize;
    for (;;) {
        q.startIndex = (int)out.size();
        const size_t before = out.size();
        int total = 0;
        if (!client.queryItems(q, out, total, /*append=*/true)) { error = "Loading failed: " + client.lastError(); return false; }
        if (out.size() == before) break;                         // an empty page: that was all
        if ((int)out.size() >= total || (int)out.size() >= library::kMaxLoaded) break;
    }
    return true;
}

// Runs `job` on a helper thread and waits for it. If a thread cannot be made, runs it right here instead.
template <class F>
void runBlocking(F& job) {
    try {
        std::thread t([&job] { job(); });
        t.join();
    } catch (...) {
        job();
    }
}

} // namespace

bool loadOverview(Overview& out, std::string& error) {
    bool ok = false;
    std::string err;
    auto job = [&] {
        Conn c;
        if (!connect(c, err)) return;
        JellyfinClient& client = *c.client;
        std::vector<JellyfinItem> views;
        if (!client.getViews(views)) { err = "Could not read your libraries"; return; }

        const bool cacheOk = g_cache.userId == c.account.userId && !g_cache.albums.empty() && (Clock::now() - g_cache.albumsAt) < kAlbumCacheLife;
        std::vector<picker::Album> albums;
        std::vector<picker::Song> topCandidates;
        bool anyMusic = false;
        for (const JellyfinItem& v : views) {
            if (v.collectionType != "music") continue;
            anyMusic = true;
            if (!cacheOk) {
                library::Query q;
                q.source = library::Query::Source::AllAlbums;
                q.parentId = v.id;
                std::vector<JellyfinItem> items;
                if (!queryAll(client, q, items, err)) return;
                for (const JellyfinItem& it : items) if (it.type == "MusicAlbum" && !it.id.empty()) albums.push_back(toAlbum(it));
            }
            library::Query t;                                        // this library's three most played songs
            t.source = library::Query::Source::Songs;
            t.parentId = v.id;
            t.sortBy = "PlayCount";
            t.descending = true;
            t.limit = (int)picker::kTopCount;
            std::vector<JellyfinItem> items; int total = 0;
            if (client.queryItems(t, items, total)) {
                for (const JellyfinItem& it : items) if (it.type == "Audio") topCandidates.push_back(toSong(it));
            } else {
                BGM_LOG("picker: most played songs could not be read: %s", redact(client.lastError(), &c.account).c_str());
            }
        }
        if (!anyMusic) { err = "No music library on the server"; return; }

        if (cacheOk) {
            out.albums = g_cache.albums;
            out.albumsFromCache = true;
        } else {
            picker::sortAlbums(albums);
            g_cache.userId = c.account.userId;
            if (kKeepAlbumsBetweenOpenings) g_cache.albums = albums;
            g_cache.albumsAt = Clock::now();
            g_cache.songs.clear();                                   // the albums may have changed: forget their songs too
            out.albums = std::move(albums);
            out.albumsFromCache = false;
        }
        out.top = picker::topPlayed(std::move(topCandidates));
        ok = true;
    };
    runBlocking(job);
    if (!ok) { error = err.empty() ? "Could not load your music" : err; BGM_LOG("picker: overview failed: %s", error.c_str()); return false; }
    BGM_LOG("picker: %u albums (%s), %u most played", (unsigned)out.albums.size(), out.albumsFromCache ? "cached" : "loaded", (unsigned)out.top.size());
    if (out.albums.empty()) { error = "No albums found"; return false; }
    return true;
}

bool loadAlbumSongs(const std::string& albumId, const std::string& albumName, std::vector<picker::Song>& out, std::string& error) {
    if (albumId.empty()) { error = "No album"; return false; }
    const auto hit = g_cache.songs.find(albumId);
    if (hit != g_cache.songs.end()) { out = hit->second; return true; }
    bool ok = false;
    std::string err;
    std::vector<picker::Song> songs;
    auto job = [&] {
        Conn c;
        if (!connect(c, err)) return;
        library::Query q;
        q.source = library::Query::Source::Children;          // the album's own songs in disc / track order
        q.parentId = albumId;
        std::vector<JellyfinItem> items; int total = 0;
        if (!c.client->queryItems(q, items, total)) { err = "Loading failed: " + c.client->lastError(); return; }
        for (const JellyfinItem& it : items) if (it.type == "Audio" && !it.id.empty()) songs.push_back(toSong(it, albumName));
        ok = true;
    };
    runBlocking(job);
    if (!ok) { error = err.empty() ? "Could not load the album" : err; BGM_LOG("picker: album failed: %s", error.c_str()); return false; }
    if (songs.empty()) { error = "This album has no songs"; return false; }
    if (g_cache.songs.size() >= kMaxCachedAlbumSongs) g_cache.songs.erase(g_cache.songs.begin());
    g_cache.songs[albumId] = songs;
    out = std::move(songs);
    return true;
}

void releaseCache() {
    g_cache.songs.clear();
    if (!kKeepAlbumsBetweenOpenings) g_cache = Cache();
}

} // namespace musiclib
} // namespace bgm
