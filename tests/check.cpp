#include "koel.hpp"
#include "resume.hpp"
#include "vault.hpp"
#include "input.hpp"
#include "cover.hpp"
#include "player.hpp"
#include "tls.hpp"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <curl/curl.h>
#include <fstream>
#include <iostream>
#include <thread>

void waitMs(unsigned ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static Stream stream;
static unsigned char simulatedDevice=1;
bool vault::testDevice(unsigned char *out, size_t count) {
    std::memset(out, simulatedDevice, count);
    return simulatedDevice!=0;
}
static unsigned blocks, nonzero;
static bool sink(const int16_t *pcm) {
    ++blocks;
    for (int i = 0; i < Stream::block * 2; ++i) nonzero += pcm[i] != 0;
    return true;
}

static void checkResume(const Config &saved, const Config &account);

static void checkLoginAndLibrary(const Config &saved) {
    for (std::string url : {"http://local", "https://a@b", "https://x/ a",
                            "https://x?q=z", "https://x#abc", "https:///", "https://x:bad"})
        assert(!normalizeServer(url).empty());
    std::string url = "  https://demo.example.org:8443/koel/// ";
    assert(normalizeServer(url).empty() && url == "https://demo.example.org:8443/koel");
    Config result{"inchangé", "clé précédente"};
    Login login{saved.server, "demo@example.org", "invalide", {}, false};
    assert(authenticate(login, result, stream.stop).find("refusée") != std::string::npos);
    assert(result.server == "inchangé" && login.secret.empty());
    login.secret = "Clé+ &=fiction";
    assert(authenticate(login, result, stream.stop).empty());
    assert(result.apiKey == saved.apiKey && result.server == saved.server && login.secret.empty());
    assert(result.token=="42|abc.Test");
    Overview overview;
    checkResume(saved,result);
    assert(loadOverview(result,overview,stream.stop).empty());
    for (int i=0;i<8;i++) {
        assert(input::homeRow(input::homeY+32+(i%2)*200,(i/2)*400)==i);
        assert(overview[i].size()==1 && overview[i][0].title=="Carte "+std::to_string(i));
        Page page{View::Highlights, {}, {}, 0, i};
        assert(page.playable()==(i==0 || i==2 || i==4 || i==6));
        assert(page.artists()==(i==5 || i==7));
    }
    assert(overview[0][0].seconds==123 && overview[0][0].album=="Test" && overview[0][0].artist=="Artiste");
    assert(overview[1][0].id=="11" && overview[1][0].cover=="11" && overview[0][0].cover=="21");
    cover::Pixels data,thumb;
    for (auto fmt:{"jpg","webp","png","avif","avif10"}) {
        assert(loadCover(result,fmt,data,stream.stop));
        assert(cover::decode(data,thumb) && thumb.size()==cover::size*cover::size*4);
        assert(thumb[3]==0 && thumb[thumb.size()/2+4*56+3]==255);
        constexpr int w=cover::bannerWidth,h=cover::bannerHeight;
        cover::Pixels banner(w*h*4);
        auto original=thumb;
        cover::fadeBanner(thumb.data(),banner.data());
        assert(thumb==original && w%8==0);
        auto alpha=[&](int x,int y){return banner[4*(y*w+x)+3];};
        assert(alpha(0,h/2)==0 && alpha(w-1,0)==0 && alpha(w-1,h-1)==0);
        for (int x=1;x<w;++x) assert(alpha(x-1,h/2)<=alpha(x,h/2));
        assert(alpha(45,h/2)>0 && alpha(45,h/2)<180 && alpha(w-1,h/2)==255);
        assert(banner[4*((h/2)*w+w-h/2)]>235); // Le rouge reste visible à droite.
    }
    data.resize(24); // Conteneur AVIF tronqué.
    assert(!cover::decode(data,thumb) && thumb.empty());
    assert(loadCover(result,"wide",data,stream.stop));
    assert(!cover::decode(data,thumb) && thumb.empty());
    assert(loadCover(result,"blank",data,stream.stop));
    assert(!cover::decode(data,thumb) && thumb.empty());
    assert(!cover::decode({1,2,3},thumb) && thumb.empty());
    assert(!cover::decode(cover::Pixels(2*1024*1024+1),thumb));
    std::cout << "OK : pochettes JPEG, PNG, WebP et AVIF 8 et 10 bits, taille et troncature" << std::endl;
    assert(!loadOverview(saved,overview,stream.stop).empty());
    auto rejected=result;
    rejected.token="expired";
    assert(!loadOverview(rejected,overview,stream.stop).empty());
    rejected.token="empty";
    assert(loadOverview(rejected,overview,stream.stop).empty() && overview[1].empty());
    std::cout << "OK : les huit rubriques, identifiants, collections vides et session expirée" << std::endl;
    const std::string path = "config.json";
    auto bytes = [&] {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    simulatedDevice=0;
    assert(!vault::seal(path,result).empty() && !vault::stored(path));
    simulatedDevice=1;
    assert(vault::seal(path,result).empty());
    auto first = bytes();
    assert(vault::seal(path,result).empty());
    auto second = bytes();
    assert(first.size() > 48 && first != second && second.find("VK02")!=std::string::npos);
    for (const auto &s : {saved.server,saved.apiKey,result.token,std::string("demo@example.org"),std::string("fiction")})
        assert(second.find(s)==std::string::npos);
    assert(vault::stored(path) && !vault::seal(path,{saved.server, ""}).empty());
    Config clear;
    simulatedDevice=2;
    assert(!vault::open(path,clear).empty() && clear.apiKey.empty());
    simulatedDevice=1;
    assert(vault::open(path,clear).empty() && clear.apiKey==saved.apiKey && clear.token==result.token);
    assert(bytes() == second);
    clear = {};
    for (size_t pos : {size_t(76),second.size()-12}) {
        auto malformed = second;
        malformed[pos]=malformed[pos]=='A'?'B':'A';
        std::ofstream(path, std::ios::binary) << malformed;
        assert(!vault::open(path,clear).empty() && clear.server.empty());
    }
    std::ofstream(path, std::ios::binary) << second.substr(0,20);
    assert(!vault::open(path,clear).empty());
    std::ofstream(path, std::ios::binary) << second;
    assert(!std::rename(path.c_str(),(path+".bak").c_str()));
    assert(vault::open(path,clear).empty() && clear.apiKey==saved.apiKey);
    for (auto file : {"legacy.json", "legacy.json.tmp", "legacy.json.bak"})
        std::ofstream(file) << std::ifstream("fixture.json").rdbuf();
    assert(vault::open("legacy.json",clear).empty() && clear.apiKey==saved.apiKey && clear.token.empty());
    assert(!std::ifstream("legacy.json.tmp") && !std::ifstream("legacy.json.bak"));
    assert(!readLegacyConfig("legacy.json",clear).empty());
    assert(vault::open("legacy.json",clear).empty() && clear.server==saved.server);
    assert(!std::rename("config.json.install","missing-install"));
    assert(!vault::open(path,clear).empty());
    assert(!std::rename("missing-install","config.json.install"));
    std::cout << "OK : migration, chiffrement et contrôle d’intégrité" << std::endl;
    result = {};
    login = {saved.server, "demo+2fa@example.org", "Clé+ &=fiction", {}, false};
    assert(authenticate(login, result, stream.stop).empty() && !login.challenge.empty());
    assert(result.apiKey.empty() && login.secret.empty());
    login.secret = "001234";
    assert(authenticate(login, result, stream.stop).empty() && login.challenge.empty());
    assert(result.apiKey == saved.apiKey && login.secret.empty());
    result = {};
    login = {saved.server, {}, "invalide", {}, true};
    assert(!authenticate(login, result, stream.stop).empty() && result.apiKey.empty());
    login.secret = saved.apiKey;
    assert(authenticate(login, result, stream.stop).empty() && result.apiKey == saved.apiKey);
    std::vector<Song> rows;
    auto visit = [&](View v, size_t count, std::string id = {}, int offset = 0) {
        assert(loadPage(result, {v, id, {}, offset}, rows, stream.stop).empty());
        assert(rows.size() == count);
        return rows.front();
    };
    assert(visit(View::Albums, 1, {}, 50).details(false) == "5 titres");
    assert(visit(View::Library,51).id == "0");
    assert(visit(View::Library,51,{},50).id == "50");
    // Maintenir la navigation au-delà du titre 100, changer de page à
    // répétition et revenir d'une page finale plus courte.
    Screen list;
    list.page.view=View::Library;
    for (int pass=0;pass<6;++pass) {
        for (int start:{0,50,100,150,200,150,100,50}) {
            list.page.offset=start;
            assert(loadPage(result,list.page,rows,stream.stop).empty());
            assert(rows.size()==(start==200 ? 13 : 51));
            assert(rows.front().id==std::to_string(start));
            if (start==100) {
                assert(rows[0].title=="Été ? 東京" && rows[0].artist=="Zoé");
                assert(rows[0].album.size()==192 && rows[0].album.substr(190)=="É");
                assert(rows[1].artist.empty() && rows[1].cover=="1234");
                assert(rows[2].artist.empty() && rows[2].album.empty() && !rows[2].seconds);
            }
            rows.resize(std::min(rows.size(),size_t(pageSize)));
            list.songs=std::move(rows);
            input::selectList(list,0);
            for (int i=0;i<int(list.songs.size());++i) {
                input::selectList(list,i);
                int top=input::topRow(list);
                assert(list.cursor==i && top<=i && top+input::visible>i);
                assert(list.songs[i].id==std::to_string(start+i));
            }
        }
    }
    assert(loadPage(result,{View::Search,{},"ignore-limit"},rows,stream.stop).empty());
    assert(rows.size()==pageSize+1 && rows.back().id=="50");
    for (const char *term:{"too-deep","too-large"}) {
        auto error=loadPage(result,{View::Search,{},term},rows,stream.stop);
        assert(!error.empty() && rows.size()==pageSize+1 && rows.back().id=="50");
    }
    std::cout << "OK : 48 chargements, 5 pages, titres UTF-8 et réponses excessives" << std::endl;
    assert(loadPage(result,{View::Search,{},"Été & +"},rows,stream.stop).empty());
    assert(rows.size() == 1 && rows[0].title == "Été");
    assert(loadPage(result,{View::Search,{},"absent"},rows,stream.stop).empty() && rows.empty());
    std::cout << "OK : bibliothèque paginée et recherche UTF-8" << std::endl;
    SearchResults results;
    Page resultsPage{View::Results,{},"Été mix & +"};
    assert(loadSearch(result,resultsPage.title,results,stream.stop).empty());
    for (int i=0;i<3;++i) {
        auto &group=results[i];
        assert(group.items.size()==50 && group.more);
        assert(group.items.front().id==std::string(searchGroups[i].key)+"-0");
        auto page=resultsPage.searchList(i);
        assert(page.paginated() && page.playable()==(i==0) && page.artists()==(i==1));
        assert(page.catalog()==(i==0));
        page.offset=50;
        assert(loadPage(result,page,rows,stream.stop).empty());
        assert(rows.size()==size_t(i+2) && rows.front().id==std::string(searchGroups[i].key)+"-50");
    }
    assert(results[0].items.front().title=="Été" && results[0].items.front().seconds==8);
    assert(results[1].items.front().details(true)=="1 album" && results[1].items.front().cover=="avif");
    assert(results[2].items.front().title=="Reflets" && results[2].items.front().itemCount==5);
    assert(!loadSearch(result,"invalide",results,stream.stop).empty() && results[0].more);
    assert(loadSearch(result,"solo",results,stream.stop).empty());
    assert(results[0].items.empty() && results[1].items.size()==1 && results[2].items.empty());
    std::atomic<bool> interrupted{true};
    assert(loadSearch(result,"vide",results,interrupted).empty() && results[1].items.size()==1);
    assert(loadSearch(result,"vide",results,stream.stop).empty());
    for (const auto &group:results) assert(group.items.empty() && !group.more);
    std::cout << "OK : recherche par rubrique, trois paginations, données absentes et annulation" << std::endl;
    auto artist = visit(View::Artists, 1);
    assert(artist.details(true) == "1 album" && artist.cover=="avif");
    auto portrait=[&](std::string id,std::string hint={}) {
        Page page{View::Artist,id,"Test",0,0,hint};
        assert(loadPage(result,page,rows,stream.stop,&page.cover).empty());
        return page.cover;
    };
    assert(portrait(artist.id,"old")=="avif" && portrait("number")=="42");
    assert(portrait("hint","jpg")=="jpg" && portrait("hint")=="hint");
    assert(portrait("no-art","old").empty() && rows[0].cover=="avif");
    std::cout << "OK : bannière artiste, portrait, indication de la liste et vinyle" << std::endl;
    auto album = visit(View::Artist, 1, artist.id);
    assert(album.cover=="avif" && visit(View::Album, 5, album.id).album == album.title);
    auto albumKey=[&](std::string id,std::string hint={}) {
        Page page{View::Album,id,"Reflets",0,0,hint};
        assert(loadPage(result,page,rows,stream.stop,&page.cover).empty());
        return page.cover;
    };
    assert(albumKey("11")=="11" && albumKey("11","jpg")=="jpg");
    assert(albumKey("number","old")=="123");
    assert(albumKey("no-art","old").empty() && albumKey("song-art")=="png");
    assert(albumKey("empty-album")=="webp" && rows.empty());
    std::cout << "OK : bannière d’album, fondu et absence de pochette" << std::endl;
    auto albums=visit(View::Artist, 2, "multi");
    assert(albums.id==album.id);
    std::vector<Song> tracks;
    std::atomic<int> albumsDone{0};
    assert(loadArtistTracks(result,rows,tracks,stream.stop,albumsDone).empty() && albumsDone==2);
    assert(tracks.size()==6 && tracks.back().id=="unique");
    std::atomic<bool> cancel{true};
    assert(loadArtistTracks(result,rows,tracks,cancel,albumsDone).empty() && tracks.size()==6);
    auto playlist = visit(View::Playlists, 1);
    assert(visit(View::Playlist, 5, playlist.id).title == "Été");
    assert(visit(View::Favorites, 1).id == "17" && rows[0].cover=="avif");
    std::cout << "OK : connexion, 2FA, clé directe, sauvegarde, albums, artistes, playlists et favoris" << std::endl;
}

static void checkResume(const Config &saved, const Config &account) {
    using namespace resume;
    Tracker tracker;
    Point point;
    bool check=false;
    std::atomic<bool> cancel{false};
    Remote remote;
    assert(fetch(account,remote,tracker.subsonic,cancel) && remote.tracks.empty() && remote.track.id.empty());
    const Order initial{"17","test+2&id","17"}, reordered{"test+2&id","17","17"};
    auto ids=[&] {
        Order order;
        for (const auto &s:remote.tracks) order.push_back(s.id);
        return order;
    };
    Config web=account;
    web.token="web-long";
    assert(fetch(web,remote,tracker.subsonic,cancel) && remote.tracks.size()==127);
    PlayQueue imported;
    assert(imported.restore(std::move(remote.tracks),remote.track.id));
    assert(imported.index==102 && remote.seconds==5 && imported.tracks.back().id=="web-126");
    int next=-1;
    assert(imported.advance(1,true,next)==PlayQueue::Step::Track && imported.tracks[next].id=="web-103");
    std::cout << "OK : file Web de 127 titres, reprise du 103e et enchaînement" << std::endl;
    web.token="web-list";
    assert(fetch(web,remote,tracker.subsonic,cancel) && ids()==reordered && remote.track.id==reordered[0]);
    web.token="web-broken";
    assert(!fetch(web,remote,tracker.subsonic,cancel) && ids()==reordered);
    web.token="web-paused";
    assert(fetch(web,remote,tracker.subsonic,cancel));
    assert(remote.track.id=="test+2&id" && remote.seconds==3 && remote.track.seconds==8);
    assert(ids()==Order{"17"});
    assert(remote.track.title=="Été" && remote.track.artist=="Test" &&
           remote.track.album=="Reflets" && remote.track.cover=="11");
    for (auto token:{"web-end","web-negative","web-overflow","web-null","web-invalid"}) {
        web.token=token;
        assert(!fetch(web,remote,tracker.subsonic,cancel));
        assert(remote.track.id=="test+2&id" && remote.seconds==3);
    }
    Song track{"17","Été","Test","wav",8,"Reflets"};
    tracker.changeOrder();
    tracker.start(track);
    assert(!tracker.take(point,check)); // Aucun envoi avant le premier échantillon.
    auto deliver=[&](int seconds,bool first) {
        assert(tracker.take(point,check) && check==first && point.seconds==seconds);
        assert(save(account,point,check ? initial : Order{},tracker.subsonic,cancel) && !tracker.subsonic);
        tracker.complete(point,true);
        assert(tracker.status==Status::Saved);
    };
    tracker.observe(0,false);
    deliver(0,true);
    assert(fetch(account,remote,tracker.subsonic,cancel) && remote.seconds==0 && remote.track.id=="17");
    assert(ids()==initial);
    tracker.observe(4,false);
    assert(!tracker.take(point,check));
    tracker.observe(5,false);
    deliver(5,false);
    tracker.observe(7,true);
    deliver(7,false);
    assert(fetch(saved,remote,tracker.subsonic,cancel) && remote.track.id=="17" && remote.seconds==7);
    assert(tracker.matchesSaved(remote));
    remote.seconds=2;
    assert(!tracker.matchesSaved(remote));
    remote.seconds=7;
    remote.track.id="other";
    assert(!tracker.matchesSaved(remote));
    for (int i=0;i<100;++i) tracker.observe(7,true);
    assert(!tracker.take(point,check));
    tracker.start(track); // Recherche temporelle, toujours en pause.
    tracker.observe(3,true);
    deliver(3,false);
    assert(!tracker.take(point,check));

    // Une réponse lente ne peut pas valider le morceau suivant.
    tracker.observe(3,false);
    Point old;
    assert(tracker.take(old,check));
    track.id="test+1&id";
    tracker.start(track);
    tracker.observe(0,false);
    tracker.observe(1,true);
    tracker.complete(old,true);
    assert(tracker.status==Status::Saving);
    deliver(1,false);
    bool sub=false;
    // Une modification d'ordre est publiée, les simples pauses n'écrivent que la position.
    assert(save(account,point,reordered,sub,cancel) && !sub);
    assert(fetch(account,remote,sub,cancel) && remote.track.id==point.song && remote.seconds==1);
    assert(ids()==reordered);
    assert(fetch(saved,remote,sub,cancel) && remote.track.id==point.song && remote.track.format=="flac");
    assert(ids()==initial);
    Config rejected=account;
    rejected.token="html";
    assert(!save(rejected,point,{},sub,cancel) && !sub);
    rejected.token="busy";
    assert(!save(rejected,point,{},sub,cancel) && !sub);
    cancel=true;
    assert(!save(account,point,{},sub,cancel));
    assert(!fetch(account,remote,sub,cancel));
    cancel=false;
    assert(save(saved,point,{},sub,cancel)); // Clé seule, millisecondes.
    assert(save(saved,point,reordered,sub,cancel));
    assert(!save(saved,point,Order(991,"17"),sub,cancel));
    rejected.token="expired";
    assert(fetch(rejected,remote,sub,cancel) && sub && remote.track.id==point.song);
    assert(ids()==reordered);
    sub=false;
    assert(save(rejected,point,{},sub,cancel) && sub);
    rejected=saved;
    rejected.apiKey="wrong";
    assert(!save(rejected,point,{},sub,cancel));

    tracker={};
    tracker.changeOrder();
    track.seconds=180;
    tracker.start(track);
    tracker.observe(0,false);
    assert(tracker.take(point,check));
    tracker.complete(point,false);
    assert(tracker.status==Status::Failed);
    tracker.observe(29,false);
    assert(!tracker.take(point,check));
    tracker.observe(30,false);
    assert(tracker.take(point,check) && check);
    tracker.complete(point,true);
    tracker.observe(32,false,true);
    assert(tracker.take(point,check) && point.seconds==32);
    tracker.changeOrder();
    tracker.complete(point,true);
    assert(tracker.orderPending()); // La réponse précédente ne valide pas le nouvel ordre.
    tracker.acceptOrder();
    assert(!tracker.orderPending());
    std::cout << "OK : reprise et file bidirectionnelle, ordre, doublons, pause, clé seule" << std::endl;
}

static void checkQueue() {
    using Step=PlayQueue::Step;
    Screen s;
    auto &q=s.queue;
    int next=-1;
    assert(q.advance(1,true,next)==Step::End);
    Song a,b;
    a.id="a"; b.id="b";
    assert(q.restore({a,b,a},"b") && q.index==1);
    q.index=2;
    assert(!q.restore({a,b,a},"a") && q.index==2);
    assert(q.restore({b,a,a},"a") && q.index==2);
    assert(q.restore({b,a},"outside") && q.index==-1);
    assert(q.advance(1,true,next)==Step::Track && next==0);
    assert(q.restore({},"") && q.tracks.empty());
    for (auto v:{View::Playlist,View::Album,View::Artist}) {
        s.page.view=v;
        assert(!s.canShuffle());
        s.songs.resize(20);
        for (int i=0;i<20;++i) s.songs[i].id=std::to_string(i/2);
        assert(s.canShuffle());
        q.assign(s.page,s.songs);
        q.shuffle(92);
        assert(q.index==0 && q.shuffled && q.matches(s.page));
        // Deux occurrences du même titre sont deux positions de playlist.
        std::vector<std::string> before,after;
        for (const auto &song:s.songs) before.push_back(song.id);
        for (const auto &song:q.tracks) after.push_back(song.id);
        assert(before!=after);
        std::sort(before.begin(),before.end());
        std::sort(after.begin(),after.end());
        assert(before==after);
        s.songs.clear();
        s.page.view=View::Queue;
        assert(!s.canShuffle() && s.page.playable() && s.rows().size()==20);
        for (int i=1;i<20;++i) {
            assert(q.advance(1,true,next)==Step::Track && next==i);
            input::selectList(s,q.index=next);
        }
        assert(input::listRow(s,input::listBottom-1)==19);
        assert(q.advance(1,true,next)==Step::End);
        assert(q.advance(1,false,next)==Step::Track && next==0);
    }
    for (auto v:{View::Library,View::Search}) {
        q.assign({v,{},"test"},std::vector<Song>(pageSize),true);
        assert(!q.shuffled && q.advance(-1,false,next)==Step::End);
        q.index=pageSize-1;
        assert(q.advance(1,true,next)==Step::Page && next==0);
        q.assign({v,{},"test",pageSize},std::vector<Song>(1));
        assert(q.advance(-1,false,next)==Step::Page && next==pageSize-1);
        assert(q.advance(1,true,next)==Step::End);
    }
    std::cout << "OK : ordre de lecture, doublons, mélange, défilement et fin de file" << std::endl;
}

static void checkControls() {
    using namespace input;
    assert(stick(128,130)==Move::None && stick(140,12)==Move::Up);
    assert(stick(244,120)==Move::Right && stick(130,236)==Move::Down);
    Screen search;
    search.page.view=View::Results;
    search.results[0].items.resize(7);
    search.results[2].items.resize(2);
    selectResult(search,0,9);
    assert(search.resultColumn==resultCards && !search.resultSong());
    moveResultRow(search,1);
    assert(search.cursor==2 && search.resultColumn==1);
    moveResultRow(search,-1);
    assert(search.cursor==0 && search.resultSong()==&search.results[0].items[1]);
    moveResultRow(search,-1);
    assert(search.searchFocus);
    assert(resultHit(search,230,130)==0 && resultHit(search,860,75)==resultCards);
    assert(resultHit(search,900,144)==2 && resultHit(search,452,150)==-1);
    assert(resultHit(search,285,250)==-1 && resultHit(search,875,395)==-1);
    assert(resultHit(search,490,395)==1 && resultHit(search,220,459)==-1);
    Finger finger;
    finger.update(1,570,125,false,false,0,0,false,true);
    auto showAll=finger.update(1,440,120,false,false,0,0,false,true);
    assert(showAll.kind==Kind::Page && resultRow(showAll.y)==0);
    assert(finger.update(0,0,0).kind==Kind::None);
    finger.update(1,270,240);
    assert(finger.update(0,0,0).kind==Kind::Tap);
    finger.update(1,270,300);
    assert(finger.update(1,270,234).step==66);
    assert(finger.update(0,0,0).kind==Kind::None);
    finger.update(1,550,283);
    assert(finger.update(1,390,283).kind==Kind::Page);
    assert(finger.update(0,0,0).kind==Kind::None);
    finger.update(1,300,355);
    finger.update(2,300,355);
    assert(finger.update(0,0,0).kind==Kind::None);
    Screen ui;
    assert(menuCount==8 && int(View::Search)>=menuCount);
    ui.overview[5].resize(10);
    selectHome(ui,5,8);
    assert(ui.cursor==5 && ui.columns[5]==8 && ui.first[5]==5 && ui.homeScroll==800);
    selectHome(ui,7,8);
    assert(ui.homeScroll==maxScroll && ui.columns[7]==0 && ui.first[7]==0);
    assert(homeRow(52,0)==-1 && homeRow(452,maxScroll)==7 && homeRow(458,maxScroll)==-1);
    assert(homeColumn(389)==1 && homeColumn(911)==3 && homeColumn(942)==-1);
    assert(sliderOffset(60)==0 && sliderOffset(442)==maxScroll);
    assert(finger.update(1,942,100,true).kind==Kind::Slider);
    assert(finger.update(1,942,425,true).kind==Kind::Slider);
    assert(finger.update(0,0,0,true).kind==Kind::None);
    auto grab=finger.update(1,942,sliderTop(600)+7,true,false,600);
    assert(grab.kind==Kind::Slider && sliderOffset(grab.y)==600);
    assert(sliderOffset(finger.update(1,942,490,true,false,600).y)==maxScroll);
    finger.update(0,0,0,true);
    finger.update(1,300,244,true);
    auto drag=finger.update(1,300,144,true);
    assert(drag.kind==Kind::DragHome && drag.step==100);
    assert(finger.update(0,0,0,true).kind==Kind::None);
    assert(finger.update(1,650,500,true,true).kind==Kind::Seek);
    assert(finger.update(1,757,490,true,true).kind==Kind::Seek);
    auto commit=finger.update(0,0,0,true,true);
    assert(commit.kind==Kind::Commit && seekSecond(commit.x,180)==90);
    assert(seekSecond(0,180)==0 && seekSecond(958,180)==179 && seekSecond(752,0)==-1);
    assert(stick(194,128)==Move::Right && seekStick(194,128)==Move::None);
    assert(seekStick(213,128)==Move::None && seekStick(43,128)==Move::None);
    assert(seekStick(214,128)==Move::Right && seekStick(42,128)==Move::Left);
    assert(seekStick(228,0)==Move::None);
    for (auto page:{View::Library,View::Albums,View::Artists,View::Playlists,View::Favorites}) {
        ui.page.view=page;
        for (int n:{0,1,5,6,12,50,4000}) {
            ui.songs.resize(n);
            selectList(ui,n-1);
            assert(topRow(ui)==std::max(0,n-5));
            assert(listSliderOffset(n,listBottom)==listMax(n));
            scrollTo(ui,0);
            if (n<=visible) {
                assert(listMax(n)==0 && topRow(ui)==0);
                assert(listRow(ui,firstRow)==(n?0:-1));
                continue;
            }
            auto event=finger.update(1,942,firstRow+6,false,false,0,n);
            assert(event.kind==Kind::ListSlider && event.step==0);
            int end=finger.update(1,942,listBottom,false,false,0,n).step;
            assert(end==listMax(n));
            scrollTo(ui,end);
            assert(ui.cursor>=n-visible && listRow(ui,listBottom-1)==n-1);
            assert(finger.update(0,0,0).kind==Kind::None);
            finger.update(1,360,260,false,false,end,n);
            auto dragList=finger.update(1,364,288,false,false,end,n);
            assert(dragList.kind==Kind::DragList && dragList.step==end-28);
            scrollTo(ui,dragList.step);
            assert(listRow(ui,firstRow+27)==n-6 && listRow(ui,firstRow+28)==n-5);
            assert(finger.update(0,0,0).kind==Kind::None);
            selectList(ui,0);
            assert(ui.listScroll==0 && ui.cursor==0);
        }
    }
    finger.update(1,440,355,false,false,listMax(50),50,true);
    auto next=finger.update(1,440,280,false,false,listMax(50),50,true);
    assert(next.kind==Kind::Page && next.step==1);
    assert(finger.update(0,0,0).kind==Kind::None);
    std::cout << "OK : gestes tactiles, sticks et défilement" << std::endl;
}
static void checkLanguage() {
    using namespace language;
    const char *path="language.txt";
    init(path,true);
    assert(preference()==Choice::System && !english());
    init(path,false);
    assert(english() && std::string(categories[0].label())=="Recently played");
    Song item;
    item.itemCount=2;
    assert(item.details(false)=="2 tracks" && item.displayTitle()=="Untitled");
    std::string bad="http://example.org";
    assert(normalizeServer(bad).find("Enter")!=std::string::npos);
    assert(choose(Choice::French));
    init(path,false);
    assert(!english() && !systemIsFrench() && item.details(false)=="2 titres");
    assert(choose(Choice::English));
    init(path,true);
    assert(english() && systemIsFrench() && preference()==Choice::English);
    assert(choose(Choice::System) && !english());
    init(path,false);
    assert(english() && preference()==Choice::System);
    std::ofstream(path)<<"broken";
    init(path,true);
    assert(!english() && preference()==Choice::System);
    std::cout << "OK : langue système, changements immédiats, persistance, fichier invalide" << std::endl;
}
int main() {
    checkLanguage();
    checkQueue();
    checkControls();
    assert(curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK);
    TlsReport report;
    std::cout << curl_version() << std::endl;
    std::strcpy(report.curlError, "mbedTLS: (-0x7780) exemple prive");
    const auto detail = report.describe(nullptr, CURLE_SSL_CONNECT_ERROR, "ping");
    assert(detail.find("SSL 7780") != std::string::npos);
    assert(detail.find("exemple") == std::string::npos);
    auto memory = report.describe(nullptr, CURLE_OUT_OF_MEMORY, "ping");
    assert(memory.find("Allocation (27) ping") != std::string::npos);
    assert(memory.find("avant CA") != std::string::npos);
    report.entered = true;
    memory = report.describe(nullptr, CURLE_OUT_OF_MEMORY, "ping");
    assert(memory.find("connexion TLS") != std::string::npos);
    assert(memory.find("exemple") == std::string::npos);
    Config config;
    assert(!readLegacyConfig("absent", config).empty());
    std::ofstream("bad") << R"({"server":"http://local","apiKey":"test"})";
    assert(!readLegacyConfig("bad", config).empty());
    assert(readLegacyConfig("fixture.json", config).empty());
    assert(config.server.back() != '/');
    assert(play(stream, sink, true).empty());
    assert(stream.samples == 72000 && nonzero > 0);
    std::cout << "OK : configuration et test sonore" << std::endl;
    stream.reset();

    std::vector<Song> tracks;
    const std::string mode = std::getenv("VK_TEST_BUNDLE") ? std::getenv("VK_TEST_BUNDLE") : "normal";
    if (mode == "broken") {
        auto failure = loadSongs(config, tracks, stream.stop);
        std::cout << failure << std::endl;
        assert(failure.find("TLS 77 ping | CA 0/1 | DER #1") != std::string::npos);
        assert(failure.find(config.apiKey) == std::string::npos && tracks.empty());
        curl_global_cleanup();
        return 0;
    }
    checkLoginAndLibrary(config);
    Config bad = config;
    bad.apiKey = "wrong";
    auto error = loadSongs(bad, tracks, stream.stop);
    std::cout << "Clé de test incorrecte : " << error << std::endl;
    assert(error.find("refusé") != std::string::npos && tracks.empty());
    bad.server += "/redirect";
    assert(loadSongs(bad, tracks, stream.stop).find("Redirection") != std::string::npos);
    bad.server = config.server;
    bad.server.replace(8, 9, "127.0.0.1");
    assert(loadSongs(bad, tracks, stream.stop).find("refusé (60)") != std::string::npos);
    assert(readLegacyConfig("untrusted.json", bad).empty());
    auto failure = loadSongs(bad, tracks, stream.stop);
    std::cout << mode << " : " << failure << std::endl;
    assert(failure.find("refusé (60)") != std::string::npos);
    assert(failure.find("CA ") != std::string::npos && failure.find("CA 0/") == std::string::npos);
    assert(failure.find(config.apiKey) == std::string::npos);
    assert((failure.find("DER #1") != std::string::npos) == (mode == "partial"));
    // Reproduire les relances avec Triangle sur des threads successifs.
    for (int attempt = 0; attempt < 5; ++attempt) {
        std::thread network([&] { error = loadSongs(config, tracks, stream.stop); });
        network.join();
        if (!error.empty()) std::cout << error << std::endl;
        assert(error.empty());
    }
    assert(tracks.size() == 5 && tracks[0].title == "Été" && tracks[0].id == "17");
    std::cout << "OK : HTTPS sans app0, clé, redirection, nom et confiance TLS, liste UTF-8" << std::endl;

    for (auto &song : tracks) {
        stream.reset();
        nonzero = blocks = 0;
        std::string net;
        std::thread producer([&] {
            net = streamSong(config, song, stream.stop, Stream::receive, &stream);
            stream.complete=net.empty();
            stream.eof = true;
        });
        auto err = play(stream, sink, false);
        stream.stop = true;
        producer.join();
        std::cout << song.format << " " << stream.samples << " échantillons par canal "
                  << net << " " << err << std::endl;
        assert(net.empty() && err.empty());
        auto expected = static_cast<unsigned>(song.seconds * Stream::rate);
        assert(blocks && nonzero > expected / 2);
        assert(stream.samples > expected - 4800 && stream.samples < expected + 4800);
        auto total=stream.samples.load();
        unsigned offset=(song.format=="mp3" ? 4 : 1)*Stream::rate;
        blocks=nonzero=0;
        assert(stream.ready);
        assert(stream.replay(offset) && !stream.ready);
        stream.paused=true;
        std::thread restart([&]{ err=play(stream,sink,false); });
        for (int i=0;i<200 && !stream.ready;++i) waitMs(5);
        assert(stream.ready && !stream.seeking && stream.samples==offset);
        if (song.format=="mp3") {
            std::vector<Song> page;
            cover::Pixels art;
            // Le point est issu des échantillons après recherche dans le MP3.
            // La pochette et la bibliothèque utilisent simultanément deux autres canaux TLS.
            std::thread saving([&]{
                Config account=config;
                account.token="42|abc.Test";
                resume::Tracker tracker;
                tracker.start(song);
                tracker.observe(stream.samples/Stream::rate,stream.paused);
                resume::Point point;
                bool first=false;
                assert(tracker.take(point,first) && !first && point.seconds==4);
                assert(resume::save(account,point,{},tracker.subsonic,stream.stop));
            });
            std::thread images([&]{assert(loadCover(config,"jpg",art,stream.stop));});
            assert(loadPage(config,{View::Library,{},{}},page,stream.stop).empty());
            images.join();
            saving.join();
            assert(!art.empty() && page.size()==51 && stream.paused && stream.samples==offset);
        }
        stream.paused=false;
        restart.join();
        assert(err.empty() && nonzero>0);
        assert(std::abs(int(stream.samples)-int(total))<2000);
        assert(std::abs(int(blocks*Stream::block)-int(total-offset))<3200);
        if (song.format=="mp3") {
            assert(stream.replay(0));
            assert(play(stream,sink,false).empty() && stream.samples==total);

            // Reprendre à froid, sans réutiliser les données de la piste précédente.
            stream.reset();
            Config web=config;
            web.token="web-paused";
            resume::Remote remote;
            bool sub=false;
            assert(resume::fetch(web,remote,sub,stream.stop) && remote.seconds==3);
            stream.reset(remote.seconds*Stream::rate);
            blocks=nonzero=0;
            std::thread download([&]{
                net=streamSong(config,remote.track,stream.stop,Stream::receive,&stream);
                stream.eof=true;
            });
            err=play(stream,sink,false);
            stream.stop=true;
            download.join();
            assert(net.empty() && err.empty() && stream.ready && !stream.seeking);
            assert(std::abs(int(stream.samples)-int(total))<2000 && nonzero>0);
            assert(std::abs(int(blocks*Stream::block)-int(total-3*Stream::rate))<3200);
            std::cout << "OK : reprise Web vers Vita à 3 s, cinq secondes de MP3 décodées" << std::endl;
        }
    }
    stream.reset();
    stream.paused = true;
    std::thread paused([] { play(stream, sink, true); });
    waitMs(50);
    assert(stream.samples == 0);
    stream.paused = false;
    paused.join();
    assert(stream.samples == 72000);
    stream.reset();
    std::thread blocked([] { play(stream, sink, false); });
    waitMs(50);
    stream.stop = true;
    blocked.join();
    assert(!stream.samples);
    stream.reset();
    assert(!stream.replay(0));
    std::vector<unsigned char> data(13 * 1024 * 1024, 0);
    std::thread full([&] { assert(!Stream::receive(&stream, data.data(), data.size())); });
    waitMs(50);
    stream.stop = true;
    full.join();
    std::cout << "OK : pause, reprise et annulation avec tampon vide ou plein" << std::endl;
    curl_global_cleanup();
}
