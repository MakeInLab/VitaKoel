#include "screen.hpp"
#include "input.hpp"
#include <vita2d.h>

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
    s.page.view=View::Search;
    s.page.title="Orbite";
    s.section=int(View::Search);
    s.more=false;
    s.songs={s.playing};
    s.cursor=0;
    save("apercu-recherche.png");
    s.settings=true;
    s.form.challenge="test";
    s.form.secret="secret";
    s.focus=1;
    save("apercu-2fa.png");
    language::init("/tmp/preview-language.txt",false);
    save("apercu-2fa-en.png");
    closeScreen();
}
