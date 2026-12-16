# RetroYTM

A music client for the **Nokia 808 PureView** (Symbian Belle, 360x640 touch) in two versions that live in this repo:

| Version | What it is | Install |
|---|---|---|
| **RetroYTM (native)**, `native-app/` | The main app: a fast C++ app, no Python, no relay. Current release **0.2.17**. | `RetroYTM-Native-<version>.sis` from the [releases](https://github.com/RetroSym/RetroYTM/releases) tagged `native-v...` |
| RetroYTM (PyS60), `pys60/` | The older Python for S60 app (0.7.x), kept as a fallback. | `RetroYTM.sis` from the releases tagged `v...`; needs the Python for S60 runtime |

Both talk HTTPS straight to the music service with [RetroTLS](https://github.com/RetroSym/retrotls-s60) (BearSSL), with no relay or PC in between. Inspired by the desktop client ytm-rs.

## RetroYTM (native)

### What it does
- Plays **all the music on the phone** (memory card folders) offline, with tags and embedded album covers. The *On this phone* page has sections: Shuffle all, All songs, Artists, Albums, Folders and Recently added.
- Streams from the music service: search with suggestions, Home and Explore feeds, moods, albums, playlists, artists, song radio, synced lyrics (LRCLIB), related songs.
- **Sort** song lists (Recently liked, Oldest, Title, Artist, Album, Time) and **select several songs** (long press) to download, queue or add to a playlist in one go.
- **Equaliser**: the phone's own sound effects on the music player, an 8 band equaliser with presets and a Custom preset, bass boost, stereo widening and loudness. Open it from the EQ button on Now Playing (quick sheet) or full screen.
- **Smooth, polished look**: rounded cards, pills, sliders, icons and artwork corners are drawn with smooth edges, artists show as circles, and menus open as a dark sheet from the bottom. One amber accent colour throughout.
- **Landscape layout** and a Screen rotation setting (Auto / Portrait / Landscape, in Settings > Display), made for landscape phones such as the Nokia E6.
- Queue, shuffle, repeat, seek, likes, mini and full player, sleep timer, keeps playing in the background and with the screen locked.
- **Offline downloads** to a folder you choose (for example `F:\YTM`), as `Artist - Title.aac` with tags. Downloads of songs you already played are copied at once.
- Hardware volume keys and **Bluetooth earbud taps** (play/pause, next, previous) control the player.
- Offline mode: with no network it starts on your phone music and resumes the last song and position.
- Optional sign-in with a cookie file (see below) for the account's liked music, playlists, albums and artists.

### Requirements (what to install)
- A **Nokia 808 PureView** (Symbian Belle). Other phones are untested.
- **Only `RetroYTM-Native-<version>.sis`.** No Python for S60 runtime and no other package is needed: it was installed and tested on a real 808 with that one file. (The SIS depends only on platform "S60 3rd Edition".) The app uses the phone's C library (Open C). The 808 has it already; if an install on another phone complains about a missing component, install `pips.sis` (Open C) first: [download](https://github.com/manojanasuri16/RetroArchive-vault/releases/download/pys60-2.0.0-runtime/pips.sis), or see the [RetroArchive page](https://retrosym.github.io/RetroArchive/sdks/pys60-2-runtime/).
- It is **self-signed**: in the phone's App. manager settings allow installing all software, and install from the file manager (the 808 refuses silent installs from a PC).
- A data connection for streaming (Wi-Fi or mobile data; the app picks one by itself). Phone music needs none.
- Updating from an older native version works over the top. Equaliser settings are kept between starts. It is a separate app from the PyS60 RetroYTM; both can be installed.

### Which phones
Only the **Nokia 808 PureView** is tested. The rest is reasoning, not testing:

| Phone group | Expected |
|---|---|
| Nokia 808 PureView | Works (tested) |
| Nokia E6 (640x480 landscape) | A tester reports streaming and local files work on 0.2.14 with some scaling issues. 0.2.16 adds a proper landscape layout: feedback welcome |
| Symbian Belle / Anna touch phones with a 360x640 screen (700, 701, X7, C7, C6-01, N8, E6) | Probably fine. Slower processors, so scrolling may be less smooth; you may need `pips.sis` (Open C) |
| S60 5th Edition touch phones (5800, N97, X6) | Maybe. Installs, but little RAM and an older OS: expect slowness or out-of-memory |
| Other touch sizes (603 and E7 landscape, 500, 600) | Unlikely to look right: the layout is made for 360x640 portrait |
| Non-touch S60 3rd Edition (N79, N82, E-series) | No. The package installs but the interface needs a touch screen |

If you try it on another phone, please open an issue and say what happened.

### Install
1. Download `RetroYTM-Native-<version>.sis` from the [releases](https://github.com/RetroSym/RetroYTM/releases) (tag `native-v...`) and copy it to the phone.
2. Open it in the file manager and accept the self-signed warning.
3. Start **RetroYTM** from the menu. Pick your music folders in Library > Settings if yours are not `E:\Music` or `F:\Music`.

### Sign-in (optional)
Copy a `cookie.txt` (Netscape format, or the `Cookie:` header) of music.youtube.com to `E:\Data\RetroYTM\cookie.txt`, then Library > Sign in with a cookie. The cookie is a full sign-in for your account: keep the file private and never share it.

### Status
Tested by hand on a real Nokia 808 (2026-12-13 to 2026-12-14): local and streamed playback, next track, seek, background playback, volume keys, earbud taps, downloads to a folder, local covers, On this phone sections, offline start, search, lyrics. The equaliser and the smooth look (0.2.17) pass the host tests and build cleanly, but have not been tried on the phone yet: reports welcome. Account sign-in works (Liked music loads); its sort order is being improved. Not tested: flight mode end to end, sleep timer.

### Known limits
- With Wi-Fi on, Bluetooth earbuds can have short audio gaps. This is the phone's Wi-Fi and Bluetooth radios clashing, not the app; turn Wi-Fi off while listening to music on the phone.
- Unofficial hobby client: it can stop working when the music service changes.
- Nokia 808 only (360x640 touch).

### Build (native)
`native-app/build.sh` builds `dist/RetroYTMn.sis` with the owner's toolchain ([symbian-s60v3-toolchain](https://github.com/RetroSym/symbian-s60v3-toolchain)), S60 3.2 SDK, gcce. The portable parsers are published on their own as [ytm-core-cpp](https://github.com/RetroSym/ytm-core-cpp) (373 host tests). UID `0xE7A3D505`. See `native-app/ARCH.md`.

**Unofficial.** RetroYTM is a hobby client for personal use. It is not made,
endorsed or supported by the music service or its owner, uses none of their
logos or artwork, and can stop working whenever the service changes.



# RetroYTM (PyS60, older version)

Written for Python for S60 2.0 (the original version, now a fallback; the native app is the main one).

## Requirements

- A Nokia 808 PureView (Symbian Belle, touch screen). Other touch phones with
  Python for S60 2.0 may work but are untested.
- **Python for S60 2.0.0 runtime** (and Open C, `pips.sis`): install it first.
  It is not inside this SIS.
- A data connection. Pick the access point (Wi-Fi works best) at the first
  start; the phone's default connection does not start on its own.

## Status (2026-12-11)

| Part | State |
|---|---|
| Core (`ytm.py`, `rjson.py`, `adts.py`, `net.py`, `player.py`, `store.py`, `appcore.py`, `ui.py`) | Tested on the PC against the real servers (search with filters and continuation, home, explore, charts, moods, album, playlist, artist, radio queue, playlist queue, visitor session, player client chain, whole songs over HLS, direct download, ADTS conversion). Offline unit tests pass on Python 2.7 and 3 |
| UI | Rendered on the PC with live data (`tests/preview.py`); runs on the 808 |
| `kf_retrotls.pyd` (PyS60 2.0 build of RetroTLS 0.2.0) | Built; loads and works on the 808 |
| Network on the 808 | The default connection does not start on its own (error -1), so the app asks for an access point at the first start (Library menu: Access point...). API calls and thumbnails work with a chosen access point |
| Playback on the 808 | 0.2.0 plays songs on a real 808 (owner's test, 2026-12-11) |
| 0.3.0 features (home mood chips and more pages, search suggestions, Up next / Lyrics / Related tabs, shuffle, repeat off/all/one, autoplay radio, sleep timer, loudness normalization, queue menu) | Tested on the PC with live data (`tests/preview.py`). Not yet tested on the 808 |
| 0.5.0 features (sign-in with a cookie file, signed requests, account name, Liked music / playlists / albums / artists of the account, likes and dislikes sent to the account, add to an account playlist, new account playlist) | Offline unit tests (cookie parsing, SHA-1 and SAPISIDHASH, request shapes, answer parsing) and the PC preview (drawing only). **Not tested against the real service with a real account, and not tested on the 808** |
| 0.4.0 features (Library > Downloads: save songs for offline in the background, play them without a connection, remove; download marks on song rows; ListenBrainz scrobbling with a queue for offline listens; Settings page; touch feedback, fling scrolling, placeholder rows while loading, thumbnail prefetch) | Offline unit tests and the PC preview pass; ListenBrainz checked on the PC only against its error answer (no real token used). Not yet tested on the 808 |

### Known limits

- The visitor session needs one ~700 KB page from music.youtube.com (kept for
  6 hours), so the first song after a start takes a few seconds longer.
- When a song is played from a direct client that the stream server limits,
  only the start of it may come (the player shows "Only the start of this song
  is available"). The HLS client gives whole songs.
- Home without an account has only a few shelves; the app adds the new
  releases feed. Explore shows the explore feed, charts, moods and genres.
- Lyrics come from LRCLIB (lrclib.net). Songs it does not know have none.
- No playback speed control: the PyS60 `audio.Sound` player has no rate
  setting.
- ListenBrainz: paste the user token from listenbrainz.org/settings in
  Settings. A listen is sent after half the song or 4 minutes (whichever
  comes first); songs under 30 seconds are not sent.
- Normalization only lowers loud songs (the server's loudness value), it
  never boosts quiet ones.

## Sign-in (optional)

1. In a desktop browser, sign in at music.youtube.com.
2. Export the cookies for youtube.com as a Netscape `cookies.txt` (a
   browser add-on does this), or copy the `Cookie:` request header from the
   browser's developer tools into a text file.
3. Copy the file to the phone as `E:\Data\RetroYTM\cookie.txt` (for
   example `symdb push cookie.txt 'E:\Data\RetroYTM\cookie.txt'`).
4. In RetroYTM: Library > Settings > Sign in with a cookie.

The cookie is a full sign-in for your account: anyone with the file can use
it. It stays in that file on the card and in memory, is sent only to
music.youtube.com, and is never written to a log. Settings > (your name) >
Sign out deletes the file. Signing out in the browser also ends it. QR
sign-in is not offered: the music service has no QR or device-code sign-in
that gives web-client cookies.

## How it works

- `ytm.py` builds the API requests (music search/browse/next with the web
  music client, with the visitor id from the music.youtube.com page as ytm-rs
  does) and parses the JSON into simple dicts.
- Streams follow ytm-rs: a chain of player clients from `clients.json`
  (VISIONOS with an audio-only HLS playlist, then IOS_PRODUCER and ANDROID_VR
  with direct URLs that are checked to serve before use). The app writes the
  default `E:\Data\RetroYTM\clients.json` on first use; edit it on the card
  (same format as ytm-rs's `config/clients.json`, `"enabled": false` skips a
  client) to change clients without a new release.
- HLS songs: the AAC rendition (itag 234, the original-language track when a
  video has dubs) is 'packed audio', ID3 + ADTS per segment; the segments are
  fetched in order, the ID3 tag is dropped and the frames appended to the song
  file. Playback starts after 20 s (3 segments).
  Every request carries an `X-Goog-FieldMask`, so the answers are small
  (search 200 KB -> 28 KB), which keeps parsing fast on the phone.
- `rjson.py`: JSON for Python 2.5 (no `json` module in PyS60 2.0); one regular
  expression tokenizer, no recursion. 50 KB parse in ~10 ms on the PC.
- `adts.py`: a direct audio stream (AAC in fragmented MP4) is converted to a plain
  ADTS `.aac` file while it downloads, byte for byte what
  `ffmpeg -c copy -f adts` writes. ADTS plays from the first frame, so playback
  starts after 20 s of audio and the file keeps growing; when playback reaches
  the end of what was there, the player reopens it at the same position.
- `net.py`: one transfer at a time through RetroTLS, by priority (what you
  tapped, then the song, then thumbnails, then the next song's prefetch). A
  stream server that does not answer is retried on the fallback server named
  in the URL.
- `player.py`: queue, session and client chain, HLS segments or ranged
  downloads in 256 KB chunks, prefetch of the next
  song, song cache (last 40 songs) in `E:\Data\RetroYTM\songs`.
- `ui.py`: everything drawn on one Canvas (double buffered): top bar, pages of
  shelves (horizontal rows of cards) and lists, mini player, bottom tabs
  Home / Explore / Library, full-screen now playing (art, seek bar, prev /
  play / next, like, volume, queue). Tap, drag to scroll (rows scroll
  sideways), long press or `...` for the song menu (play next, add to queue,
  radio, like, add to playlist).
- `store.py`: `E:\Data\RetroYTM\library.json` (likes, history, playlists,
  cache index, settings).

Files on the phone: `E:\Data\RetroYTM\` (library, songs, thumbs, tmp),
logs `E:\retroytm_log.txt` and `E:\retroytm_tls_log.txt`.

## Source code of components

- HTTPS: [RetroTLS](https://github.com/RetroSym/retrotls-s60) 0.2.0
  (`kf_retrotls.pyd`, BearSSL), MIT.
- `rjson.py`, `adts.py` and `check_py25.py` are also published on their own in
  [pys60-toolbox](https://github.com/RetroSym/pys60-toolbox) (`py25/`).
- Toolchain: [symbian-s60v3-toolchain](https://github.com/RetroSym/symbian-s60v3-toolchain)
  and the PyS60 2.0 packager from [SymbioLink](https://github.com/RetroSym/SymbioLink)
  (`scripts/ensymble20.py`).

## Build

The build script expects the owner's folder layout (`retrotls/`,
`retrosend/tools/`, `symbian-s60v3-toolchain/` next to `retroytm/`).

```sh
cd ../retrotls && ./build.sh pyd       # kf_retrotls.pyd (PyS60 2.0 build)
cd ../retroytm/pys60
sh tests/run.sh                        # offline tests + Python 2.5 check
python3 tests/live.py                  # live API checks (network)
python3 tests/live_player.py           # live download + ADTS + player
python3 tests/preview.py OUTDIR        # live UI screenshots (PIL)
sh build_sis.sh                        # dist/RetroYTM.sis
```

`build_sis.sh` uses the PyS60 2.0 packager generated from the 2.0 sources
(`symbiolink/scripts/ensymble20.py`), ships the `.py` files as source, puts
`kf_retrotls.pyd` in `\sys\bin` (installed as `kf_retrotls_e7a3d501.pyd`,
listed in `white-list.cfg`), self-signs with `cert/` (git-ignored) and
depends only on platform 0x101F7961.

## Install

1. Python for S60 2.0.0 runtime (package 0x20022EE8) and Open C (`pips.sis`)
   must be on the phone. They are not inside this SIS.
2. Install `RetroYTM.sis` from the
   [releases](https://github.com/RetroSym/RetroYTM/releases)
   (self-signed; open it from the file manager).
3. At the first start pick the access point (Wi-Fi) to use.

UIDs: app + SIS `0xE7A3D501`, `kf_retrotls.pyd` `0xE7A3D502`.
Capabilities: LocalServices, NetworkServices, ReadUserData, WriteUserData,
UserEnvironment.

## Credit

If you build on this, a link back to this repository is appreciated.

## Licence

MIT (own code, see `LICENSE`). RetroTLS / BearSSL: MIT.
No logo, name or artwork of the music service is used; the app icon is
original.

Built with the help of AI coding tools.
