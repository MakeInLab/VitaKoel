#include "language.hpp"
#include "koel.hpp"
#include "resume.hpp"
#include "tls.hpp"

#include <curl/curl.h>
#include <jsoncpp/json/json.h>
#include <cstdio>
#include <algorithm>
#include <fstream>
#include <memory>
#include <new>
#include <unordered_set>

namespace {
bool parse(const std::string &text, Json::Value &value) {
    Json::CharReaderBuilder options;
    options["stackLimit"] = 48;
    options["failIfExtra"] = true;
    options["rejectDupKeys"] = true;
    std::unique_ptr<Json::CharReader> reader(options.newCharReader());
    try {
        return reader->parse(text.data(), text.data() + text.size(), &value, nullptr)
            && value.isObject();
    } catch (const Json::Exception &) {
        // JsonCpp peut lever une exception si sa limite de profondeur est atteinte.
        return false;
    }
}

std::string field(const Json::Value &object, const char *name) {
    const char *begin=nullptr,*end=nullptr;
    if (!object.isObject() || !object[name].getString(&begin,&end) || !begin ||
        end-begin>1024 || std::find(begin,end,'\0')!=end) return {};
    std::string value(begin,end);
    for (char &c : value) if (static_cast<unsigned char>(c) < 32) c = ' ';
    return value;
}

std::string coverId(const Json::Value &item) {
    return item["coverArt"].isUInt64() ? item["coverArt"].asString() : field(item,"coverArt");
}

// Le moteur de texte Vita convertit les chaînes en UCS-2. Ne lui transmettre
// que des caractères complets et représentables, sans toucher aux ID ni aux clés.
std::string displayField(const Json::Value &object,const char *name) {
    auto raw=field(object,name);
    std::string out;
    out.reserve(std::min<size_t>(raw.size(),192));
    for (size_t i=0;i<raw.size() && out.size()<192;) {
        const unsigned char c=raw[i];
        if (c<0x80) {
            out+=raw[i++];
            continue;
        }
        size_t n=c<0xc2 || c>0xf4 ? 1 : c<0xe0 ? 2 : c<0xf0 ? 3 : 4;
        bool valid=n>1 && i+n<=raw.size();
        for (size_t j=1;valid && j<n;++j)
            valid=(raw[i+j]&0xc0)==0x80;
        if (valid && n==3) {
            auto second=static_cast<unsigned char>(raw[i+1]);
            valid=!(c==0xe0 && second<0xa0) && !(c==0xed && second>=0xa0);
        }
        if (!valid || n==4) {
            out+='?';
            i+=valid ? n : 1;
        } else {
            if (out.size()+n>192) break;
            out.append(raw,i,n);
            i+=n;
        }
    }
    return out;
}

struct Request {
    CURL *curl;
    const std::atomic<bool> &stop;
    Receiver receive;
    void *target;
    bool audio;
    const char *error = nullptr;
};

int progress(void *data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<Request *>(data)->stop.load() ? 1 : 0;
}

size_t writeChunk(char *ptr, size_t size, size_t count, void *data) {
    auto &r = *static_cast<Request *>(data);
    size_t n = size * count;
    if (r.stop) return 0;
    long status = 0;
    curl_easy_getinfo(r.curl, CURLINFO_RESPONSE_CODE, &status);
    if (status != 200 && status != 206) return 0;
    char *type = nullptr;
    curl_easy_getinfo(r.curl, CURLINFO_CONTENT_TYPE, &type);
    if (r.audio && type && (std::string(type).find("text/") == 0
            || std::string(type).find("json") != std::string::npos
            || std::string(type).find("xml") != std::string::npos)) {
        r.error = tr("Koel a renvoyé un message au lieu du son.","Koel returned a message instead of audio.");
        return 0;
    }
    try {
        if (r.receive(r.target,reinterpret_cast<unsigned char *>(ptr),n)) return n;
        r.error = r.audio ? tr("Lecture interrompue.","Playback interrupted.") : tr("Réponse trop volumineuse.","Response too large.");
    } catch (const std::bad_alloc &) {
        // Ne pas propager d'exception C++ au travers du rappel C de libcurl.
        r.error=tr("Mémoire insuffisante.","Out of memory.");
    }
    return 0;
}


#ifndef VK_VERSION
#define VK_VERSION "test"
#endif

std::string encode(const std::string &s) {
    char *p = curl_easy_escape(nullptr, s.data(), static_cast<int>(s.size()));
    std::string encoded = p ? p : "";
    curl_free(p);
    return encoded;
}

// Une seule implémentation HTTPS pour les deux API. Un jeton Koel ne doit
// jamais être envoyé à /rest, ni suivre une redirection vers un autre site.
std::string transfer(const std::string &server, const std::string &path, const std::string &method,
                     const std::string &verb, const std::string &body, const std::string &bearer,
                     const std::atomic<bool> &stop, Receiver receive, void *target, bool audio = false,
                     long *responseCode = nullptr) {
    if (stop) return {};
    TlsReport tls;
    const bool artwork = method=="getCoverArt";
    const bool playbackUpdate=method=="queue" || method=="getPlayQueue" || method=="getSong" || method=="savePlayQueue";
    tls.channel=playbackUpdate ? 3 : audio ? 1 : artwork ? 2 : 0;
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
    if (!audio) {
        headers.reset(curl_slist_append(nullptr, artwork ? "Accept: image/*" : "Accept: application/json"));
        if (!headers) return tr("Mémoire insuffisante.","Out of memory.");
    }
    if (verb=="PUT") {
        auto *next=curl_slist_append(headers.get(), "Content-Type: application/json");
        if (!next) return tr("Mémoire insuffisante.","Out of memory.");
    }
    if (!bearer.empty()) {
        if (bearer.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~+/=|") != std::string::npos)
            return tr("Jeton Koel invalide.","Invalid Koel token.");
        std::string auth = "Authorization: Bearer " + bearer;
        if (!curl_slist_append(headers.get(), auth.c_str())) return tr("Mémoire insuffisante.","Out of memory.");
    }
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
    CURL *curl = handle.get();
    if (!curl) return tr("Impossible de démarrer HTTPS.","Could not start HTTPS.");
    const std::string url = server + path;
    Request r{curl, stop, receive, target, audio};
    auto error = configureTls(curl, tls);
    auto set = [&](CURLoption option, auto value) {
        if (!error.empty()) return;
        auto rc = curl_easy_setopt(curl, option, value);
        if (rc != CURLE_OK)
            error = "curl " + std::to_string(rc) + " | option " + std::to_string(option);
    };
    set(CURLOPT_URL, url.c_str());
    if (verb == "POST" || verb == "PUT") set(CURLOPT_POSTFIELDS, body.c_str());
    if (verb == "PUT") set(CURLOPT_CUSTOMREQUEST, "PUT");
    else if (verb == "DELETE") set(CURLOPT_CUSTOMREQUEST, "DELETE");
    if (headers) set(CURLOPT_HTTPHEADER, headers.get());
    set(CURLOPT_USERAGENT, "VitaKoel/" VK_VERSION);
    set(CURLOPT_PROTOCOLS_STR, "https");
    set(CURLOPT_FOLLOWLOCATION, 0L);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_CONNECTTIMEOUT, 12L);
    if (!audio) set(CURLOPT_TIMEOUT, playbackUpdate ? 7L : artwork ? 8L : 25L);
    set(CURLOPT_WRITEFUNCTION, writeChunk);
    set(CURLOPT_WRITEDATA, &r);
    set(CURLOPT_NOPROGRESS, 0L);
    set(CURLOPT_XFERINFOFUNCTION, progress);
    set(CURLOPT_XFERINFODATA, &r);
    if (!error.empty()) return error;

    CURLcode code = curl_easy_perform(curl);
    if (stop) return {};
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    if (responseCode) *responseCode=status;
    if (status >= 300 && status < 400) return tr("Redirection refusée. Vérifie l’URL finale de Koel.","Redirect refused. Check the final Koel URL.");
    if ((status == 401 || status == 403) && path == "/api/overview")
        return tr("Session Koel expirée. Reconnecte-toi dans Paramètres.","Koel session expired. Sign in again under Settings.");
    if (status == 401 || status == 403)
        return bearer.empty() && path.rfind("/api/", 0) == 0
            ? tr("Connexion refusée. Vérifie tes identifiants ou ton code.","Sign-in failed. Check your credentials or code.")
            : tr("Accès refusé par Koel.","Access denied by Koel.");
    if (status == 429) return tr("Trop de tentatives. Patiente une minute.","Too many attempts. Wait a minute.");
    if (status >= 400) return tr("Erreur HTTP ","HTTP error ") + std::to_string(status) + tr(" sur "," on ") + method + ".";
    if (r.error) return r.error;
    switch (code) {
        case CURLE_OK: return status >= 200 && status < 300 ? "" : tr("Réponse HTTP inattendue.","Unexpected HTTP response.");
        case CURLE_OUT_OF_MEMORY:
        case CURLE_PEER_FAILED_VERIFICATION:
        case CURLE_SSL_CONNECT_ERROR:
        case CURLE_SSL_CACERT_BADFILE:
            return tls.describe(curl, code, method);
        case CURLE_COULDNT_RESOLVE_HOST: return tr("Serveur introuvable. Vérifie l’URL et le DNS.","Server not found. Check the URL and DNS.");
        case CURLE_COULDNT_CONNECT: return tr("Connexion impossible. Vérifie le Wi-Fi et le port.","Could not connect. Check Wi-Fi and the port.");
        case CURLE_OPERATION_TIMEDOUT: return tr("Le serveur ne répond pas.","The server is not responding.");
        default: return tr("Erreur réseau ","Network error ") + std::to_string(code) + tr(" sur "," on ") + method + ".";
    }
}


bool collect(void *target, const unsigned char *data, size_t n) {
    auto &text = *static_cast<std::string *>(target);
    if (n > 4 * 1024 * 1024 - text.size()) return false;
    text.append(reinterpret_cast<const char *>(data), n);
    return true;
}

std::string subsonic(const Config &config, const std::string &method, const std::string &args,
                     const std::atomic<bool> &stop, Receiver receive, void *target) {
    auto key = encode(config.apiKey);
    if (key.empty()) return tr("Clé Subsonic absente ou illisible.","Missing or unreadable Subsonic key.");
    return transfer(config.server, "/rest/" + method + ".view", method, "POST",
                    "v=1.16.1&c=VitaKoel&f=json&apiKey=" + key + args, {},
                    stop, receive, target, method == "stream");
}

std::string query(const Config &config, const std::string &method, const std::string &args,
                  const std::atomic<bool> &stop, Json::Value &response) {
    std::string text;
    // Une page de 50 lignes et sa sentinelle n'ont pas besoin du budget de
    // l'index complet. Couper la réception avant de construire l'arbre JSON.
    const bool paged=method=="search3" || method=="getAlbumList2";
    auto collectPage=[](void *target,const unsigned char *data,size_t n) {
        auto &body=*static_cast<std::string *>(target);
        if (n>1024*1024-body.size()) return false;
        body.append(reinterpret_cast<const char *>(data),n);
        return true;
    };
    if (paged) text.reserve(64*1024);
    auto error = subsonic(config, method, args, stop, paged ? +collectPage : collect, &text);
    if (!error.empty() || stop) return error;
    Json::Value root;
    if (!parse(text, root) || !root["subsonic-response"].isObject())
        return tr("Réponse inattendue. Vérifie l’adresse de Koel.","Unexpected response. Check the Koel URL.");
    response = std::move(root["subsonic-response"]);
    if (field(response, "status") != "ok") {
        const auto &err = response["error"];
        int code = err.isObject() && err["code"].isInt() ? err["code"].asInt() : 0;
        if (code == 40 || code == 41 || code == 44) return tr("Accès refusé. Vérifie la clé Subsonic.","Access denied. Check the Subsonic key.");
        return tr("Erreur Subsonic ","Subsonic error ") + std::to_string(code) + tr(" sur "," on ") + method + ".";
    }
    return {};
}

std::string idOf(const Json::Value &item) {
    if (!item.isObject()) return {};
    return item["id"].isUInt64() ? item["id"].asString() : field(item, "id");
}

Song readItem(const Json::Value &s, bool native, bool playable) {
    Song item;
    item.id=idOf(s);
    if (item.id.empty()) return {};
    item.title=displayField(s,playable ? "title" : "name");
    if (native) {
        item.cover=playable ? (s["album_id"].isUInt64() ? s["album_id"].asString() : field(s,"album_id")) : item.id;
        item.artist=displayField(s,"artist_name");
    } else item.cover=coverId(s);
    if (item.artist.empty()) item.artist=displayField(s,"artist");
    item.album=displayField(s,native ? "album_name" : "album");
    item.format=field(s,"suffix");
    const auto &duration=s[native ? "length" : "duration"];
    if (duration.isNumeric()) {
        double seconds=duration.asDouble();
        if (seconds>0 && seconds<86400) item.seconds=int(seconds+(native ? .5 : 0));
    }
    return item;
}

Song listItem(const Json::Value &s, bool playable, bool artist) {
    auto item=readItem(s,false,playable);
    if (!playable && !item.id.empty()) {
        const auto &count=s[artist ? "albumCount" : "songCount"];
        if (count.isUInt()) item.itemCount=count.asUInt();
    }
    return item;
}

// Un seul appel pour l'aperçu. Ensuite, demander uniquement la rubrique
// ouverte, avec son propre décalage. La 51e ligne indique la page suivante.
std::string searchArgs(const std::string &encoded,int group,int offset) {
    std::string args="&query="+encoded;
    for (int i=0;i<int(searchGroups.size());++i) {
        const std::string key=searchGroups[i].key;
        bool requested=group<0 || group==i;
        args+="&"+key+"Count="+std::to_string(requested ? pageSize+1 : 0);
        if (requested) args+="&"+key+"Offset="+std::to_string(offset);
    }
    return args;
}

const Json::Value &payload(const Json::Value &root) {
    return root["data"].isObject() ? root["data"] : root;
}

void trim(std::string &s) {
    s.erase(0, s.find_first_not_of(" \t\r\n"));
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
}
} // namespace

std::string normalizeServer(std::string &url) {
    trim(url);
    while (!url.empty() && url.back() == '/') url.pop_back();
    if (url.size() <= 8 || url.size() > 512 || url.rfind("https://", 0) != 0 ||
        url[8] == '/' || url.find_first_of("?#@\\") != std::string::npos ||
        std::any_of(url.begin(), url.end(), [](unsigned char ch){ return ch <= 32 || ch == 127; }))
        return tr("Indique l’adresse HTTPS de Koel, sans /rest.","Enter the Koel HTTPS URL without /rest.");
    std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> u(curl_url(), curl_url_cleanup);
    if (!u || curl_url_set(u.get(), CURLUPART_URL, url.c_str(), CURLU_DISALLOW_USER) != CURLUE_OK)
        return tr("Adresse du serveur invalide.","Invalid server address.");
    return {};
}

std::string readLegacyConfig(const char *path, Config &out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        // Récupération après une interruption pendant le remplacement.
        file.open(std::string(path) + ".bak", std::ios::binary);
        if (!file) return tr("Aucune connexion enregistrée.","No saved account.");
    }
    char data[4096];
    file.read(data, sizeof data);
    Json::Value obj;
    if (file.gcount() == sizeof data || !parse(std::string(data, file.gcount()), obj))
        return tr("Configuration illisible. Reconnecte-toi.","Unreadable settings. Sign in again.");
    if (obj.size() != 2 || !obj.isMember("server") || !obj.isMember("apiKey"))
        return tr("Configuration non reconnue. Reconnecte-toi.","Unknown settings format. Sign in again.");
    auto server = field(obj, "server");
    auto key = field(obj, "apiKey");
    auto error = normalizeServer(server);
    if (!error.empty()) return error;
    if (server == "https://musique.example.org" || key.empty() || key.rfind("REMPLACER_", 0) == 0)
        return tr("Renseigne ton serveur et tes identifiants.","Enter your server and credentials.");
    out = {server, key};
    return {};
}

std::string authenticate(Login &login, Config &out, const std::atomic<bool> &stop) {
    std::string secret;
    secret.swap(login.secret);
    auto error = normalizeServer(login.server);
    if (!error.empty()) return error;
    Config candidate{login.server, {}};
    if (login.useKey) {
        trim(secret);
        if (secret.empty() || secret.size() > 1024) return tr("Saisis ta clé Subsonic.","Enter your Subsonic key.");
        candidate.apiKey = secret;
    } else {
        trim(login.email);
        const bool second = !login.challenge.empty();
        if (secret.empty() || (!second && login.email.find('@') == std::string::npos))
            return second ? tr("Saisis le code de vérification.","Enter the verification code.") : tr("Saisis ton e-mail et ton mot de passe.","Enter your email and password.");
        std::string body = second
            ? "login_token=" + encode(login.challenge) + "&code=" + encode(secret)
            : "email=" + encode(login.email) + "&password=" + encode(secret);
        std::string text;
        error = transfer(candidate.server, second ? "/api/me/two-factor-challenge" : "/api/me",
                         tr("connexion","sign-in"), "POST", body, {}, stop, collect, &text);
        if (!error.empty() || stop) return error;
        Json::Value result;
        if (!parse(text, result)) return tr("Réponse Koel inattendue. Essaie la clé Subsonic.","Unexpected Koel response. Try a Subsonic key.");
        const auto &auth = payload(result);
        if (auth["two_factor"].isBool() && auth["two_factor"].asBool()) {
            login.challenge = field(auth, "login_token");
            return login.challenge.empty() ? tr("Défi 2FA indisponible. Essaie la clé Subsonic.","2FA unavailable. Try a Subsonic key.") : "";
        }
        login.challenge.clear();
        const auto token = field(auth, "token");
        if (token.empty()) return tr("Jeton Koel absent. Essaie la clé Subsonic.","Missing Koel token. Try a Subsonic key.");
        text.clear();
        error = transfer(candidate.server, "/api/me", tr("profil","profile"), "GET", {}, token, stop, collect, &text);
        Json::Value profile;
        if (error.empty() && !stop && parse(text, profile))
            candidate.apiKey = field(payload(profile), "subsonic_api_key");
        if (stop || !error.empty() || candidate.apiKey.empty()) {
            text.clear();
            transfer(candidate.server, "/api/me", tr("déconnexion","sign-out"), "DELETE", {}, token, stop, collect, &text);
            if (stop || !error.empty()) return error;
            return tr("Clé absente du profil. Utilise le mode Clé Subsonic.","Key missing from profile. Use Subsonic key mode.");
        }
        candidate.token = token;
    }
    Json::Value ping;
    error = query(candidate, "ping", {}, stop, ping);
    if (error.empty() && !stop) out = std::move(candidate);
    else if (!candidate.token.empty() && !stop) {
        std::string ignored;
        transfer(candidate.server, "/api/me", tr("déconnexion","sign-out"), "DELETE", {}, candidate.token,
                 stop, collect, &ignored);
    }
    return error;
}

std::string loadOverview(const Config &config, Overview &out, const std::atomic<bool> &stop) {
    if (config.token.empty()) return tr("Pour l’accueil personnalisé, connecte ton compte dans Paramètres.","For a personalized home page, sign in under Settings.");
    std::string text;
    auto error = transfer(config.server, "/api/overview", tr("accueil","home"), "GET", {}, config.token,
                          stop, collect, &text);
    if (stop) return {};
    if (!error.empty()) return error;

    Json::Value document;
    if (!parse(text,document)) return tr("Réponse inattendue sur l’accueil Koel.","Unexpected Koel home page response.");
    const auto &root = payload(document);
    Overview rows;
    bool recognized = false;
    for (size_t i=0; i<categories.size(); ++i) {
        const auto &category = categories[i];
        const auto &value = root[category.key];
        const auto &list = value.isObject() ? value["data"] : value;
        if (!list.isArray()) continue;
        recognized = true;
        for (const auto &s : list) {
            if (stop) return {};
            auto row=readItem(s,true,category.content==Content::Songs);
            if (row.id.empty()) continue;
            rows[i].push_back(std::move(row));
            if (rows[i].size() == 100) break;
        }
    }
    if (!recognized) return tr("Rubriques indisponibles avec cette version de Koel.","Home sections unavailable in this Koel version.");
    out = std::move(rows);
    return {};
}

bool loadCover(const Config &config, const std::string &id, std::vector<unsigned char> &data,
               const std::atomic<bool> &stop) {
    data.clear();
    auto encoded=encode(id);
    if (encoded.empty()) return false;
    auto collectImage=[](void *target,const unsigned char *p,size_t n) {
        auto &v=*static_cast<std::vector<unsigned char> *>(target);
        if (n>2*1024*1024-v.size()) return false;
        v.insert(v.end(),p,p+n);
        return true;
    };
    auto err=subsonic(config,"getCoverArt","&id="+encoded+"&size=144",stop,collectImage,&data);
    return !stop && err.empty() && !data.empty();
}

std::string loadSearch(const Config &config,const std::string &term,SearchResults &out,
                       const std::atomic<bool> &stop) {
    auto encoded=encode(term);
    if (encoded.empty()) return tr("Saisis un terme à rechercher.","Enter a search term.");
    Json::Value response;
    auto error=query(config,"search3",searchArgs(encoded,-1,0),stop,response);
    if (!error.empty() || stop) return error;
    const auto &result=response["searchResult3"];
    if (!result.isObject() && !(result.isArray() && result.empty()))
        return tr("Résultats de recherche illisibles.","Could not read the search results.");
    SearchResults groups;
    if (result.isObject()) {
        for (size_t i=0;i<groups.size();++i) {
            const auto &type=searchGroups[i];
            const auto &list=result[type.key];
            if (list.isNull()) continue;
            if (!list.isArray()) return tr("Liste Koel illisible.","Could not read the Koel list.");
            auto &group=groups[i];
            for (const auto &row:list) {
                if (stop) return {};
                auto item=listItem(row,type.content==Content::Songs,type.content==Content::Artists);
                if (item.id.empty()) continue;
                if (group.items.size()==pageSize) { group.more=true; break; }
                group.items.push_back(std::move(item));
            }
        }
    }
    if (!stop) out=std::move(groups);
    return {};
}

std::string loadPage(const Config &config, const Page &page, std::vector<Song> &rows,
                     const std::atomic<bool> &stop, std::string *bannerCover) {
    std::string method, args, group, list;
    switch (page.view) {
        case View::Random:
            method = "getRandomSongs"; group = "randomSongs"; list = "song"; args = "&size=20"; break;
        case View::Library:
        case View::Search: {
            // Koel énumère la collection visible par cet utilisateur avec une requête vide.
            const int type=page.view==View::Search ? page.category : 0;
            if (type<0 || type>=int(searchGroups.size())) return tr("Rubrique inconnue.","Unknown section.");
            auto term = page.view == View::Search ? encode(page.title) : "%22%22";
            if (term.empty()) return tr("Saisis un terme à rechercher.","Enter a search term.");
            method="search3"; group="searchResult3"; list=searchGroups[type].key;
            args=searchArgs(term,type,page.offset);
            break;
        }
        case View::Albums:
            method = "getAlbumList2"; group = "albumList2"; list = "album";
            args = "&type=alphabeticalByName&size=" + std::to_string(pageSize + 1)
                 + "&offset=" + std::to_string(page.offset);
            break;
        case View::Artists:
            method = "getArtists"; group = "artists"; list = "index"; break;
        case View::Playlists:
            method = "getPlaylists"; group = "playlists"; list = "playlist"; break;
        case View::Favorites:
            method = "getStarred2"; group = "starred2"; list = "song"; break;
        case View::Artist:
            method = "getArtist"; group = "artist"; list = "album"; break;
        case View::Album:
            method = "getAlbum"; group = "album"; list = "song"; break;
        case View::Playlist:
            method = "getPlaylist"; group = "playlist"; list = "entry"; break;
        default: return tr("Page inconnue.","Unknown page.");
    }
    if (!page.id.empty()) args += "&id=" + encode(page.id);
    Json::Value response;
    auto error = query(config, method, args, stop, response);
    if (!error.empty() || stop) return error;
    if (!response[group].isObject() && !response[group].isArray())
        return tr("Réponse incomplète sur ","Incomplete response on ") + method + ".";
    std::vector<Song> items;
    if (page.paginated()) items.reserve(pageSize+1);
    auto append = [&](const Json::Value &s) {
        auto item=listItem(s,page.playable(),page.artists());
        if (!item.id.empty()) items.push_back(std::move(item));
    };
    if (response[group].isObject()) {
        const auto &array = response[group][list];
        if (!array.isNull() && !array.isArray()) return tr("Liste Koel illisible.","Could not read the Koel list.");
        for (const auto &s : array) {
            if (stop) return {};
            if (page.view == View::Artists) {
                if (s.isObject() && s["artist"].isArray())
                    for (const auto &artist : s["artist"]) append(artist);
            } else append(s);
            if (page.paginated() && items.size()>=pageSize+1) break;
            if (page.view == View::Random && items.size() == 20) break;
        }
    }
    if (page.view==View::Artist && bannerCover) {
        const auto &artist=response[group];
        // Un portrait absent ne doit pas être remplacé par le premier album.
        if (artist.isObject() && artist.isMember("coverArt")) *bannerCover=coverId(artist);
        else *bannerCover=page.cover.empty() ? page.id : page.cover;
    } else if (page.view==View::Album && bannerCover) {
        const auto &album=response[group];
        // Koel peut donner la pochette sur la fiche, dans la liste des
        // albums ou sur les pistes. Un champ explicitement vide fait foi.
        std::string key;
        if (album.isObject() && album.isMember("coverArt")) key=coverId(album);
        else {
            key=page.cover;
            if (key.empty() || key==page.id) {
                for (const auto &song:items) if (!song.cover.empty()) {
                    key=song.cover;
                    break;
                }
            }
            if (key.empty()) key=page.id;
        }
        *bannerCover=std::move(key);
    }
    rows = std::move(items);
    return {};
}

std::string loadArtistTracks(const Config &config, const std::vector<Song> &albums,
                             std::vector<Song> &rows, const std::atomic<bool> &stop,
                             std::atomic<int> &albumsDone) {
    // Une seule réponse JSON en mémoire à la fois. Ne publier la liste
    // qu'une fois tous les albums reçus, sans erreur ni annulation.
    std::unordered_set<std::string> seen;
    std::vector<Song> tracks;
    for (const auto &album : albums) {
        if (stop) return {};
        std::vector<Song> songs;
        auto error = loadPage(config, {View::Album, album.id, {}}, songs, stop);
        if (!error.empty() || stop) return error;
        for (auto &song : songs)
            if (seen.insert(song.id).second) tracks.push_back(std::move(song));
        ++albumsDone;
    }
    if (!stop) rows = std::move(tracks);
    return {};
}

std::string loadSongs(const Config &config, std::vector<Song> &songs,
                      const std::atomic<bool> &stop) {
    Json::Value response;
    auto error = query(config, "ping", {}, stop, response);
    if (!error.empty() || stop) return error;
    return loadPage(config, {View::Random, {}, {}}, songs, stop);
}

std::string streamSong(const Config &config, const Song &song, const std::atomic<bool> &stop,
                       Receiver receive, void *target) {
    auto id = encode(song.id);
    if (id.empty()) return tr("Encodage du titre impossible.","Could not encode the track ID.");
    return subsonic(config, "stream", "&format=raw&id=" + id, stop, receive, target);
}

namespace {
bool queueRequest(const Config &config,bool &useSubsonic,const std::atomic<bool> &stop,
                  const char *path,const Json::Value &value,std::string &reply) {
    Json::StreamWriterBuilder writer;
    writer["indentation"]="";
    const bool read=value.isNull();
    long status=0;
    reply.clear();
    auto error=transfer(config.server,path,"queue",read ? "GET" : "PUT",
                        read ? "" : Json::writeString(writer,value),
                        config.token,stop,collect,&reply,false,&status);
    // Les écritures natives de Koel 10 répondent sans contenu.
    // Une page HTML de connexion avec HTTP 200 ne vaut pas confirmation.
    if (status==404 || status==405 || status==401) useSubsonic=true;
    return !stop && error.empty() && status==(read ? 200 : 204);
}

bool readOrder(const Json::Value &list,bool native,std::vector<Song> &tracks,const std::atomic<bool> &stop) {
    if (!list.isArray()) return false;
    tracks.reserve(list.size());
    for (const auto &entry:list) {
        if (stop) return false;
        auto song=readItem(entry,native,true);
        if (song.id.empty()) return false; // Ne jamais accepter une file partielle.
        tracks.push_back(std::move(song));
    }
    return true;
}

bool readPosition(const Json::Value &position, bool native, int &seconds) {
    if (!position.isUInt64()) return false;
    auto value=position.asUInt64()/(native ? 1 : 1000);
    if (value>=86400) return false;
    seconds=int(value);
    return true;
}
} // namespace

bool resume::fetch(const Config &config, Remote &remote, bool &useSubsonic,
                   const std::atomic<bool> &stop) {
    if (stop) return false;
    Remote result;
    if (!useSubsonic && !config.token.empty()) {
        std::string reply;
        if (queueRequest(config,useSubsonic,stop,"/api/queue/state",{},reply)) {
            Json::Value root;
            if (!parse(reply,root)) return false;
            const auto &state=payload(root);
            if (!readOrder(state["songs"],true,result.tracks,stop)) return false;
            if (!state["current_song"].isNull()) {
                result.track=readItem(state["current_song"],true,true);
                if (result.track.id.empty() || !readPosition(state["playback_position"],true,result.seconds))
                    return false;
            }
        } else if (!useSubsonic) return false;
    }
    if (useSubsonic || config.token.empty()) {
        Json::Value root;
        if (stop || !query(config,"getPlayQueue",{},stop,root).empty() || stop) return false;
        const auto &queue=root["playQueue"];
        if (!queue.isNull() && !queue.isObject()) return false;
        if (!queue["entry"].isNull() && !readOrder(queue["entry"],false,result.tracks,stop)) return false;
        auto id=queue["current"].isUInt64() ? queue["current"].asString() : field(queue,"current");
        if (!id.empty()) {
            if (!queue["position"].isNull() && !readPosition(queue["position"],false,result.seconds)) return false;
            auto current=std::find_if(result.tracks.begin(),result.tracks.end(),[&](const Song &s){return s.id==id;});
            if (current!=result.tracks.end()) result.track=*current;
            else {
                // Le titre en cours sur Koel peut être extérieur à la file.
                Json::Value detail;
                auto encoded=encode(id);
                if (stop || encoded.empty() || !query(config,"getSong","&id="+encoded,stop,detail).empty()) return false;
                result.track=readItem(detail["song"],false,true);
                if (result.track.id!=id) return false;
            }
        }
    }
    if (stop) return false;
    if (result.track.id.empty() && !result.tracks.empty()) result.track=result.tracks.front();
    const auto &track=result.track;
    if (!track.id.empty() && ((result.seconds>0 && result.seconds>=track.seconds) ||
        track.format=="m4a" || track.format=="mp4")) return false;
    remote=std::move(result);
    return true;
}

bool resume::save(const Config &config, const Point &point, const Order &order,
                  bool &useSubsonic, const std::atomic<bool> &stop) {
    if (stop || point.song.empty() || point.seconds<0) return false;
    if (!useSubsonic && !config.token.empty()) {
        std::string reply;
        if (!order.empty()) {
            Json::Value state;
            auto &songs=state["songs"];
            for (const auto &id:order) {
                if (stop || id.empty()) return false;
                songs.append(id);
            }
            if (!queueRequest(config,useSubsonic,stop,"/api/queue/state",state,reply) && !useSubsonic)
                return false;
        }
        if (!useSubsonic && !stop) {
            Json::Value status;
            status["song"]=point.song;
            status["position"]=point.seconds;
            if (queueRequest(config,useSubsonic,stop,"/api/queue/playback-status",status,reply)) return true;
        }
        if (stop || !useSubsonic) return false;
    }

    // Subsonic écrit toujours la file et le point ensemble. Pour une simple
    // mise à jour de position, conserver le dernier ordre reçu du serveur.
    if (stop || config.apiKey.empty() || order.size()>990) return false;
    auto current=encode(point.song);
    if (current.empty()) return false;
    std::string args;
    auto append=[&](const std::string &id) {
        auto encoded=encode(id);
        if (stop || encoded.empty()) return false;
        args+="&id="+encoded;
        return true;
    };
    if (!order.empty()) {
        for (const auto &id:order) if (!append(id)) return false;
    } else {
        Json::Value state;
        if (!query(config,"getPlayQueue",{},stop,state).empty() || stop) return false;
        const auto &queue=state["playQueue"];
        if (!queue.isNull() && !queue.isObject()) return false;
        const auto &entries=queue["entry"];
        // Garder une marge sous la limite usuelle de variables POST de PHP.
        if (!entries.isNull() && (!entries.isArray() || entries.size()>990)) return false;
        for (const auto &item:entries) if (!append(idOf(item))) return false;
    }
    if (args.empty()) args="&id="+current;
    args+="&current="+current+"&position="+std::to_string(int64_t(point.seconds)*1000);
    Json::Value response;
    return query(config,"savePlayQueue",args,stop,response).empty() && !stop;
}
