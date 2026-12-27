#pragma once

#include "koel.hpp"
#include <algorithm>

namespace resume {
struct Point {
    std::string song;
    int seconds = 0;
    unsigned generation = 0, orderRevision = 0;
};

struct Remote {
    Song track;
    int seconds = 0;
    std::vector<Song> tracks;
};

enum class Status { Idle, Saving, Saved, Failed };

// Piloté par le thread principal. Une requête en cours garde une copie
// immuable de son point. On fusionne les changements survenus entre-temps.
class Tracker {
    Point latest;
    int duration=0;
    bool paused=false;
    bool first=true, pending=false, failed=false;
    unsigned savedOrder=0;
public:
    Status status=Status::Idle;
    bool subsonic=false;

    bool matchesSaved(const Remote &remote) const {
        return status==Status::Saved && latest.song==remote.track.id && latest.seconds==remote.seconds;
    }

    void changeOrder() {
        ++latest.orderRevision;
        pending=false;
    }
    void acceptOrder() { savedOrder=latest.orderRevision; }
    bool orderPending() const { return latest.orderRevision!=savedOrder; }

    void start(const Song &track) {
        ++latest.generation;
        latest.song=track.id;
        duration=track.seconds;
        pending=false;
        first=true;
        status=Status::Idle;
    }

    // Ne jamais publier une prévisualisation ou la progression du téléchargement.
    void observe(int second, bool isPaused, bool stopping=false) {
        if (latest.song.empty()) return;
        if (duration>0) second=std::min(second,duration-1);
        second=std::max(0,second);
        const bool changed=paused!=isPaused;
        const bool due=!isPaused && second-latest.seconds>=(failed ? 30 : 5);
        if (!first && !changed && !due && !stopping) return;
        if (!first && stopping && second==latest.seconds) return;
        paused=isPaused;
        first=false;
        latest.seconds=second;
        pending=true;
        status=Status::Saving;
    }

    bool take(Point &point, bool &sendOrder) {
        if (!pending) return false;
        point=latest;
        sendOrder=orderPending();
        pending=false;
        return true;
    }

    void complete(const Point &point, bool ok) {
        if (ok) savedOrder=point.orderRevision;
        if (latest.generation!=point.generation) return;
        failed=!ok;
        if (!pending && !first) status=ok ? Status::Saved : Status::Failed;
    }
};

// Le protocole natif exprime la position en secondes, Subsonic en millisecondes.
bool fetch(const Config &config, Remote &remote, bool &subsonic, const std::atomic<bool> &stop);
// Une liste vide signifie que seule la position a changé sur la Vita.
using Order = std::vector<std::string>;
bool save(const Config &config, const Point &point, const Order &order,
          bool &subsonic, const std::atomic<bool> &stop);
} // namespace resume
