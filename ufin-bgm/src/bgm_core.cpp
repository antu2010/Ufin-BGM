#include "bgm_core.h"

namespace bgm {

namespace {
bool userMatches(const std::string& fileUser, const std::string& account) {
    return fileUser.empty() || account.empty() || fileUser == account;
}
} // namespace

StartKind chooseStart(const StartInputs& in) {
    if (in.settings.source == Source::Playlist && !in.settings.playlistId.empty()) return StartKind::Playlist;
    if (in.settings.source == Source::LibraryMix) return StartKind::LibraryMix;

    const bool ufin = in.haveUfinQueue && userMatches(in.ufinQueueUser, in.accountUserId);
    const bool own = in.settings.resumePreviousSession && in.haveOwnSession && userMatches(in.ownSessionUser, in.accountUserId);
    if (ufin && own) return in.ufinQueueTime > in.ownSessionTime ? StartKind::UfinQueue : StartKind::OwnSession;
    if (own) return StartKind::OwnSession;
    if (ufin) return StartKind::UfinQueue;
    return StartKind::LibraryMix; // nothing remembered: a random mix from the music library
}

std::unique_ptr<Queue> buildQueue(const Handoff& h, const Settings& settings, uint32_t seed) {
    std::vector<HandoffTrack> items;
    items.reserve(h.tracks.size());
    for (const HandoffTrack& t : h.tracks) if (!t.id.empty()) items.push_back(t);
    if (items.empty()) return nullptr;
    size_t start = (h.index >= 0 && (size_t)h.index < items.size()) ? (size_t)h.index : 0;
    std::unique_ptr<Queue> q(new Queue(std::move(items), start, settings.shuffle, seed));
    q->setRepeat((Queue::Repeat)settings.repeat);
    return q;
}

std::unique_ptr<Queue> buildQueueFromItems(const std::vector<JellyfinItem>& list, const Settings& settings, uint32_t seed) {
    std::vector<HandoffTrack> items;
    items.reserve(list.size());
    for (const JellyfinItem& i : list) {
        if (i.type != "Audio" || i.id.empty()) continue;
        HandoffTrack t;
        t.id = i.id; t.name = i.name; t.artist = i.artist; t.album = i.album; t.runTimeTicks = i.runTimeTicks;
        items.push_back(std::move(t));
    }
    if (items.empty()) return nullptr;
    std::unique_ptr<Queue> q(new Queue(std::move(items), 0, settings.shuffle, seed));
    q->setRepeat((Queue::Repeat)settings.repeat);
    return q;
}

Handoff windowHandoff(const Queue& q, const std::string& userId) {
    Handoff h;
    h.userId = userId;
    h.shuffle = q.shuffled();
    h.repeat = (int)q.repeat();
    if (q.empty()) return h;
    const size_t cur = q.position();
    size_t from = 0, to = q.size();
    if (q.size() > kMaxHandoffTracks) {          // same window as makeHandoff(): a little behind, the rest ahead
        const size_t back = kMaxHandoffTracks / 10;
        from = cur > back ? cur - back : 0;
        to = from + kMaxHandoffTracks;
        if (to > q.size()) { to = q.size(); from = to - kMaxHandoffTracks; }
    }
    h.tracks.reserve(to - from);
    for (size_t i = from; i < to; i++) h.tracks.push_back(q.at(i));
    h.index = (int)(cur - from);
    return h;
}

uint32_t backoffMs(int failures) {
    if (failures <= 0) return 0;
    if (failures >= 6) return 30000;
    return 1000u << (failures - 1); // 1, 2, 4, 8, 16 s
}

void NowPlaying::trackQueued(uint64_t submittedFrames, const TrackInfo& t) { pending_.push_back({submittedFrames, t}); }

bool NowPlaying::poll(uint64_t playedFrames, TrackInfo& out) {
    if (pending_.empty() || playedFrames < pending_.front().at) return false;
    // several tracks can have become audible between two polls (very short tracks): report the latest
    while (pending_.size() > 1 && playedFrames >= pending_[1].at) pending_.pop_front();
    current_ = pending_.front().track;
    currentStart_ = pending_.front().at;
    haveCurrent_ = true;
    pending_.pop_front();
    out = current_;
    return true;
}

int64_t NowPlaying::positionMs(uint64_t playedFrames) const {
    if (!haveCurrent_ || playedFrames < currentStart_) return 0;
    return current_.startOffsetMs + (int64_t)((playedFrames - currentStart_) * 1000ull / 48000ull);
}

void NowPlaying::reset() {
    pending_.clear();
    current_ = TrackInfo();
    currentStart_ = 0;
    haveCurrent_ = false;
}

std::string toastText(const TrackInfo& t, size_t maxBytes) {
    std::string s = "Now playing: " + (t.name.empty() ? std::string("Unknown") : t.name);
    if (!t.artist.empty()) s += " - " + t.artist;
    // drop control characters (a stray newline would break the notification)
    for (char& c : s) if ((unsigned char)c < 0x20) c = ' ';
    if (s.size() <= maxBytes) return s;
    size_t cut = maxBytes > 3 ? maxBytes - 3 : maxBytes;
    while (cut > 0 && (((unsigned char)s[cut]) & 0xC0) == 0x80) cut--; // never split a UTF-8 sequence
    return s.substr(0, cut) + "...";
}

} // namespace bgm
