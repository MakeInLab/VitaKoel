"""Un faux Koel local. Les morceaux et la clé sont entièrement fictifs."""
import http.server
import json
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading
import urllib.parse
import urllib.request

tracks = {}
secret = "essai+sans&compte=1"
authorization = "Bearer 42|abc.Test"
album = {"id": 11, "coverArt": "avif", "name": "Reflets", "artist": "Test", "songCount": 5}
artist = {"id": "art+&", "coverArt": "avif", "name": "Test", "albumCount": 1}
playlist = {"id": "é+1", "name": "Matin", "songCount": 5}


class Koel(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def respond(self, payload, mime, chunked=False):
        self.send_response(200)
        self.send_header("Content-Type", mime)
        if chunked:
            self.send_header("Transfer-Encoding", "chunked")
        else:
            self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        for i in range(0, len(payload), 3343):
            part = payload[i:i+3343]
            if chunked:
                self.wfile.write(f"{len(part):X}\r\n".encode() + part + b"\r\n")
            else:
                self.wfile.write(part)
        if chunked:
            self.wfile.write(b"0\r\n\r\n")

    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/api/queue/state":
            def native(track):
                return dict(id=track["id"], title=track["title"], length=track["duration"],
                            artist_name=track["artist"], album_name=track["album"], album_id=11)

            auth = self.headers["Authorization"]
            if auth == "Bearer expired":
                self.send_error(401)
                return
            if auth == "Bearer web-long":
                items = [dict(native(tracks["17"]), id=f"web-{i}") for i in range(127)]
                self.respond(json.dumps(dict(songs=items, current_song=items[102], playback_position=5)).encode(),
                             "application/json")
                return
            if auth in ("Bearer web-list", "Bearer web-broken"):
                items = [native(tracks[k]) for k in ("test+2&id", "17", "17")]
                if auth.endswith("broken"):
                    items[1] = None
                self.respond(json.dumps(dict(songs=items, current_song=None, playback_position=0)).encode(),
                             "application/json")
                return
            if auth.startswith("Bearer web-"):
                # État d'un navigateur dont le titre courant est hors de la file.
                position = {"paused": 3, "end": 8, "negative": -1, "overflow": 2**40,
                            "null": None, "invalid": "3"}[auth[11:]]
                state = dict(songs=[native(tracks["17"])], current_song=native(tracks["test+2&id"]),
                             playback_position=position)
                self.respond(json.dumps({"data": state}).encode(), "application/json")
                return
            assert auth == authorization
            songs = [native(tracks[i]) for i in self.server.order]
            current = native(tracks[self.server.current]) if self.server.current else None
            self.respond(json.dumps(dict(songs=songs, current_song=current,
                                         playback_position=self.server.seconds)).encode(), "application/json")
            return
        if self.path == "/api/overview":
            auth = self.headers["Authorization"]
            if auth == "Bearer expired":
                self.send_error(401)
                return
            if auth == "Bearer empty":
                self.respond(b'{"data":{"recently_played_songs":[]}}', "application/json")
                return
            assert auth == authorization
            keys = ("recently_played_songs", "recently_added_albums", "similar_songs", "most_played_albums",
                    "most_played_songs", "most_played_artists", "recently_added_songs", "recently_added_artists")
            values = {}
            for i, key in enumerate(keys):
                item = dict(id=i+10, length=123.1, album_id=21, artist_name="Artiste", album_name="Test")
                item["title" if i%2==0 else "name"] = f"Carte {i}"
                values[key] = [item] if i!=2 else {"data":[item]}
            self.respond(json.dumps(values).encode(),"application/json")
            return
        assert self.path == "/api/me" and self.headers["Authorization"] == authorization
        self.respond(json.dumps({"data": {"subsonic_api_key": secret}}).encode(), "application/json")

    def do_PUT(self):
        assert self.headers["Content-Type"] == "application/json"
        assert self.headers["Accept"] == "application/json" and "?" not in self.path
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        auth = self.headers["Authorization"]
        if auth == "Bearer html":
            self.respond(b"<html>Login</html>", "text/html")
            return
        if auth in ("Bearer expired", "Bearer busy"):
            self.send_error(401 if auth == "Bearer expired" else 503)
            return
        assert auth == authorization
        if self.path == "/api/queue/state":
            expected = [["17", "test+2&id", "17"], ["test+2&id", "17", "17"]]
            assert body == {"songs": expected[len(self.server.queue_writes)]}
            self.server.queue_writes.append(body["songs"])
            self.server.order = body["songs"]
        else:
            assert self.path == "/api/queue/playback-status"
            assert set(body) == {"song", "position"} and body["song"] in tracks
            assert type(body["position"]) is int and self.server.order
            self.server.current = body["song"]
            self.server.seconds = body["position"]
            self.server.saved_positions.append((body["song"], body["position"]))
        self.send_response(204)
        self.end_headers()

    def do_DELETE(self):
        assert self.path == "/api/me" and self.headers["Authorization"] == authorization
        self.server.closed_tokens += 1
        self.send_response(204)
        self.end_headers()

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"])).decode()
        data = dict(urllib.parse.parse_qsl(body))
        assert self.headers["Authorization"] is None
        if self.path.startswith("/api/"):
            assert self.headers["Accept"] == "application/json"
            if self.path == "/api/me":
                if data.get("password") != "Clé+ &=fiction":
                    self.send_error(401)
                    return
                if data["email"] == "demo+2fa@example.org":
                    self.respond(b'{"two_factor":true,"login_token":"X&+"}', "application/json")
                    return
                assert data["email"] == "demo@example.org"
            else:
                assert self.path == "/api/me/two-factor-challenge"
                assert data == {"login_token": "X&+", "code": "001234"}
            self.respond(b'{"token":"42|abc.Test"}', "application/json")
            return
        assert data["f"] == "json" and data["c"] == "VitaKoel" and data["v"] == "1.16.1"
        assert "?" not in self.path
        response = {"status": "ok"}
        if self.path.startswith("/redirect/"):
            self.send_response(307)
            self.send_header("Location", "/rest/ping.view")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if data.get("apiKey") != secret:
            response = {"status": "failed", "error": {"code": 40}}
        elif self.path == "/rest/getPlayQueue.view":
            response["playQueue"] = dict(entry=[tracks[i] for i in self.server.sub_order],
                                         current=self.server.current, position=self.server.seconds * 1000)
        elif self.path == "/rest/getSong.view":
            assert data["id"] == "test+1&id"
            response["song"] = tracks[data["id"]]
            self.server.lookups += 1
        elif self.path == "/rest/savePlayQueue.view":
            ids = urllib.parse.parse_qs(body)["id"]
            expected = ["17", "test+2&id", "17"] if self.server.subsonic_writes == 0 else ["test+2&id", "17", "17"]
            assert ids == expected
            self.server.sub_order = ids
            assert data["current"] == "test+1&id" and data["position"] == "1000"
            self.server.subsonic_writes += 1
        elif self.path == "/rest/getRandomSongs.view":
            assert data["size"] == "20"
            response["randomSongs"] = {"song": list(tracks.values())}
        elif self.path == "/rest/getAlbumList2.view":
            assert data["type"] == "alphabeticalByName" and data["size"] == "51" and data["offset"] == "50"
            response["albumList2"] = {"album": [album]}
        elif self.path == "/rest/search3.view":
            if data["query"] in ("Été mix & +", "solo", "vide", "invalide"):
                result = {}
                for key, base, total in (("song", tracks["17"], 52), ("artist", artist, 53), ("album", album, 54)):
                    count = int(data[key+"Count"])
                    if not count:
                        continue
                    assert count == 51
                    start = int(data[key+"Offset"])
                    assert start in (0, 50)
                    if data["query"] == "Été mix & +":
                        result[key] = [dict(base, id=f"{key}-{j}") for j in range(start, min(start+count, total))]
                    elif data["query"] == "solo" and key == "artist":
                        result[key] = [base]
                    elif data["query"] == "invalide":
                        result[key] = "malformed"
                response["searchResult3"] = result
                self.respond(json.dumps({"subsonic-response": response}).encode(), "application/json")
                return
            assert data["artistCount"] == data["albumCount"] == "0" and data["songCount"] == "51"
            start = int(data["songOffset"])
            if data["query"] == '""':
                rows = [dict(tracks["17"], id=n, title=f"Chanson {n}") for n in range(213)]
                rows[100].update(title="Été 🎵 東京", artist="Zoé", album="É" * 250)
                rows[101].update(artist="A" * 3000, coverArt=1234)
                rows[102].update(artist=None, album={}, duration="0")
            elif data["query"] == "ignore-limit":
                response["searchResult3"] = {"song": [dict(tracks["17"], id=n) for n in range(650)]}
                self.respond(json.dumps({"subsonic-response": response}).encode(), "application/json")
                return
            elif data["query"] == "too-deep":
                self.respond(b'{"x":' + b'['*64 + b']'*64 + b'}', "application/json")
                return
            elif data["query"] == "too-large":
                try:
                    self.respond(b'{"x":"' + b'a'*(1024*1024) + b'"}', "application/json")
                except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                    self.close_connection = True
                return
            elif data["query"] == "Été & +":
                rows = [tracks["17"]]
            else:
                assert data["query"] == "absent"
                rows = []
            response["searchResult3"] = {"song": rows[start:start+51]}
        elif self.path == "/rest/getArtists.view":
            response["artists"] = {"index": [{"name": "T", "artist": [artist]}]}
        elif self.path == "/rest/getArtist.view":
            assert data["id"] in (artist["id"], "multi", "no-art", "hint", "number")
            albums = [album, dict(album, id=12)] if data["id"] == "multi" else [album]
            response["artist"] = dict(artist, album=albums)
            if data["id"] == "no-art":
                response["artist"]["coverArt"] = None
            if data["id"] == "number":
                response["artist"]["coverArt"] = 42
            if data["id"] == "hint":
                response["artist"].pop("coverArt")
        elif self.path == "/rest/getAlbum.view":
            assert data["id"] in (str(album["id"]), "12", "no-art", "song-art", "number", "empty-album")
            songs = list(tracks.values())
            if data["id"] == "12":
                songs = [songs[0], dict(songs[1], id="unique")]
            # Le groupe d'albums de test a des pochettes, ces pistes n'en ont pas.
            songs = [{k: v for k, v in s.items() if k != "coverArt"} for s in songs]
            response["album"] = dict(album, song=songs)
            response["album"].pop("coverArt")
            if data["id"] == "no-art":
                response["album"]["coverArt"] = None
            elif data["id"] == "song-art":
                response["album"]["song"] = [songs[0], dict(songs[1], coverArt="png")]
            elif data["id"] == "number":
                response["album"]["coverArt"] = 123
            elif data["id"] == "empty-album":
                response["album"].update(coverArt="webp", song=[])
        elif self.path == "/rest/getPlaylists.view":
            response["playlists"] = {"playlist": [playlist]}
        elif self.path == "/rest/getPlaylist.view":
            assert data["id"] == playlist["id"]
            response["playlist"] = dict(playlist, entry=list(tracks.values()))
        elif self.path == "/rest/getStarred2.view":
            response["starred2"] = {"song": [tracks["17"]]}
        elif self.path == "/rest/getCoverArt.view":
            assert data["size"] == "144" and self.headers["Accept"] == "image/*"
            assert data["id"] in ("jpg", "png", "webp", "blank", "avif", "avif10", "wide")
            self.respond(Path("art."+data["id"]).read_bytes(), "image/"+data["id"])
            return
        elif self.path == "/rest/stream.view":
            assert data["format"] == "raw"
            fmt = tracks[data["id"]]["suffix"]
            audio = Path("tone." + fmt).read_bytes()
            self.respond(audio, "application/octet-stream", chunked=fmt in ("wav", "mp3"))
            return
        else:
            assert self.path == "/rest/ping.view"
        payload = json.dumps({"subsonic-response": response}).encode()
        self.respond(payload, "application/json", chunked="randomSongs" in response)


binary = Path("check").resolve()
trusted_cert = Path("local.crt").resolve()
trusted_key = Path("local.key").resolve()
with tempfile.TemporaryDirectory() as work:
    import os
    os.chdir(work)
    # Même domaine, mais ce deuxième certificat n'est pas dans l'exécutable.
    subprocess.run(["openssl", "req", "-x509", "-nodes", "-newkey", "rsa:2048",
                    "-keyout", "other.key", "-out", "other.crt", "-days", "1", "-subj", "/CN=localhost",
                    "-addext", "subjectAltName=DNS:localhost"], stderr=subprocess.DEVNULL, check=True)
    for ext in ["jpg", "png", "webp"]:
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=c=red:size=456x334",
                        "-frames:v", "1", "-threads", "1", "art."+ext], check=True)
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=c=black@0:size=16x16,format=rgba",
                    "-frames:v", "1", "-threads", "1", "-f", "image2", "-c:v", "png", "art.blank"], check=True)
    subprocess.run(["avifenc", "-s", "10", "art.png", "art.avif"], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["avifenc", "-s", "10", "-d", "10", "art.png", "art.avif10"],
                   check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=c=red:size=2050x24",
                    "-frames:v", "1", "-threads", "1", "wide.png"], check=True)
    subprocess.run(["avifenc", "-s", "10", "wide.png", "art.wide"], check=True, stdout=subprocess.DEVNULL)
    for i, fmt in enumerate(["wav", "flac", "mp3", "ogg", "aac"]):
        duration = 8 if fmt in ("wav", "mp3") else 2
        uid = 17 if not i else f"test+{i}&id"
        tracks[str(uid)] = dict(id=uid, title="Été", artist="Test", album="Reflets", suffix=fmt, duration=duration, coverArt="avif")
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                        f"sine=frequency=440:sample_rate=44100:duration={duration}",
                        "-ac", "2" if i == 0 else "1", "tone." + fmt], check=True)

    def serve(cert, key, filename):
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Koel)
        server.closed_tokens = 0
        server.lookups = 0
        server.subsonic_writes = 0
        server.order, server.saved_positions, server.queue_writes = [], [], []
        server.sub_order = ["17", "test+2&id", "17"]
        server.current, server.seconds = None, 0
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        if os.environ.get("VK_TEST_BUNDLE") == "partial":
            ctx.maximum_version = ssl.TLSVersion.TLSv1_2
        else:
            ctx.minimum_version = ssl.TLSVersion.TLSv1_3
        ctx.load_cert_chain(cert, key)
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
        url = f"https://localhost:{server.server_port}/"
        Path(filename).write_text(json.dumps({"server": url, "apiKey": secret}))
        threading.Thread(target=server.serve_forever, daemon=True).start()
        return server

    servers = [serve(trusted_cert, trusted_key, "fixture.json"),
               serve("other.crt", "other.key", "untrusted.json")]
    try:
        subprocess.run([binary], check=True, timeout=90)
        assert servers[0].closed_tokens == 0
        if os.environ.get("VK_TEST_BUNDLE") != "broken":
            server = servers[0]
            assert server.saved_positions == (
                [("17", t) for t in (0, 5, 7, 3)] + [("test+1&id", 1)] * 2 + [("test+2&id", 4)]
            )
            assert len(server.queue_writes) == 2
            assert server.subsonic_writes == 3 and server.lookups == 2
            # Relecture par un second client avec la même session.
            request = urllib.request.Request(f"https://localhost:{server.server_port}/api/queue/state",
                                             headers={"Authorization": authorization})
            with urllib.request.urlopen(request, context=ssl.create_default_context(cafile=trusted_cert.with_name("issuer.crt")),
                                        timeout=5) as reply:
                state = json.load(reply)
            assert [song["id"] for song in state["songs"]] == ["test+2&id", 17, 17]
            assert state["current_song"]["id"] == "test+2&id" and state["playback_position"] == 4
            print("OK : un second client retrouve le MP3 en pause à 4 secondes")
    finally:
        for server in servers:
            server.shutdown()
            server.server_close()
