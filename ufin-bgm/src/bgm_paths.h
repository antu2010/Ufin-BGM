// bgm_paths.h -- where the plugin's files live. All of them sit next to Ufin's own config.json.
//
// BGM_SD_ROOT is how a WUPS plugin reaches the SD card through wut's devoptab ("fs:/vol/external01"; Ufin itself,
// an application, writes "/vol/external01"). Override with -DBGM_SD_ROOT=\"...\" if your setup mounts it differently.
#pragma once

#ifndef BGM_SD_ROOT
#define BGM_SD_ROOT "fs:/vol/external01"
#endif

#define BGM_UFIN_DIR BGM_SD_ROOT "/wiiu/apps/ufin"

namespace bgm {
constexpr const char* kUfinConfigPath = BGM_UFIN_DIR "/config.json";            // Ufin's: READ-ONLY for the plugin
constexpr const char* kUfinQueuePath = BGM_UFIN_DIR "/bgmusic_queue.json";       // written by Ufin, read by the plugin
constexpr const char* kPluginSettingsPath = BGM_UFIN_DIR "/bgmusic_plugin.json"; // the plugin's settings
constexpr const char* kPluginStatePath = BGM_UFIN_DIR "/bgmusic_state.json";     // the plugin's saved session
} // namespace bgm
