#include "bgm_handoff.h"

#include <cstdio>
#include <cstring>

#include "vendor/cJSON.h"

namespace bgm {

Handoff makeHandoff(const std::string& userId, const PlayQueue& queue) {
    Handoff h;
    h.userId = userId;
    h.shuffle = queue.shuffled();
    h.repeat = (int)queue.repeat();
    if (queue.empty()) return h;
    std::vector<JellyfinItem> all;
    size_t cur = 0;
    queue.snapshot(all, cur);
    // keep a window around the current track: a little behind it, the rest ahead
    size_t from = 0;
    size_t to = all.size();
    if (all.size() > kMaxHandoffTracks) {
        const size_t back = kMaxHandoffTracks / 10;
        from = cur > back ? cur - back : 0;
        to = from + kMaxHandoffTracks;
        if (to > all.size()) { to = all.size(); from = to - kMaxHandoffTracks; }
    }
    for (size_t i = from; i < to; i++) {
        if (all[i].id.empty()) continue;
        HandoffTrack t;
        t.id = all[i].id;
        t.name = all[i].name;
        t.artist = all[i].artist;
        t.album = all[i].album;
        t.runTimeTicks = all[i].runTimeTicks;
        h.tracks.push_back(t);
        if (i == cur) h.index = (int)h.tracks.size() - 1;
    }
    return h;
}

std::string toJson(const Handoff& h) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "version", h.version);
    cJSON_AddStringToObject(root, "user_id", h.userId.c_str());
    cJSON_AddNumberToObject(root, "index", h.index);
    cJSON_AddBoolToObject(root, "shuffle", h.shuffle);
    cJSON_AddNumberToObject(root, "repeat", h.repeat);
    if (h.positionMs > 0) cJSON_AddNumberToObject(root, "position_ms", (double)h.positionMs);
    cJSON* arr = cJSON_AddArrayToObject(root, "tracks");
    for (const HandoffTrack& t : h.tracks) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", t.id.c_str());
        cJSON_AddStringToObject(o, "name", t.name.c_str());
        if (!t.artist.empty()) cJSON_AddStringToObject(o, "artist", t.artist.c_str());
        if (!t.album.empty()) cJSON_AddStringToObject(o, "album", t.album.c_str());
        if (t.runTimeTicks > 0) cJSON_AddNumberToObject(o, "ticks", (double)t.runTimeTicks);
        cJSON_AddItemToArray(arr, o);
    }
    char* printed = cJSON_PrintUnformatted(root);
    std::string out = printed ? printed : "";
    if (printed) cJSON_free(printed);
    cJSON_Delete(root);
    return out;
}

static std::string str(const cJSON* o, const char* key) {
    const cJSON* v = cJSON_GetObjectItem(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}

bool fromJson(const std::string& json, Handoff& out, std::string& error) {
    out = Handoff();
    cJSON* root = cJSON_Parse(json.c_str());
    if (!root || !cJSON_IsObject(root)) { if (root) cJSON_Delete(root); error = "not a JSON object"; return false; }
    const cJSON* ver = cJSON_GetObjectItem(root, "version");
    out.version = cJSON_IsNumber(ver) ? (int)ver->valuedouble : 0;
    if (out.version < 1 || out.version > kHandoffVersion) { cJSON_Delete(root); error = "unsupported version"; return false; }
    out.userId = str(root, "user_id");
    const cJSON* idx = cJSON_GetObjectItem(root, "index");
    out.index = cJSON_IsNumber(idx) ? (int)idx->valuedouble : 0;
    const cJSON* sh = cJSON_GetObjectItem(root, "shuffle");
    out.shuffle = cJSON_IsTrue(sh);
    const cJSON* rp = cJSON_GetObjectItem(root, "repeat");
    out.repeat = cJSON_IsNumber(rp) ? (int)rp->valuedouble : 0;
    if (out.repeat < 0 || out.repeat > 2) out.repeat = 0;
    const cJSON* pm = cJSON_GetObjectItem(root, "position_ms");
    out.positionMs = cJSON_IsNumber(pm) && pm->valuedouble > 0 ? (int64_t)pm->valuedouble : 0;
    const cJSON* arr = cJSON_GetObjectItem(root, "tracks");
    if (!cJSON_IsArray(arr)) { cJSON_Delete(root); error = "no tracks"; return false; }
    const cJSON* e = nullptr;
    cJSON_ArrayForEach(e, arr) {
        if (!cJSON_IsObject(e) || out.tracks.size() >= kMaxHandoffTracks) continue;
        HandoffTrack t;
        t.id = str(e, "id");
        if (t.id.empty()) continue;
        t.name = str(e, "name");
        t.artist = str(e, "artist");
        t.album = str(e, "album");
        const cJSON* tk = cJSON_GetObjectItem(e, "ticks");
        t.runTimeTicks = cJSON_IsNumber(tk) ? (int64_t)tk->valuedouble : 0;
        out.tracks.push_back(t);
    }
    cJSON_Delete(root);
    if (out.tracks.empty()) { error = "queue is empty"; return false; }
    if (out.index < 0 || out.index >= (int)out.tracks.size()) out.index = 0;
    return true;
}

bool saveHandoff(const char* path, const std::string& userId, const PlayQueue& queue) {
    static std::string last;
    const std::string json = toJson(makeHandoff(userId, queue));
    if (json == last) return true;
    const std::string tmp = std::string(path) + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(json.data(), 1, json.size(), f) == json.size();
    std::fclose(f);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path); // rename() onto an existing file is not guaranteed on every FAT layer
    if (std::rename(tmp.c_str(), path) != 0) { std::remove(tmp.c_str()); return false; }
    last = json;
    return true;
}

} // namespace bgm
