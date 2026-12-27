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

    bool sameOrder(const std::vector<Song> &items) const {
        return tracks.size()==items.size() && std::equal(tracks.begin(),tracks.end(),items.begin(),
            [](const Song &a,const Song &b){return a.id==b.id;});
    }

    // Koel donne l'identifiant courant, sans numéro d'occurrence. Conserver
    // celle de la Vita si possible, y compris après un mélange.
    bool restore(std::vector<Song> items,const std::string &current) {
        const int previous=index;
        bool changed=!sameOrder(items);
        if (changed) assign({View::Queue,{},"Koel"},std::move(items));
        if (previous>=0 && previous<int(tracks.size()) && tracks[previous].id==current) {
            index=previous;
        } else {
            auto match=std::find_if(tracks.begin(),tracks.end(),[&](const Song &s){return s.id==current;});
            index=match==tracks.end() ? -1 : int(match-tracks.begin());
        }
        return changed || previous!=index;
    }

    bool matches(const Page &page) const {
        return page.view == source.view && page.id == source.id && page.offset == source.offset &&
               page.title == source.title && page.category == source.category;
    }

    enum class Step { Track, Page, End };
    Step advance(int delta, bool automatic, int &next) const {
        const int count = tracks.size();
        if (!count) return Step::End;
        if (index<0) {
            // Le morceau en cours peut être extérieur à la file Web.
            next=delta>0 ? 0 : count-1;
            return Step::Track;
        }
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
