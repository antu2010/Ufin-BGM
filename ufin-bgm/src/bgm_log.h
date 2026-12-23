// bgm_log.h -- logging for the plugin: the Aroma log (OSReport) AND the optional SD-card log (ab_sdlog.h).
// The SD log is on while <SD>/wiiu/apps/ufin/audiobridge_log.on exists (the plugin menu has a switch for it).
// RULE: never pass a token, a password or a Jellyfin request path to BGM_LOG. Server error text goes through
// bgm::redact() first (bgm_account.h); stream paths carry the token in "ApiKey=" and are never logged at all.
#pragma once
#include <coreinit/debug.h>

#include "../../audiobridge/core/ab_sdlog.h"

#define BGM_LOG(fmt, ...)                                    \
    do {                                                     \
        OSReport("[ufin-bgm] " fmt "\n", ##__VA_ARGS__);     \
        absl::log("ufin-bgm", fmt, ##__VA_ARGS__);           \
    } while (0)
