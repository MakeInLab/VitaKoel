#pragma once

#include "language.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

struct Config {
    std::string server, apiKey;
    // Jeton de session de l’API native, distinct de la clé Subsonic.
    std::string token{};
};

struct Login {
    std::string server, email, secret, challenge;
    bool useKey = false;
};

// Les collections utilisent les mêmes lignes que les pistes, avec une
// destination déterminée par la page, jamais par le texte affiché.
struct Song {
    std::string id, title, artist, format;
    int seconds = 0;
    std::string album;
    std::string cover{};
    int64_t itemCount = -1;
    std::string displayTitle() const { return title.empty() ? tr("Sans titre","Untitled") : title; }
    std::string details(bool artist) const {
        if (itemCount<0) return album;
        return std::to_string(itemCount) + (artist ? (itemCount==1 ? " album" : " albums") :
            (itemCount==1 ? tr(" titre"," track") : tr(" titres"," tracks")));
    }
};

enum class View { Home, Library, Albums, Artists, Playlists, Favorites, Queue, Settings, Search, Artist, Album, Playlist, Highlights, Random, Results };
constexpr int menuCount = static_cast<int>(View::Settings) + 1;
enum class Content { Songs, Albums, Artists };
struct Category {
    const char *fr, *en, *key;
    const char *label() const { return tr(fr,en); }
    Content content;
};
inline constexpr std::array<Category,8> categories{{
    {"Joués récemment", "Recently played", "recently_played_songs", Content::Songs},
    {"Derniers albums", "Latest albums", "recently_added_albums", Content::Albums},
    {"Vous pourriez également aimer", "You might also like", "similar_songs", Content::Songs},
    {"Top albums", "Top albums", "most_played_albums", Content::Albums},
    {"Sons les plus joués", "Most played songs", "most_played_songs", Content::Songs},
    {"Top artistes", "Top artists", "most_played_artists", Content::Artists},
    {"Nouveaux sons", "New songs", "recently_added_songs", Content::Songs},
    {"Nouveaux artistes", "New artists", "recently_added_artists", Content::Artists}
}};
using Overview = std::array<std::vector<Song>, categories.size()>;
inline constexpr std::array<Category,3> searchGroups{{
    {"Morceaux","Songs","song",Content::Songs},
    {"Artistes","Artists","artist",Content::Artists},
    {"Albums","Albums","album",Content::Albums}
}};
struct SearchGroup {
    std::vector<Song> items;
    bool more=false;
};
using SearchResults=std::array<SearchGroup,searchGroups.size()>;

struct Page {
    View view = View::Home;
    std::string id, title;
    int offset = 0;
    int category = 0;
    std::string cover{};
    bool highlights() const { return view == View::Highlights; }
    bool hasBannerArt() const { return view==View::Album || view==View::Artist; }
    bool searching() const { return view==View::Results || view==View::Search; }
    Page searchList(int group) const { return {View::Search,{},title,0,group}; }
    bool artists() const {
        return view == View::Artists || (view==View::Search && category==1) ||
               (highlights() && categories[category].content == Content::Artists);
    }
    bool catalog() const { return view==View::Library || (view==View::Search && category==0); }
    bool paginated() const { return view==View::Library || view==View::Search || view==View::Albums; }
    bool shuffleable() const {
        return view == View::Playlist || view == View::Album || view == View::Artist;
    }
    bool playable() const {
        return catalog() || view == View::Queue || view == View::Random || view == View::Favorites ||
               (highlights() && categories[category].content == Content::Songs) ||
               view == View::Album || view == View::Playlist;
    }
};
constexpr int pageSize = 50;

std::string readLegacyConfig(const char *path, Config &out);
std::string normalizeServer(std::string &url);
// Si challenge est renseigné après un succès, il reste à fournir le code 2FA.
std::string authenticate(Login &login, Config &out, const std::atomic<bool> &stop);
std::string loadOverview(const Config &config, Overview &out, const std::atomic<bool> &stop);
bool loadCover(const Config &config, const std::string &id, std::vector<unsigned char> &data,
               const std::atomic<bool> &stop);
std::string loadSearch(const Config &config,const std::string &term,SearchResults &out,
                       const std::atomic<bool> &stop);
std::string loadPage(const Config &config, const Page &page, std::vector<Song> &rows,
                     const std::atomic<bool> &stop, std::string *bannerCover = nullptr);
std::string loadArtistTracks(const Config &config, const std::vector<Song> &albums,
                             std::vector<Song> &rows, const std::atomic<bool> &stop,
                             std::atomic<int> &albumsDone);
std::string loadSongs(const Config &config, std::vector<Song> &songs,
                      const std::atomic<bool> &stop);

using Receiver = bool (*)(void *, const unsigned char *, size_t);
std::string streamSong(const Config &config, const Song &song, const std::atomic<bool> &stop,
                       Receiver receive, void *target);
