# Hi-Res Streaming Mode

Online Mode now has two kinds of streaming:

- **Standard Streaming**: YouTube Music's own AAC stream, as before.
- **Hi-Res Streaming** (Settings > Online streaming > Hi-Res Mode): the same YouTube Music search,
  browsing and queue. When a song starts, RetroYTM looks for the same recording in lossless at a
  source it may legally stream, checks the stream itself, and plays it while it downloads into a
  temporary buffer. When no such recording exists, it says so and plays the standard stream
  (or waits for your Play, if you chose "Ask").

Nothing here copies code from other projects or uses private or unofficial endpoints, shared app
secrets or DRM workarounds. Every source below uses its documented, public API.

## What each source can do (December 2026)

| Source | What RetroYTM does with it | What it needs |
|---|---|---|
| Internet Archive | Searches, matches and **streams** FLAC (16- and 24-bit) | Nothing. Only items with a Creative Commons or public-domain licence URL are used, so this is openly licensed music (netlabels, live archives, public domain), not the chart catalogue |
| MusicBrainz | Identification only: finds the song's ISRCs from title, artist and length | Nothing (sends a User-Agent naming RetroYTM, as its rules ask) |
| TIDAL | Catalogue look-up by ISRC: can tell you TIDAL has the song in lossless / Hi-Res | A free app registration at developer.tidal.com (client id + secret in `hires_keys.txt`). **No playback**: TIDAL gives full tracks only through its own Player SDK (Android, iOS, Web) with a TIDAL login and encrypted manifests, which can't run on Symbian |
| Qobuz | Not built (a stub that says why) | Qobuz has no public developer programme; API app ids are given to approved partners only, and streaming also needs a Qobuz subscription. If Qobuz ever approves RetroYTM and documents the access, an adapter can be added next to the others |

Also checked and not usable for this: Deezer's public API (30-second previews only, no lossless),
7digital (commercial agreement, its streaming API serves MP3 / AAC), Apple Music and Amazon Music
(DRM-protected, no raw streams for third-party players).

So, today, most chart songs will show **"No Hi-Res for this song"** and play the standard stream.
The engine is built so a licensed source can be added later as one more adapter
(`core/hrsource.h`, class `Provider`) without touching the rest.

## The 808's real audio limits

- RetroYTM's own PCM player (`symbian/pcm_audio.cpp`) feeds the phone's audio server through
  `CMMFDevSound`. The S60 3.2 / Belle DevSound encodings are 8-bit and 16-bit PCM only (no 24-bit
  format exists in `TMMFSoundEncoding`), and the player opens it at 48 kHz at most.
- So every stream leaves the app as **16-bit PCM at up to 48 kHz**. 24-bit is dithered (TPDF) to
  16-bit; 88.2 / 176.4 kHz go to 44.1 kHz and 96 / 192 kHz to 48 kHz through the core resampler.
- The Now Playing screen and Audio quality page say this: "Plays as 16-bit / 48 kHz on this phone".
  The source's real format is shown separately, and it is never shown as the output.
- `tests/symbian_hires_caps` (hires_caps.exe) can list what DevSound reports on the phone; its
  results are not in this repository, so nothing here assumes more than the 16-bit / 48 kHz path.
- A 24/192 FLAC is about 4-9 Mbit/s and decoding it on the 808's ARM11 costs more CPU than 24/96 or
  24/48. Medium or Low give the same sound out of the 808 with less data and less CPU.

## How a song is resolved

```
YouTube Music song (title, artist, album, length)
  -> MusicBrainz: ISRCs of recordings with the same title, artist and length (within 5 s)
  -> each source: search -> candidates (Internet Archive: items -> FLAC files)
  -> core/hrmatch Score: ISRC match = 100 (length must agree within 10 s);
     else title (decorations like "(Official Video)", "feat." removed) + artist + length (<= 10 s)
     + album; a different version (live, remix, acoustic, instrumental, karaoke, cover,
     sped up / slowed, demo, edits) is never accepted; accepted at 70 or more
  -> core/hrquality PickFormat: the best offer for the preference (below)
  -> stream check: the first bytes must be FLAC; bits / rate / length come from STREAMINFO,
     not from the source's listing ("listed as 24-bit, the file is 16-bit" is shown)
  -> first ~8 s analysed (core/hrprobe Analyser): a 24-bit file with 16-bit audio, a 96 / 192 kHz
     file with nothing above ~22-24 kHz (upsampled), or a lossless file with a lossy file's cut-off
     are labelled for what they are and never shown as Hi-Res
  -> streamed in 1 MB byte ranges into E:\Data\RetroYTMN\cache\hires_stream.hrs (deleted when the
     song changes); playback opens after the header + 4 s, the decoder only reads bytes that are in
     (core/hrstream StreamPlan), network errors back off 2-32 s and the player keeps its place
     (silence instead of an underrun) until data comes back
```

If the chosen file fails the check, the next offer or candidate is tried. If nothing is left, the
song plays the standard stream (or waits for Play), with the reason in Audio quality.

## The three preferences

They order what a source really has; nothing is converted to reach them.

- **Highest**: 24-bit / 192 kHz, then the highest genuine resolution (24/176.4, 24/96, ...),
  then 16-bit lossless.
- **Medium**: 24-bit / 96 kHz, then 24/88.2, then other 24-bit (48 / 44.1, then 176.4 / 192),
  then 16-bit lossless.
- **Low**: 24-bit / 48 kHz, then 24/44.1, then 16-bit lossless (less data), then higher 24-bit rates.

Lossless always beats lossy. "Hi-Res" means lossless and 24-bit or above 48 kHz, after the checks.

## On the phone

- Settings > Online streaming: Hi-Res Mode on / off, Hi-Res quality (Highest / Medium / Low),
  When a song has no Hi-Res (play the standard stream / ask), Hi-Res sources (what each needs).
- Now Playing, under the artist: `FLAC · 24-bit / 96 kHz · Internet Archive` (accent colour when
  verified Hi-Res), `Hi-Res: looking for a lossless match...`, `... · waiting for the network`,
  `AAC · 131 kbps · YouTube Music (no Hi-Res)`.
- Player ... menu: Audio quality (source, codec, bit depth, sample rate, bitrate, lossless or not
  and how that was checked, Hi-Res or not, the analysis, the phone's output), Play the standard
  stream, Try Hi-Res for this song.
- `E:\Data\RetroYTMN\hires_keys.txt` (optional, never logged):

```
tidal_client_id=...
tidal_client_secret=...
tidal_country=IN
```

## Code

- `core/hrquality.*` formats, preferences, labels, 808 output path
- `core/hrmatch.*` matching
- `core/hrprobe.*` header probe (FLAC, MP3, ADTS, MP4, Ogg, WAV) and the analyser
- `core/hrstream.*` byte-range plan, gates, back-off, speed check
- `core/hrsource.*` MusicBrainz, Internet Archive, TIDAL catalogue, Qobuz stub, resolver
- `symbian/hires.*` CHiResEngine: runs the resolver over CNetHub, streams, probes, analyses
- `symbian/hires_io.h` what CPlayer sees; `symbian/player.cpp` Hi-Res branch in StartL /
  MaybeOpen, fallback, `symbian/pcm_audio.*` stream gate (growing file)
- Host tests: `tests/test_hrquality.cpp`, `test_hrmatch.cpp`, `test_hrprobe.cpp` (ffmpeg-made files),
  `test_hrstream.cpp` (a 24/96 FLAC streamed in pieces with a dropped connection: bit-exact),
  `test_hrsource.cpp` (fixtures in the documented JSON shapes; the hosts were not reachable from
  the build machine, so the shapes are from the APIs' documentation)
