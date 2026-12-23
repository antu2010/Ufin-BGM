# Third-party code

| Component | Use | Licence |
| --- | --- | --- |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | HTTPS (`src/vendor/mbedtls`) | Apache-2.0, see `src/vendor/mbedtls/LICENSE` |
| [cJSON](https://github.com/DaveGamble/cJSON) | JSON (`src/vendor/cJSON.*`) | MIT, notice in the source files |
| [FFmpeg-wiiu](https://github.com/GaryOderNichts/FFmpeg-wiiu) | AAC / MP4 decoding, linked statically | LGPL-2.1-or-later |
| [WiiU-AudioBridge](https://github.com/antu2010/WiiU-AudioBridge) | audio output | MIT |
| WUT, WUMS, WUPS, libnotifications | Wii U runtime | see their repositories |

The FFmpeg used in releases is built by `tools/build-small-ffmpeg.sh`, which states the source and the changes made to
it. With that script and this source you can rebuild and relink the plugin against a modified FFmpeg.
