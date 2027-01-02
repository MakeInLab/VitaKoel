#pragma once

#include "queue.hpp"

enum class Mode { Idle, Music, Test };
enum class Input { Server, Email, Secret, Code, Search };

inline constexpr int resultCards=3;

struct Screen {
    std::vector<Song> songs;
    PlayQueue queue;
    Page page;
    const std::vector<Song> &rows() const { return page.view == View::Queue ? queue.tracks : songs; }
    bool canShuffle() const { return page.shuffleable() && !songs.empty(); }
    bool shuffleFocus = false;
    int albumsLoaded = -1;
    Overview overview;
    SearchResults results;
    int resultColumn=0;
    const Song *resultSong() const {
        return page.view==View::Results && cursor==0 && resultColumn<resultCards &&
               resultColumn<int(results[0].items.size()) ? &results[0].items[resultColumn] : nullptr;
    }
    bool homeReady = false;
    bool searchFocus = false;
    int homeScroll = 0, listScroll = 0;
    std::array<int, categories.size()> columns{}, first{};
    int previewTime = -1;
    bool seeking = false;
    Song playing;
    std::string message, server;
    Mode mode = Mode::Idle;
    // Une reprise à l'arrêt n'ouvre ni flux audio ni décodeur.
    int resumeAt = -1;
    bool hasTrack() const { return mode==Mode::Music || resumeAt>=0; }
    bool connected = false, busy = false, sidebar = false;
    bool paused = false, stopping = false;
    int cursor = 0, menu = 0, section = 0;
    unsigned samples = 0;
    bool settings = false, remember = true;
    Login form;
    int focus = 0;
    bool typing = false;
    bool more = false, hasVault = false;

    bool challenge() const { return !form.challenge.empty(); }
    int secretRow() const { return challenge() ? 0 : (form.useKey ? 2 : 3); }
    int submitRow() const { return challenge() ? 1 : secretRow() + 2; }
};

bool initScreen();
void drawScreen(const Screen &screen);
void closeScreen();
