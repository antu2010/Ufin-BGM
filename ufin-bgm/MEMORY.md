# Memory use of the plugin

A WUPS plugin lives in a small, shared region of the console's memory, and the game has its own. What the plugin takes is
(1) its own code and tables, loaded once, and (2) what it allocates while it runs.

## Loaded size (the part that was largest)

`bgm_ffmpeg_min.cpp` defines FFmpeg's codec / demuxer / parser / filter lists with only the AAC decoder and the MP4
demuxer. Without it FFmpeg's own lists pull in H.264, MPEG-4, H.263, MP3, AC-3 and their tables (the earlier `.wps`
carried nine decoders; the plugin uses one). Measured on a PC with FFmpeg 4.3 and the real `Decoder`: 3.38 MB -> 2.02 MB
(text -566 KB, bss -796 KB), decoded audio bit-identical. `make BGM_FULL_FFMPEG=1` turns it off.

A separate AAC-only FFmpeg build is not needed: measured the same way, it is only about 4 KB smaller than a full build
linked with this shim, so a shared FFmpeg install can stay as it is. The shim changes only what this plugin links.
`ff_cos_*` (about 0.5 MB of zeroed tables) is in both. To drop those, `tools/build-small-ffmpeg.sh` builds a private
FFmpeg with a two-line patch (FFT tables capped at 2048 points; AAC needs at most 512) into `~/ffmpeg-bgm`; then
`make clean && make package` (the Makefile uses `~/ffmpeg-bgm` by default). PC measurement: bss -516 KB, decoded audio bit-identical.

## While running

| What | Before | Now |
| --- | --- | --- |
| Play queue | `JellyfinItem` per song (~490 B on the console, 18 strings) | `HandoffTrack` (~104 B) |
| Saving the session (every 20 s) | copied the whole queue twice, then built JSON of all of it | 300-track window, no queue copy (also fixes resuming in queues longer than 300) |
| "Up next" list | copied the whole queue | reads 6 entries in place |
| HTTP reply (every Jellyfin call) | 3 copies of the body at the peak | 1 (in-place de-chunking) |
| Query pages | copied into the list | moved |
| Picker lists | album list held twice, song cache unbounded, all kept after the menu closed | released when the menu closes; song cache capped at 12 albums |

Trade-off: reopening "Pick music" reloads the album list from the server (`kKeepAlbumsBetweenOpenings` in
`bgm_library.cpp` keeps it, at the old memory cost).

## Not changed

AudioBridge's ring buffer (256 KiB, `kStreamBufferMs` in `bgm_player.cpp`) is allocated by the module, not the plugin.
A fragmented MP4 grows FFmpeg's sample index by roughly 1 KB per second of the *current* track; it is freed with the track.
