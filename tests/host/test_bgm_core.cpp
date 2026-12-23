// Host tests for the plugin's decision logic (bgm_core): session source, queue building, backoff, now-playing.
#include "../../ufin-bgm/src/bgm_core.h"
#include "check.h"

static bgm::Handoff handoff(int n, int index) {
    bgm::Handoff h; h.index = index; h.userId = "u1";
    for (int i = 0; i < n; i++) { bgm::HandoffTrack t; t.id = "t" + std::to_string(i); t.name = "N" + std::to_string(i); h.tracks.push_back(t); }
    return h;
}

static void testChooseStart() {
    bgm::StartInputs in;
    in.accountUserId = "u1";
    CHECK(bgm::chooseStart(in) == bgm::StartKind::LibraryMix);            // nothing remembered
    in.haveUfinQueue = true; in.ufinQueueUser = "u1"; in.ufinQueueTime = 100;
    CHECK(bgm::chooseStart(in) == bgm::StartKind::UfinQueue);
    in.haveOwnSession = true; in.ownSessionUser = "u1"; in.ownSessionTime = 200;   // plugin played later: continue it
    CHECK(bgm::chooseStart(in) == bgm::StartKind::OwnSession);
    in.ufinQueueTime = 300;                                                // the user used Ufin since: new intent wins
    CHECK(bgm::chooseStart(in) == bgm::StartKind::UfinQueue);
    in.ufinQueueTime = 100;
    in.settings.resumePreviousSession = false;                             // "don't continue": own session ignored
    CHECK(bgm::chooseStart(in) == bgm::StartKind::UfinQueue);
    in.settings.resumePreviousSession = true;
    in.accountUserId = "u2";                                               // the active profile changed: both stale
    CHECK(bgm::chooseStart(in) == bgm::StartKind::LibraryMix);
    in.ufinQueueUser = ""; in.accountUserId = "u2";                        // an anonymous queue is accepted
    CHECK(bgm::chooseStart(in) == bgm::StartKind::UfinQueue);
    in.settings.source = bgm::Source::LibraryMix;
    CHECK(bgm::chooseStart(in) == bgm::StartKind::LibraryMix);
    in.settings.source = bgm::Source::Playlist; in.settings.playlistId = "abc123";
    CHECK(bgm::chooseStart(in) == bgm::StartKind::Playlist);
    in.settings.playlistId.clear();                                        // playlist chosen but no id: not a playlist
    CHECK(bgm::chooseStart(in) != bgm::StartKind::Playlist);
}

static void testWindowHandoff() {
    bgm::Settings s;
    auto big = bgm::buildQueue(handoff(1000, 700), s, 1);
    const bgm::Handoff h = bgm::windowHandoff(*big, "u1");
    CHECK_EQ(h.tracks.size(), bgm::kMaxHandoffTracks);                    // never more than fromJson() reads back
    CHECK_STR(h.tracks[(size_t)h.index].id, "t700");                      // the current track is inside the window
    CHECK_STR(h.userId, "u1");
    // what is saved is what loads: a round trip through the file format keeps the place
    bgm::Handoff back; std::string err;
    CHECK(bgm::fromJson(bgm::toJson(h), back, err));
    CHECK_STR(back.tracks[(size_t)back.index].id, "t700");
    auto atEnd = bgm::buildQueue(handoff(1000, 999), s, 1);
    const bgm::Handoff e = bgm::windowHandoff(*atEnd, "u1");
    CHECK_EQ(e.tracks.size(), bgm::kMaxHandoffTracks);
    CHECK_STR(e.tracks[(size_t)e.index].id, "t999");
    auto small = bgm::buildQueue(handoff(5, 3), s, 1);
    const bgm::Handoff m = bgm::windowHandoff(*small, "u1");
    CHECK_EQ(m.tracks.size(), (size_t)5); CHECK_EQ(m.index, 3);
    bgm::Settings sh; sh.shuffle = true;                                  // play order, not list order
    auto shuffled = bgm::buildQueue(handoff(50, 10), sh, 42);
    shuffled->next(); shuffled->next();
    const bgm::Handoff w = bgm::windowHandoff(*shuffled, "u1");
    CHECK_STR(w.tracks[(size_t)w.index].id, shuffled->current().id);
    CHECK(w.shuffle);
}

static void testQueue() {
    bgm::Settings s;
    auto q = bgm::buildQueue(handoff(5, 2), s, 7);
    CHECK(q != nullptr);
    CHECK_EQ(q->current().id, std::string("t2"));
    CHECK(q->next()); CHECK_EQ(q->current().id, std::string("t3"));
    s.repeat = 1;
    auto r = bgm::buildQueue(handoff(2, 1), s, 7);
    CHECK(r->repeat() == PlayQueue::Repeat::All);
    CHECK(r->next());                       // wraps
    s.shuffle = true; s.repeat = 0;
    auto sh = bgm::buildQueue(handoff(20, 5), s, 99);
    CHECK_EQ(sh->current().id, std::string("t5"));                          // shuffling keeps the current track first
    CHECK(sh->shuffled());
    CHECK(bgm::buildQueue(handoff(0, 0), s, 1) == nullptr);
    CHECK(bgm::buildQueue(handoff(3, 99), bgm::Settings(), 1)->current().id == "t0");  // bad index -> first
    std::vector<JellyfinItem> mixed(3);
    mixed[0].id = "a"; mixed[0].type = "Audio";
    mixed[1].id = "b"; mixed[1].type = "MusicAlbum";
    mixed[2].id = ""; mixed[2].type = "Audio";
    auto fq = bgm::buildQueueFromItems(mixed, bgm::Settings(), 1);
    CHECK_EQ(fq->size(), 1u);
    CHECK(bgm::buildQueueFromItems({}, bgm::Settings(), 1) == nullptr);
}

static void testBackoff() {
    CHECK_EQ(bgm::backoffMs(0), 0u); CHECK_EQ(bgm::backoffMs(1), 1000u); CHECK_EQ(bgm::backoffMs(2), 2000u);
    CHECK_EQ(bgm::backoffMs(5), 16000u); CHECK_EQ(bgm::backoffMs(6), 30000u); CHECK_EQ(bgm::backoffMs(500), 30000u);
}

static void testNowPlaying() {
    bgm::NowPlaying np;
    bgm::TrackInfo a; a.id = "a"; a.name = "A";
    bgm::TrackInfo b; b.id = "b"; b.name = "B"; b.startOffsetMs = 5000;
    bgm::TrackInfo out;
    np.trackQueued(0, a);
    CHECK(np.poll(0, out)); CHECK_EQ(out.id, std::string("a"));              // first track audible at once
    CHECK(!np.poll(10, out));
    np.trackQueued(480000, b);                                               // 10 s of A are buffered ahead
    CHECK(!np.poll(100000, out));                                            // B is fetched but not yet heard
    CHECK_EQ(np.positionMs(96000), 2000);
    CHECK(np.poll(480000, out)); CHECK_EQ(out.id, std::string("b"));         // announced when it is heard
    CHECK_EQ(np.positionMs(480000 + 48000), 5000 + 1000);                    // resume offset is added
    CHECK(!np.poll(999999, out));                                            // once per track
    // two very short tracks heard between polls: the latest is reported
    bgm::TrackInfo c; c.id = "c"; bgm::TrackInfo d; d.id = "d";
    np.trackQueued(1000000, c); np.trackQueued(1000100, d);
    CHECK(np.poll(1000200, out)); CHECK_EQ(out.id, std::string("d"));
    np.reset();
    CHECK(!np.hasCurrent()); CHECK_EQ(np.positionMs(5), 0);
}

static void testToast() {
    bgm::TrackInfo t; t.name = "Song"; t.artist = "Band";
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: Song - Band"));
    t.artist.clear();
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: Song"));
    t.name = "";
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: Unknown"));
    t.name = "A\nB";
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: A B"));
    t.name = std::string(200, 'x');
    CHECK(bgm::toastText(t).size() <= 60);
    CHECK(bgm::toastText(t).substr(bgm::toastText(t).size() - 3) == "...");
    // a multi-byte character straddling the cut is dropped whole, never split
    t.name = std::string(44, 'x') + "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9";
    const std::string s = bgm::toastText(t, 60);
    bool valid = true;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0xC0) { if (i + 1 >= s.size() || ((unsigned char)s[i + 1] & 0xC0) != 0x80) valid = false; }
    }
    CHECK(valid);
}

int main() {
    testChooseStart(); testQueue(); testWindowHandoff(); testBackoff(); testNowPlaying(); testToast();
    return check::finish("test_bgm_core");
}
