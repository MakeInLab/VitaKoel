#include "language.hpp"
#include "screen.hpp"
#include "input.hpp"
#include "cover.hpp"
#include <cstring>
#include <deque>
#include "player.hpp"
#include <vita2d.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
using Color = unsigned;
constexpr Color rgb(unsigned c) {
    return RGBA8((c >> 16) & 255, (c >> 8) & 255, c & 255, 255);
}
constexpr Color ink = rgb(0x0d0e16), sidebar = rgb(0x10121b), bar = rgb(0x151723);
constexpr Color rule = rgb(0x2b2d40), shade = rgb(0x1b1b2b), active = rgb(0x30273f);
constexpr Color paper = rgb(0xf8f5ff), grey = rgb(0xb2b6ce), quiet = rgb(0x9299b5);
constexpr Color pink = rgb(0xff91bc), lilac = rgb(0xd19bf7), green = rgb(0x76e1bc);
const char *section(int index) {
    constexpr const char *fr[]={"Accueil", "Bibliothèque", "Albums", "Artistes", "Playlists", "Favoris", "File de lecture", "Paramètres", "Recherche"};
    constexpr const char *en[]={"Home","Library","Albums","Artists","Playlists","Favorites","Play queue","Settings","Search"};
    static_assert(std::size(fr)==std::size(en));
    if (index<0 || index>=int(std::size(fr))) return tr("Musique","Music");
    return tr(fr[index],en[index]);
}
vita2d_font *regular = nullptr, *heavy = nullptr;
vita2d_pgf *fallback = nullptr;
vita2d_texture *logo = nullptr, *banner = nullptr, *albumBackground = nullptr;
vita2d_texture *albumArt=nullptr;
std::string albumKey;

int measure(const std::string &value, int size, bool bold) {
    if (fallback) return vita2d_pgf_text_width(fallback, size / 22.f, value.c_str());
    return vita2d_font_text_width(bold ? heavy : regular, size, value.c_str());
}
std::string fit(const std::string &s, int size, bool bold, int width) {
    if (s.size() < 192 && measure(s, size, bold) <= width) return s;
    size_t low = 0, high = std::min<size_t>(s.size(), 192);
    while (low < high) {
        size_t mid = (low + high + 1) / 2, end = mid;
        while (end && end < s.size() && (s[end] & 0xc0) == 0x80) --end;
        if (measure(s.substr(0, end) + "…", size, bold) <= width) low = mid;
        else high = mid - 1;
    }
    while (low && low < s.size() && (s[low] & 0xc0) == 0x80) --low;
    return s.substr(0, low) + "…";
}
void text(int x, int y, const std::string &s, int size, Color color, int width, bool bold = false) {
    if (s.empty()) return;
    auto label = fit(s, size, bold, width);
    if (fallback) vita2d_pgf_draw_text(fallback, x, y, color, size / 22.f, label.c_str());
    else vita2d_font_draw_text(bold ? heavy : regular, x, y, color, size, label.c_str());
}
void center(int x, int y, const std::string &s, int size, Color color, int width, bool bold = false) {
    auto label = fit(s, size, bold, width);
    text(x - measure(label, size, bold)/2, y, label, size, color, width, bold);
}
void rect(int x, int y, int w, int h, Color c) {
    if (w > 0 && h > 0) vita2d_draw_rectangle(x, y, w, h, c);
}
void dot(int x, int y, int radius, Color c) { vita2d_draw_fill_circle(x, y, radius, c); }
void box(int x, int y, int w, int h, int r, Color c) {
    rect(x+r, y, w-2*r, h, c);
    rect(x, y+r, w, h-2*r, c);
    for (int u : {x+r, x+w-r})
        for (int v : {y+r, y+h-r}) dot(u, v, r, c);
}
void line(int x, int y, int a, int b, Color c) {
    vita2d_draw_line(x, y, a, b, c);
    if (std::abs(a-x) > std::abs(b-y)) vita2d_draw_line(x, y+1, a, b+1, c);
    else vita2d_draw_line(x+1, y, a+1, b, c);
}
void note(int x, int y, Color c) {
    dot(x-6, y+6, 3, c);
    dot(x+4, y+4, 3, c);
    line(x-4, y+6, x-4, y-6, c);
    line(x+6, y+4, x+6, y-8, c);
    line(x-4, y-6, x+6, y-8, c);
    line(x-4, y-4, x+6, y-6, c);
}
void icon(int i, int x, int y, Color c, Color bg) {
    switch (i) {
    case 0:
        line(x-9,y,x,y-8,c); line(x,y-8,x+9,y,c);
        line(x-6,y-2,x-6,y+7,c); line(x+6,y-2,x+6,y+7,c);
        line(x-6,y+7,x+7,y+7,c); break;
    case 1:
        rect(x-8,y-7,3,15,c); rect(x-3,y-7,3,15,c);
        line(x+3,y-7,x+7,y+7,c); break;
    case 2:
        dot(x-2,y-2,7,c); dot(x-2,y-2,5,bg); line(x+3,y+3,x+8,y+8,c); break;
    case 3:
        dot(x,y,9,c); dot(x,y,7,bg); dot(x,y,3,c); dot(x,y,1,bg); break;
    case 4:
        dot(x,y-4,5,c); dot(x,y-4,3,bg);
        line(x-8,y+8,x-8,y+5,c); line(x-8,y+5,x-4,y+2,c);
        line(x-4,y+2,x+4,y+2,c); line(x+4,y+2,x+8,y+5,c);
        line(x+8,y+5,x+8,y+8,c); break;
    case 5:
        for (int n : {-6, 0, 6}) {
            rect(x-8,y+n,3,2,c); rect(x-2,y+n,10,2,c);
        }
        break;
    case 6:
        dot(x-4,y-3,5,c); dot(x+4,y-3,5,c);
        for (int j=0; j<9; ++j) rect(x-8+j,y+j,17-j*2,1,c);
        break;
    case 8:
        rect(x-9,y-7,18,2,c);
        rect(x-9,y-1,10,2,c);
        rect(x-9,y+5,10,2,c);
        for (int j=0;j<6;++j) rect(x+4+j,y-2+j,1,11-j*2,c);
        break;
    case 7:
        dot(x,y,8,c); dot(x,y,6,bg); dot(x,y,3,c);
        for (int n=0; n<8; ++n)
            dot(x+std::round(8*std::cos(n*.7854)), y+std::round(8*std::sin(n*.7854)), 2, c);
    }
}
void navigation(const Screen &s) {
    rect(0,0,192,458,sidebar);
    rect(191,0,1,458,rule);
    if (logo) vita2d_draw_texture(logo, 13, 10);
    else note(38,35,lilac);
    text(67,37,"VitaKoel",25,paper,114,true);
    dot(70+measure("VitaKoel",25,true),35,3,pink);
    text(68,54,"PS VITA  /  v" VK_VERSION,12,grey,119,true);
    text(22,78,tr("E X P L O R E R","E X P L O R E"),12,quiet,160,true);
    for (int i=0; i<menuCount; ++i) {
        int y = input::menuY(i);
        bool selected = i == (s.settings ? menuCount-1 : s.sidebar ? s.menu : s.section);
        bool focused = selected && s.sidebar && !s.settings;
        Color bg = selected ? (focused ? rgb(0x4c3766) : active) : sidebar;
        if (selected) {
            box(12,y-17,167,35,9,bg);
            box(12,y-13,4,27,2,focused ? pink : lilac);
        }
        Color fg = selected ? paper : grey;
        int symbol=i==int(View::Queue) ? 8 : i==int(View::Settings) ? 7 : i>=2 ? i+1 : i;
        icon(symbol,35,y,selected ? lilac : grey,bg);
        text(56,y+6,section(i),17,fg,119,selected);
    }
    text(22,357,"A P P L I C A T I O N",12,quiet,160,true);
    rect(20,408,152,1,rule);
    dot(26,432,4,s.connected ? green : lilac);
    text(38,437,s.connected ? tr("Connecté","Connected") : tr("Hors ligne","Offline"),15,grey,136,true);
}

void header(const Screen &s) {
    rect(192,0,768,51,ink);
    rect(192,51,768,1,rule);
    std::string info = s.message;
    if (s.albumsLoaded>=0) {
        info=tr("Préparation de la file    /    ","Preparing queue    /    ")+
             std::to_string(s.albumsLoaded)+" / "+std::to_string(s.songs.size())+
             tr(" albums    /    Rond pour annuler"," albums    /    Circle to cancel");
    } else if (s.busy) info=s.settings && s.mode==Mode::Idle ? tr("Connexion à Koel…","Signing in to Koel…") : tr("Chargement…","Loading…");
    if (s.mode == Mode::Test) info = tr("Test sonore en cours…","Playing test tones…");
    if (s.stopping) info = tr("Changement de lecture…","Switching playback…");
    bool canSearch=!s.settings && !s.busy && !s.stopping && s.mode!=Mode::Test;
    bool results=s.page.view==View::Results && canSearch && info.empty();
    if (results) {
        if (s.searchFocus) box(468,6,468,40,18,pink);
        box(470,8,464,36,16,active);
        icon(2,491,26,lilac,active);
        text(513,32,s.page.title,17,paper,397,true);
    } else if (canSearch) {
        if (s.searchFocus) box(468,8,144,36,16,pink);
        box(470,10,140,32,14,active);
        icon(2,489,26,lilac,active);
        text(508,32,tr("Rechercher","Search"),16,paper,98,true);
    }
    if (info.empty()) {
        text(218,32,s.settings ? tr("APPLI","APP") : tr("MUSIQUE","MUSIC"),13,quiet,78,true);
        text(300,32,"/",16,quiet,10);
        text(321,32,section(s.settings ? menuCount-1 : s.section),17,paper,220,true);

        if (results) return;
        if (s.connected) {
            box(627,11,307,30,15,shade);
            dot(645,26,4,green);
            text(658,31,s.server,15,grey,261);
        } else text(800,32,"Subsonic",16,lilac,90,true);
    } else if (canSearch) {
        // La recherche reste visible même si le serveur renvoie un message.
        text(218,32,section(s.section),17,paper,230,true);
        size_t split=info.size();
        if (measure(info,14,true)>312) {
            while (split>0 && measure(info.substr(0,split),14,true)>312) {
                size_t space=info.rfind(' ',split-1);
                if (space==std::string::npos) break;
                split=space;
            }
        }
        text(627,split<info.size()?21:31,info.substr(0,split),14,pink,312,true);
        if (split<info.size()) text(627,40,info.substr(split+1),14,pink,312,true);
    } else text(218,33,info,17,s.busy ? lilac : pink,706,true);
}

void hero(const Screen &s) {
    if (s.settings) {
        if (banner) {
            vita2d_draw_texture_part(banner,218,62,0,20,716,79);
            // Rétablir les coins du bandeau après recadrage.
            constexpr int edges[]={10,7,5,4,3,2,2,1,1,1};
            for (int i=0;i<10;++i) for (int y:{62+i,140-i}) {
                rect(218,y,edges[i],1,ink);
                rect(934-edges[i],y,edges[i],1,ink);
            }
        } else box(218,62,716,79,12,active);
        const auto first=s.challenge() ? tr("Double ","Two-factor ") : tr("Connexion ","Sign in ");
        const auto second=s.challenge() ? tr("authentification","authentication") : tr("à Koel","to Koel");
        text(240,97,first,28,paper,305,true);
        text(240+measure(first,28,true),97,second,28,pink,292,true);
        text(240,124,s.challenge() ? tr("Entre le code de ton application d’authentification.","Enter the code from your authenticator app.") :
              tr("Saisis l’adresse de Koel sans ajouter /rest ni /api.","Enter the Koel URL without /rest or /api."),16,paper,473);
        return;
    }
    if (s.page.hasBannerArt() && albumBackground && albumArt &&
        !albumKey.empty() && albumKey==s.page.cover) {
        vita2d_draw_texture(albumBackground,218,65);
        vita2d_draw_texture(albumArt,934-cover::bannerWidth,65);
    } else if (banner) vita2d_draw_texture(banner,218,65);
    else box(218,65,716,116,15,active);
    const bool detail = !s.settings && !s.page.title.empty();
    std::string eyebrow = tr("V O T R E    U N I V E R S    M U S I C A L","Y O U R    M U S I C");
    std::string first, second, sub;
    if (s.page.view==View::Queue) {
        const auto &q=s.queue;
        first=tr("File de ","Play ");
        second=tr("lecture","queue");
        eyebrow=q.shuffled ? tr("L E C T U R E    A L É A T O I R E","S H U F F L E") :
                              tr("O R D R E    D E    L E C T U R E","P L A Y B A C K    O R D E R");
        if (q.tracks.empty()) sub=tr("Lance un morceau pour créer une file.","Play a song to start a queue.");
        else if (q.source.catalog()) {
            sub=std::string(section(int(q.source.view))) + "    /    " +
                std::to_string(q.source.offset+1) + " – " + std::to_string(q.source.offset+q.tracks.size());
            if (q.more) sub+=tr("    /    Suite automatique","    /    More songs follow");
        } else if (q.source.view==View::Home || q.source.highlights()) sub=categories[q.source.category].label();
        else if (!q.source.title.empty()) sub=q.source.title;
        else sub=q.source.view==View::Favorites ? section(int(View::Favorites)) : tr("Sélection","Selection");
    } else if (s.page.catalog() || s.page.view==View::Search) {
        bool search = s.page.view == View::Search;
        eyebrow = search ? tr("R E C H E R C H E","S E A R C H") : tr("B I B L I O T H È Q U E","L I B R A R Y");
        first = search ? s.page.title : tr("Tous les ","All ");
        second = search ? "" : tr("morceaux","songs");
        sub = search ? tr("Touche Rechercher pour modifier ta recherche.","Tap Search to change your query.") :
                       tr("Balaye la liste de droite à gauche pour changer de page.","Swipe left on the list to turn the page.");
    } else {
        if (s.page.highlights()) eyebrow=tr("A C C U E I L","H O M E");
        else if (s.page.view==View::Artist) eyebrow=tr("A R T I S T E","A R T I S T");
        else eyebrow = tr("B I B L I O T H È Q U E","L I B R A R Y");
        first = s.page.highlights() ? categories[s.page.category].label() :
                detail ? s.page.title : section(s.section);
        sub = s.page.view == View::Albums ? tr("Par ordre alphabétique    /    Page ","Alphabetical order    /    Page ") + std::to_string(s.page.offset/pageSize+1) :
              s.canShuffle() ? tr("Haut depuis la première ligne pour mélanger les titres.","Press Up on the first row to shuffle tracks.") :
              s.page.playable() ? tr("Choisis un morceau pour lancer la lecture.","Choose a song to start playback.") :
              s.page.artists() ? tr("Choisis un artiste pour parcourir ses albums.","Choose an artist to browse their albums.") :
              s.page.view == View::Playlists ? tr("Retrouve les playlists de ton serveur.","Browse playlists on your server.") : tr("Choisis un album pour voir les titres.","Choose an album to see its tracks.");
    }
    text(242,93,eyebrow,12,rgb(0xf3c2f0),443,true);
    text(241,132,first,measure(first,33,true)>446 ? 28 : 33,paper,446,true);
    if (!second.empty()) text(241+measure(first,33,true),132,second,33,pink,292,true);
    text(242,160,sub,16,paper,446);
}

std::string clockText(int seconds) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%d:%02d", seconds/60, seconds%60);
    return buf;
}
void tile(int x, int y, const Song &item, int side, bool moving) {
    constexpr Color colors[] = {rgb(0x845aa4),rgb(0xae577c),rgb(0x536eaf),rgb(0x357a81),
                                rgb(0x866453),rgb(0x6155a0),rgb(0x905986)};
    unsigned seed = 0;
    for (unsigned char c : item.id) seed = seed*31 + c;
    box(x,y,side,side,7,colors[seed%7]);
    x += side/2;
    y += side/2;
    if (moving) {
        for (int i=-2; i<=2; ++i) {
            const int h[] = {3,7,10,5,7};
            rect(x+4*i-1,y-h[i+2],2,h[i+2]*2,paper);
        }
    } else note(x,y,paper);
}

using Entry=std::pair<std::string,vita2d_texture *>;
std::deque<Entry> cache;
vita2d_texture *lookup(const std::string &key) {
    if (!key.empty()) for (auto &entry:cache) if (entry.first==key) return entry.second;
    return nullptr;
}

// Préparer une seule texture de fondu entre deux images. La miniature
// reste intacte pour l'accueil et le lecteur, même si on change de fiche.
void prepareBanner(const Screen &s) {
    if (s.settings || !s.page.hasBannerArt() || !albumBackground ||
        s.page.cover.empty() || albumKey==s.page.cover) return;
    auto source=lookup(s.page.cover);
    if (!source) return;
    if (!albumArt) albumArt=vita2d_create_empty_texture(cover::bannerWidth,cover::bannerHeight);
    albumKey=s.page.cover;
    if (albumArt) {
        auto *src=static_cast<const unsigned char *>(vita2d_texture_get_datap(source));
        auto *dst=static_cast<unsigned char *>(vita2d_texture_get_datap(albumArt));
        cover::fadeBanner(src,dst);
    }
}

// Les pochettes absentes conservent une identité visuelle stable par album.
void sleeve(int cx,int cy,const Song &item,bool artist) {
    constexpr Color base[]={rgb(0x8650a9),rgb(0x385aa7),rgb(0xa74366),rgb(0x246871),
                            rgb(0xb05f49),rgb(0x634fa2),rgb(0x36736b),rgb(0x814579)};
    constexpr Color light[]={rgb(0xffbfdf),rgb(0x89dcfc),rgb(0xffc7a6),rgb(0x88e9c7),
                             rgb(0xffdb91),rgb(0xc5c1ff),rgb(0xcef69e),rgb(0xfaa3d1)};
    unsigned seed=0;
    for (unsigned char c:item.cover.empty() ? item.id : item.cover) seed=seed*31+c;
    Color bg=base[seed%8],fg=light[seed%8];
    box(cx-56,cy-56,112,112,13,bg);
    dot(cx,cy,43,ink);
    for (int r : {38,33,28,23}) {
        dot(cx,cy,r,rgb(0x292635));
        dot(cx,cy,r-1,ink);
    }
    dot(cx,cy,17,fg);
    if (artist) icon(4,cx,cy,ink,fg);
    else note(cx,cy,ink);
    for (int sign : {-1,1}) {
        int x=cx+sign*40, y=cy-sign*39;
        rect(x-5,y-1,10,2,fg);
        rect(x-1,y-5,2,10,fg);
        dot(x-sign*10,y-sign*5,2,fg);
    }
}

void home(const Screen &s) {
    using namespace input;
    for (int r=0;r<int(categories.size());++r) {
        int y=homeY+r*rowStep-s.homeScroll;
        if (y+rowStep<=52 || y>=458) continue;
        const auto &list=s.overview[r];
        bool focused=s.cursor==r && !s.sidebar && !s.searchFocus;
        text(220,y+22,categories[r].label(),22,paper,510,true);
        if (list.empty()) {
            box(219,y+36,691,143,14,focused ? active : shade);
            const char *empty=s.busy ? tr("Chargement…","Loading…") :
                !s.homeReady ? tr("Ouvrir les paramètres","Open settings") :
                r==2 ? tr("Pas encore de suggestions","No suggestions yet") : tr("Aucun élément pour le moment","Nothing here yet");
            center(565,y+113,empty,17,focused ? lilac : grey,610);
            continue;
        }
        int first=s.first[r], end=std::min(first+columns,int(list.size()));
        if (int(list.size())>columns) {
            auto count=std::to_string(first+1)+" – "+std::to_string(end)+" / "+std::to_string(list.size());
            text(905-measure(count,14,true),y+21,count,14,focused ? lilac : quiet,162,true);
        }
        for (int j=first;j<end;++j) {
            int x=homeX+(j-first)*cell+cell/2;
            const auto &item=list[j];
            bool chosen=focused && s.columns[r]==j;
            bool playing=categories[r].content==Content::Songs &&
                         s.hasTrack() && item.id==s.playing.id;
            if (chosen) {
                box(x-61,y+29,122,122,18,pink);
                box(x-58,y+32,116,116,15,ink);
            }
            if (auto t=lookup(item.cover)) vita2d_draw_texture(t,x-56,y+34);
            else sleeve(x,y+90,item,categories[r].content==Content::Artists);
            if (playing) {
                dot(x+37,y+127,13,ink);
                if (s.paused) { rect(x+32,y+122,3,11,pink); rect(x+39,y+122,3,11,pink); }
                else for (int k=-1;k<=1;++k) {
                    int h=k==-1?4:k==0?7:5;
                    rect(x+37+5*k-1,y+127-h,3,2*h,pink);
                }
            }
            center(x,y+168,item.displayTitle(),16,chosen || playing ? pink : paper,cell-12,true);
            if (!item.artist.empty()) center(x,y+186,item.artist,14,grey,cell-12);
        }
    }
    int top=sliderTop(s.homeScroll);
    box(scrollX-3,scrollTop,6,scrollBottom-scrollTop,3,rule);
    box(scrollX-4,top,8,thumb,4,lilac);
}

void searchResults(const Screen &s) {
    using namespace input;
    for (int r=0;r<int(searchGroups.size());++r) {
        const auto &group=s.results[r];
        int n=group.items.size();
        bool focused=!s.sidebar && !s.searchFocus && s.cursor==r;
        int y=resultY+r*resultStep;
        const auto &type=searchGroups[r];
        const char *label=type.label();
        text(resultLeft,y+25,label,21,paper,250,true);
        int badge=resultLeft+measure(label,21,true)+11;
        int w=group.more ? 44 : n>9 ? 34 : 26;
        box(badge,y+7,w,22,10,active);
        center(badge+w/2,y+23,std::to_string(n)+(group.more ? "+" : ""),14,lilac,w-2,true);
        if (!n) {
            box(resultLeft,y+resultTop,716,resultHeight,12,shade);
            const char *empty=type.content==Content::Songs ? tr("Aucun morceau","No songs") :
                type.content==Content::Artists ? tr("Aucun artiste","No artists") : tr("Aucun album","No albums");
            center(576,y+86,empty,17,grey,600);
            continue;
        }
        if (n>resultCards) {
            bool chosen=focused && s.resultColumn==resultCards;
            Color fg=chosen ? ink : lilac;
            box(resultMoreX,y+2,114,31,14,chosen ? pink : active);
            center(resultMoreX+49,y+23,tr("Tout voir","See all"),15,fg,85,true);
            line(911,y+13,916,y+18,fg);
            line(916,y+18,911,y+23,fg);
        }
        for (int c=0;c<std::min(n,resultCards);++c) {
            const auto &item=group.items[c];
            int x=resultLeft+c*resultStride,top=y+resultTop;
            bool chosen=focused && s.resultColumn==c;
            bool playing=type.content==Content::Songs && s.hasTrack() && item.id==s.playing.id;
            if (chosen) box(x-2,top-2,resultWidth+4,resultHeight+4,14,pink);
            box(x,top,resultWidth,resultHeight,12,chosen ? active : shade);
            if (auto t=lookup(item.cover))
                vita2d_draw_texture_scale(t,x+10,top+10,64.f/cover::size,64.f/cover::size);
            else {
                box(x+10,top+10,64,64,9,rule);
                if (type.content==Content::Songs) note(x+42,top+42,lilac);
                else icon(type.content==Content::Artists ? 4 : 3,x+42,top+42,lilac,rule);
            }
            auto sub=type.content==Content::Artists ? item.details(true) : item.artist;
            if (sub.empty() && type.content==Content::Albums) sub=item.details(false);
            if (sub.empty() && type.content==Content::Songs) sub=item.album;
            text(x+85,top+(sub.empty()?48:37),item.displayTitle(),16,playing || chosen ? pink : paper,138,true);
            if (!sub.empty()) text(x+85,top+58,sub,14,grey,138);
        }
    }
}

void libraryRows(const Screen &s) {
    const bool playable=s.page.playable();
    const int count=s.rows().size();
    int top = input::topRow(s);
    const int lines=input::visible+(s.listScroll%input::rowHeight!=0);
    for (int i=top; i<std::min(count,top+lines); ++i) {
        const auto &song = s.rows()[i];
        int y = input::firstRow + i*input::rowHeight - s.listScroll;
        bool selected = i==s.cursor && !s.sidebar && !s.searchFocus && !s.shuffleFocus;
        bool byIndex=s.page.view==View::Queue || (!s.queue.shuffled && s.queue.matches(s.page));
        bool playing = playable && s.hasTrack() && song.id==s.playing.id &&
                       (!byIndex || s.queue.index==i);
        if (selected) box(218,y,716,44,9,active);
        else if (i>top && (s.sidebar || s.cursor!=i-1)) rect(226,y-1,695,1,shade);
        if (auto t=lookup(song.cover))
            vita2d_draw_texture_scale(t,229,y+5,34.f/cover::size,34.f/cover::size);
        else tile(229,y+5,song,34,playing && !s.paused);
        int width = playable ? 338 : 455;
        text(277,y+(song.artist.empty()?28:19),song.displayTitle(),17,playing ? pink : paper,width,true);
        text(277,y+36,song.artist,14,grey,width);
        text(playable ? 627 : 741,y+27,song.details(s.page.artists()),15,grey,playable ? 206 : 139);
        if (playable) {
            auto time = song.seconds ? clockText(song.seconds) : "–:––";
            text(916-measure(time,15,false),y+27,time,15,selected ? paper : grey,75);
        } else {
            line(906,y+17,911,y+22,lilac);
            line(911,y+22,906,y+27,lilac);
        }
    }
}

void library(const Screen &s) {
    // Recouvrir les bords des lignes partielles au lieu de changer le tampon
    // de stencil en plein rendu. Le bandeau et les en-têtes sont dessinés après.
    libraryRows(s);
    rect(192,input::firstRow-input::rowHeight,768,input::rowHeight,ink);
    rect(192,input::listBottom,768,458-input::listBottom,ink);
    hero(s);
    bool playable = s.page.playable();
    int count = static_cast<int>(s.rows().size());
    std::string heading = playable ? tr("Morceaux","Songs") : s.page.artists() ? tr("Artistes","Artists") :
        s.page.view == View::Playlists ? "Playlists" : "Albums";
    text(219,211,heading,20,paper,300,true);
    if (s.canShuffle()) {
        constexpr int left=input::shuffleLeft, top=input::shuffleTop;
        Color bg=s.shuffleFocus ? pink : active, fg=s.shuffleFocus ? ink : lilac;
        box(left,top,input::shuffleWidth,input::shuffleHeight,16,bg);
        const int x=left+27, y=top+16;
        for (int d : {-1,1}) {
            line(x-10,y-5*d,x-5,y-5*d,fg);
            line(x-5,y-5*d,x+4,y+5*d,fg);
            line(x+4,y+5*d,x+10,y+5*d,fg);
            line(x+7,y+5*d-3,x+10,y+5*d,fg);
            line(x+7,y+5*d+3,x+10,y+5*d,fg);
        }
        center(left+98,y+6,tr("Aléatoire","Shuffle"),17,fg,113,true);
    } else if (s.page.view==View::Queue && count && s.hasTrack()) {
        std::string label=s.paused ? tr("En pause","Paused") : tr("En lecture","Playing");
        if (s.queue.index>=0) label+="   ·   "+std::to_string(s.queue.index+1);
        text(410,210,label,15,pink,200,true);
    }
    if (s.page.paginated()) {
        bool back = s.page.offset > 0;
        box(779,185,38,32,10,back ? active : shade);
        box(894,185,38,32,10,s.more ? active : shade);
        center(798,207,"‹",24,back ? lilac : quiet,30,true);
        center(913,207,"›",24,s.more ? lilac : quiet,30,true);
        center(855,206,"P. " + std::to_string(s.page.offset/pageSize+1),15,paper,72,true);
    }
    if (playable && count) text(627,210,"ALBUM",12,quiet,140,true);
    if (count) {
        auto position = std::to_string(s.cursor+1) + " / " + std::to_string(count);
        if (s.page.paginated()) {
            position = std::to_string(s.page.offset+1) + " – " + std::to_string(s.page.offset+count);
            text(443,210,position,15,lilac,160,true);
        } else text(931-measure(position,15,true),210,position,15,lilac,125,true);
    } else if (!s.busy) {
        center(576,315,tr("Aucun élément dans cette sélection.","No items in this selection."),19,grey,640,true);
        center(576,343,tr("Gauche pour ouvrir le menu.","Press left to open the menu."),16,quiet,620);
    }
    if (count>input::visible) {
        int y=input::listSliderTop(count,s.listScroll);
        box(input::scrollX-3,input::firstRow,6,input::listHeight,3,rule);
        box(input::scrollX-4,y,8,input::listThumb(count),4,lilac);
    }
}

void form(const Screen &s) {
    int langY=input::languageTop;
    bool langFocus=s.focus==-1;
    box(218,langY,716,40,9,langFocus ? lilac : shade);
    box(220,langY+2,712,36,7,shade);
    text(235,langY+26,tr("Langue","Language"),16,langFocus ? paper : grey,154,true);
    const char *system=language::systemIsFrench() ? tr("Système · Français","System · French") :
                                                  tr("Système · Anglais","System · English");
    const char *choices[]={system,"Français","English"};
    for (int i=0;i<3;++i) {
        bool selected=int(language::preference())==i;
        int left=input::languageLeft+i*input::languageWidth;
        if (selected) box(left+3,langY+5,input::languageWidth-7,30,7,langFocus ? lilac : active);
        center(left+input::languageWidth/2,langY+26,choices[i],16,
               selected ? (langFocus ? ink : pink) : grey,input::languageWidth-12,selected);
    }
    auto field = [&](int row, const std::string &name, const std::string &value, bool placeholder=false) {
        bool on = row == s.focus;
        int y = 193 + row*44;
        if (on) box(218,y,716,40,9,lilac);
        box(220,y+2,712,36,7,on ? active : shade);
        text(235,y+26,name,16,on ? paper : grey,184,true);
        text(426,y+26,value,17,placeholder ? quiet : paper,452);
        if (on) center(908,y+26,"×",20,lilac,27,true);
    };
    bool empty = s.form.secret.empty();
    if (s.challenge()) {
        field(0,tr("Code de vérification","Verification code"),empty ? tr("Saisir le code","Enter code") : "••••••",empty);
    } else {
        field(0,tr("Adresse du serveur","Server address"),s.form.server);
        field(1,tr("Identification","Sign-in method"),s.form.useKey ? tr("‹    Clé Subsonic    ›","‹    Subsonic key    ›") : tr("‹    E-mail et mot de passe    ›","‹    Email and password    ›"));
        if (!s.form.useKey)
            field(2,tr("E-mail","Email"),s.form.email.empty() ? tr("nom@exemple.fr","name@example.org") : s.form.email,s.form.email.empty());
        field(s.secretRow(),s.form.useKey ? tr("Clé Subsonic","Subsonic key") : tr("Mot de passe","Password"),
              empty ? tr("Appuie sur Croix pour saisir","Press Cross to enter") : "••••••••",empty);
        field(s.secretRow()+1,tr("Mémoriser","Remember me"),s.remember ? tr("Oui    ·    Chiffrement automatique sur cette Vita","Yes    ·    Automatically encrypted on this Vita") :
                                                tr("Non    ·    Uniquement pour cette session","No    ·    This session only"));
    }
    int y = 193 + s.submitRow()*44;
    bool focused = s.focus == s.submitRow();
    box(218,y,716,40,10,focused ? lilac : active);
    center(576,y+26,s.busy ? tr("Connexion…","Signing in…") : s.challenge() ? tr("Valider le code","Verify code") : tr("Se connecter","Sign in"),
           18,focused ? ink : paper,640,true);
}

void triangle(int x, int y, int dir, Color color, int r) {
    for (int i=0; i<r*3/2; ++i) {
        int h=r-i*2/3;
        rect(x+dir*(i-r/2),y-h,1,2*h+1,color);
    }
}
void crossButton(int x,int y) {
    constexpr Color blue = rgb(0x84b9ff);
    dot(x,y,14,blue);
    dot(x,y,12,ink);
    line(x-6,y-6,x+6,y+6,blue);
    line(x-6,y+6,x+6,y-6,blue);
}
void circleButton(int x,int y) {
    dot(x,y,14,rgb(0xff8989)); dot(x,y,12,ink);
    dot(x,y,8,rgb(0xff8989)); dot(x,y,6,ink);
}
void squareButton(int x,int y) {
    dot(x,y,14,pink); dot(x,y,12,ink);
    rect(x-7,y-7,14,14,pink); rect(x-5,y-5,10,10,ink);
}
void shoulder(int x,int y,const char *label) {
    box(x-14,y-11,28,22,6,grey); box(x-12,y-9,24,18,4,ink);
    center(x,y+5,label,14,paper,22,true);
}
void bottom(const Screen &s) {
    rect(0,458,960,86,bar);
    rect(0,458,960,1,rule);
    if (s.settings) {
        crossButton(31,501);
        text(54,507,tr("Lire / Valider","Play / Confirm"),16,paper,122,true);
        circleButton(202,501);
        text(225,507,tr("Retour / Arrêt","Back / Stop"),16,paper,128,true);
        squareButton(380,501);
        text(403,507,tr("Lecture / Pause","Play / Pause"),16,paper,131,true);
        shoulder(560,501,"L"); shoulder(594,501,"R");
        text(617,507,tr("Pistes","Tracks"),16,paper,85,true);
        dot(724,501,14,grey); dot(724,501,12,ink);
        constexpr auto tri=rgb(0x6de5cc);
        line(717,506,724,494,tri); line(724,494,731,506,tri); line(717,506,731,506,tri);
        text(747,507,s.hasVault ? tr("Actualiser / Reconnecter","Refresh / Reconnect") : tr("Actualiser","Refresh"),16,paper,207,true);
        return;
    }
    bool playing = s.hasTrack();
    const Song *song = playing ? &s.playing :
                       s.page.playable() && s.cursor>=0 && s.cursor<int(s.rows().size()) ?
                       &s.rows()[s.cursor] : nullptr;
    if (!playing && s.resultSong()) song=s.resultSong();
    if (!playing && s.page.view==View::Home && categories[s.cursor].content==Content::Songs &&
        s.columns[s.cursor]<int(s.overview[s.cursor].size())) song=&s.overview[s.cursor][s.columns[s.cursor]];
    if (song) {
        if (auto t=lookup(song->cover)) vita2d_draw_texture_scale(t,20,476,50.f/cover::size,50.f/cover::size);
        else tile(20,476,*song,50,false);
        text(83,495,song->displayTitle(),17,paper,282,true);
        text(83,518,song->artist,15,grey,282);
    } else {
        text(22,496,"VitaKoel",18,paper,240,true);
        text(22,518,tr("Choisis un morceau","Choose a song"),15,grey,240);
    }
    Color button = song ? paper : quiet;
    dot(480,501,22,button);
    if (playing && !s.paused) {
        rect(474,494,4,15,ink); rect(482,494,4,15,ink);
    } else triangle(480,501,1,bar,8);
    for (int d : {-1,1}) {
        int x = 480+55*d;
        triangle(x,501,d,button,6);
        rect(x+7*d,495,2,13,button);
    }
    bool dragging=playing && s.previewTime>=0;
    int elapsed=dragging ? s.previewTime : playing ? int(s.samples/Stream::rate) : 0;
    int seconds = song ? song->seconds : 0;
    center(602,506,clockText(elapsed),14,dragging ? pink : grey,59);
    center(911,506,seconds ? clockText(seconds) : "–:––",14,grey,59);
    constexpr int width=input::seekRight-input::seekLeft;
    box(input::seekLeft,498,width,6,3,rule);
    if (seconds>0) {
        int length=std::min(width,int(1LL*width*elapsed/seconds));
        auto accent=dragging ? pink : lilac;
        rect(input::seekLeft,498,length,6,accent);
        dot(input::seekLeft+length,501,dragging ? 9 : 6,accent);
    }
    if (playing && !dragging && (s.seeking || s.paused)) {
        auto label=s.seeking ? tr("Repositionnement…","Seeking…") : tr("En pause","Paused");
        center(756,529,label,13,lilac,318,true);
    }
}
} // namespace

namespace cover {
bool cached(const std::string &key) {
    for (const auto &entry:cache) if (entry.first==key) return true;
    return false;
}
void install(const std::string &key,const Pixels &pixels) {
    if (cache.size()>=36) {
        if (cache.front().first==albumKey) albumKey.clear();
        if (auto t=cache.front().second) {
            vita2d_wait_rendering_done();
            vita2d_free_texture(t);
        }
        cache.pop_front();
    }
    vita2d_texture *t=nullptr;
    if (pixels.size()==size*size*4) {
        t=vita2d_create_empty_texture(size,size);
        if (t) {
            // Les lignes RGBA de 112 pixels sont déjà alignées sur huit pixels.
            std::memcpy(vita2d_texture_get_datap(t),pixels.data(),pixels.size());
        }
    }
    cache.emplace_back(key,t);
}
void clear() {
    vita2d_wait_rendering_done();
    for (auto &entry:cache) if (entry.second) vita2d_free_texture(entry.second);
    cache.clear();
    if (albumArt) vita2d_free_texture(albumArt);
    albumArt=nullptr;
    albumKey.clear();
}
} // namespace cover

bool initScreen() {
    if (vita2d_init() < 0) return false;
    vita2d_set_clear_color(ink);
    regular = vita2d_load_font_file("app0:/Lato-Regular.ttf");
    heavy = vita2d_load_font_file("app0:/Lato-Bold.ttf");
    if (!regular || !heavy) {
        fallback = vita2d_load_default_pgf();
        if (!fallback) { closeScreen(); return false; }
    }
    logo = vita2d_load_PNG_file("app0:/logo.png");
    banner = vita2d_load_PNG_file("app0:/banner.png");
    albumBackground = vita2d_load_PNG_file("app0:/album-bg.png");
    // L'atlas de vita2d réutilise la taille du premier rendu de chaque glyphe.
    // Préparer les lettres des titres avant les petites étiquettes du menu.
    measure("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyzàâçèéêîôùûï0123456789.,",33,true);
    return true;
}

void drawScreen(const Screen &s) {
    prepareBanner(s);
    vita2d_start_drawing();
    vita2d_clear_screen();
    navigation(s);
    if (!s.settings && s.page.view==View::Home) home(s);
    else if (!s.settings && s.page.view==View::Results) searchResults(s);
    else if (s.settings) {
        hero(s);
        form(s);
    } else library(s);
    header(s);
    bottom(s);
    vita2d_end_drawing();
    if (s.typing) vita2d_common_dialog_update();
    vita2d_swap_buffers();
    // start_drawing réinitialise le même tampon de sommets à chaque image.
    // Ne jamais le réécrire pendant que le GPU lit encore la précédente.
    vita2d_wait_rendering_done();
}

void closeScreen() {
    cover::clear();
    vita2d_wait_rendering_done();
    if (logo) vita2d_free_texture(logo);
    if (banner) vita2d_free_texture(banner);
    if (albumBackground) vita2d_free_texture(albumBackground);
    if (regular) vita2d_free_font(regular);
    if (heavy) vita2d_free_font(heavy);
    if (fallback) vita2d_free_pgf(fallback);
    vita2d_fini();
}
