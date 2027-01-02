#include "screen.hpp"
#include "input.hpp"
#include <vita2d.h>
#include "cover.hpp"

// Pochette fictive pour tester le fondu sur une image contrastée.
static cover::Pixels sampleCover(int variant=0) {
    constexpr int n=cover::size;
    cover::Pixels image(n*n*4);
    for (int y=0;y<n;++y) for (int x=0;x<n;++x) {
        float t=1-std::abs(y-62)/62.f;
        unsigned r=50+198*t,g=36+82*t,b=109+16*t;
        if (std::hypot(x-68,y-44)<18) { r=255; g=217; b=158; }
        if (y<35 && (x*37+y*71+x*y)%137==0) { r=255; g=234; b=192; }
        if (y>60 && std::abs(x-68)<3+(105-y)*.34+5*std::sin(y*y)) {
            r=250; g=160; b=134;
        }
        for (int j=0;j<3;++j) {
            double ridge=49+6*j+8*std::sin(x*.07+j)+3*std::cos(.21*x+j);
            if (y>=ridge && y<=66+2*j) { r=104-j*36; g=52-j*13; b=114-j*20; }
        }
        if (y>86+10*std::sin(x*.054-1)+3*std::sin(x*.18)) { r=28; g=22; b=57; }
        auto p=image.data()+4*(y*n+x);
        p[0]=variant==1 ? b : variant==2 ? g : r;
        p[1]=variant==1 ? r : variant==2 ? b : g;
        p[2]=variant==1 ? g : variant==2 ? r : b;
        p[3]=255;
    }
    return image;
}

// Silhouette fictive utilisée pour vérifier les fiches artistes.
static cover::Pixels portrait(int variant) {
    constexpr int n=cover::size;
    cover::Pixels image(n*n*4);
    for (int y=0;y<n;++y) for (int x=0;x<n;++x) {
        int u=variant==1 ? n-1-x : x;
        int r=93+y,g=48+y/2,b=145+y/3;
        if (std::hypot(u-61,y-52)<43) { r=255; g=208-y/2; b=150; }
        if (std::hypot(u-53,y-46)<23 || std::hypot(u-40,y-52)<21 ||
            std::hypot(u-54,y-54)<21 || (u>=39 && u<=61 && y>=58) ||
            (u>68 && u<81-std::abs(y-57) && y<59) ||
            (y>=86 && std::hypot(u-49,(y-111)*1.5)<40)) {
            r=29; g=21; b=56;
        }
        if (std::abs(std::hypot(u-49,y-62)-6)<1) {r=255; g=216; b=148;}
        auto p=image.data()+4*(y*n+x);
        p[0]=variant==1 ? g : r; p[1]=variant==2 ? b : g; p[2]=variant==1 ? r : b; p[3]=255;
    }
    return image;
}

int main() {
    if (!initScreen()) return 1;
    language::init("/tmp/preview-language.txt",true);
    Screen s;
    auto save = [&](const char *name) {
        drawScreen(s);
        assert(cairo_surface_write_to_png(surface,name)==CAIRO_STATUS_SUCCESS);
    };
    s.settings=true;
    s.form.server="https://musique.exemple.fr";
    s.hasVault=true;
    s.focus=-1;
    save("apercu-parametres.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-settings-en.png");
    language::choose(language::Choice::French);
    save("apercu-langue.png");
    language::choose(language::Choice::System);
    language::init("/tmp/preview-language.txt",true);
    s.settings=false;
    s.server="musique.exemple.fr";
    s.connected=true;
    s.songs={
        {"1","Les lumières du soir","Élodie Vasseur","mp3",224,"Reflets"},
        {"5","Orbite","Studio Minuit","mp3",261,"Gravité"},
        {"6","Dans les rues de Lisbonne","Les passagers","mp3",178,"Carnets de voyage"},
        {"4","Le long de l’océan","Amaia","mp3",241,"Marée haute"},
        {"2","Aube","Léon Marceau","mp3",212,"Fragments"}
    };
    s.homeReady=true;
    for (int r=0;r<8;++r) for (int i=0;i<5;++i) {
        Song item=s.songs[(i+r*3)%5];
        if (categories[r].content==Content::Albums) item.title=item.album;
        if (categories[r].content==Content::Artists) { item.title=item.artist; item.artist=""; }
        s.overview[r].push_back(item);
    }
    s.mode=Mode::Music;
    s.playing=s.songs[1];
    s.samples=48000*95;
    s.cursor=0;
    save("apercu-accueil.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-home-en.png");
    language::init("/tmp/preview-language.txt",true);
    input::selectHome(s,7,2);
    s.paused=true;
    save("apercu-accueil-bas.png");
    input::selectHome(s,2,2);
    s.homeScroll=368;
    save("apercu-defilement.png");
    s.paused=false;
    s.cursor=1;
    s.page={View::Highlights,{},categories[0].label(),0,0};
    s.songs=s.overview[0];
    save("apercu-lecteur.png");
    s.page={View::Playlist,"demo","Voyage de nuit"};
    s.section=int(View::Playlists);
    s.shuffleFocus=true;
    save("apercu-aleatoire.png");
    s.shuffleFocus=false;
    s.queue.assign(s.page,s.songs);
    s.queue.shuffle(92);
    s.queue.index=1;
    s.playing=s.queue.tracks[1];
    s.page={View::Queue,{},{}};
    s.section=int(View::Queue);
    save("apercu-file.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-queue-en.png");
    language::init("/tmp/preview-language.txt",true);
    s.page={};
    s.playing=s.songs[1];
    s.songs.push_back(s.overview[2].front());
    s.songs.push_back(s.overview[6].front());
    s.mode=Mode::Idle;
    s.page.view=View::Library;
    s.section = 1;
    s.songs.resize(50);
    s.more=true;
    save("apercu-bibliotheque.png");
    for (int i=5;i<50;++i) s.songs[i]=s.overview[0][i%5];
    input::scrollTo(s,862);
    s.mode=Mode::Music;
    s.paused=true;
    language::init("/tmp/preview-language.txt",false);
    save("apercu-library-en.png");
    language::init("/tmp/preview-language.txt",true);
    s.listScroll=0;
    s.mode=Mode::Idle;
    s.paused=false;
    s.page={View::Results,{},"Minuit"};
    s.section=int(View::Search);
    s.more=false;
    s.songs.clear();
    s.cursor=0;
    const char *names[]={"Studio Minuit","Minuit Bleu","Après Minuit"};
    const char *records[]={"Minuit solaire","Minuit à Tokyo","Après minuit"};
    const char *songs[]={"Minuit pile","Train de minuit","À minuit"};
    for (int i=0;i<3;++i) {
        auto id=std::to_string(i);
        cover::install("art"+id,portrait(i));
        cover::install("disc"+id,sampleCover(i));
        s.results[0].items.push_back({"s"+id,songs[i],names[i],"mp3",224,records[i],"disc"+id});
        s.results[1].items.push_back({"a"+id,names[i],{},"",0,{},"art"+id,5-i});
        s.results[2].items.push_back({"d"+id,records[i],names[i],"",0,{},"disc"+id,10+i});
    }
    s.results[0].items.resize(12);
    s.results[1].items.resize(4);
    s.results[2].items.resize(7);
    save("apercu-recherche.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-search-en.png");
    language::init("/tmp/preview-language.txt",true);
    s.page={View::Artist,"a0","Studio Minuit",0,0,"art0"};
    s.section=int(View::Artists);
    s.songs=s.results[2].items;
    s.songs.resize(3);
    for (auto &song:s.songs) song.artist=s.page.title;
    save("apercu-artiste.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-artist-en.png");
    language::init("/tmp/preview-language.txt",true);
    s.page.cover.clear();
    save("apercu-artiste-vinyle.png");
    s.page={View::Album,"101","Reflets",0,0,"cover-101"};
    s.section=int(View::Albums);
    s.songs=s.overview[0];
    const char *titles[]={"Les lumières du soir","Sur la rive","Sillage","Équinoxe","Dernier reflet"};
    for (int i=0;i<5;++i) {
        s.songs[i].artist="Élodie Vasseur";
        s.songs[i].album="Reflets";
        s.songs[i].title=titles[i];
        s.songs[i].cover=s.page.cover;
    }
    save("apercu-album-vinyle.png");
    cover::install(s.page.cover,sampleCover());
    save("apercu-album.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-album-en.png");
    s.resumeAt=95;
    s.paused=true;
    s.playing=s.songs[0];
    s.samples=48000*95;
    save("apercu-resume-en.png");
    language::init("/tmp/preview-language.txt",true);
    save("apercu-reprise.png");
    s.resumeAt=-1;
    s.paused=false;
    s.page.cover="absent";
    cover::install(s.page.cover,{});
    save("apercu-album-absent.png");
    cover::clear();
    s.settings=true;
    s.form.challenge="test";
    s.form.secret="secret";
    s.focus=1;
    save("apercu-2fa.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-2fa-en.png");
    closeScreen();
}
