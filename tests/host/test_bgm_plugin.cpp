// Host tests for the ufin-bgm plugin's pure parts: its own settings file, account resolution from Ufin's REAL
// config loader (read-only!), compatibility with the shipped config.json.example, and secret redaction.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

#include "../../ufin-bgm/src/bgm_account.h"
#include "../../ufin-bgm/src/bgm_config.h"
#include "check.h"

static void writeFile(const std::string& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
static std::string readFile(const std::string& path) { std::ifstream in(path, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); return ss.str(); }
static const std::string D = "/tmp/bgm_plugin_test";

static void testSettings() {
    std::string note;
    // missing file: defaults, no complaint
    bgm::Settings s = bgm::loadSettings((D + "/none.json").c_str(), &note);
    CHECK(s.enabled && s.volume == 70 && !s.shuffle && s.repeat == 0 && !s.startOnGameLaunch && s.resumePreviousSession);
    CHECK(!s.duckingEnabled && s.duckingVolume == 35 && s.output == bgm::Output::Both && !s.trackToast && s.shortcuts);
    CHECK(note.empty());
    // the example from the task description parses
    s = bgm::parseSettings("{\"enabled\":true,\"volume\":80,\"shuffle\":false,\"repeat\":false,\"startOnGameLaunch\":false,"
                           "\"resumePreviousSession\":true,\"duckingEnabled\":false,\"duckingVolume\":35,\"outputDevice\":\"tv\"}", &note);
    CHECK_EQ(s.volume, 80); CHECK(s.output == bgm::Output::Tv); CHECK_EQ(s.repeat, 0);
    // clamping and wrong types
    s = bgm::parseSettings("{\"volume\":500,\"duckingVolume\":-9,\"repeat\":\"one\",\"outputDevice\":\"gamepad\",\"enabled\":\"yes\",\"trackToast\":true}");
    CHECK_EQ(s.volume, 100); CHECK_EQ(s.duckingVolume, 0); CHECK_EQ(s.repeat, 2);
    CHECK(s.output == bgm::Output::GamePad); CHECK(s.enabled);      // "yes" is not a bool: default kept
    CHECK(s.trackToast);
    s = bgm::parseSettings("{\"outputDevice\":\"headphones\",\"source\":\"playlist\",\"playlistId\":\"not hex!\"}");
    CHECK(s.output == bgm::Output::Both);
    CHECK(s.source == bgm::Source::LastUfinQueue);                  // a playlist source without a valid id falls back
    // ignoreTitles: only well-formed 16-digit hex ids survive (lower-cased)
    s = bgm::parseSettings("{\"ignoreTitles\":[\"0005000013374842\",\"00050000ABCDEF12\",\"nope\",42,\"123\"]}");
    CHECK_EQ(s.ignoreTitles.size(), 2u);
    CHECK_EQ(s.ignoreTitles[1], std::string("00050000abcdef12"));
    // garbage never crashes
    for (const char* bad : {"", "{", "[]", "null", "42", "{\"volume\":{}}", "\xff\xfe\x00garbage", "{\"repeat\":[1]}"}) {
        std::string n2;
        bgm::Settings g = bgm::parseSettings(bad, &n2);
        CHECK(g.volume >= 0 && g.volume <= 100);
    }
    bgm::parseSettings("{{{", &note);
    CHECK(!note.empty());

    // saving keeps unknown keys and writes only on request
    mkdir(D.c_str(), 0777);
    const std::string p = D + "/bgmusic_plugin.json";
    writeFile(p, "{\"volume\":10,\"futureKey\":{\"a\":[1,2,3]},\"note\":\"hand written\"}");
    bgm::Settings t = bgm::loadSettings(p.c_str());
    CHECK_EQ(t.volume, 10);
    t.volume = 55; t.trackToast = true; t.output = bgm::Output::GamePad; t.repeat = 1;
    CHECK(bgm::saveSettings(p.c_str(), t));
    const std::string after = readFile(p);
    CHECK(after.find("futureKey") != std::string::npos);
    CHECK(after.find("hand written") != std::string::npos);
    bgm::Settings u = bgm::loadSettings(p.c_str());
    CHECK_EQ(u.volume, 55); CHECK(u.trackToast); CHECK(u.output == bgm::Output::GamePad); CHECK_EQ(u.repeat, 1);
    // a malformed file is set aside, not destroyed
    writeFile(p, "{ this is not json");
    CHECK(bgm::saveSettings(p.c_str(), t));
    CHECK_EQ(readFile(p + ".bad"), std::string("{ this is not json"));
    CHECK_EQ(bgm::loadSettings(p.c_str()).volume, 55);
    CHECK(!bgm::saveSettings("/nonexistent-dir/x/y.json", t));
    t.ignoreTitles = {"0005000013374842"};
    CHECK(bgm::saveSettings(p.c_str(), t));
    CHECK_EQ(bgm::loadSettings(p.c_str()).ignoreTitles.size(), 1u);
}

static void testAccounts() {
    mkdir(D.c_str(), 0777);
    const std::string cp = D + "/config.json";
    const std::string multi =
        "{\"host\":\"10.0.0.5\",\"port\":8096,\"username\":\"top\",\"user_id\":\"U-top\",\"access_token\":\"TOKEN-TOP-1234\",\"device_id\":\"DEV-1\","
        "\"future_ufin_option\":123,\"last_profile\":1,"
        "\"profiles\":[{\"name\":\"Alice\",\"host\":\"10.0.0.5\",\"port\":8096,\"user_id\":\"U-a\",\"access_token\":\"TOKEN-ALICE-1234\"},"
        "{\"name\":\"Bob\",\"host\":\"music.example\",\"port\":8920,\"user_id\":\"U-b\",\"access_token\":\"TOKEN-BOB-1234\"},"
        "{\"name\":\"Expired\",\"host\":\"10.0.0.5\",\"port\":8096,\"user_id\":\"U-e\",\"access_token\":\"\"}],"
        "\"tls_servers\":[{\"host\":\"music.example\",\"port\":8920,\"pin\":\"" + std::string(64, 'a') + "\"}]}";
    writeFile(cp, multi);
    struct stat before; stat(cp.c_str(), &before);
    const std::string textBefore = readFile(cp);

    bgm::Account a; std::string err;
    CHECK(bgm::loadAccount(cp.c_str(), a, err) == bgm::AccountStatus::Ok);
    CHECK_EQ(a.name, std::string("Bob"));                      // the active profile = last_profile
    CHECK_EQ(a.host, std::string("music.example")); CHECK_EQ(a.port, 8920);
    CHECK_EQ(a.userId, std::string("U-b")); CHECK_EQ(a.token, std::string("TOKEN-BOB-1234"));
    CHECK_EQ(a.deviceId, std::string("DEV-1"));
    CHECK(a.https); CHECK_EQ(a.pin, std::string(64, 'a'));
    CHECK_EQ(a.profileIndex, 1);
    CHECK(!a.needsLogin);

    // reading never modifies Ufin's file (content and unknown fields intact)
    CHECK_EQ(readFile(cp), textBefore);
    struct stat afterSt; stat(cp.c_str(), &afterSt);
    CHECK_EQ((long long)afterSt.st_mtime, (long long)before.st_mtime);

    // last_profile points at a profile with an expired sign-in: fall back to the top-level (mirrored) account
    std::string expiredActive = multi;
    expiredActive.replace(expiredActive.find("\"last_profile\":1"), 16, "\"last_profile\":2");
    writeFile(cp, expiredActive);
    CHECK(bgm::loadAccount(cp.c_str(), a, err) == bgm::AccountStatus::Ok);
    CHECK_EQ(a.userId, std::string("U-top")); CHECK_EQ(a.profileIndex, -1);
    CHECK(!a.https);

    // only profiles, no top-level sign-in and no last_profile: the first one that is signed in
    writeFile(cp, "{\"profiles\":[{\"name\":\"X\",\"host\":\"h\",\"port\":1,\"user_id\":\"ux\",\"access_token\":\"\"},"
                  "{\"name\":\"Y\",\"host\":\"h2\",\"port\":2,\"user_id\":\"uy\",\"access_token\":\"TOKEN-Y-9999\"}]}");
    CHECK(bgm::loadAccount(cp.c_str(), a, err) == bgm::AccountStatus::Ok);
    CHECK_EQ(a.name, std::string("Y"));

    // the shipped config.json.example (user name + password, no token): sign in at start-up, in memory
    writeFile(cp, "{\"host\":\"192.168.1.43\",\"port\":8096,\"username\":\"your-user\",\"password\":\"your-password\"}");
    CHECK(bgm::loadAccount(cp.c_str(), a, err) == bgm::AccountStatus::Ok);
    CHECK(a.needsLogin); CHECK_EQ(a.username, std::string("your-user")); CHECK(a.token.empty());

    // problems
    writeFile(cp, "{\"host\":\"h\",\"port\":8096,\"profiles\":[{\"name\":\"Z\",\"host\":\"h\",\"port\":8096,\"user_id\":\"u\",\"access_token\":\"\"}]}");
    CHECK(bgm::loadAccount(cp.c_str(), a, err) == bgm::AccountStatus::NotSignedIn);
    writeFile(cp, "{}");
    CHECK(bgm::loadAccount(cp.c_str(), a, err) == bgm::AccountStatus::NoServer);
    writeFile(cp, "{ broken");
    CHECK(bgm::loadAccount(cp.c_str(), a, err) == bgm::AccountStatus::BadConfig);
    CHECK(bgm::loadAccount((D + "/missing.json").c_str(), a, err) == bgm::AccountStatus::NoConfig);
    CHECK(std::string(bgm::describe(bgm::AccountStatus::NoConfig)).size() > 5);
    CHECK(bgm::configStamp(cp.c_str()) != 0);
    CHECK_EQ(bgm::configStamp((D + "/missing.json").c_str()), 0ull);
}

static void testRedact() {
    bgm::Account a; a.token = "SECRET-TOKEN-ABCD"; a.password = "hunter2hunter2";
    const std::string url = "/Audio/123/stream.mp4?ApiKey=SECRET-TOKEN-ABCD&audioCodec=aac&static=false";
    const std::string r = bgm::redact("GET " + url + " failed, token SECRET-TOKEN-ABCD, pw hunter2hunter2", &a);
    CHECK(r.find("SECRET") == std::string::npos);
    CHECK(r.find("hunter2") == std::string::npos);
    CHECK(r.find("audioCodec=aac") != std::string::npos);        // the rest stays readable
    // even with no account at hand, key=value secrets are removed
    CHECK(bgm::redact("x?api_key=abcdef12345&y=1").find("abcdef12345") == std::string::npos);
    CHECK(bgm::redact("X-Emby-Token=zzzzzzzz ok").find("zzzzzzzz") == std::string::npos);
    CHECK_EQ(bgm::redact("nothing secret here"), std::string("nothing secret here"));
}

int main() {
    testSettings();
    testAccounts();
    testRedact();
    return check::finish("test_bgm_plugin");
}
