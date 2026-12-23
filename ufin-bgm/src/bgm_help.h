// bgm_help.h -- the plugin's help text (pure: tested on a PC by tests/host/test_bgm_help.cpp).
//
// It is NOT shown in the plugin's menu (every item of that menu costs memory, and a help screen made it too big to open).
// Instead `make` turns it into HELP.md (tools/gen_help.cpp), which is committed to the repository. When you add or change an
// option, a key or a shortcut: change the text here, rebuild, and HELP.md follows.
#pragma once

#include <string>
#include <vector>

#include "bgm_config.h"
#include "bgm_shortcuts.h"

namespace bgm {
namespace help {

struct Topic {
    std::string title;
    std::vector<std::string> paragraphs;  // each one becomes a bullet; short ones without "." or ":" are sub-headings
};

// `forFile`: the text of HELP.md (the shortcuts are the defaults a fresh install has), not of a person's own settings.
inline std::vector<Topic> topics(const Settings& given, bool forFile = false) {
    using shortcuts::comboName;
    const Settings defaults;
    const Settings& s = forFile ? defaults : given;      // the file never shows anybody's own settings
    std::vector<Topic> t;

    t.push_back({"Quick start", {
        "Open this menu any time with L + Down + - on the GamePad (the Aroma plugin menu).",
        "Music plays inside games only, not in the Wii U Menu.",
        "To start: Music player > Controls > A, or press your play / pause shortcut (default ZL + ZR + A). Or switch on \"Start music when a game starts\" in More options.",
        "It plays what you last played in Ufin, or a random mix of your music (More options > What to play).",
        "Every change works at once and is saved when you close the menu.",
    }});

    t.push_back({"Music player", {
        "Song and Artist: what plays now. Long texts scroll. Time: how far you are, with a bar.",
        "Controls: A = play / pause. Left = previous song (in the first 3 seconds; later it restarts the song). Right = next song.",
        "Seek: Left / Right jump back / forward by the seek step (10 seconds, change it in More options). Near the end, forward means the next song.",
        "Favorite: A adds the playing song to your favorites, or removes it.",
        "Sleep timer: Left / Right = Off, 15, 30, 45, 60, 90, 120 minutes, End of song, End of album. It pauses the music (it does not stop it): press play to go on. Not kept for the next game.",
        "Volume 0 - 100. Shuffle: random order, the playing song stays first. Repeat: Off, All songs, or This song.",
    }});

    t.push_back({"Up next and queue", {
        "Up next shows the next 6 songs. Songs you added come first.",
        "Added by you: how many added songs are waiting. A on it forgets them.",
        "Add songs in Pick music: X = Play next (right after the song that plays now). Y = Add to queue (after the songs you added before).",
        "The music keeps playing. Added songs play before the rest of the album or list.",
        "A (play now) replaces the whole queue, added songs included.",
        "If nothing is playing, X or Y simply start the music.",
        "Added songs are forgotten when the game closes.",
    }});

    t.push_back({"Pick music", {
        "It loads your library from the server when you open it (a moment, the screen waits). Albums are remembered for 15 minutes.",
        "Library: shows what is going on, or a problem. A = try again.",
        "Top 1 - 3: your most played songs (the server's play counts). A plays it, the other two follow.",
        "Favorite: your favorites, newest first. Left / Right browse, L / R jump 5, A plays it and the rest follow, X / Y queue it, - removes it.",
        "Album: all your albums by title. Left / Right browse (hold to run), L / R jump 10. A opens the album. X / Y queue the whole album.",
        "Song: the songs of the opened album. Left / Right browse, L / R jump 5. A plays the album from this song. X / Y queue this song.",
        "Keys: A = play now, X = play next, Y = add to queue.",
    }});

    t.push_back({"Favorites", {
        "Your own list, kept in this plugin only: bgmusic_favorites.json on the SD card. Nothing is sent to Jellyfin.",
        "Up to 200 songs. When it is full, the oldest one makes room.",
        "Add or remove the playing song: Music player > Favorite (A), or the Favorite shortcut (default " + comboName(shortcuts::kDefaultFavorite) + ").",
        "They are listed right under the Top 3 in Pick music. There - removes the one you are on.",
    }});

    Topic sc;
    sc.title = "Shortcuts";
    sc.paragraphs = {
        "Hold the buttons of a shortcut during a game. GamePad only (a Pro Controller does not work).",
        "Button shortcuts: Off. On, the game gets the buttons too (the default). On, hide the buttons from the game: while you hold a shortcut, the game does not see its buttons.",
        forFile ? "Default shortcuts (every one can be changed):" : "Your shortcuts now:",
        "Play / pause: " + comboName((uint32_t)s.shortcutComboPlayPause),
        "Next song: " + comboName((uint32_t)s.shortcutComboNext),
        "Previous song: " + comboName((uint32_t)s.shortcutComboPrevious),
        "Volume up: " + comboName((uint32_t)s.shortcutComboVolumeUp),
        "Volume down: " + comboName((uint32_t)s.shortcutComboVolumeDown),
        "Seek back: " + comboName((uint32_t)s.shortcutComboSeekBack),
        "Seek forward: " + comboName((uint32_t)s.shortcutComboSeekForward),
        "Favorite / unfavorite: " + comboName((uint32_t)s.shortcutComboFavorite),
        "To change one: highlight its line, press A, let go of everything, then hold the buttons you want and let go. Up to 4 buttons. It gives up after 15 seconds. X = back to the default.",
        "Not allowed: L + Down + - (it opens this menu), HOME (the system keeps it).",
        "The TV button works, too. While a shortcut uses it, the TV menu is switched off. Change that shortcut to get the TV menu back.",
        "Two shortcuts with the same buttons: only the first one works. If two overlap, the one with more buttons wins.",
    };
    t.push_back(sc);

    t.push_back({"Status notification", {
        "A notification that stays on the screen and shows what plays. Off by default: Status notification > Always show it.",
        "Show: choose its parts: Playing / Paused, song title, artist, time (1:23 / 3:45), progress bar.",
        "Examples: \"Playing: Song - Artist  1:23 / 3:45\", or just the title, or just the time and the bar.",
        "Too long? Only the song and artist are cut. It updates about once a second. With no song it says \"Music:\" and what is going on.",
    }});

    t.push_back({"All options", {
        "Main screen",
        "Background music: the master switch. Off = no music at all.",
        "Play on: TV and GamePad, TV only, or GamePad only.",
        "Show the song name when it changes: a short pop-up for every new song.",
        "More options",
        "Start music when a game starts: off = you press play yourself.",
        "Continue where I left off: carries on with the last song and place.",
        "What to play: What I played in Ufin, or A random mix of my music.",
        "Seek step (seconds): how far the seek buttons jump, 5 - 60.",
        "Count plays on my Jellyfin server: tells the server what you play (as Ufin), so play counts and Top 3 grow. Off = nothing is reported.",
        "Lower the music during voice chat, and its volume (0 - 100).",
        "Write a log file to the SD card: only for finding problems.",
    }});

    t.push_back({"Keys in the menu", {
        "Everywhere: Up / Down move, A choose or switch, B go back, Left / Right change a value.",
        "Music player: Controls A / Left / Right. Seek Left / Right. Favorite A. Sleep timer Left / Right.",
        "Up next: A on \"Added by you\" clears the added songs.",
        "Pick music: Left / Right browse (hold to run), L / R jump (10 albums, 5 songs), A play now, X play next, Y add to queue, - remove a favorite.",
        "Shortcuts lines: A change the buttons, X back to the default.",
        "Open the plugin menu: L + Down + -.",
    }});

    t.push_back({"Problems and tips", {
        "\"Start a game first\": music only plays inside games.",
        "\"Sign in again in Ufin\": this plugin uses Ufin's saved login. Sign in in Ufin.",
        "A shortcut also does something in the game? Use \"On, hide the buttons from the game\", or pick other buttons.",
        "Skip some games: put their 16-digit title IDs in \"ignoreTitles\" in bgmusic_plugin.json.",
        "Files on the SD card, in wiiu/apps/ufin: bgmusic_plugin.json (settings), bgmusic_state.json (where you stopped), bgmusic_favorites.json.",
        "Asking for help? Switch on the log in More options and send the log file.",
    }});

    return t;
}

// ---- HELP.md ----

inline bool isHeading(const std::string& p) { return !p.empty() && p.size() <= 24 && p.find_first_of(".:") == std::string::npos; }

// GitHub's link name of a heading: lower case, spaces become "-", everything but letters, digits and "-" is dropped.
inline std::string anchor(const std::string& title) {
    std::string a;
    for (char c : title) {
        if (c >= 'A' && c <= 'Z') a += (char)(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') a += c;
        else if (c == ' ') a += '-';
    }
    return a;
}

inline std::string markdown(const Settings& s = Settings()) {
    const std::vector<Topic> all = topics(s, true);
    std::string md;
    md += "# Ufin Background Music - Help\n\n";
    md += "Ufin Background Music is an Aroma (WUPS) plugin that plays your Jellyfin music in the background while you play Wii U games. "
          "It uses the account you are signed in with in Ufin, and it needs the AudioBridge Aroma module.\n\n";
    md += "> This file is generated by `make` from `src/bgm_help.h`. Do not edit it by hand: change the source and rebuild.\n\n";
    md += "## Contents\n\n";
    for (size_t i = 0; i < all.size(); i++) md += std::to_string(i + 1) + ". [" + all[i].title + "](#" + anchor(all[i].title) + ")\n";
    md += "\n";
    for (const Topic& t : all) {
        md += "## " + t.title + "\n\n";
        bool inList = false;
        for (const std::string& p : t.paragraphs) {
            if (isHeading(p)) {
                if (inList) md += "\n";
                md += "### " + p + "\n\n";
                inList = false;
            } else {
                md += "- " + p + "\n";
                inList = true;
            }
        }
        md += "\n";
    }
    return md;
}

} // namespace help
} // namespace bgm
