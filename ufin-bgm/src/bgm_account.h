// bgm_account.h -- which Jellyfin account the plugin plays as. READ-ONLY use of Ufin's own config.json.
//
// The plugin does not log in, does not store credentials and does not keep a copy of them on the SD card. It runs
// Ufin's own loader (loadConfigFromFile, src/config_loader.cpp) over Ufin's config.json and picks the account Ufin
// itself would use:
//   1. profiles[last_profile], when that profile exists, has a server and holds a saved sign-in (access token);
//   2. else the top-level host/port/user_id/access_token (Ufin mirrors the last-used profile there, and an older
//      config.json has only these);
//   3. else the first profile that has a saved sign-in;
//   4. else, for a hand-written config.json, the top-level host/port/username/password (sign in at start-up, in memory).
// Nothing here ever writes config.json (saveConfigToFile is never called), so Ufin's format, unknown fields and
// settings are untouched by construction.
#pragma once

#include <string>

#include "config_loader.h"

namespace bgm {

struct Account {
    std::string host;
    int port = 0;
    std::string userId;
    std::string token;       // a secret: never logged, never written anywhere
    std::string deviceId;    // Ufin's device id, so the server sees the same console
    std::string name;        // for display only
    bool https = false;
    std::string pin;         // pinned certificate for https servers (as Ufin stores it)
    int profileIndex = -1;   // which profile it came from, -1 = the top-level fields
    // A hand-written config.json (see config.json.example) has a user name and password instead of a saved sign-in.
    // Ufin signs in with those at start-up; the plugin does the same, in memory only: the token it gets is never
    // written anywhere, and the password is only ever read from Ufin's file.
    bool needsLogin = false;
    std::string username;
    std::string password;    // a secret: never logged
};

enum class AccountStatus { Ok, NoConfig, BadConfig, NoServer, NotSignedIn };

AccountStatus resolveAccount(const UfinConfig& cfg, Account& out);
AccountStatus loadAccount(const char* configPath, Account& out, std::string& error);
const char* describe(AccountStatus s); // short, user-facing
// Cheap change detector for config.json (size + modification time folded into one number; 0 = unreadable).
unsigned long long configStamp(const char* path);
// Removes the token (and "ApiKey=..." / "api_key=..." values) from text before it is logged.
std::string redact(const std::string& text, const Account* account = nullptr);

} // namespace bgm
