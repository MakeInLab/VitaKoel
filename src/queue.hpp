#pragma once

#include "koel.hpp"
#include <algorithm>
#include <random>

// La file garde son ordre et sa source quand on navigue ailleurs.
// Pour une recherche ou la bibliothèque, seule la page active reste en RAM.
struct PlayQueue {
    Page source;
    std::vector<Song> tracks;
    int index = -1;
    bool shuffled = false, more = false;

    void assign(Page page, std::vector<Song> items, bool hasNext = false) {
        source = std::move(page);
        tracks = std::move(items);
        index = tracks.empty() ? -1 : 0;
        more = hasNext;
        shuffled = false;
    }

    void shuffle(unsigned seed) {
        std::shuffle(tracks.begin(), tracks.end(), std::mt19937(seed));
        index = tracks.empty() ? -1 : 0;
        shuffled = true;
    }

    bool matches(const Page &page) const {
        return page.view == source.view && page.id == source.id && page.offset == source.offset &&
               page.title == source.title && page.category == source.category;
    }

    enum class Step { Track, Page, End };
    Step advance(int delta, bool automatic, int &next) const {
        const int count = tracks.size();
        if (index < 0 || !count) return Step::End;
        next = index + delta;
        if (next >= 0 && next < count) return Step::Track;
        if (source.catalog()) {
            if (delta > 0 ? !more : source.offset == 0) return Step::End;
            next = delta > 0 ? 0 : pageSize - 1;
            return Step::Page;
        }
        if (automatic) return Step::End;
        next = delta > 0 ? 0 : count - 1;
        return Step::Track;
    }
};
