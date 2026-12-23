# Ufin Background Music

An [Aroma](https://aroma.foryour.cafe/) plugin for the Wii U that plays your **Jellyfin** music while you play other games.

It uses the sign-in of the Ufin app and sends audio through [WiiU-AudioBridge](https://github.com/antu2010/WiiU-AudioBridge).

## Features

- Picks up what you were playing in Ufin, or plays a playlist or a random mix from your library
- Browse and pick music from the Aroma plugin menu
- Button shortcuts, shuffle, repeat, volume, TV / GamePad output
- Optional song-name pop-ups, and lower volume during voice chat
- Built to be light on memory, so it can run next to other plugins ([details](ufin-bgm/MEMORY.md))

## Install

You need Aroma, a Jellyfin server, and Ufin installed and signed in once.

1. Download `Ufin-BGM-vX.Y.Z.zip` from [Releases](../../releases/latest).
2. Unzip it onto the root of your SD card and merge the folders. It contains the plugin and the AudioBridge module.
3. Start a game and press **ZL + ZR + A**.

## Controls

Hold **ZL + ZR**, then press:

| Button | Action |
| --- | --- |
| A | play / pause |
| Right | next track |
| Left | back / restart |
| Up / Down | volume |

Settings are under *Ufin Background Music* in the Aroma plugin menu (**L + D-Pad Down + Minus**). Every option is
explained in [HELP.md](ufin-bgm/HELP.md).

## Build

You need devkitPro (devkitPPC, wut), WUMS, WUPS and libnotifications. See [BUILDING.md](BUILDING.md).

```sh
git clone --recursive https://github.com/antu2010/Ufin-BGM.git
cd Ufin-BGM
export DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC
bash tools/build-small-ffmpeg.sh   # once: a private AAC-only FFmpeg in ~/ffmpeg-bgm
make check-env
make package                       # result: dist/sd/
```

The small FFmpeg saves about 800 KB of the plugin's size and leaves a shared FFmpeg install untouched.
`make test` runs the PC-side tests (needs only `g++`).

## Release (maintainer)

```sh
tools/release.sh patch --dry-run   # build and package, publish nothing
tools/release.sh patch             # or minor, major, or an exact version such as 1.2.0
```

It tests, bumps the plugin version, builds, zips, tags, pushes and creates the GitHub release. It needs `zip` and a
signed-in [GitHub CLI](https://cli.github.com/) (`gh auth login`).

## AI Use
AI was heavily used to write this plugin's code, the main idea, design and UI/UX were made by me

## Troubleshooting

See [BUILDING.md](BUILDING.md#5-troubleshooting). To get a log, create the file
`sd:/wiiu/apps/ufin/audiobridge_log.on`; the log is written to `audiobridge_log.txt` beside it.

## Licence

[MIT](LICENSE). Bundled and linked libraries have their own licences: [THIRD_PARTY.md](THIRD_PARTY.md).
