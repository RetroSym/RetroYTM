# RetroYTM

A native C++ music client for the **Nokia 808 PureView** (Symbian Belle, 360x640 touch). No Python, no relay: it talks HTTPS straight to the music service with [RetroTLS](https://github.com/RetroSym/retrotls-s60) (BearSSL). Inspired by the desktop client ytm-rs.

Install `RetroYTM-Native-<version>.sis` from the [releases](https://github.com/RetroSym/RetroYTM/releases) (tags `native-v...`). Current release **0.4.59**.

<img src="docs/screens/flow.jpg" width="180" alt="Cover flow"> <img src="docs/screens/hires.jpg" width="180" alt="Cover flow with Hi-Res on"> <img src="docs/screens/library.jpg" width="180" alt="Library tiles"> <img src="docs/screens/player.jpg" width="180" alt="Player"> <img src="docs/screens/video.jpg" width="180" alt="Music video">

<img src="docs/screens/landscape.jpg" width="380" alt="Player in landscape">

The same app with the Symbian Classic interface:

<img src="docs/screens/classic.jpg" width="180" alt="Symbian Classic: the music on the phone"> <img src="docs/screens/classic-video.jpg" width="380" alt="Symbian Classic: full-screen video with its controls">

### What it does
- **Two interfaces** (0.4.57): on first start, also after an update from an older version, the app asks for **Modern** (the look below) or **Symbian Classic**, made of the phone's own lists, menus and settings pages in the phone's theme. Both use the same music, downloads, likes and settings. Change it in Settings > Display > Interface; it applies at the next start. In Classic, tap a full-screen video for its controls: pause, a seek bar and the small picture. Double tap the left or right side to jump 10 seconds.
- **New look (0.4)**, drawn by the graphics chip on phones with a 360x640 screen: a cover flow you swipe through, album pages in the colours of the cover, and a player that slides up. Inspired by the Symbian player Overflow.
- **Library and Cover flow button** at the top: one tap goes to a page of tiles (Songs, Videos, Albums, Artists, Playlists, Hi-Res, Downloads, Folders, Languages) and back.
- **Hi-Res button** in the offline cover flow: it turns gold and the covers change to your hi-res music. An album has one cover, a mix by many artists has one cover per song. Tap it again for all music.
- **Video downloads**: download the song, its music video, or both. You choose the resolution first and see the progress. Videos are saved under their own title in `F:\YT` and play offline from Library > Videos.
- **Video quality and full screen**: change the resolution while watching, and double tap the picture to jump 10 seconds. The song and its video each remember where you left them.
- **Hold next or previous** to seek inside the song.
- Plays **all the music on the phone** (memory card folders) offline, with tags and embedded album covers. The *On this phone* page has sections: Shuffle all, All songs, Artists, Albums, Folders and Recently added.
- Streams from the music service: search with suggestions, Home and Explore feeds, moods, albums, playlists, artists, song radio, synced lyrics (LRCLIB), related songs.
- **Song / Video switch** on Now Playing: tap the video side and the song's music video plays (360p by default). It starts from the beginning, or from the same moment as the song if you choose that in Settings > Playback > Video starts. Switch back and the song carries on. It needs a connection and works for online songs, not for music files on the phone. Songs without a video say "Video not available".
- **Keep watching while you browse**: swipe the player down and the video keeps playing in the bar at the bottom. Tap the bar to open it again.
- **Tap a lyric line** in synced lyrics to jump to that part of the song.
- **Quality labels** on the songs on your phone, for example `FLAC 24-bit / 96 kHz` or `MP3 320 kbps`.
- **Offline / Online switch** in the top row: Offline shows only what is on the phone and starts no connection. Online shows the music service's Home.
- **Hi-res FLAC** up to 24-bit 96/192 kHz files (resampled to what the phone accepts), with a Hi-Res section, and a fix for CTIA headsets in the 808's OMTP jack.
- **Songs by language** (Library > On this phone > Languages), and a swipe on the cover for the next or previous song.
- **Sort** song lists (Recently liked, Oldest, Title, Artist, Album, Time) and **select several songs** (long press) to download, queue or add to a playlist in one go.
- **Equaliser**: the phone's own sound effects on the music player, an 8 band equaliser with presets and a Custom preset, bass boost, stereo widening and loudness. Open it from the EQ button on Now Playing (quick sheet) or full screen.
- **Smooth, polished look**: rounded cards, pills, sliders, icons and artwork corners are drawn with smooth edges, artists show as circles, and menus open as a dark sheet from the bottom. One amber accent colour throughout.
- **Landscape**: on 360x640 phones the app turns when the phone's own auto-rotate is on: hold it upright for portrait, on its side for landscape. Lying flat keeps the screen as it is. Phones such as the Nokia E6 keep the older interface with its Screen rotation setting.
- Queue, shuffle, repeat, seek, likes, mini and full player, sleep timer, keeps playing in the background and with the screen locked.
- **Offline downloads** to a folder you choose (for example `F:\YTM`), as `Artist - Title.aac` with tags. Downloads of songs you already played are copied at once.
- **Ogg Vorbis (.ogg, .oga) and Opus (.opus) files** play from the phone's memory card, with tags, through the app's own decoders.
- **Format pill** on Now Playing: the file type and quality (for example FLAC 24-bit / 48 kHz) and where the song comes from: Streaming, Cached (streamed and kept in the song cache) or Offline (a download or a file on the phone).
- **Volume slider** always on Now Playing and on the video screen, with - and + buttons, next to the hardware volume keys.
- Settings for text size (Normal, Large, Larger), a Region for Home, a hidden status bar and a Minimize button; menus open over the current screen with a blurred backdrop.
- Hardware volume keys and **Bluetooth earbud taps** (play/pause, next, previous) control the player.
- With no network it starts on your phone music and resumes the last song and position.
- Optional sign-in with a cookie file (see below) for the account's liked music, playlists, albums and artists.

### Requirements (what to install)
- A **Nokia 808 PureView** (Symbian Belle). Other phones are untested.
- **Only `RetroYTM-Native-<version>.sis`.** No Python and no other package is needed: it was installed and tested on a real 808 with that one file. (The SIS depends only on platform "S60 3rd Edition".) The app uses the phone's C library (Open C). The 808 has it already; if an install on another phone complains about a missing component, install `pips.sis` (Open C) first: [download](https://github.com/manojanasuri16/RetroArchive-vault/releases/download/pys60-2.0.0-runtime/pips.sis).
- It is **self-signed**: in the phone's App. manager settings allow installing all software, and install from the file manager (the 808 refuses silent installs from a PC).
- A data connection for streaming (Wi-Fi or mobile data; the app picks one by itself). Phone music needs none.
- Updating from an older native version works over the top. Equaliser settings are kept between starts.
- **Known issue:** streaming sometimes fails with "Cannot play" because YouTube answers some requests from the phone with a "confirm you're not a bot" check. Since 0.2.38 the app does a full TLS handshake on every connection and tries the other API hosts, which cut the failures a lot in testing (about 2 in 13 songs) but did not remove them. Tap the song again, or play it once on Wi-Fi and it stays cached.

### Which phones
Only the **Nokia 808 PureView** is tested. The rest is reasoning, not testing:

| Phone group | Expected |
|---|---|
| Nokia 808 PureView | Works (tested) |
| Nokia E6 (640x480 landscape) | A tester reports streaming and local files work on 0.2.14 with some scaling issues. 0.2.16 adds a proper landscape layout: feedback welcome |
| Symbian Belle / Anna touch phones with a 360x640 screen (700, 701, X7, C7, C6-01, N8) | Probably fine. Slower processors, so scrolling may be less smooth; you may need `pips.sis` (Open C) |
| S60 5th Edition touch phones (5800, N97, X6) | Maybe. Installs, but little RAM and an older OS: expect slowness or out-of-memory |
| Nokia E7 (360x640) | A tester runs 0.4.42 on it. It got stuck when Screen rotation was set to Landscape: 0.4.45 fixes that, checked on the 808 only so far |
| Other touch sizes (603 landscape, 500, 600) | Unlikely to look right: the layout is made for 360x640 portrait |
| Non-touch S60 3rd Edition (N79, N82, E-series) | No. The package installs but the interface needs a touch screen |

If you try it on another phone, please open an issue and say what happened.

### Install
1. Download `RetroYTM-Native-<version>.sis` from the [releases](https://github.com/RetroSym/RetroYTM/releases) (tag `native-v...`) and copy it to the phone.
2. Open it in the file manager and accept the self-signed warning.
3. Start **RetroYTM** from the menu. Pick your music folders in Library > Settings if yours are not `E:\Music` or `F:\Music`.

### Sign-in (optional)
Copy a `cookie.txt` (Netscape format, or the `Cookie:` header) of music.youtube.com to `E:\Data\RetroYTM\cookie.txt`, then Library > Sign in with a cookie. The cookie is a full sign-in for your account: keep the file private and never share it.

### Status
Tested by hand on a real Nokia 808:
- 2026-12-13 to 2026-12-14: local and streamed playback, next track, seek, background playback, volume keys, earbud taps, downloads to a folder, local covers, On this phone sections, offline start, search, lyrics.
- 2026-12-23 (0.2.33): hi-res FLAC and the headset fix.
- 2026-12-25 (0.2.41 to 0.2.45): the Song / Video switch, videos starting from the beginning, and the video bar that keeps playing and opens again.

- 2026-12-26 (0.4.38): the new look in portrait and landscape, all library tiles offline and online, song and video playback, video downloads, saved videos offline, and pausing while a video loads.
- 2026-12-27 (0.4.41): the Hi-Res button in the cover flow (portrait), and a saved 1280x536 video after a restart of the phone.
- 2026-12-27 (0.4.42): the Library button from the Hi-Res cover flow and from the online page.
- 2026-12-27 (0.4.45): starting with Screen rotation set to Landscape and to Auto, and Settings > About.
- 2026-12-27 (0.4.46): the screen stays bright while a video plays.
- 2026-12-28 (0.4.47): starts faster. The first screen no longer waits for a large web page, and the songs on the phone are grouped faster.
- 2026-12-28 (0.4.57): the interface question after an update, and Symbian Classic on a dark theme, upright and in landscape: lists, search, queue, downloads, lyrics, equaliser, video and settings. In both interfaces a video goes on after another app was in front.
- 2026-12-28 (0.4.59), Symbian Classic: the search keyboard stays upright, one volume message that follows the keys, and the full-screen video controls (tap, seek bar, pause, double tap to jump 10 seconds, small picture), with downloaded and streamed videos.

Not tested: Symbian Classic with a light theme, during a phone call and with headset keys, signing in with a new cookie since 0.4.57, streams going on in a lower quality when graphics memory is short, the Hi-Res button in landscape, flight mode end to end, sleep timer, the older interface since 0.4, the headset pause key while a video loads, and holding the phone sideways the other way round.

The portable code passes its 19 host test suites.

### Known limits
- With Wi-Fi on, Bluetooth earbuds can have short audio gaps. This is the phone's Wi-Fi and Bluetooth radios clashing, not the app; turn Wi-Fi off while listening to music on the phone.
- Unofficial hobby client: it can stop working when the music service changes.
- Videos need the phone's graphics memory, and something on the phone fills it over many hours (what does is not known). A video then shows "Too little graphics memory free (-12017)": restart the phone and it plays again.
- Tested on the Nokia 808 only (360x640 touch).
- Signing in with a cookie does not work right now for some accounts: the service answers that the cookie is not valid any more. Everything else works without an account.

### Build
`native-app/build.sh` builds `dist/RetroYTM.sis` with the owner's toolchain ([symbian-s60v3-toolchain](https://github.com/RetroSym/symbian-s60v3-toolchain)), S60 3.2 SDK, gcce. The portable parsers are published on their own as [ytm-core-cpp](https://github.com/RetroSym/ytm-core-cpp) (630 host checks) and the audio decoders (FLAC, MP3, Ogg Vorbis, Opus, resampler, file quality probe) as [audio-decoders-cpp](https://github.com/RetroSym/audio-decoders-cpp). UID `0xE7A3D505`. See `native-app/ARCH.md`.

Symbian Classic lives in `retroytmcl.dll` (`native-app/classic/`, Avkon, built with the Belle SDK, UID `0xE7A3D526`) and is loaded only when it is chosen.

The new look lives in `retroytmgl.dll` (`native-app/gpu/`, OpenGL ES 2.0, UID `0xE7A3D51A`) and is loaded only where the phone supports it. Its first version is published with a demo as [belle-gles2-ui](https://github.com/RetroSym/belle-gles2-ui). The build also needs the GLES 2 files of the Belle SDK.

**Unofficial.** RetroYTM is a hobby client for personal use. It is not made,
endorsed or supported by the music service or its owner, uses none of their
logos or artwork, and can stop working whenever the service changes.


## Support

RetroYTM is free. If it is useful to you, you can support its development.

[![Support on Patreon](https://img.shields.io/badge/Support%20on-Patreon-F96854?style=for-the-badge&logo=patreon&logoColor=white)](https://www.patreon.com/c/manojanasuri)

## Credit

If you build on this, a link back to this repository is appreciated.

## Licence

MIT (own code, see `LICENSE`). RetroTLS / BearSSL: MIT.
No logo, name or artwork of the music service is used; the app icon is
original.

Built with the help of AI coding tools.
