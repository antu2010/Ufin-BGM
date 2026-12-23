// Ufin -> background-music plugin hand-off: what Ufin writes, what the plugin accepts, and that nothing secret
// is in it.
#include <cstdio>
#include <fstream>
#include <sstream>

#include "../../src/bgm_handoff.h"
#include "check.h"

static JellyfinItem track(const std::string& id, const std::string& name) {
    JellyfinItem t;
    t.id = id; t.name = name; t.type = "Audio"; t.artist = "Artist " + id; t.album = "Album"; t.runTimeTicks = 1800000000;
    return t;
}

int main() {
    std::vector<JellyfinItem> items;
    for (int i = 0; i < 10; i++) items.push_back(track("id" + std::to_string(i), "Song " + std::to_string(i)));
    PlayQueue q(items, 4, false, 1);
    q.setRepeat(PlayQueue::Repeat::All);

    bgm::Handoff h = bgm::makeHandoff("user-1", q);
    CHECK_EQ(h.tracks.size(), 10u);
    CHECK_EQ(h.index, 4);
    CHECK_EQ(h.repeat, 1);
    CHECK_EQ(h.tracks[4].id, std::string("id4"));

    const std::string json = bgm::toJson(h);
    // privacy: only ids and display names, never credentials or server details
    CHECK(json.find("token") == std::string::npos);
    CHECK(json.find("password") == std::string::npos);
    CHECK(json.find("host") == std::string::npos);
    CHECK(json.find("ApiKey") == std::string::npos);

    bgm::Handoff back; std::string err;
    CHECK(bgm::fromJson(json, back, err));
    CHECK_EQ(back.userId, std::string("user-1"));
    CHECK_EQ(back.index, 4);
    CHECK_EQ(back.tracks.size(), 10u);
    CHECK_EQ(back.tracks[9].name, std::string("Song 9"));
    CHECK_EQ(back.tracks[0].runTimeTicks, (int64_t)1800000000);

    // shuffled queue: the hand-off is in play order, current track at its position
    PlayQueue sq(items, 4, true, 12345);
    bgm::Handoff sh = bgm::makeHandoff("u", sq);
    CHECK(sh.shuffle);
    CHECK_EQ(sh.tracks.size(), 10u);
    CHECK_EQ(sh.tracks[(size_t)sh.index].id, std::string("id4"));

    // a long queue is trimmed around the current track
    std::vector<JellyfinItem> many;
    for (int i = 0; i < 1000; i++) many.push_back(track("m" + std::to_string(i), "S"));
    PlayQueue big(many, 500, false, 1);
    bgm::Handoff bh = bgm::makeHandoff("u", big);
    CHECK_EQ(bh.tracks.size(), bgm::kMaxHandoffTracks);
    CHECK_EQ(bh.tracks[(size_t)bh.index].id, std::string("m500"));
    PlayQueue edge(many, 999, false, 1);
    bgm::Handoff eh = bgm::makeHandoff("u", edge);
    CHECK_EQ(eh.tracks[(size_t)eh.index].id, std::string("m999"));
    PlayQueue start(many, 0, false, 1);
    CHECK_EQ(bgm::makeHandoff("u", start).tracks[0].id, std::string("m0"));

    // lenient reader: unknown fields ignored, bad input rejected without crashing
    CHECK(bgm::fromJson("{\"version\":1,\"user_id\":\"x\",\"future\":[1,2],\"tracks\":[{\"id\":\"a\",\"extra\":true}]}", back, err));
    CHECK_EQ(back.tracks.size(), 1u);
    CHECK_EQ(back.tracks[0].name, std::string(""));
    CHECK(!bgm::fromJson("", back, err));
    CHECK(!bgm::fromJson("[1,2,3]", back, err));
    CHECK(!bgm::fromJson("{\"version\":99,\"tracks\":[{\"id\":\"a\"}]}", back, err));
    CHECK(!bgm::fromJson("{\"version\":1,\"tracks\":[]}", back, err));
    CHECK(!bgm::fromJson("{\"version\":1,\"tracks\":[{\"name\":\"no id\"}]}", back, err));
    CHECK(!bgm::fromJson("{\"version\":1,\"tracks\":\"nope\"}", back, err));
    CHECK(bgm::fromJson("{\"version\":1,\"index\":77,\"repeat\":9,\"tracks\":[{\"id\":\"a\"},{\"id\":\"b\"}]}", back, err));
    CHECK_EQ(back.index, 0);      // out-of-range index falls back to the first track
    CHECK_EQ(back.repeat, 0);

    // atomic write + unchanged-content skip
    const char* path = "/tmp/bgm_handoff_test.json";
    std::remove(path);
    CHECK(bgm::saveHandoff(path, "user-1", q));
    std::ifstream in(path); std::stringstream ss; ss << in.rdbuf();
    CHECK_EQ(ss.str(), json);
    std::remove(path);
    CHECK(bgm::saveHandoff(path, "user-1", q));          // identical content: skipped, file not recreated
    std::ifstream in2(path);
    CHECK(!in2.good());
    CHECK(!bgm::saveHandoff("/nonexistent-dir/x.json", "other-user", q)); // I/O failure is reported, not fatal
    return check::finish("test_bgm_handoff");
}
