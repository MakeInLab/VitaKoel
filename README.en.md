# VitaKoel

[Français](README.md) · **v1.0.1** · [![PS Vita](https://img.shields.io/badge/PS%20Vita-003791?style=flat&logo=PlayStation)](https://www.rinnegatamante.eu/vitadb/#/info/2264)

VitaKoel is an independent homebrew client for streaming music from a self-hosted [Koel](https://github.com/koel/koel) server to a PS Vita. Browse titles by touch, find a song with the Vita keyboard and play it over Wi-Fi.

> [!IMPORTANT]
> **This project is vibe-coded.** Much of the code was generated with AI from natural language requests. Bugs may remain, especially on the console. Version 1.0.1 is experimental. It has been built with VitaSDK and tested on a PC and a PS Vita.

![VitaKoel home screen showing recent plays and new albums](docs/home.png)

*PC preview at 960 × 544 with fictional data. Vinyl graphics stand in for missing artwork.*

## Installation and first playback

You need a PS Vita that can run homebrew, VitaShell, Wi-Fi and a Koel server reachable over HTTPS with a trusted certificate. Check that [Subsonic](https://docs.koel.dev/usage/subsonic) is available in your Koel profile.

1. Copy the VPK from the [Releases](https://github.com/MakeInLab/VitaKoel/releases) page to the Vita. Or install it with [VitaDB](https://www.rinnegatamante.eu/vitadb/#/info/2264) To build it from source, see [Building](#building).
2. Open the VPK in VitaShell to install it. Version 1.0.1 keeps the app ID `VKEL00001` and reuses accounts saved since version 0.9.1. The internal Vita package revision is `01.01`.
3. In **Settings**, enter the final Koel address, such as `https://music.example.org/koel`. Leave out `/api`, `/rest` and any fragment starting with `#`.
4. Choose **Email and password**, then **Sign in**. Enter your two-factor code if prompted. **Subsonic key** mode supports browsing and playback. The personalized home screen requires a Koel session created by signing in with email.
5. Open **Library**, select a title and press **Cross**. To check audio output without a server, press **Square** while the player is idle. You should hear three notes.

**Language** changes take effect immediately. **System** reads the console language at startup and falls back to English for unsupported languages. Choose **Français** or **English** for a fixed language. This preference is saved even if you choose not to remember your account.

<details>
<summary>View settings</summary>

![Language and sign-in preferences](docs/settings.png)

</details>

## Navigation and playback

Home shows eight sections from Koel, including recent plays, recommendations and new releases. Tap a section title to see its list. Results depend on the history available on the server.

| Control | Action |
| --- | --- |
| D-pad or left stick | Navigate. Move left at the edge of a list or row to open **Explore**. Move right in the sidebar to return to the current page. |
| Cross | Open the highlighted page, confirm a choice or play a track. |
| Front touchscreen | Tap items, swipe vertically or drag the scrollbar on the right. |
| Horizontal swipe | Browse a row on Home or change pages in a paginated list. |
| **Search** in the top bar | Open the keyboard. You can also move up from the first row to select Search. |
| Square | Pause or resume playback, even after changing pages. |
| L / R | Skip to the previous or next track during playback. |
| Timeline or right stick | Drag to a position or move horizontally in five-second steps. Release to seek. |
| Circle | Go back, cancel a request or stop playback from a top-level page. |
| Triangle | Refresh the page, edit the search query or retry a saved login in Settings. |
| PS | Return to LiveArea to close the application. |

The scrollbar appears when a list has more than five rows. In **Library**, **Albums** and full search lists it represents the current page of up to 50 entries. Use the arrows beside the page number to change pages.

VitaKoel displays albums, tracks covers and artist images in **AVIF, JPEG, PNG and WebP**. Visible artwork loads one image at a time. Files are limited to 2 MiB each, with a maximum resolution of 2,048 × 2,048 pixels for AVIF.

Album covers and artist portraits blend into the right side of the banner. The vinyl record stays visible while the image loads or if it is missing or unreadable.

<details>
<summary>Preview an album banner</summary>

![Album page for the fictional album Reflets with its cover on the right](docs/album-en.png)

</details>

<details>
<summary>Preview an artist banner</summary>

![Portrait of the fictional band Studio Minuit in the banner above its albums](docs/artist.png)

</details>

### Search

Enter a name or title in **Search**. The **Songs**, **Artists** and **Albums** sections each show up to three results. Select a song to play it, an artist to browse their albums or an album to see its tracks.

If a section has more results, tap **See all** or swipe left on the row. With the D-pad, move right past the third result and press **Cross**. **Circle** returns to the overview with your selection preserved. Press **Triangle** to edit the search.

<details>
<summary>Preview search results</summary>

![Search for Minuit showing matching songs, artists and albums](docs/search.png)

</details>

### Resume playback between Koel Web and the Vita

Use the same Koel account on both devices. With Koel 10.0.0, VitaKoel syncs the queue, current track and playback position in the background.

**From Koel Web to the Vita**

Pause the track in your browser and open VitaKoel. Find the list under **Explore → Play queue**. The player shows the track paused at the last saved second. Press **Square** or tap **Play** to resume. The Vita checks the queue every 30 seconds. Press **Triangle** on Home or in the queue to refresh immediately. During playback, the current track and position stay unchanged even when the web queue changes.

**From the Vita to Koel Web**

Select a song or use **Shuffle**. Once playback starts, the new queue replaces the web queue for the same account in the order shown on the Vita. Press **Square** to pause. Give the Vita a few seconds online before putting it to sleep. Open or reload **Koel Web** and press **Play**. VitaKoel sends the playback position when playback starts, every five seconds of progress, after a seek and when you pause.

<details>
<summary>View the paused player</summary>

![Track ready to resume at 1 minute and 35 seconds on the Vita](docs/resume.png)

</details>

If the current song has been removed from the web queue, it can still play. The Vita then continues with the first track in the queue. When two devices play at once, the last position received by the server wins.

With email sign-in, VitaKoel sends a new order to Koel’s native API when the list changes. Playback position updates are separate. With a key alone, VitaKoel uses the Subsonic methods `getPlayQueue`, `getSong` for tracks outside the queue, and `savePlayQueue`. In this mode, every position update includes the queue. VitaKoel skips uploads for queues larger than 990 entries to avoid truncating them. Sync errors stay silent, so a connection problem may leave the saved position out of date.

### Play queue and shuffle

Select a track to play the rest of the list from that position. Open **Explore → Play queue** to see the current track in pink. Tap a row or press **Cross** to jump to it. **L** and **R** follow this order even when you browse other pages. Playback stops after the last track. A short gap may occur while the next stream opens.

On a **playlist**, **album** or **artist** page, tap **Shuffle**, or press **Up** on the first row and then **Cross**. The queue opens and playback starts. Each entry plays once, including duplicate entries in playlists. For an artist, VitaKoel collects songs from the artist’s albums and removes duplicate track IDs. Press **Circle** to cancel loading. To return to the original order, select a track in the original list.

![Play queue after shuffling a playlist](docs/queue.png)

The [play queue](src/queue.hpp) stays in memory for the session. In the library and search results, the synced queue contains up to 50 songs from the current page, even when you start playback from the search overview. The Vita loads and syncs the next page when playback reaches it. Network or decoding errors stop playback.

## From server to headphones

- [The network client](src/koel.cpp) uses libcurl with Mbed TLS. Koel’s native API handles login and Home. Subsonic requests browse the collection and fetch the original audio stream using `format=raw`.
- [The player](src/player.cpp) holds up to 12 MiB of compressed audio in a ring buffer. Networking and decoding run in separate tasks. Pages and artwork have independent requests.
- FFmpeg uses `libavformat` to identify the stream and `libavcodec` to decode it. `libswresample` converts audio to 48 kHz, 16-bit stereo PCM. The Vita feeds `sceAudioOutOutput` blocks of 1,024 samples per channel, around 21 ms of audio per block.
- Seeking is available when Koel supplies a duration. The track stays paused if you seek while paused. A fully cached track can be replayed from memory. Otherwise the player requests the stream again and reads up to the target, so seeking time depends on file size and Wi-Fi speed.

PC tests cover **MP3, FLAC, WAV, Ogg Vorbis and raw AAC**. M4A and MP4 containers and redirects to external storage are unsupported. Saving a resume point does not add a play to your listening history.

## Local data

With **Remember me** enabled, [the storage module](src/vault.cpp) encrypts the server address, Subsonic key and session token together using AES-256-GCM in `ux0:data/VitaKoel/config.json`. The client does not save passwords or verification codes. The language setting is stored separately in `language.txt`.

Saved credentials depend on the console and installation. Anyone with access to the signed-in Vita can use the account. Turning off **Remember me** for a new session leaves any previous saved account in place. Keep configuration files, keys and tokens out of bug reports.

## Building

From the repository root, run this command in PowerShell with Docker Desktop set to Linux containers.

```powershell
.\build.ps1
```

[The build script](build.ps1) uses the `vitasdk/vitasdk:2026.08` image and caches the `curl-mbedtls` package and the sources of [libavif](https://github.com/AOMediaCodec/libavif) and [libaom](https://aomedia.googlesource.com/aom/). The initial downloads require network access. [CMake](CMakeLists.txt) verifies the archives, compiles the decoders and builds `build/VitaKoel.vpk` in an offline container.

### PC tests

On Ubuntu 24.04, install the dependencies and run the test suite from the repository root.

```sh
sudo apt install build-essential cmake curl bzip2 xz-utils python3 openssl ca-certificates \
  zlib1g-dev libzstd-dev ffmpeg libjsoncpp-dev libavformat-dev libswresample-dev \
  libturbojpeg0-dev libpng-dev libwebp-dev libavif-dev libavif-bin
export VK_TLS_PREFIX="$PWD/build/linux-tls"
sh tests/prepare-linux.sh
sh tests/run.sh
```

The [test suite](tests/check.cpp) uses [local mock HTTPS servers](tests/mock.py) and temporary tracks and images. No real Koel account is required. When reporting an issue, include the VitaKoel and Koel versions, audio format, steps to reproduce and the error message. Remove private details first.

To run the paging tests with AddressSanitizer and UndefinedBehaviorSanitizer, use `VK_SANITIZE=1 sh tests/run.sh`. The mock server provides a library of 213 songs, with 13 songs on its last page.

## Credits

The interface draws inspiration from [Koel Desktop](https://github.com/MakeInLab/Koel-Desktop-2.0). Built with [VitaSDK](https://vitasdk.org/), vita2d and [FFmpeg](https://ffmpeg.org/). Lato fonts are bundled with the [OFL license](assets/OFL.txt). VitaKoel is a community project independent of Sony, Koel and MakeInLab.

## License

VitaKoel’s original code is released under the [MIT License](LICENSE).

Third-party libraries, fonts, artwork and other assets retain their respective licenses. For example, the Lato fonts remain under the [SIL Open Font License](assets/OFL.txt). If you redistribute the VPK, also review the terms of the bundled components.
