# RetroYTM

A native C++ music client for the **Nokia 808 PureView** (Symbian Belle, 360x640 touch). No Python, no relay: it talks HTTPS straight to the music service with [RetroTLS](https://github.com/RetroSym/retrotls-s60) (BearSSL). Inspired by the desktop client ytm-rs.

Install `RetroYTM-Native-<version>.sis` from the [releases](https://github.com/RetroSym/RetroYTM/releases) (tags `native-v...`). Current release **0.2.45**.

### What it does
- Plays **all the music on the phone** (memory card folders) offline, with tags and embedded album covers. The *On this phone* page has sections: Shuffle all, All songs, Artists, Albums, Folders and Recently added.
- Streams from the music service: search with suggestions, Home and Explore feeds, moods, albums, playlists, artists, song radio, synced lyrics (LRCLIB), related songs.
- **Song / Video switch** on Now Playing: tap the video side and the song's music video plays (360p by default). It starts from the beginning, or from the same moment as the song if you choose that in Settings > Playback > Video starts. Switch back and the song carries on. It needs a connection and works for online songs, not for music files on the phone. Songs without a video say "Video not available".
- **Keep watching while you browse**: swipe the video down and it keeps playing in a bar above the tabs. Tap the bar to open it again, or tap the X to close it and leave the song paused.
- **Tap a lyric line** in synced lyrics to jump to that part of the song.
- **Quality labels** on the songs on your phone, for example `FLAC 24-bit / 96 kHz` or `MP3 320 kbps`.
- **Online / Offline switch** in the top bar: Offline shows only the music on the phone and starts no connection.
- **Hi-res FLAC** up to 24-bit 96/192 kHz files (resampled to what the phone accepts), with a Hi-Res section, and a fix for CTIA headsets in the 808's OMTP jack.
- **Songs by language** (Library > On this phone > Languages), and a swipe on the cover for the next or previous song.
- **Sort** song lists (Recently liked, Oldest, Title, Artist, Album, Time) and **select several songs** (long press) to download, queue or add to a playlist in one go.
- **Equaliser**: the phone's own sound effects on the music player, an 8 band equaliser with presets and a Custom preset, bass boost, stereo widening and loudness. Open it from the EQ button on Now Playing (quick sheet) or full screen.
- **Smooth, polished look**: rounded cards, pills, sliders, icons and artwork corners are drawn with smooth edges, artists show as circles, and menus open as a dark sheet from the bottom. One amber accent colour throughout.
- **Landscape layout** and a Screen rotation setting (Auto / Portrait / Landscape, in Settings > Display), made for landscape phones such as the Nokia E6.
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
Tested by hand on a real Nokia 808:
- 2026-12-13 to 2026-12-14: local and streamed playback, next track, seek, background playback, volume keys, earbud taps, downloads to a folder, local covers, On this phone sections, offline start, search, lyrics.
- 2026-12-23 (0.2.33): hi-res FLAC and the headset fix.
- 2026-12-25 (0.2.41 to 0.2.45): the Song / Video switch, videos starting from the beginning, and the video bar that keeps playing and opens again.

New in 0.2.45 and not confirmed by hand yet: dragging the volume slider on the video screen, the fix for videos that sometimes started at low volume, and the fix for covers blinking on Home. Not tested: flight mode end to end, sleep timer.

The portable code passes its 18 host test suites.

### Known limits
- With Wi-Fi on, Bluetooth earbuds can have short audio gaps. This is the phone's Wi-Fi and Bluetooth radios clashing, not the app; turn Wi-Fi off while listening to music on the phone.
- Unofficial hobby client: it can stop working when the music service changes.
- Nokia 808 only (360x640 touch).

### Build
`native-app/build.sh` builds `dist/RetroYTMn.sis` with the owner's toolchain ([symbian-s60v3-toolchain](https://github.com/RetroSym/symbian-s60v3-toolchain)), S60 3.2 SDK, gcce. The portable parsers are published on their own as [ytm-core-cpp](https://github.com/RetroSym/ytm-core-cpp) (630 host checks) and the audio decoders (FLAC, MP3, Ogg Vorbis, Opus, resampler, file quality probe) as [audio-decoders-cpp](https://github.com/RetroSym/audio-decoders-cpp). UID `0xE7A3D505`. See `native-app/ARCH.md`.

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
