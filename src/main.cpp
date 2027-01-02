#include "language.hpp"
#include "screen.hpp"
#include "resume.hpp"
#include "vault.hpp"
#include "cover.hpp"
#include "input.hpp"
#include <psp2/touch.h>
#include "keyboard.hpp"
#include <algorithm>
#include "player.hpp"

#include <curl/curl.h>
#include <psp2/audioout.h>
#include <psp2/apputil.h>
#include <psp2/system_param.h>
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <cstring>
#include <cstdio>
#include <new>
#include <malloc.h>

void waitMs(unsigned ms) { sceKernelDelayThread(ms * 1000); }

namespace {
constexpr char configFile[] = "ux0:data/VitaKoel/config.json";
constexpr char previousFile[] = "ux0:data/VitaKoel/config.vkc";
Screen ui;
Overview incomingHome;
Config config;
Stream stream;
alignas(64) unsigned char netMemory[2 * 1024 * 1024];

struct Network {
    bool module = false, net = false, ctl = false, curl = false;
    bool init() {
        module = sceSysmoduleLoadModule(SCE_SYSMODULE_NET) >= 0;
        SceNetInitParam params{};
        params.memory = netMemory;
        params.size = sizeof netMemory;
        net = module && sceNetInit(&params) >= 0;
        ctl = net && sceNetCtlInit() >= 0;
        curl = ctl && curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
        return curl;
    }
    ~Network() {
        if (curl) curl_global_cleanup();
        if (ctl) sceNetCtlTerm();
        if (net) sceNetTerm();
        if (module) sceSysmoduleUnloadModule(SCE_SYSMODULE_NET);
    }
} network;

// Les résultats des threads ne sont consultés qu'après leur arrêt.
struct Task {
    SceUID id = -1;
    std::atomic<bool> done{true};
    std::string error;

    bool start(const char *name, SceKernelThreadEntry fn) {
        id = sceKernelCreateThread(name, fn, 0x10000100, 768 * 1024, 0, 0, nullptr);
        if (id < 0) return false;
        done = false;
        if (sceKernelStartThread(id, 0, nullptr) >= 0) return true;
        sceKernelDeleteThread(id);
        id = -1;
        done = true;
        return false;
    }
    void join() {
        if (id < 0) return;
        sceKernelWaitThreadEnd(id, nullptr, nullptr);
        sceKernelDeleteThread(id);
        id = -1;
    }
} http, audio, music, art, syncTask;
std::atomic<bool> pageStop{false}, artStop{false};
Config artConfig;
std::string artKey;
cover::Pixels thumb;

int fetchArt(SceSize,void *) {
    cover::Pixels data;
    thumb.clear();
    try {
        if (loadCover(artConfig,artKey,data,artStop) && !artStop && !cover::decode(data,thumb))
            thumb.clear();
    } catch (const std::exception &) {
        thumb.clear(); // Une pochette indisponible ne doit pas interrompre la lecture.
    }
    art.done=true;
    return 0;
}

bool requestArt(const std::string &key) {
    if (key.empty() || cover::cached(key)) return false;
    artKey=key;
    artConfig=config;
    artStop=false;
    if (!art.start("KoelArt",fetchArt)) cover::install(key,{});
    return true;
}

void artwork() {
    if (art.id>=0) {
        if (!art.done) return;
        art.join();
        if (!artStop) cover::install(artKey,thumb);
        artConfig={};
    }
    if (ui.settings || ui.busy) return;
    if (ui.hasTrack() && requestArt(ui.playing.cover)) return;
    if (ui.page.hasBannerArt() && requestArt(ui.page.cover)) return;
    if (ui.page.view==View::Results) {
        for (const auto &group:ui.results)
            for (int i=0;i<std::min(resultCards,int(group.items.size()));++i)
                if (requestArt(group.items[i].cover)) return;
        return;
    }
    if (ui.page.view!=View::Home) {
        // Les listes défilent parfois plus vite que le réseau. Ne charger
        // que les lignes actuellement visibles, une requête à la fois.
        const auto &rows=ui.rows();
        int top=input::topRow(ui);
        int lines=input::visible+(ui.listScroll%input::rowHeight!=0);
        for (int i=top;i<std::min(int(rows.size()),top+lines);++i)
            if (requestArt(rows[i].cover)) return;
        return;
    }
    if (!ui.homeReady) return;
    int last=(ui.homeScroll+2*input::rowStep-1)/input::rowStep;
    for (int r=ui.homeScroll/input::rowStep;r<=last;++r) {
        const auto &row=ui.overview[r];
        int end=std::min(int(row.size()),ui.first[r]+input::columns);
        for (int i=ui.first[r];i<end;++i) {
            if (requestArt(row[i].cover)) return;
        }
    }
}

enum class Action { None, Saved, Login, Root, Child, Back, Refresh, Flip, FlipPlay, Shuffle, QueuePage, Settings, Play, Queued, Seek, Test, Restore };
struct Destination {
    Action action = Action::None;
    Page page;
    int index = 0;
    int scroll = 0;
};
Destination pending, current;
std::vector<Destination> history;
std::vector<Song> incoming;
SearchResults incomingResults;
Config candidate;
Login login;
Input field = Input::Server;
int port = -1;
bool autoPending = false;
std::atomic<int> albumsDone{0};
bool seekPaused=false, stickSeeking=false;

int sectionMenu() { return ui.section<menuCount ? ui.section : 0; }

bool signingIn(Action action) {
    return action == Action::Login || action == Action::Saved;
}

// Une seule ligne locale remplace la précédente. Aucun nom de morceau,
// identifiant, contenu de la réponse ou détail du serveur n'y est inscrit.
bool checkFirstFrame=false;
void libraryStatus(const char *stage,int offset,int rows) {
    auto info=mallinfo();
    if (FILE *f=std::fopen("ux0:data/VitaKoel/library.log","wb")) {
        std::fprintf(f,"VitaKoel %s stage=%s page=%d rows=%d heap_used_KiB=%u\n",
                     VK_VERSION,stage,offset/pageSize+1,rows,unsigned(info.uordblks/1024));
        std::fclose(f);
    }
}

void requestPage() {
    if (current.action == Action::Saved) {
        Config saved;
        http.error = vault::open(configFile,saved);
        if (http.error.empty() && !pageStop) {
            Login savedKey{saved.server,{},std::move(saved.apiKey),{},true};
            http.error = authenticate(savedKey,candidate,pageStop);
            if (http.error.empty() && !pageStop) candidate.token = std::move(saved.token);
        }
    } else if (current.action == Action::Login) {
        http.error = authenticate(login, candidate, pageStop);
    } else if (current.action == Action::Shuffle) {
        // Les lignes restent en lecture seule tant que la tâche de page tourne.
        http.error = loadArtistTracks(config, ui.songs, incoming, pageStop, albumsDone);
    } else if (current.page.view==View::Results) {
        http.error=loadSearch(config,current.page.title,incomingResults,pageStop);
    } else if (current.page.view == View::Home || current.page.highlights()) {
        http.error = loadOverview(config, incomingHome, pageStop);
    } else {
        http.error = loadPage(config, current.page, incoming, pageStop, &current.page.cover);
    }
}

int fetchPage(SceSize, void *) {
    try {
        requestPage();
    } catch (const std::bad_alloc &) {
        http.error=tr("Mémoire insuffisante.","Out of memory.");
    } catch (const std::exception &) {
        http.error=tr("Réponse Koel illisible.","Unreadable Koel response.");
    }
    http.done = true;
    return 0;
}

int fetchMusic(SceSize, void *) {
    music.error = streamSong(config, ui.playing, stream.stop, Stream::receive, &stream);
    stream.complete = music.error.empty() && !stream.stop;
    stream.eof = true;
    music.done = true;
    return 0;
}

bool output(const int16_t *pcm) {
    // Alterner deux blocs pendant que la console joue le précédent.
    alignas(64) static int16_t buffers[2][Stream::block * 2];
    static int index = 0;
    index ^= 1;
    std::memcpy(buffers[index], pcm, sizeof buffers[index]);
    return sceAudioOutOutput(port, buffers[index]) >= 0;
}

int listen(SceSize, void *) {
    port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, Stream::block,
                               Stream::rate, SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) {
        audio.error = tr("Port audio indisponible.","Audio port unavailable.");
    } else {
        audio.error = play(stream, output, ui.mode == Mode::Test);
        sceAudioOutOutput(port, nullptr);
        sceAudioOutReleasePort(port);
    }
    stream.stop = true; // Réveille le réseau si le décodeur s'est arrêté avant lui.
    audio.done = true;
    return 0;
}

// Une seule synchronisation HTTPS à la fois. Ne jamais bloquer la boucle de rendu,
// la tâche audio ou les requêtes des pages pour attendre le serveur.
resume::Tracker tracker;
std::atomic<bool> syncStop{false};
struct SyncJob {
    Config account;
    resume::Point point;
    resume::Remote remote;
    resume::Order order;
    bool reading=false, automatic=false, orderOnly=false;
    bool subsonic=false, ok=false;
} syncJob;
bool refreshResume=false;
constexpr unsigned resumeIntervalUs=30u*1000000u;
unsigned lastSync=0;
resume::Remote pendingResume;

void stop(Destination next = {});

bool canReadState() {
    if (!ui.connected || ui.settings || ui.typing || ui.stopping || autoPending ||
        stickSeeking || ui.previewTime>=0 || (ui.busy && (signingIn(current.action) ||
        current.action==Action::Shuffle || current.action==Action::QueuePage ||
        current.action==Action::FlipPlay))) return false;
    if (ui.mode==Mode::Idle) return true;
    if (ui.mode!=Mode::Music || !stream.ready || stream.seeking) return false;
    if (!stream.paused) return !tracker.orderPending();
    // Si la dernière sauvegarde a échoué, garder la pause locale jusqu'à
    // une actualisation explicite. Une position distante peut être plus ancienne.
    return tracker.status==resume::Status::Saved ||
           (tracker.status==resume::Status::Failed && (refreshResume || (syncJob.reading && !syncJob.automatic)));
}

void restoreTrack() {
    ui.playing=std::move(pendingResume.track);
    ui.resumeAt=pendingResume.seconds;
    pendingResume={};
}

void applyRemote(resume::Remote remote,bool orderOnly,bool automatic) {
    // Une mise à jour de la liste reste possible en pleine lecture. La piste
    // et sa position ne changent alors jamais sous les doigts de l'utilisateur.
    bool keepPlaying=orderOnly || (ui.mode==Mode::Music && !stream.paused);
    bool echo=automatic && ui.resumeAt<0 && tracker.matchesSaved(remote);
    bool restore=!keepPlaying && !echo && !remote.track.id.empty();
    auto &queue=ui.queue;
    bool follow=queue.tracks.empty() || ui.cursor==queue.index;
    const auto &currentId=restore ? remote.track.id : ui.playing.id;
    if (queue.restore(std::move(remote.tracks),currentId) && ui.page.view==View::Queue)
        input::selectList(ui,follow ? queue.index : ui.cursor);
    tracker.acceptOrder();
    if (!restore) {
        if (remote.track.id.empty() && ui.resumeAt>=0) {
            ui.resumeAt=-1;
            ui.playing={};
        }
        return;
    }
    int local=ui.resumeAt>=0 ? ui.resumeAt : int(stream.samples/Stream::rate);
    if (ui.hasTrack() && remote.track.id==ui.playing.id && remote.seconds==local) return;
    pendingResume=std::move(remote);
    // Le thread du flux utilise encore ui.playing jusqu'à sa fermeture.
    if (ui.mode==Mode::Music) stop({Action::Restore,{}});
    else restoreTrack();
}

int transferProgress(SceSize,void *) {
    try {
        if (syncJob.reading)
            syncJob.ok=resume::fetch(syncJob.account,syncJob.remote,syncJob.subsonic,syncStop);
        else
            syncJob.ok=resume::save(syncJob.account,syncJob.point,syncJob.order,syncJob.subsonic,syncStop);
    } catch (const std::exception &) {
        syncJob.ok=false;
    }
    syncTask.done=true;
    return 0;
}

void finishProgress() {
    if (!syncStop) {
        tracker.subsonic=syncJob.subsonic;
        if (!syncJob.reading) tracker.complete(syncJob.point,syncJob.ok);
        else if (syncJob.ok && canReadState())
            applyRemote(std::move(syncJob.remote),syncJob.orderOnly,syncJob.automatic);
    }
    vault::wipe(syncJob.account.token);
    vault::wipe(syncJob.account.apiKey);
    syncJob={};
}

void syncProgress() {
    if (syncTask.id>=0 && syncTask.done) {
        syncTask.join();
        finishProgress();
    }
    if (ui.mode==Mode::Music && !ui.stopping && stream.ready && !stream.seeking)
        tracker.observe(int(stream.samples/Stream::rate),stream.paused);
    if (syncTask.id>=0) {
        if (syncJob.reading && !canReadState()) syncStop=true;
        return;
    }
    // Les envois ont priorité. Le thread réseau ne lit jamais la file de
    // l'interface, qui peut changer pendant un transfert.
    const unsigned now=sceKernelGetProcessTimeLow();
    bool sendOrder=false;
    if (tracker.take(syncJob.point,sendOrder)) {
        if (sendOrder) {
            syncJob.order.reserve(ui.queue.tracks.size());
            for (const auto &song:ui.queue.tracks) syncJob.order.push_back(song.id);
        }
        if (sendOrder || stream.paused) lastSync=now;
    } else {
        if (!canReadState()) return;
        if (!refreshResume) {
            if (now-lastSync<resumeIntervalUs) return;
            if (!ui.hasTrack() && tracker.orderPending()) return;
            syncJob.automatic=true;
        }
        syncJob.orderOnly=ui.mode==Mode::Music && !stream.paused;
        syncJob.reading=true;
        refreshResume=false;
        lastSync=now;
    }
    syncStop=false;
    syncJob.account=config;
    syncJob.subsonic=tracker.subsonic;
    if (!syncTask.start("KoelResume",transferProgress)) finishProgress();
}

void settings() {
    ui.hasVault = vault::stored(configFile);
    vault::wipe(ui.form.secret);
    ui.settings = true;
    ui.searchFocus = ui.shuffleFocus = false;
    ui.sidebar = false;
    ui.form = {};
    ui.form.server = config.server.empty() ? "https://" : config.server;
    ui.focus = config.server.empty() ? 0 : -1;
    ui.remember = true;
    ui.message.clear();
}

void stop(Destination next) {
    if (next.action==Action::None && ui.mode==Mode::Music && stream.ready)
        tracker.observe(int(stream.samples/Stream::rate),stream.paused,true);
    autoPending=false;
    pending = std::move(next);
    ui.stopping = true;
    stream.stop = true;
}

void finishPage();

void begin(Action action, Page page = {}, int index = 0) {
    // Le flux audio possède sa propre tâche, indépendante du chargement des pages.
    if (ui.stopping || (ui.busy && action!=Action::Queued)) return;
    const bool playback=action==Action::Play || action==Action::Queued ||
                        action==Action::Seek || action==Action::Test;
    if (action==Action::Refresh) refreshResume=true;
    if (playback || signingIn(action)) {
        autoPending=false;
        refreshResume=false;
        if (syncJob.reading) syncStop=true;
    }
    if (ui.mode!=Mode::Idle && (playback || signingIn(action))) {
        stop({action,page,index});
        return;
    }
    if (action!=Action::Queued && action!=Action::QueuePage && action!=Action::Seek)
        ui.searchFocus=ui.shuffleFocus=false;
    ui.message.clear();
    if (action == Action::Settings) {
        settings();
        return;
    }
    if (!playback) {
        http.error.clear();
        pageStop=false;
        current = {action, page, index};
        incoming.clear();
        if (page.view!=View::Home || signingIn(action)) artStop=true;
        incomingHome = {};
        incomingResults = {};
        if (action==Action::Shuffle && page.view!=View::Artist) {
            incoming=std::move(ui.songs);
            finishPage();
            return;
        }
        if (action==Action::Child && page.view==View::Search && ui.page.view==View::Results) {
            incoming=ui.results[page.category].items;
            finishPage();
            return;
        }
        if (page.view==View::Queue || (action==Action::Back && (page.view==View::Home || page.view==View::Results)) ||
            (page.highlights() && action!=Action::Refresh)) {
            // Le retour depuis un album ou un artiste conserve l’ordre et la sélection.
            finishPage();
            return;
        }
        if (!network.curl) {
            ui.message = tr("Réseau indisponible. Relance VitaKoel.","Network unavailable. Restart VitaKoel.");
            return;
        }
        if (action == Action::Login) {
            login = {ui.form.server, ui.form.email, {}, ui.form.challenge, ui.form.useKey};
            login.secret.swap(ui.form.secret);
        }
        candidate = {};
        if (page.view==View::Library && action!=Action::QueuePage) libraryStatus("request",page.offset,0);
        albumsDone=0;
        ui.busy = http.start("KoelPage", fetchPage);
        if (ui.busy && action==Action::Shuffle) ui.albumsLoaded=0;
        if (!ui.busy) {
            login = {};
            ui.message = tr("Impossible de lancer la tâche.","Could not start the task.");
        }
        return;
    }
    audio.error.clear();
    music.error.clear();
    if (action==Action::Play) {
        const bool home=ui.page.view==View::Home;
        const bool results=ui.page.view==View::Results;
        const auto &list=home ? ui.overview[ui.cursor] : results ? ui.results[0].items : ui.songs;
        if (index<0 || index>=int(list.size())) return;
        if (!ui.queue.sameOrder(list)) tracker.changeOrder();
        // La file ne contient que les morceaux, même depuis l'aperçu mixte.
        ui.queue.assign(results ? ui.page.searchList(0) : ui.page,list,results ? ui.results[0].more : ui.more);
        if (home) ui.queue.source.category=ui.cursor;
        else if (!results) input::selectList(ui,index);
    }
    int start=0;
    if (action==Action::Queued && index<0 && ui.resumeAt>=0) {
        // Koel autorise une piste en cours hors de la file.
        start=ui.resumeAt;
        if (ui.queue.tracks.empty()) {
            ui.queue.assign({View::Queue,{},"Koel"},{ui.playing});
            tracker.changeOrder();
        }
    } else if (action==Action::Play || action==Action::Queued) {
        if (index<0 || index>=int(ui.queue.tracks.size())) return;
        ui.queue.index=index;
        const auto &track=ui.queue.tracks[index];
        if (ui.resumeAt>=0 && track.id==ui.playing.id) start=ui.resumeAt;
        ui.resumeAt=-1;
        ui.playing=track;
        if (ui.playing.format=="m4a" || ui.playing.format=="mp4") {
            ui.message=tr("M4A non pris en charge. Choisis un autre titre.","M4A is unsupported. Choose another track.");
            return;
        }
    }
    const bool seek=action==Action::Seek;
    const unsigned offset=unsigned(seek ? index : start)*Stream::rate;
    // Un titre restauré peut être différent de celui qui est resté en cache.
    const bool cached=seek && ui.resumeAt<0 && stream.replay(offset);
    ui.resumeAt=-1;
    if (!cached) stream.reset(offset);
    stream.paused=seek && seekPaused;
    if (action!=Action::Test && !cached && !music.start("KoelStream",fetchMusic)) {
        ui.message=tr("Impossible de lancer le réseau.","Could not start streaming.");
        return;
    }
    ui.mode=action==Action::Test ? Mode::Test : Mode::Music;
    if (!audio.start("KoelAudio", listen)) {
        audio.error = tr("Impossible de lancer la lecture.","Could not start playback.");
        stream.stop = true;
    } else if (ui.mode==Mode::Music) {
        tracker.start(ui.playing);
    }
}

std::string notice;
void enterAccount() {
    // Une réponse tardive de l'ancien compte ne doit jamais valider le nouveau.
    syncStop=true;
    tracker={};
    refreshResume=true;
    pendingResume={};
    ui.resumeAt=-1;
    vault::wipe(config.apiKey);
    vault::wipe(config.token);
    artStop=true;
    cover::clear();
    ui.queue={};
    autoPending=false;
    ui.playing={};
    ui.columns={};
    ui.first={};
    ui.homeScroll=0;
    ui.overview = {};
    ui.results = {};
    ui.resultColumn=0;
    ui.homeReady = false;
    config = std::move(candidate);
    ui.server = config.server.substr(8);
    ui.settings = false;
    ui.connected = true;
    ui.form = {};
    ui.page = {};
    ui.more = false;
    ui.cursor = ui.section = ui.menu = 0;
    ui.songs.clear();
    history.clear();
    begin(Action::Root);
}

void finishPage() {
    Action action = current.action;
    if (signingIn(action)) {
        if (action == Action::Login) ui.form = std::move(login);
        login = {};
        if (!http.error.empty()) {
            ui.message = http.error;
            ui.focus = action == Action::Saved ? 1 : ui.secretRow();
            return;
        }
        if (ui.challenge()) { ui.focus = 0; return; }
        notice.clear();
        if (action == Action::Login) {
            if (ui.remember) {
                notice = vault::seal(configFile,candidate);
                ui.hasVault = vault::stored(configFile);
            } else notice = tr("Connecté pour cette session.","Signed in for this session.");
        }
        enterAccount();
        return;
    }
    if (!http.error.empty()) {
        ui.message = notice.empty() ? http.error : notice;
        notice.clear();
        if (current.page.view!=View::Home) return;
    } else if ((current.page.view==View::Home && action!=Action::Back) ||
               (current.page.highlights() && action==Action::Refresh)) {
        ui.overview = std::move(incomingHome);
        ui.homeReady = true;
        for (size_t r=0;r<categories.size();++r) {
            int n=ui.overview[r].size();
            ui.columns[r]=std::min(ui.columns[r],std::max(0,n-1));
            ui.first[r]=std::min(ui.first[r],std::max(0,n-input::columns));
        }
    }
    if (action==Action::Shuffle || action==Action::QueuePage) {
        if (incoming.empty()) {
            ui.message=tr("Aucun morceau disponible.","No songs available.");
            return;
        }
        if (action==Action::Shuffle) {
            tracker.changeOrder();
            ui.queue.assign(current.page,std::move(incoming));
            ui.queue.shuffle(sceKernelGetProcessTimeLow());
            begin(Action::Root,{View::Queue,{},{}});
        } else {
            // Le catalogue avance avec la lecture uniquement si la sélection
            // suit encore la piste. Ne jamais remplacer une autre page ouverte.
            bool follow=!ui.settings && !ui.sidebar && !ui.searchFocus &&
                        ui.queue.matches(ui.page) && ui.cursor==ui.queue.index;
            bool more=incoming.size()>pageSize;
            if (more) incoming.resize(pageSize);
            tracker.changeOrder();
            ui.queue.assign(current.page,std::move(incoming),more);
            ui.queue.index=std::min(current.index,int(ui.queue.tracks.size())-1);
            if (follow) {
                ui.page=current.page;
                ui.more=more;
                ui.songs=ui.queue.tracks;
            }
            if (follow || ui.page.view==View::Queue) input::selectList(ui,ui.queue.index);
        }
        begin(Action::Queued,{},ui.queue.index);
        return;
    }
    if (current.page.highlights()) incoming = ui.overview[current.page.category];
    if ((action == Action::Flip || action == Action::FlipPlay) && incoming.empty()) {
        ui.message = tr("Fin de la liste.","End of the list.");
        return;
    }
    ui.more = current.page.paginated() && incoming.size() > pageSize;
    if (ui.more) incoming.resize(pageSize);
    if (action==Action::Child && current.page.view==View::Search && ui.page.view==View::Results)
        ui.more=ui.results[current.page.category].more;
    int restore=action==Action::Refresh ? ui.listScroll : 0;
    if (action == Action::Root) {
        history.clear();
        bool results=current.page.view==View::Results;
        ui.section=static_cast<int>(results ? View::Search : current.page.view);
        ui.results=std::move(incomingResults);
        ui.resultColumn=0;
    } else if (action == Action::Child) {
        history.push_back({Action::Back, ui.page, ui.cursor,ui.listScroll});
    } else if (action == Action::Back) {
        restore=history.back().scroll;
        history.pop_back();
    }
    ui.page = current.page;
    ui.menu = sectionMenu();
    ui.sidebar = false;
    ui.songs = std::move(incoming);
    ui.listScroll=restore;
    if (ui.page.view==View::Results) {
        input::selectResult(ui,current.index,ui.resultColumn);
        if (ui.results[ui.cursor].items.empty()) {
            input::moveResultRow(ui,1);
            ui.searchFocus=ui.results[ui.cursor].items.empty();
        }
    } else input::selectList(ui,ui.page.view==View::Queue ? ui.queue.index : current.index);
    if (ui.page.view==View::Home) {
        int row=std::clamp(current.index,0,int(categories.size())-1);
        input::selectHome(ui,row,ui.columns[row]);
    }
    if (!notice.empty()) ui.message = notice;
    notice.clear();
    if (action == Action::FlipPlay) begin(Action::Play, {}, ui.cursor);
}

void changeTrack(int step, bool automatic=false);

void finish() {
    if (ui.albumsLoaded>=0) ui.albumsLoaded=albumsDone;
    if (ui.busy && http.done) {
        ui.albumsLoaded=-1;
        http.join();
        ui.busy=false;
        const bool library=current.page.view==View::Library && current.action!=Action::QueuePage;
        const int offset=current.page.offset;
        if (!pageStop) {
            if (library) {
                checkFirstFrame=http.error.empty() && !incoming.empty();
                libraryStatus(checkFirstFrame ? "received" : http.error.empty() ? "empty" : "error",
                              offset,std::min(pageSize,int(incoming.size())));
            }
            finishPage();
        } else {
            if (library) libraryStatus("cancelled",offset,0);
            login={};
            candidate={};
            ui.message.clear();
        }
    }
    if (autoPending && !ui.busy && !ui.typing) {
        autoPending=false;
        changeTrack(1,true);
    }
    if (ui.mode==Mode::Idle || !music.done || !audio.done) return;
    music.join();
    audio.join();
    auto mode=ui.mode;
    ui.mode=Mode::Idle;
    ui.previewTime=-1;
    stickSeeking=false;
    if (ui.stopping) {
        ui.stopping=false;
        auto next=pending;
        pending={};
        if (next.action==Action::Restore) restoreTrack();
        else if (next.action!=Action::None) begin(next.action,next.page,next.index);
    } else if (!music.error.empty()) ui.message=music.error;
    else if (!audio.error.empty()) ui.message=audio.error;
    else if (mode==Mode::Test) ui.message=tr("Test terminé. Tu dois entendre trois notes.","Test complete. You should have heard three notes.");
    else if (stream.eof) {
        // Le thread audio met aussi stop à la fin normale. Seul ui.stopping
        // signale une interruption demandée (arrêt, saut, recherche temporelle).
        changeTrack(1,true);
    }
}

void changeLoginMode() {
    ui.form.useKey = !ui.form.useKey;
    vault::wipe(ui.form.secret);
    ui.message.clear();
}

void edit(Input which, const std::string &value = {}) {
    field = which;
    ui.message = showKeyboard(field, value);
    ui.typing = ui.message.empty();
}

void readKeyboard() {
    std::string value;
    bool accepted = false;
    if (!pollKeyboard(value, accepted)) return;
    ui.typing = false;
    if (!accepted) return;
    if (field == Input::Search) {
        value.erase(0, value.find_first_not_of(" \t\r\n"));
        value.erase(value.find_last_not_of(" \t\r\n")+1);
        if (!value.empty()) begin(Action::Root, {View::Results, {}, value});
        else ui.message = tr("Saisis un mot à rechercher.","Enter a search term.");
    } else if (field == Input::Server) {
        if (value != ui.form.server) vault::wipe(ui.form.secret);
        ui.form.server = value;
        ui.focus = 1;
    } else if (field == Input::Email) {
        ui.form.email = value;
        ui.focus = ui.secretRow();
    } else {
        ui.form.secret = std::move(value);
        ui.focus = ui.submitRow();
    }
}

void chooseLanguage(int index) {
    ui.focus=-1;
    ui.message.clear();
    if (!language::choose(static_cast<language::Choice>(index)))
        ui.message=tr("Langue modifiée pour cette session. Vérifie le stockage.",
                      "Language changed for this session. Check storage.");
}

void formControls(unsigned keys) {
    if (keys & SCE_CTRL_CIRCLE) {
        if (ui.challenge()) {
            ui.form.challenge.clear();
            vault::wipe(ui.form.secret);
            ui.focus = ui.secretRow();
        } else if (ui.connected) {
            vault::wipe(ui.form.secret);
            ui.form = {};
            ui.settings = false;
            ui.menu = sectionMenu();
        }
        ui.message.clear();
        return;
    }
    if ((keys & SCE_CTRL_TRIANGLE) && ui.hasVault) {
        vault::wipe(ui.form.secret);
        ui.form = {};
        ui.form.server = "https://";
        begin(Action::Saved);
        return;
    }
    // La ligne de langue précède les champs du compte, y compris pendant la 2FA.
    if (keys & SCE_CTRL_UP) ui.focus=ui.focus==-1 ? ui.submitRow() : ui.focus-1;
    if (keys & SCE_CTRL_DOWN) ui.focus=ui.focus==ui.submitRow() ? -1 : ui.focus+1;
    if (ui.focus==-1) {
        if (keys & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS)) {
            int next=int(language::preference())+(keys&SCE_CTRL_LEFT ? 2 : 1);
            chooseLanguage(next%3);
        }
        return;
    }
    if (!ui.challenge() && (keys & SCE_CTRL_CROSS)) {
        if (ui.focus == 1) { changeLoginMode(); return; }
        if (ui.focus == ui.secretRow() + 1) { ui.remember = !ui.remember; return; }
    }
    if (!(keys & SCE_CTRL_CROSS)) return;
    if (ui.focus == ui.submitRow()) begin(Action::Login);
    else if (ui.challenge()) edit(Input::Code);
    else if (ui.focus == 0) edit(Input::Server, ui.form.server);
    else if (ui.focus == ui.secretRow()) edit(Input::Secret);
    else edit(Input::Email, ui.form.email);
}

void flip(int step, bool play = false, bool edge = false) {
    if (!ui.page.paginated() || (step < 0 && !ui.page.offset) || (step > 0 && !ui.more)) return;
    auto page = ui.page;
    page.offset += step * pageSize;
    begin(play ? Action::FlipPlay : Action::Flip, page, step < 0 && edge ? pageSize-1 : 0);
}

void scrollList(int delta) {
    const int count = ui.rows().size();
    if (!count) {
        if (delta < 0 && ui.page.offset) flip(-1);
        return;
    }
    if (ui.page.paginated()) {
        if (ui.cursor == 0 && delta < 0) { flip(-1,false,true); return; }
        if (ui.cursor == count-1 && delta > 0) { flip(1); return; }
    } else if (delta == -1 || delta == 1) {
        input::selectList(ui,(ui.cursor+count+delta)%count);
        return;
    }
    input::selectList(ui,ui.cursor+delta);
}

void search() {
    edit(Input::Search,ui.page.searching() ? ui.page.title : "");
}

void focusMenu(bool active) {
    ui.searchFocus=ui.shuffleFocus=false;
    ui.sidebar=active;
    ui.menu=sectionMenu();
}

void togglePause() {
    if (syncJob.reading) syncStop=true;
    stream.paused=!stream.paused;
}

void chooseSong(const Song &item,int index) {
    const bool queued=ui.page.view==View::Queue;
    Page source=ui.page.view==View::Results ? ui.page.searchList(0) : ui.page;
    if (source.view==View::Home) source.category=ui.cursor;
    bool same=queued || (!ui.queue.shuffled && ui.queue.matches(source));
    if (ui.mode==Mode::Music && same && index==ui.queue.index && item.id==ui.playing.id)
        togglePause();
    else begin(queued ? Action::Queued : Action::Play,{},index);
}

void chooseResult() {
    const auto &items=ui.results[ui.cursor].items;
    int index=ui.resultColumn;
    if (index<0 || index>=int(items.size())) return;
    if (index==resultCards) {
        begin(Action::Child,ui.page.searchList(ui.cursor));
        return;
    }
    const auto &item=items[index];
    auto kind=searchGroups[ui.cursor].content;
    if (kind==Content::Songs) chooseSong(item,index);
    else begin(Action::Child,{kind==Content::Artists ? View::Artist : View::Album,item.id,item.title,0,0,item.cover});
}

void chooseHome() {
    if (!ui.homeReady) { begin(Action::Settings); return; }
    int row=ui.cursor, index=ui.columns[row];
    if (index>=int(ui.overview[row].size())) return;
    auto kind=categories[row].content;
    const auto &item=ui.overview[row][index];
    if (kind==Content::Songs) chooseSong(item,index);
    else begin(Action::Child,{kind==Content::Artists ? View::Artist : View::Album,item.id,item.title,0,0,item.cover});
}

void changeTrack(int step, bool automatic) {
    auto &queue=ui.queue;
    int next=0;
    switch (queue.advance(step,automatic,next)) {
        case PlayQueue::Step::End: return;
        case PlayQueue::Step::Page: {
            // Seul le passage de page doit attendre la requête en cours ou
            // la fermeture du clavier. Les titres déjà listés restent jouables.
            if (automatic && (ui.busy || ui.typing)) {
                autoPending=true;
                return;
            }
            auto page=queue.source;
            page.offset+=step*pageSize;
            begin(Action::QueuePage,page,next);
            return;
        }
        case PlayQueue::Step::Track: break;
    }
    if (!ui.settings && !ui.searchFocus && !ui.shuffleFocus) {
        if (ui.page.view==View::Queue) {
            if (!automatic || ui.cursor==queue.index) input::selectList(ui,next);
        } else if (ui.page.view==View::Home && queue.source.view==View::Home &&
                   ui.cursor==queue.source.category && (!automatic || ui.columns[ui.cursor]==queue.index) &&
                   next<int(ui.overview[ui.cursor].size()) && ui.overview[ui.cursor][next].id==queue.tracks[next].id) {
            input::selectHome(ui,ui.cursor,next);
        } else if (!queue.shuffled && queue.matches(ui.page) && (!automatic || ui.cursor==queue.index) &&
                   next<int(ui.songs.size()) && ui.songs[next].id==queue.tracks[next].id) {
            input::selectList(ui,next);
        }
    }
    begin(Action::Queued,{},next);
}

void playPause() {
    if (ui.mode==Mode::Music) togglePause();
    else if (ui.resumeAt>=0) begin(Action::Queued,{},ui.queue.index);
    else if (!ui.busy && !syncJob.reading && !refreshResume) begin(Action::Test);
}

void controls(unsigned keys) {
    if (ui.stopping || !keys) return;
    if (ui.busy || ui.mode==Mode::Test) {
        if (keys & SCE_CTRL_CIRCLE) {
            if (ui.busy) pageStop=true;
            else stop();
        } else if ((keys & SCE_CTRL_SQUARE) && ui.hasTrack() && !signingIn(current.action)) playPause();
        return;
    }
    if (keys & SCE_CTRL_SQUARE) {
        playPause();
        return;
    }
    if (ui.settings) { formControls(keys); return; }
    if (keys & SCE_CTRL_CIRCLE) {
        if (ui.sidebar || ui.searchFocus || ui.shuffleFocus) focusMenu(false);
        else if (!history.empty()) begin(Action::Back, history.back().page, history.back().index);
        else if (ui.mode==Mode::Music && !stream.paused) stop();
        else focusMenu(true);
        return;
    }
    const int step=keys & SCE_CTRL_RTRIGGER ? 1 : (keys & SCE_CTRL_LTRIGGER ? -1 : 0);
    if (step && ui.hasTrack()) { changeTrack(step); return; }
    if (ui.sidebar) {
        if (keys & SCE_CTRL_RIGHT) { focusMenu(false); return; }
        if (keys & SCE_CTRL_UP) ui.menu=(ui.menu+menuCount-1)%menuCount;
        if (keys & SCE_CTRL_DOWN) ui.menu=(ui.menu+1)%menuCount;
        if (keys & SCE_CTRL_CROSS) {
            auto view=static_cast<View>(ui.menu);
            if (view==View::Settings) begin(Action::Settings);
            else if (view==ui.page.view) focusMenu(false);
            else begin(Action::Root,{view,{},{}});
        }
        return;
    }
    if (ui.searchFocus) {
        if (keys & SCE_CTRL_LEFT) focusMenu(true);
        else if (keys & SCE_CTRL_DOWN) {
            if (ui.page.view==View::Results && ui.results[ui.cursor].items.empty()) return;
            ui.searchFocus=false;
            ui.shuffleFocus=ui.canShuffle();
        } else if ((keys & SCE_CTRL_CROSS) || ((keys & SCE_CTRL_TRIANGLE) && ui.page.searching())) search();
        return;
    }
    if (ui.shuffleFocus) {
        if (keys & SCE_CTRL_LEFT) focusMenu(true);
        else if (keys & (SCE_CTRL_UP | SCE_CTRL_RIGHT)) {
            ui.shuffleFocus=false;
            ui.searchFocus=true;
        } else if (keys & SCE_CTRL_DOWN) ui.shuffleFocus=false;
        else if (keys & SCE_CTRL_CROSS) begin(Action::Shuffle,ui.page);
        return;
    }
    if (keys & SCE_CTRL_TRIANGLE) {
        if (ui.page.searching()) search();
        else begin(Action::Refresh,ui.page,ui.cursor);
        return;
    }
    if (ui.page.view==View::Results) {
        if ((keys & SCE_CTRL_LEFT) && !ui.resultColumn) focusMenu(true);
        else if (keys & (SCE_CTRL_UP|SCE_CTRL_DOWN)) input::moveResultRow(ui,keys&SCE_CTRL_UP ? -1 : 1);
        else if (keys & (SCE_CTRL_LEFT|SCE_CTRL_RIGHT))
            input::selectResult(ui,ui.cursor,ui.resultColumn+(keys&SCE_CTRL_LEFT ? -1 : 1));
        else if (keys & SCE_CTRL_CROSS) chooseResult();
        return;
    }
    if (ui.page.view==View::Home) {
        int row=ui.cursor, column=ui.columns[row];
        if ((keys & SCE_CTRL_LEFT) && !column) focusMenu(true);
        else if ((keys & SCE_CTRL_UP) && !row) ui.searchFocus=true;
        else if (keys & (SCE_CTRL_UP|SCE_CTRL_DOWN)) {
            int target=std::min(int(categories.size())-1,row+(keys&SCE_CTRL_UP ? -1 : 1));
            input::selectHome(ui,target,ui.first[target]+column-ui.first[row]);
        } else if (keys & (SCE_CTRL_LEFT|SCE_CTRL_RIGHT))
            input::selectHome(ui,row,column+(keys&SCE_CTRL_LEFT ? -1 : 1));
        else if (keys & SCE_CTRL_CROSS) chooseHome();
        return;
    }
    if (keys & SCE_CTRL_LEFT) { focusMenu(true); return; }
    if ((keys & SCE_CTRL_UP) && !ui.cursor && ui.canShuffle()) {
        ui.shuffleFocus=true;
        return;
    }
    if ((keys & SCE_CTRL_RIGHT) || ((keys & SCE_CTRL_UP) && !ui.cursor && !ui.page.offset)) {
        ui.searchFocus=true;
        return;
    }
    const int count=ui.rows().size();
    if (step && ui.page.view==View::Albums) { flip(step); return; }
    if (keys & SCE_CTRL_UP) { scrollList(-1); return; }
    if (keys & SCE_CTRL_DOWN) { scrollList(1); return; }
    if (!count) return;
    if (ui.cursor<0 || ui.cursor>=count) input::selectList(ui,ui.cursor);
    if (step && ui.page.playable()) {
        if (ui.page.catalog() && (ui.cursor+step<0 || ui.cursor+step>=count)) flip(step,true,true);
        else {
            input::selectList(ui,(ui.cursor+count+step)%count);
            chooseSong(ui.rows()[ui.cursor],ui.cursor);
        }
    } else if (step) input::selectList(ui,ui.cursor+5*step);
    else if (keys & SCE_CTRL_CROSS) {
        const auto &item=ui.rows()[ui.cursor];
        if (ui.page.playable()) chooseSong(item,ui.cursor);
        else {
            auto view=ui.page.artists() ? View::Artist :
                      ui.page.view==View::Playlists ? View::Playlist : View::Album;
            begin(Action::Child,{view,item.id,item.title,0,0,item.cover});
        }
    }
}

void commitSeek() {
    int pos=ui.previewTime;
    ui.previewTime=-1;
    stickSeeking=false;
    if (pos<0 || !ui.hasTrack() || ui.stopping || ui.busy) return;
    seekPaused=ui.resumeAt>=0 || stream.paused;
    begin(Action::Seek,{},pos);
}

void gesture(input::Event e) {
    using input::Kind;
    if (e.kind==Kind::None || ui.stopping) return;
    const int x=e.x, y=e.y;
    if (ui.busy || ui.mode==Mode::Test) {
        if (e.kind==Kind::Tap && y<52 && x>=192 && x<820) controls(SCE_CTRL_CIRCLE);
        return;
    }
    if (ui.settings) {
        if (e.kind != Kind::Tap) return;
        if (x>=218 && x<=934 && y>=input::languageTop && y<input::languageTop+40) {
            ui.focus=-1;
            if (x>=input::languageLeft)
                chooseLanguage(std::min(2,(x-input::languageLeft)/input::languageWidth));
        } else if (x>=218 && x<=934 && y>=193 && y<193+44*(ui.submitRow()+1)) {
            ui.focus = (y-193)/44;
            controls(SCE_CTRL_CROSS);
        } else if (y>=458 && x<179) controls(SCE_CTRL_CROSS);
        else if (y>=458 && x<356) controls(SCE_CTRL_CIRCLE);
        else if (y>=458 && x<536) controls(SCE_CTRL_SQUARE);
        else if (y>=458 && x>=706 && ui.hasVault) controls(SCE_CTRL_TRIANGLE);
        else if (x<192 && ui.connected) controls(SCE_CTRL_CIRCLE);
        return;
    }
    if (e.kind==Kind::Cancel) { ui.previewTime=-1; stickSeeking=false; return; }
    if (e.kind==Kind::Seek || e.kind==Kind::Commit) {
        if (!ui.hasTrack() || stickSeeking) return;
        ui.previewTime=input::seekSecond(x,ui.playing.seconds);
        if (e.kind==Kind::Commit) commitSeek();
        return;
    }
    const bool home=ui.page.view==View::Home;
    if (e.kind==Kind::DragHome || e.kind==Kind::Slider) {
        if (!home) return;
        focusMenu(false);
        ui.homeScroll=e.kind==Kind::Slider ? input::sliderOffset(y) :
                      std::clamp(ui.homeScroll+e.step,0,input::maxScroll);
        int start=(ui.homeScroll+input::rowStep-1)/input::rowStep;
        ui.cursor=std::clamp(ui.cursor,start,ui.homeScroll/input::rowStep+1);
        return;
    }
    if (e.kind==Kind::DragList || e.kind==Kind::ListSlider) {
        if (!home) {
            focusMenu(false);
            input::scrollTo(ui,e.step);
        }
        return;
    }
    if (e.kind==Kind::Page) {
        focusMenu(false);
        if (ui.page.view==View::Results) {
            int row=input::resultRow(y);
            if (row>=0 && ui.results[row].items.size()>resultCards) {
                input::selectResult(ui,row,resultCards);
                chooseResult();
            }
        } else if (home) {
            int row=input::homeRow(y,ui.homeScroll);
            if (row<0) return;
            int first=std::clamp(ui.first[row]+input::columns*e.step,0,
                                 std::max(0,int(ui.overview[row].size())-input::columns));
            ui.first[row]=first;
            input::selectHome(ui,row,first);
        } else if (ui.page.paginated()) flip(e.step);
        else scrollList(e.step*input::visible);
        return;
    }
    if (y>=458) {
        if (x>=394 && x<566 && (ui.hasTrack() || ui.page.playable() || ui.resultSong() ||
            (home && categories[ui.cursor].content==Content::Songs))) {
            focusMenu(false);
            if (x<452) controls(SCE_CTRL_LTRIGGER);
            else if (x>508) controls(SCE_CTRL_RTRIGGER);
            else if (ui.hasTrack()) playPause();
            else controls(SCE_CTRL_CROSS);
        }
        return;
    }
    if (x<192) {
        for (int i=0; i<menuCount; ++i) {
            if (std::abs(y-input::menuY(i)) < 19) {
                ui.menu=i;
                ui.sidebar=true;
                controls(SCE_CTRL_CROSS);
                break;
            }
        }
        return;
    }
    focusMenu(false);
    if (y<52) {
        if (x>=460 && x<(ui.page.view==View::Results ? 935 : 620)) search();
        else if (x<455 && !history.empty()) controls(SCE_CTRL_CIRCLE);
    } else if (ui.page.view==View::Results) {
        int col=input::resultHit(ui,x,y);
        if (col>=0) {
            input::selectResult(ui,input::resultRow(y),col);
            chooseResult();
        }
    } else if (home) {
        int r=input::homeRow(y,ui.homeScroll), col=input::homeColumn(x);
        if (r<0 || col<0) return;
        if (!ui.homeReady) { begin(Action::Settings); return; }
        if ((y-input::homeY+ui.homeScroll)%input::rowStep<31) {
            ui.cursor=r;
            begin(Action::Child,{View::Highlights,{},{},0,r});
        } else if (ui.first[r]+col<int(ui.overview[r].size())) {
            input::selectHome(ui,r,ui.first[r]+col);
            chooseHome();
        }
    } else if (ui.canShuffle() && x>=input::shuffleLeft && x<input::shuffleLeft+input::shuffleWidth &&
               y>=input::shuffleTop && y<input::shuffleTop+input::shuffleHeight) {
        begin(Action::Shuffle,ui.page);
    } else if (y>=181 && y<input::firstRow && ui.page.paginated() && x>=775) {
        if (x<819) flip(-1);
        else if (x>=892) flip(1);
    } else if (y>=input::firstRow && y<input::firstRow+input::visible*input::rowHeight) {
        int row=input::listRow(ui,y);
        if (row>=0) {
            input::selectList(ui,row);
            controls(SCE_CTRL_CROSS);
        }
    }
}

struct TouchPanel {
    input::Finger finger;
    SceTouchPanelInfo area{};
    bool enabled=false;
    void start() {
        enabled = sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT,SCE_TOUCH_SAMPLING_STATE_START)>=0;
        if (sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT,&area)<0 || area.maxDispX<=area.minDispX || area.maxDispY<=area.minDispY) {
            area.minDispX=area.minDispY=0;
            area.maxDispX=1919; area.maxDispY=1087;
        }
    }
    void poll() {
        SceTouchData data{};
        if (!enabled || sceTouchPeek(SCE_TOUCH_PORT_FRONT,&data,1)<=0) return;
        auto point=data.report[0];
        int x=(int(point.x)-area.minDispX)*960/(1+area.maxDispX-area.minDispX);
        int y=(int(point.y)-area.minDispY)*544/(1+area.maxDispY-area.minDispY);
        bool home=ui.page.view==View::Home;
        gesture(finger.update(data.reportNum,std::clamp(x,0,959),std::clamp(y,0,543),
                              !ui.settings && home,
                              !ui.settings && ui.hasTrack() && ui.playing.seconds>0,
                              home ? ui.homeScroll : ui.listScroll,ui.settings ? 0 : int(ui.rows().size()),
                              !ui.settings && ui.page.paginated(),!ui.settings && ui.page.view==View::Results));
    }
};

unsigned leftStick(const SceCtrlData &pad) {
    using input::Move;
    switch (input::stick(pad.lx,pad.ly)) {
        case Move::Up: return SCE_CTRL_UP;
        case Move::Down: return SCE_CTRL_DOWN;
        case Move::Left: return SCE_CTRL_LEFT;
        case Move::Right: return SCE_CTRL_RIGHT;
        default: return 0;
    }
}

void rightStick(input::Move move) {
    using input::Move;
    static auto previous=Move::None;
    static int held=0;
    if (!ui.hasTrack() || ui.busy || ui.settings || ui.stopping || ui.playing.seconds<=0) {
        previous=Move::None;
        return;
    }
    if (move!=Move::Left && move!=Move::Right) {
        if (stickSeeking) commitSeek();
        previous=Move::None;
        return;
    }
    if (!stickSeeking && ui.previewTime>=0) return;
    if (move!=previous || !stickSeeking) held=0;
    previous=move;
    if (held++%12) return;
    int pos=stickSeeking ? ui.previewTime : ui.resumeAt>=0 ? ui.resumeAt : int(stream.samples/Stream::rate);
    stickSeeking=true;
    ui.previewTime=std::clamp(pos+(move==Move::Right ? 5 : -5),0,ui.playing.seconds-1);
}
} // namespace

int main() {
    initKeyboard();
    if (!initScreen()) { closeKeyboard(); return 1; }
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir("ux0:data/VitaKoel", 0777);
    int lang=0;
    bool french=sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG,&lang)>=0 &&
                lang==SCE_SYSTEM_PARAM_LANG_FRENCH;
    language::init("ux0:data/VitaKoel/language.txt",french);
    network.init();
    settings();
    if (ui.hasVault) begin(Action::Saved);
    else if (vault::stored(previousFile)) ui.message = tr("Version " VK_VERSION " · Reconnecte ton compte Koel une fois.","Version " VK_VERSION " · Sign in to Koel once more.");
    TouchPanel panel;
    panel.start();
    bool analog=sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG)>=0;
    constexpr unsigned directions=SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT;
    constexpr unsigned actions=directions | SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE | SCE_CTRL_SQUARE |
                               SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER;
    unsigned last=0, frame=0, held=0;
    // Le cycle de vie est géré par le système via le bouton PS.
    for (;;) {
        // Une direction maintenue ne doit pas sauter une ligne dès la fin
        // d'une requête. Reprendre le délai initial une fois la page affichée.
        if (ui.busy || ui.stopping) held=0;
        finish();
        artwork();
        SceCtrlData pad{};
        bool havePad=sceCtrlPeekBufferPositive(0,&pad,1)>0;
        unsigned buttons=havePad ? pad.buttons & actions : 0;
        if (analog && havePad && !(buttons & directions)) buttons|=leftStick(pad);
        unsigned pressed=buttons & ~last;
        last=buttons;
        if (ui.typing) {
            panel.finger.reset();
            readKeyboard();
            held=0;
        } else {
            unsigned direction=last & (SCE_CTRL_UP | SCE_CTRL_DOWN);
            if (!ui.sidebar && !ui.settings && (ui.page.view==View::Home || ui.page.view==View::Results))
                direction |= last & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
            if (!direction || (pressed & direction)) held=0;
            else if (++held>=22 && held%5==0) pressed |= direction;
            if (pressed) {
                panel.finger.reset();
                ui.previewTime=-1;
                stickSeeking=false;
                controls(pressed);
            } else {
                if (analog && havePad) rightStick(input::seekStick(pad.rx,pad.ry));
                panel.poll();
            }
        }
        syncProgress();
        ui.seeking=ui.mode==Mode::Music && stream.seeking;
        ui.samples=ui.resumeAt>=0 ? unsigned(ui.resumeAt)*Stream::rate : stream.samples.load();
        ui.paused=ui.resumeAt>=0 || stream.paused;
        if ((ui.busy || (ui.mode==Mode::Music && !ui.paused)) && ++frame%120==0)
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        drawScreen(ui);
        if (checkFirstFrame) {
            libraryStatus("rendered",ui.page.offset,int(ui.rows().size()));
            checkFirstFrame=false;
        }
    }
}
