# Ufin Background Music (WUPS plugin)

Plays Jellyfin music while you play other Wii U games. It reads the account from the installed Ufin app's `config.json` (read-only), and sends decoded PCM through the AudioBridge module.

The standalone repository instructions, prerequisites, build steps and SD-card installation guide are in [`../README.md`](../README.md) and [`../BUILDING.md`](../BUILDING.md). AudioBridge's module/API design is documented in [`../audiobridge/docs/ARCHITECTURE.md`](../audiobridge/docs/ARCHITECTURE.md).

Source map: `main.cpp` (hooks, shortcuts, pop-ups) · `bgm_player.*` (worker: sign-in, queue, stream, decode, submit) · `bgm_ui.*` (settings menu) · `bgm_core.*` (source choice, queue, retry/back-off and now-playing logic) · `bgm_config.*` (plugin settings) · `bgm_account.*` (account from Ufin's config). The shared Ufin source snapshot is in the repository-root `src/` folder and is compiled directly; the full Ufin app is not duplicated here.

## Help

Every screen, option, key and shortcut is explained in [HELP.md](HELP.md). It is generated from `src/bgm_help.h` with `make help`; after changing an option or key, update the source help text and commit the regenerated file.
