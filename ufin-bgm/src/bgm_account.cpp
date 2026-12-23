#include "bgm_account.h"

#include <sys/stat.h>

namespace bgm {

namespace {
bool usable(const Profile& p) { return !p.host.empty() && p.port > 0 && !p.accessToken.empty(); }

void fill(Account& a, const UfinConfig& cfg, const std::string& host, int port, const std::string& userId,
          const std::string& token, const std::string& name, int idx) {
    a.host = host;
    a.port = port;
    a.userId = userId;
    a.token = token;
    a.name = name;
    a.deviceId = cfg.deviceId;
    a.profileIndex = idx;
    const TlsServer* tls = findTlsServer(cfg.tlsServers, host, port);
    a.https = tls != nullptr;
    a.pin = tls ? tls->pin : std::string();
}
} // namespace

AccountStatus resolveAccount(const UfinConfig& cfg, Account& out) {
    out = Account();
    if (cfg.lastProfile >= 0 && (size_t)cfg.lastProfile < cfg.profiles.size()) {
        const Profile& p = cfg.profiles[(size_t)cfg.lastProfile];
        if (usable(p)) { fill(out, cfg, p.host, p.port, p.userId, p.accessToken, p.name, cfg.lastProfile); return AccountStatus::Ok; }
    }
    if (!cfg.host.empty() && cfg.port > 0 && !cfg.accessToken.empty()) {
        fill(out, cfg, cfg.host, cfg.port, cfg.userId, cfg.accessToken, cfg.username, -1);
        return AccountStatus::Ok;
    }
    for (size_t i = 0; i < cfg.profiles.size(); i++) {
        if (usable(cfg.profiles[i])) {
            const Profile& p = cfg.profiles[i];
            fill(out, cfg, p.host, p.port, p.userId, p.accessToken, p.name, (int)i);
            return AccountStatus::Ok;
        }
    }
    if (!cfg.host.empty() && cfg.port > 0 && !cfg.username.empty() && !cfg.password.empty()) {
        fill(out, cfg, cfg.host, cfg.port, cfg.userId, "", cfg.username, -1);
        out.needsLogin = true;
        out.username = cfg.username;
        out.password = cfg.password;
        return AccountStatus::Ok;
    }
    const bool anyServer = !cfg.host.empty() || !cfg.profiles.empty();
    return anyServer ? AccountStatus::NotSignedIn : AccountStatus::NoServer;
}

AccountStatus loadAccount(const char* configPath, Account& out, std::string& error) {
    out = Account();
    UfinConfig cfg;
    error.clear();
    if (!loadConfigFromFile(configPath, cfg, error)) {
        // Ufin's loader reports "config.json not found" for a missing file and other text for a broken one.
        return error.find("not found") != std::string::npos ? AccountStatus::NoConfig : AccountStatus::BadConfig;
    }
    return resolveAccount(cfg, out);
}

const char* describe(AccountStatus s) {
    switch (s) {
        case AccountStatus::Ok: return "Signed in";
        case AccountStatus::NoConfig: return "Open Ufin once and sign in";
        case AccountStatus::BadConfig: return "Ufin's config.json can't be read";
        case AccountStatus::NoServer: return "No server set up in Ufin";
        case AccountStatus::NotSignedIn: return "Sign in again in Ufin";
    }
    return "";
}

unsigned long long configStamp(const char* path) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return ((unsigned long long)st.st_mtime << 20) ^ (unsigned long long)st.st_size ^ 1ull;
}

std::string redact(const std::string& text, const Account* account) {
    std::string s = text;
    auto replaceAll = [&](const std::string& needle, const std::string& with) {
        if (needle.size() < 4) return;
        for (size_t at = s.find(needle); at != std::string::npos; at = s.find(needle, at + with.size())) s.replace(at, needle.size(), with);
    };
    if (account) { replaceAll(account->token, "***"); replaceAll(account->password, "***"); }
    for (const char* key : {"ApiKey=", "api_key=", "X-Emby-Token=", "Token=\""}) {
        const std::string k = key;
        for (size_t at = s.find(k); at != std::string::npos; at = s.find(k, at + k.size() + 3)) {
            size_t end = at + k.size();
            while (end < s.size() && s[end] != '&' && s[end] != ' ' && s[end] != '"' && s[end] != '\n') end++;
            s.replace(at + k.size(), end - (at + k.size()), "***");
        }
    }
    return s;
}

} // namespace bgm
