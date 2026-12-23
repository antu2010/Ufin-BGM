# Building and installing WiiU-AudioBridge and Ufin Background Music

> These instructions are for the three build components bundled here: AudioBridge (WUMS module + SDK) and the Ufin-BGM
> WUPS plugin. The verification ledger records both toolchain/hardware observations and items that still need retesting;
> read [`audiobridge/docs/VERIFICATION.md`](audiobridge/docs/VERIFICATION.md) before treating an individual behaviour as verified.
> `make check-env` reports missing devkitPro files, and `make test` runs the PC-side tests with `g++`.

## 1. Prerequisites

| Need | Details |
|---|---|
| devkitPro + devkitPPC | install devkitPro's pacman (`dkp-pacman`), then `sudo dkp-pacman -S wiiu-dev` (devkitPPC and wut). `export DEVKITPRO=/opt/devkitpro` and `export DEVKITPPC=$DEVKITPRO/devkitPPC` |
| WUT | comes with `wiiu-dev`. Needs `mic/mic.h`, `sndcore2/*`, `coreinit/dynload.h` (all in current WUT, v1.7.0 was consulted) |
| WUMS (WiiUModuleSystem) | build and install from `github.com/wiiu-env/WiiUModuleSystem` (`make install`) → `$DEVKITPRO/wums` |
| WUPS (WiiUPluginSystem) ≥ 0.8 | from `github.com/wiiu-env/WiiUPluginSystem` (`make install`) → `$DEVKITPRO/wups`. Version ≥ 0.8 is needed for the settings menu (or build with `BGM_NO_UI=1`) |
| libnotifications | from `github.com/wiiu-env/libnotifications` (`make install`) → `libnotifications.a` + `notifications/notifications.h` in `portlibs/wiiu` |
| FFmpeg for Wii U | run `bash tools/build-small-ffmpeg.sh` once; it installs a private AAC-only build in `~/ffmpeg-bgm`. Mbed TLS is bundled |
| (optional) docker | wiiu-env publishes build containers (e.g. `ghcr.io/wiiu-env/wiiupluginsystem`) that already hold most of the above; the upstream READMEs are authoritative for package names |

Environment: `DEVKITPRO`, `DEVKITPPC` as above. Nothing else. Check everything in one go:

```bash
bash tools/verify-toolchain.sh                     # checks toolchain + notifications + FFmpeg
```

## 2. Building (from this repository root)

```bash
# PC-side tests (no Wii U toolchain needed)
make test

# Check the Wii U toolchain, then build AudioBridge + Ufin-BGM
make check-env
make all

# Optional AudioBridge test clients
make examples

# Assemble the module + Ufin-BGM plugin into dist/sd/
make package
```

The lower-level targets are available too: `make -C audiobridge/module`, `make -C audiobridge/sdk`, and
`make -C ufin-bgm`. The Ufin-BGM Makefile reads the unchanged subset of Ufin networking/Jellyfin/TLS/decoder sources in
this repository's `src/` folder. The full Ufin app is a separate project and is not built here; the installed Ufin app
provides the shared sign-in/configuration and, when supported by that app version, the last-queue hand-off file.

## 3. Installation

Copy `dist/sd/` onto the root of the SD card (merge folders), or place the files by hand:

```
sd:/wiiu/environments/aroma/modules/homebrew_audiobridge.wms     <- AudioBridge (required)
sd:/wiiu/environments/aroma/modules/NotificationModule.wms       <- pop-up notifications (recommended; part of a normal Aroma install)
sd:/wiiu/environments/aroma/plugins/ufin_background_music.wps    <- the Ufin plugin
sd:/wiiu/apps/ufin/                                              <- Ufin's folder; already holds config.json
      config.json              Ufin's own settings and sign-in      (the plugin only READS it)
      bgmusic_queue.json       written by Ufin each track           (the plugin only READS it)
      bgmusic_plugin.json      the plugin's settings                (created when you change a setting)
      bgmusic_state.json       the plugin's saved session           (written by the plugin)
```
Required Aroma modules: your normal Aroma install (WUMS loader, plugin loader, etc.) plus `homebrew_audiobridge.wms`.
Test plugins (`pcm_test.wps`, `mic_test.wps`) go in the same `plugins/` folder, **only while testing**.

Enable: boot Aroma → open the Aroma plugin menu (**L + D-Pad Down + Minus** on the GamePad) → *Ufin Background Music*.
Plugins are enabled per-plugin there; the Aroma environment menu also lists installed modules.

**Verify AudioBridge loaded:** boot with `pcm_test.wps` installed and start any game with sound. After the game's audio
starts you should hear two tones, and the log shows `[pcm_test] output_state=1`. If the module is missing the log says
`AudioBridge module not available` and nothing else happens (that is the intended graceful failure).

## 4. First-time configuration of Ufin Background Music

**No setup and no migration.** The plugin reads Ufin's `config.json` and uses the account Ufin itself would use
(`last_profile`'s profile, else the top-level sign-in, else the first signed-in profile; a hand-written
`config.json` with user name + password also works, signing in in memory only). Nothing is asked twice and no token or
password is copied anywhere. It never writes `config.json`.

1. Sign in with Ufin once (as you already do) and play some music in it, then quit Ufin.
2. Start any game. By default music does **not** start by itself: press **ZL + ZR + A**. (Or enable *Start music when a game starts*.)
3. It plays what you were listening to in Ufin; if Ufin left nothing, a random mix from your music library.

Shortcuts (hold **ZL + ZR**, then press): **A** play/pause · **Right** next · **Left** back/restart · **Up/Down** volume ±5.
Settings menu items (plain words): Background music · Volume · Shuffle · Repeat · Play on (TV/GamePad/both) · Show the
song name when it changes · More options: Start music when a game starts · Continue where I left off · What to play ·
Button shortcuts · Lower the music during voice chat (+ level).

Settings file (`bgmusic_plugin.json`), every key optional:

| Key | Values | Default | Meaning |
|---|---|---|---|
| `enabled` | bool | `true` | master switch; off = the plugin holds no audio resources |
| `volume` | 0–100 | `70` | quadratic taper (70 % ≈ half amplitude) |
| `shuffle` | bool | `false` | |
| `repeat` | `"off"` `"all"` `"one"` | `"off"` | |
| `startOnGameLaunch` | bool | `false` | begin playing by itself once the game's audio is up |
| `resumePreviousSession` | bool | `true` | continue the plugin's last track and position |
| `duckingEnabled` / `duckingVolume` | bool / 0–100 | `false` / `35` | turn the music down while a voice stream (a call) is active |
| `outputDevice` | `"tv"` `"gamepad"` `"both"` | `"both"` | |
| `trackToast` | bool | `false` | pop-up with the song name when the song *is heard* to change |
| `shortcuts` | bool | `true` | the ZL+ZR shortcuts |
| `source` | `"last_queue"` `"library"` `"playlist"` | `"last_queue"` | what to play when nothing is being resumed |
| `playlistId` | Jellyfin playlist id | `""` | for `source: "playlist"` (advanced) |
| `ignoreTitles` | list of 16-hex-digit title ids | `[]` | applications where the plugin stays silent (advanced; e.g. Ufin installed as a channel) |

Malformed or missing file → defaults (the broken file is moved to `bgmusic_plugin.json.bad` when you next change a setting). Unknown keys are kept.

## 5. Troubleshooting

| Symptom | What to check |
|---|---|
| **Module not loading** | file is `homebrew_audiobridge.wms` in `…/aroma/modules/` (not in `plugins/`); Aroma updated (WUMSLoader prints module errors at boot). Test with `pcm_test.wps` |
| **Plugin not loading** | `.wps` in `…/aroma/plugins/`; built against a WUPS version matching your Aroma. A plugin that was built against an incompatible WUPS is skipped by the plugin loader |
| **Missing exported functions** | `bash audiobridge/tools/check-exports.sh <module.wms>` (with `powerpc-eabi-nm` available) compares the real symbol table with the ABI list. Rebuild SDK and module from the same checkout: a plugin and module with different major API versions refuse to talk (`AB_ERR_VERSION`) |
| **Missing Jellyfin configuration** | status line in the menu: *Open Ufin once and sign in* (no `config.json`) · *No server set up in Ufin* · *Ufin's config.json can't be read* · *Sign in again in Ufin* (no saved sign-in / token rejected) |
| **Authentication errors** | open Ufin and sign in again (it saves the new token; the plugin picks up the change automatically, it re-reads `config.json` when it changes) |
| **No audio output** | status in log `output_state=0`: the game has not started its audio engine (some titles never do) · `output_state=2`: see `output_error` · AudioBridge installed? · volume/“Play on” settings · paused? |
| **Microphone unavailable** | `AB_ERR_BUSY` = the game owns it; `AB_ERR_NOT_READY` = cannot start yet; rate is reported with `rate_verified=0` until measured |
| **Audio underruns / stutter** | `mix_late_events` (status) rising = the module's refill was late (CPU contention); stream `underruns` rising = the network/decoder couldn't keep up. Lower network load; report with the game name |
| **Games that conflict with audio resources** | add the game's 16-hex title id to `ignoreTitles`; the plugin stays silent there. Games that use up all AX voices may lose our (lowest-priority) voices; that is by design |
| **No song pop-ups** | `trackToast` off, or `NotificationModule.wms` missing (the log says so once) |

### The SD-card log (no log viewer needed)
All components write to one file when logging is on:

```
sd:/wiiu/apps/ufin/audiobridge_log.txt      <- the log (appended to; stops growing at 1 MiB; delete it to start fresh)
sd:/wiiu/apps/ufin/audiobridge_log.on       <- the switch: logging is ON while this file exists
```
`make package` creates the switch file for you while we are debugging. To turn logging off, delete
`audiobridge_log.on` (or use *More options → Write a log file to the SD card* in the plugin menu; it creates/deletes the
same file). The switch is checked about once a second, so it works while a game is running. Each line has a time in
milliseconds since boot and a tag: `module` and `ax` (the AudioBridge module), `pcm_test` / `mic_test`, `ufin-bgm`.
Tokens, passwords and stream URLs are never written.

What a healthy run looks like (excerpt):
```
module   === AudioBridge module v1.0.0 loaded (API 1.0) ===
module   application starting, title id 000500001010ec00
module   service thread running on core 1
ax       AXIsInit changed to 1 (output running: 0)
ax       voices started: input rate 48000 Hz, 4 voices, 960 frames per half
module   register client 'pcm_test' (sdk 1.0): 0
module   create stream 48000 Hz 2ch kind 0: 0
ax       refill #1 (voice was in half 0)
ax       heartbeat: AXIsInit=1 running=1 streams=2 renderPasses=250 fills=250 late=0 state=1 voiceOffset=512
```
If something is wrong the log says where it stopped: no `service thread running` = the module's thread never started; `AXIsInit`
staying 0 = the game's audio engine is not visible to the module; `start failed: ...` = AX voices could not be set up;
`running=1` but `fills=0` = the voice position is not advancing; `progress: ... played=0` in `ufin-bgm` lines = audio is
queued but nothing consumes it.

### Reading the logs (other ways)
Both components log with `OSReport` (`[ufin-bgm] …`, `[pcm_test] …`, `[mic_test] …`), which any Cafe OS log viewer shows
(Cemu's debug log, or a UDP/serial logger configured for your Aroma setup). **Tokens, passwords and stream URLs are never
logged** (the URL carries the token). Example lines:

```
[ufin-bgm] account: using the profile of 'Alice' on 192.168.1.43:8096
[ufin-bgm] now playing: Song Title
[ufin-bgm] stream interrupted at 83211 ms (attempt 1)
[pcm_test] output_state=1 generation=1
[mic_test] sub1 32011 samples/s, sub2 32011 samples/s, peak=2210, reported rate=32000 (verified=0), overruns=0
```

## 6. Quick reference

```bash
export DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC
bash tools/verify-toolchain.sh
make test
make -C audiobridge/module
make -C audiobridge/sdk       # builds the local SDK; no global install needed
make -C audiobridge/examples/pcm_test_plugin && make -C audiobridge/examples/mic_test_plugin
make -C ufin-bgm                  # BGM_NO_UI=1 to skip the menu; SDROOT='"/vol/external01"' to change the SD prefix
make package       # -> dist/sd/
```
Ufin-BGM host tests: `bash tests/host/run_bgm_tests.sh` (also run by `make test`).
