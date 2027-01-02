# RetroYTM native 0.2.15: phone test list

Install `dist/RetroYTM.sis` (upgrades the 0xE7A3D505 UI spike). Log: `E:\retroytmn_log.txt`.
Data: `E:\Data\RetroYTMN\` (settings, likes, history, cache\, thumbs\). Cookie: `E:\Data\RetroYTM\cookie.txt`.

## 0.4.60 Hi-Res only
- [ ] On this phone > Artists > an artist with hi-res and normal versions (Billie Eilish, say): the first row is
      "Hi-Res only: 12 of 30 songs, 24-bit or above 48 kHz". Tap: only the hi-res songs, titled "Billie Eilish
      (Hi-Res)". Its menu: Play / Shuffle play only those.
- [ ] The same on an album, a folder, a language, Singles, All songs (opens Hi-Res tracks) and an m3u playlist.
      Every interface (Modern, the new look, Symbian Classic).
- [ ] An artist with only hi-res songs, or none: no row.

## 0.4.60 Karaoke mode
- [ ] Player "..." menu > Karaoke mode (every interface): full screen, the song at the top, the line being sung
      large and filling in amber as it goes, the line before dim, the next ones below. Timed lyrics from
      LRCLIB or an .lrc; untimed ones follow the song roughly (it says so). No lyrics: "No lyrics for this song".
- [ ] A phone FLAC, Ogg or Opus song: the strip says "Singer's voice: turned down"; the lead voice is much
      quieter, bass, drums' low end, cymbals and instruments panned to the sides stay. Tap the strip: as recorded,
      tap again: down. A phone MP3: it restarts at the same point in the app's player (log "player: reopen"),
      then the same.
- [ ] A YouTube song (streamed or saved), or a phone M4A / AAC / ALAC / WMA: "only phone FLAC, MP3, Ogg or Opus
      files"; the lyrics still show. A mono song: "this song is mono, it can't be turned down".
- [ ] Next song while it shows: the new lyrics, the voice still down. Tap above the strip or any key: it closes
      and the voice is as recorded again (from the next buffer).
- [ ] Sound: songs with a lot of centred reverb keep some voice (the echo); a centred snare or piano also drops.
      Note how well it works on a few of your songs. CPU: no stutter on 24-bit/96k FLAC with the EQ on too.

## 0.4.60 Headset button: press twice or three times
- [ ] Settings > "Press the headset button twice or three times" (on by default). One press: play / pause, about
      half a second later than before (it waits to see if another press comes). Two quick presses: next song.
      Three: previous song. Log "key: headset button x2".
- [ ] Bluetooth earbuds that send one press twice: still play / pause (presses under 0.12 s apart count once).
      If your earbuds skip songs by themselves, turn the setting off: every press is play / pause at once.
- [ ] Video showing: the video's own handling of the button, as before.

## 0.4.60 Edit song info
- [ ] A phone song's menu > "Edit song info...": Title, Artist, Album, each filled with what shows now. Change
      them: "Saved in RetroYTM (the file is not changed)"; lists, Artists and Albums show the new names.
- [ ] Rescan music, restart the app: the edited names stay (<index>.edit.txt). The file's own tags are unchanged
      (check on a PC). Cancel at any of the three questions: nothing changes.
- [ ] An empty field leaves that name as it shows now.

## 0.4.60 Listening stats
- [ ] Library > Listening stats (new look: Library > playlists row): Last 7 days, the 7 days before, Today,
      Since the count began, Top artists (up to 5) with their time, and the most played song.
- [ ] Play 10 minutes: Today and Last 7 days go up by 10 min. Paused time does not count.
- [ ] Restart the app: the numbers stay (<data dir>stats.txt, days older than 35 are dropped).

## 0.4.60 Back up and restore
- [ ] Settings > Back up or restore > Back up now: toast "Backed up N files to E:\Data\RetroYTM backup\";
      the folder has settings, likes, searches, history, plays, stats, bookmarks, albums, alarm and eq\*.txt
      (not cookie.txt). The row shows "Last backup <date time>".
- [ ] Like a song, change a setting. Restore the backup... > "Restore, then restart RetroYTM": toast "Ready: close
      RetroYTM and open it again". Close and open: the like and the setting are as at the backup (log
      "restore: N files into place"); <data dir>restore\ is gone.
- [ ] Cancel at the question: nothing changes.

## 0.4.60 Wake-up alarm
- [ ] Play the song to wake up to. Settings > Wake-up alarm > "Set it, with the song playing now": pick the hour,
      then the minutes. Toast "Alarm at 7:30. Keep RetroYTM running" (a streamed song adds that a saved one rings
      without a network). The row shows "7:30 every day • <title>".
- [ ] Set it 5 minutes ahead, put RetroYTM in the background, lock the phone. At the time: the song starts quiet
      and gets to the set volume in about 30 s; "Good morning"; log "alarm: fired". The next day: again.
- [ ] Offline, with a streamed song chosen: after 20 s a random phone song plays instead (log "a phone song
      instead").
- [ ] Change the time, "Use the song playing now", "Turn it off". Restart the app: the alarm is set again.
      Change the phone's clock: the alarm follows the new time (log "clock changed").
- [ ] Known limit: closed app or a phone restart = no alarm until RetroYTM runs again.

## 0.4.60 Fade between songs
- [ ] Settings > Fade between songs: Off (default), 2 to 10 seconds. Pick 6: a song that ends by itself fades
      out over its last 6 s; the next one starts quiet and fades in over its first 6 s (streamed, saved, FLAC,
      MP3, AAC). It is not an overlap: the 808 path here plays one song at a time.
- [ ] Tapping another song or Next during a fade: the new song plays at full volume at once.
- [ ] Songs under 18 s (3x the fade): no fade. The last song with Autoplay off and no repeat: no fade-out.
- [ ] Sleep timer "end of song" still fades its own way and pauses. Battery: no change between fades (the fast
      timer only runs near a song's start or end).

## 0.4.60 m3u playlists
- [ ] Put a .m3u or .m3u8 (from Winamp, foobar2000, MusicBee, VLC...) in a music folder, beside its songs or
      with paths like ..\Album\01.flac, E:\Music\x.mp3 or file:///E:/Music/x.mp3. Rescan. Log: "local scan:
      N songs, 1 playlists".
- [ ] On this phone > Playlists: the file's name (or its #PLAYLIST: title), folder under it. Open: its songs in
      order, as far as they are on the phone (log: "playlist: 2 of 30 songs are not in the scanned music").
      Play and Shuffle from the row's menu. The new look: Library > "Phone playlists".
- [ ] A Windows (Latin-1) file with accents in the names: the songs are found. Stream URLs in it are skipped.

## 0.4.60 Bookmarks
- [ ] Play a long mix (or any song, or a video). Player "..." menu > Bookmarks...: "Add a bookmark at 12:34"
      (the time now). Toast "Bookmark at 12:34". Again at the same place: "Already a bookmark at ...".
- [ ] Later, Bookmarks...: "Go to 12:34" lists each one in time order; tapping it jumps there (streamed,
      saved, phone song, and with the video showing). Over an hour: "1:02:03".
- [ ] "Remove a bookmark..." > "Remove 12:34": gone. Restart the app: bookmarks stay (<data dir>bookmarks.txt).

## 0.4.60 Most played
- [ ] Play a song past 30 s (or past half of a short one): Library > Most played lists it, "Artist • 1 play".
      Play it again to the same point: "2 plays", and it moves above songs played once. Skipping before 30 s
      does not count. Seeking past 30 s counts once.
- [ ] The new look: Library > playlists shows "Most played" with a song count; open, Play, Shuffle work.
- [ ] Restart the app: the counts are still there (<data dir>plays.txt and plays_n.txt).

## 0.4.60 Delete songs from the phone
- [ ] A phone song's "..." menu (any interface): "Delete from phone..." (not on YouTube songs). It asks
      "Delete "<title>" from the phone? This cannot be undone." with Delete the file / Keep it.
- [ ] Keep it: nothing happens. Delete the file: the toast "Deleted from the phone", the file is gone from the
      card (check in the file manager), the list it was in shows without it, Most played too.
- [ ] The song that plays now: "It is playing: play another song first", nothing deleted.
- [ ] During a music scan: "Scanning: try again in a moment". A read-only file: deleted too.

## 0.4.60 Sleep timer fade-out
- [ ] Sleep timer 15 min: the music plays at full volume until the last 30 s, then gets quieter smoothly
      and pauses at 15 min by the clock (it used to run about twice as long: the tick count per minute
      was for a 0.25 s tick, the tick is 0.5 s). Press play: full volume again.
- [ ] "End of song": the song fades over its last 10 s, then pauses. Next play: full volume.
- [ ] Turn the timer off during the fade: full volume at once.

## 0.4.60 Home screen widget (Belle)
Build: needs the Belle publisher files in the FP2 SDK (as for RetroBattery: setup-belle.sh of
RetroSym/belle-hswidget-gcce). Without them build.sh prints "widget skipped" and the app is as before.
- [ ] Install, open RetroYTM once. Log: "widget: helper started". C:\data\retroytm_widget\ has card0/1.png
      and log.txt ("start", "publish: HsException -1 ..." until the widget is added: normal).
- [ ] Home screen: add widget, "RetroYTM" is in the list. The card shows "RetroYTM / Tap to open" at first.
- [ ] Play a song: within about a second the card shows the cover, title, artist and "Playing"; pause: "Paused";
      next song: the new one. A phone song's cover too. No cover yet: a play sign in a grey square, then the cover.
- [ ] Exit RetroYTM: the card says "Stopped".
- [ ] Tap the card with RetroYTM in the background: it comes to the front. With RetroYTM closed: it starts.
      Look in the widget's log.txt for "hs event N" / "hs item N image1" and "open: ..." and note the numbers
      (the tap numbering is not confirmed on the phone; if the tap does nothing, those lines say why).
- [ ] Restart the phone without opening RetroYTM: the card still shows the last song (and a tap opens it).
- [ ] Battery: no change while music plays (the card is only redrawn when the song or playing/paused changes).

## 0.4.60 Fewer "Cannot play" errors
- [ ] Stream songs on mobile data until one fails at first. Log: "retry 1 of 2", and if that fails too
      "player: retry 2 in 6 s" then "retry 2 of 2"; only after both "Cannot play". Note how often retry 2 saves it.
- [ ] While a song plays, the next one is fetched ahead. If that fails: "player next <id>: retry 1 of 2" about
      15 s later and "retry 2 of 2" about 60 s after that, with no message on screen; when the song comes up it
      plays at once ("perf: tap -> first audio ... prefetched").
- [ ] A saved (cached) song playing: the next streamed song is now fetched ahead too (it used to start only
      when the next song came up). With Offline on: nothing is fetched.
- [ ] Skip past a song whose fetch-ahead is waiting to retry: no crash, the new song starts normally.

## 0.4.60 Seek previews on videos
- [ ] Play a song's video (streamed). Log "video: seek previews yes". Drag the seek bar of the full-screen video
      (Modern / Classic): a 160x90 frame of that moment shows above the finger, in a white frame, and follows it;
      the picture stops above the box while dragging and is whole again on letting go; the seek lands there.
- [ ] The new look (graphics-chip player): dragging the slider under the video shows the frame of that moment in
      the picture itself; letting go plays from there.
- [ ] The first drag over a part may show a black box for a moment (the sheet loads, about 50 KB), then the frame.
- [ ] A saved video, online or offline after it was watched once: previews too (spec kept in F:\YT\sb\).
- [ ] A video without previews (log "none"): dragging works as before, no box.
- [ ] Memory: drag back and forth over a long video many times: no out-of-memory (sheets are freed after each seek).

## 0.4.60 Search history
- [ ] Search page with an empty field shows "Recent searches" (last 10, newest first) online, and now also with
      the Offline switch on in the new look (it showed only "Type a song...").
- [ ] Offline, tap a recent search: the matching songs on the phone show (before, nothing).
- [ ] Settings > Network area > "Clear search history" (with the count): empties the list, kept after a restart.

## 0.4.60 Real albums for folder dumps (Hi-Res albums)
- [ ] The Hi-Res songs whose album tag is the folder's name (or empty), 12 or more songs by 4 or more artists:
      with a connection, log "albums: N songs with a folder name as their album", then one song search every
      1.5 s ("albums: N songs moved to their real album"). Hi-Res > Albums then lists the real albums / movies.
- [ ] E:\Data\RetroYTMN\albums.txt holds "loc:id<TAB>album" lines; after a restart offline the albums stay split.
- [ ] A normal album folder (one artist, or an album tag that differs from the folder) is left as it is.
- [ ] A song the search cannot place keeps the folder album (an empty entry in albums.txt, not asked again).
- [ ] Searching yourself while it runs: your results show, the lookups go on afterwards.
- [ ] Offline mode on: no lookups (only what albums.txt already has).

## 0.4.60 About with the support page and QR code
- [ ] Settings > About (Modern and the new look) and Options > About (Symbian Classic): a full-screen page with
      "RetroYTM 0.4.60", Made by Manoj Anasuri, "Free app. Support:" https://github.com/RetroSym/RetroYTM#support
      and its QR code on white. Scan it with the Android phone: it opens the Support part of the README.
- [ ] Landscape: text on the left, the code on the right, nothing cut off. Turning the phone while it shows: redrawn.
- [ ] A tap anywhere or any key closes it; the page under it is as before.

## 0.4.60 Lyrics for the songs on the phone, also in offline mode
- [ ] Offline switch ON, Wi-Fi or data available, play a FLAC / MP3 on the phone, open Lyrics: they load
      (log "net: ..." to lrclib.net only; Home and search still say Offline mode is on).
- [ ] Settings > Network > "Lyrics in offline mode" Off: with Offline on, lyrics of a new song do not load, nothing connects.
- [ ] Play the same song again with no connection at all (flight mode): the lyrics show at once
      (log "lyrics: from a file", kept in E:\Data\RetroYTMN\lyrics\). Synced lines still follow the song.
- [ ] An .lrc next to a song ("Song.flac" + "Song.lrc") is used first, no connection needed; a plain .txt-style .lrc
      without times shows as unsynced lines.
- [ ] Streamed songs: lyrics found once also show offline later.

## 0.4.60 Sort by quality
- [ ] Library > Hi-Res (and On this phone > All songs): the sort has a new "Quality" choice (chips in Modern,
      the Order menu in the new look, Sort by in Symbian Classic). Best first: 24-bit 192 kHz, 24-bit 96 kHz,
      24-bit 88.2 kHz, 24-bit 48 kHz, 24-bit 44.1 kHz, 16-bit FLAC / ALAC / WAV, then MP3 / AAC / Ogg / Opus by
      bitrate (320 kbps before 256 before 128). Songs of the same quality go A to Z.
- [ ] The choice is kept after a restart; the other sorts still work.

## 0.4.60 The app's own equaliser (FLAC / hi-res, Ogg, Opus, MP3) and IEM profiles
- [ ] Equaliser on, a preset with bass (e.g. Bass booster), a 24-bit FLAC: the bass is clearly louder than with the
      equaliser off (before 0.4.60 FLAC ignored the equaliser). Log "pcm eq: N filters at 48000 Hz".
- [ ] Moving a slider while a FLAC plays changes the sound within a second, without clicks or dropouts.
- [ ] Seek inside a FLAC with the equaliser on: no burst of noise.
- [ ] Strong boosts (all sliders +12 dB): no crackling or distortion (the automatic preamp turns it down).
- [ ] MP3 with the equaliser on now plays through the app's own decoder (log "player pcm backend"), sounds right.
- [ ] Settings > Playback > "IEM profile (equaliser)": the list has None, V-shape balance (built in) and every
      .txt in E:\Data\RetroYTMN\eq\ (the folder is made on the first tap). Pick V-shape balance: a little less deep
      bass, softer upper treble. Copy an AutoEq / squig.link "ParametricEQ.txt" there and pick it: log
      "eq profile: N filters". A .txt with no filters says "No filters found in that file" and stays on None.
- [ ] A streamed song with a profile on: the phone's own equaliser gets the profile's curve added (sounds similar).
- [ ] Profile and sliders together: both heard; Equaliser off turns both off.
- [ ] Speed: a 24-bit / 96 kHz FLAC with a profile and sliders on, screen on, scrolling the library: no dropouts.
      Note the "pcm perf" lines compared with the equaliser off.
- [ ] The choice of profile is kept after a restart.

## 0.4.60 Volume levelling
- [ ] Settings > Playback > "Volume levelling" is On by default; tapping it switches, kept after a restart.
- [ ] A FLAC / MP3 / Ogg / Opus file with ReplayGain tags (e.g. tagged with foobar2000 or `rsgain easy`): log line
      "player level N cB -> xM/1000" at its start; a loud modern track (gain around -8 dB) plays clearly quieter
      than with levelling Off, a quiet old track (gain 0 dB or above) the same as Off.
- [ ] A file without tags: "player level 0 cB -> x1000/1000", plays as before.
- [ ] A streamed song: the level comes from the service (loud pop songs a little quieter, about 0 to -8 dB).
- [ ] Volume keys and the slider still go 0..10 and feel the same; the level is applied on top.
- [ ] Levelling Off: every song exactly as in 0.4.59 (from the next song on).

## 0.4.60 Headset remote buttons (wired IEMs through an OMTP adapter, earbuds, side rocker)
- [ ] Settings > Playback shows "Hold volume to skip songs" (On by default) and "Headset button test" (Off).
- [ ] Headset button test On, then press each button on the wired remote, then the side rocker: a message
      names each one ("Volume up: click", "Volume up: press", "Volume up: release", "Play/pause: click" ...).
      Log lines "key: ..." say the same. Note which buttons show nothing: the phone did not pass them on.
- [ ] Remote play/pause button: pauses and plays again (one toggle per tap).
- [ ] Remote volume up / down, short tap: one volume step each ("Volume N / 10"), no song change.
- [ ] Hold remote volume up about 1 s: next song, no volume change; releasing does nothing more.
- [ ] Hold remote volume down about 1 s: previous song (more than 4 s into a song: that song from the start,
      as the earbuds' previous does). Holding longer still skips only once.
- [ ] The side rocker does the same (short = volume, hold = skip). Holding it no longer changes volume by one step.
- [ ] Hold-to-skip Off: every tap or hold is one volume step, as in 0.4.59. The choice is kept after a restart.
- [ ] If the test shows "press" with no "release" for a short tap, hold-to-skip will skip on every tap:
      turn it Off and report the messages.
- [ ] In the full-screen video: hold volume up = next song; short taps change volume.

## 0.2.36 Streaming
- [ ] Tap an online song that is not cached: log "perf: tap -> first audio N ms (stream, M ms buffered)".
      Note N for 5 songs (was about 4-6 s from tap; M is now ~13800, 2 segments, was ~21000).
- [ ] Next song after the current finished downloading: "perf: tap -> first audio N ms (prefetched, ...)", N under 1 s.
- [ ] Segment lines "net: id N prio 1 GET rr...googlevideo.com ... reused" while thumbnails load (were all new-conn
      in 0.2.36 logs); thumbnails still arrive.
- [ ] "resolve ok: ... client K": the next song starts at client K (its first "resolve" line, if any, names K).
- [ ] A song refused by every client ("LOGIN_REQUIRED Sign in to confirm you're not a bot"): log "every client
      refused, new session and once more" (at most once a minute), then either "resolve ok" or
      "player <id>: no playable stream, retrying once", and only after that "Cannot play" and "perf: tap -> Cannot play".
- [ ] Wi-Fi off while a song loads: "resolve <id> client N: net -14 ..., once more", then one failure, no session
      fetch, no walk over all clients.
- [ ] Leave the app idle (nothing playing) for 2 min: "net: idle 90 s, connection closed"; next tap reconnects.
- [ ] If "-4" shows again (DNS/RConnection): log "net: -4 from the network service: new socket-server session",
      then either the request works ("net: network service works again") or "network service busy, retry in 15 s"
      and the screen says "Phone network service busy. Restart the phone if it stays"; there is no storm
      of "DNS lookup failed -4" / "connection up" lines (at most one round each 15 s).

## 0.2.36 Opus
- [ ] Copy a .opus file (e.g. `ffmpeg -i in.flac -c:a libopus -b:a 128k x.opus`), an Opus-in-.ogg and an Opus-in-.oga
      to the music folder: all three show in On this phone after the rescan with title / artist / album from the tags.
- [ ] Each plays (log: "player pcm backend", "pcm opus 48000 Hz 16-bit 2 ch"); a Vorbis .ogg still plays
      (log "pcm ogg ..."), so the sniff picks the right decoder.
- [ ] Sound is clean (no clicks between 20 ms packets), the duration shown is right, the song ends on time.
- [ ] Seek forward / back with the bar, several times: lands at the tapped time at once, no burst of noise.
- [ ] Mono / low-bitrate speech Opus (`-b:a 16k -application voip`) plays at normal pitch and speed.
- [ ] Speed: log "pcm perf: 400 frames, N ms decode": 400 Opus frames = 8 s of audio, so N/8 = ms CPU per
      audio second (PC: about 4 ms; expect roughly 60-150 ms on the 808: unmeasured). UI stays smooth while playing.
- [ ] A 5.1 Opus file or a file over 12 MB: does not play, log "pcm open failed (opus): ...", the app keeps running.

## 0.2.35: 603 tester fixes, cover swipe, songs by language
- [ ] Phone without E: (Nokia 603): data goes to F:, or C:\Data\RetroYTMN\ as a last resort (log line "boot: data dir").
      On C: the song cache keeps 3 songs and the cover cache about 60 files. Covers show.
- [ ] Settings > Network > Offline mode: on = no connection is ever started, no "no network" toasts, starts on
      "On this phone", search says "Offline mode is on". Off = connects again.
- [ ] Top search button on any "On this phone" / Hi-Res page asks "Search this phone" and lists matching files.
- [ ] Exit (Settings > Exit, or the player menu) closes the app: not in the task list afterwards (at most 4 s).
- [ ] Phone Gallery shows no song covers (cache files are .tmb); old .jpg covers are removed at start.
- [ ] Now Playing: swipe left on the cover = next song, swipe right = previous (portrait and landscape).
      A short or mostly vertical swipe does nothing; swipe down still closes the player; list / lyrics scrolling
      and the seek bar are unchanged.
- [ ] Library > On this phone > Languages (and Hi-Res Audio > Languages, hi-res songs only): a list of languages
      with song counts; tap one = its songs (sort chips, Play / Shuffle as on other local lists).
      First start after the update rescans once (index format changed). Telugu / Hindi / Tamil songs land in the
      right language by tag, genre / folder word or script; Latin-script titles with no hint are under "Other".
      Log: "local: languages grouped, N songs in M ms" (about 3000 songs: well under a second).
- [ ] Hi-Res artist and album rows now open their songs (the prefix check was off by one before).

### 0.2.35 Speed (check the log for "perf:" lines; they show ms, only the ones of 2 ms or more are written)
- What changed: the artist / album / folder / language groups and the hi-res counts are built once per scan and kept
  (names point into the songs: no heap cell per song; before, every Library rebuild and every hub open did an
  AllocL per song, several times). Local song lists are built straight from the scan result (no 1.6 KB TQItem copy
  and no temporary strings per song). Opening On this phone / Hi-Res / a list of its songs now shows the page with its
  title and "Loading..." in the first frame and builds the rows right after, so a tap answers at once.
  New log lines: "perf: page build", "perf: push page", "perf: back", "perf: player open / close", "perf: OpenListL",
  "perf: RowsL", "perf: LocalHubL", "perf: local groups", "perf: tap act N -> frame drawn M ms".
- Not done: the per-scan cache of finished list items (a second copy of up to 3000 items, about 1 MB, and it would
  need dropping when Romanize changes); building straight from the scan result removes most of that cost without it.
- Measured on the PC: nothing: this code only runs on a Symbian phone. Numbers have to come from the phone log.
- [ ] 808 with about 1000+ songs: Library > On this phone, All songs, Artists, Albums, Hi-Res Audio: the page title shows
      at once, the rows follow. Compare the "perf: tap act ... frame drawn" and "perf: OpenListL" lines (before: the
      same taps waited for the whole build).
- [ ] Library page opens and comes back (Back) without a pause; "perf: RowsL" for the Library is under a few ms.
- [ ] Back during "Loading..." leaves the page cleanly (no empty page left behind).
- [ ] After a rescan (Settings > Music folders > Rescan) the lists and counts are right again (not stale).
- [ ] Now Playing opens, closes and the first frame after the tap: see "perf: player open".

### 0.2.35 Hi-res seek / pause fix (own PCM player, FLAC and MP3)
- Cause could not be pinned without the phone, so Pause then Play and a seek while playing now do what a fresh open does:
  the old DevSound is dropped, a new one is made and initialised, the position is restored (decoder and file stay open),
  then PlayInitL. A late PlayError(KErrCancel) from our own Stop() no longer ends the song.
  Log lines "pcm: pause / resume / seek / PlayInitL / first BufferToBeFilled / PlayError / positioned at ... by seek table or REWIND".
- [ ] Hi-res FLAC (24-bit) and MP3 on the own player: drag the seek bar a few times, early and late in the song:
      it keeps playing from the right place each time, never stuck.
- [ ] Pause then Play a few times (also after a seek, and after the song has played a while): resumes where it stopped.
- [ ] The log shows "pcm: first BufferToBeFilled N ms after PlayInitL" after every resume and seek, and
      no "PlayError" other than at the end of the song. If a long seek logs "REWIND (long skip)", note how long it took to start.

## 0.2.2: hang fix, offline
- [ ] Log has `hb: <frames> <net> <decodes> <stage> idle N thumbs fetching M` every second (every 30 s in the
      background). Open a long playlist, scroll a bit, wait: `idle` drops back to 0, no `wd: UI thread stuck`.
- [ ] Thumbnails: at most one `net: thumbs N done` line per 20; only cards/rows near the view fetch.
- [ ] `E:\Data\RetroYTMN\nothumbs.txt` present = no thumbnails at all (placeholders), log says so.
- [ ] Flight mode / no IAP: starts at once, no access-point prompt, Home shows "Offline: no network" + Retry,
      On this phone opens by itself; next start opens On this phone first. Log: one `net: offline` line per 60 s max.
- [ ] Settings > Start on: Home / On this phone.
- [ ] Local songs: long list fast scroll (drag the right-edge bar, a letter shows), next song on its own,
      screen off / locked keeps playing, volume rocker. Exit and restart: last song is there, paused, same position.

## 0.2.15: sort chips and multi-select on track lists
Pages: Library > Liked music (account), album / playlist pages, Liked songs, History, Downloads, Kept on the phone,
On this phone > All songs / an artist / an album / a folder / recent. Not on lists of albums / playlists.
- [ ] Card header (green tint, art or heart, title, "N songs", Play + Shuffle) on list pages; detail pages keep the big art.
- [ ] Sort chips under the header: Recently liked (Default on non-like lists) / Oldest / Title / Artist / Album / Time.
      One tap sorts, the active chip is green; swipe the row sideways for the rest. Play / Shuffle / tapping a song
      follow the shown order. The choice is kept after a restart (one for likes, one for other lists).
- [ ] Liked music: "Loading your likes... N" while it pages through the account, then the list. Log:
      `detail page: ... more 1`, `detail more: +N songs ...`, `liked order: N items first=<title> last=<title>`.
      Recently liked must start with your newest likes (e.g. Skyfall), Oldest with the old ones (Kabhi Aar Kabhi Paar).
      Long playlists show "Load more" at the end (Title/Artist/... sorts on Liked music too, until all are loaded).
- [ ] Title / Artist / Album / Time on ~2000 local songs: log `sort N: M songs in X ms` (want < 300 ms).
- [ ] Long press a song (~0.6 s, no lift needed) or tap Select: select mode. Top bar: X, "N selected", Select all /
      Select none. Rows get circles; tapping a row toggles it (no playback). Scrolling still works. Back key / X leave.
- [ ] Floating bar above the mini player: "+ Queue" adds the selected songs to the queue, "+ Playlist" opens the
      playlist chooser and adds them all in one go (new playlist: made with all of them), "Download N" starts the
      downloads: toast "Downloading N songs to <folder>" (or "to app storage"); local files and songs already
      downloaded are skipped. Select mode ends after an action.
- [ ] Download all (pill under the chips): same for every song of the list in the shown order.
- [ ] Downloaded songs show a small green download mark before the artist line (grey while queued / loading).
- [ ] Scrolling a long list in select mode stays smooth (frame stats in the log as before).

## Start / feeds
- [ ] Starts on Home (no scroll test). Home loads (skeleton rows, then shelves), thumbnails fill in.
- [ ] Home mood chips at the top: tap one, the feed reloads; tap again to clear it.
- [ ] "Load more" at the end of Home adds shelves.
- [ ] Explore tab loads (explore + charts + moods). A mood tile opens its page.
- [ ] Album / playlist / artist open as detail pages; Play and Shuffle buttons play the tracks.
- [ ] Error + Retry works (try with no network).

## Search
- [ ] Search icon, type a query: results, then up to 4 suggestions above them (tap one = new search).
- [ ] Filter chips (Songs/Videos/Albums/Artists/Playlists) re-search. "Load more" at the end.
- [ ] Empty search page lists recent searches; tapping one searches it.

## Playback
- [ ] Song from Home/Search: plays, queue fills with its radio (UP NEXT tab).
- [ ] Song inside an album/list page: the page's songs become the queue from that song.
- [ ] Mini player: play/pause, next; seek bar on the player; prev (restart if > 4 s).
- [ ] Shuffle / repeat toggle with a toast and stay after a restart.
- [ ] Autoplay: near the queue end, related songs are appended.
- [ ] LYRICS tab loads (synced lines follow the song); RELATED tab loads.
- [ ] Volume rocker: toast "Volume N / 10", player bar moves, value kept after restart.
      Keys still work after pause/resume and after another app played audio (re-registered on every play).
- [ ] Screen off / backlight timeout (60 s, 5 min): music keeps playing. App in background (Back at root): music keeps playing.
- [ ] Local file ("On this phone") plays; it has no radio/related.

## Menus
- [ ] "..." on a song / long press: Play now, Play next, Add to queue, Start radio, Like, Add to playlist, Download.
- [ ] "..." on an album with a playlist id: Play / Open.
- [ ] Long press on a queue row: Play now, Play next, Move up/down, Remove.
- [ ] Player "..." menu: Sleep timer (Off/15/30/45/60/end of song), Autoplay, Start radio, Add to playlist, Download.
- [ ] Top-right "..." (app menu): Settings, Access point, Clear cache, About, Exit.
- [ ] Thumbs up toggles Liked songs (toast); thumbs down skips.

## Library
- [ ] Liked songs, History, On this phone (first open starts a scan), Downloads, Kept on the phone.
- [ ] Download a song: appears in Downloads; Remove download from its menu refreshes the list.
- [ ] Signed in: Liked music, Your playlists, Albums, Artists, Songs, New playlist; Add to playlist (pick or new).

## Settings
- [ ] Sign in with cookie (toast "Signed in as ..."), Sign out (deletes cookie.txt).
- [ ] ListenBrainz token (text query); status line shows waiting listens.
- [ ] Autoplay, Sleep timer, Romanise titles (Indic titles reload in Latin letters).
- [ ] Music folders: add (folder picker: drive, folders, new folder, up), remove, reset; Scan now.
- [ ] Download folder picker / app storage; Retry failed downloads; Clear the song cache.
- [ ] Access point list (phone default + IAPs); failed feeds reload after a change.
- [ ] UI test mode: next start runs the fake model + scroll test once, then back to the real app.
- [ ] Scroll test row; Exit.

## Landscape / Nokia E6 (640x480 touch, 0.2.16)
Units follow the shorter screen side: on the E6 one unit is 4/3 px (the 808 portrait is unchanged).
- [ ] Log line `view: screen 640x480 ... unit 480` and `display 640x480: auto rotation by default`.
- [ ] Home: text and art the same physical size as other E6 apps, about 4 song rows visible; shelves show 3+ cards.
- [ ] Bottom bar is one row: Home / Explore / Library on the left, the mini player on the right
      (art, title, play/pause, next); tap the mini player opens the full player.
- [ ] Explore, Search (chips, results, Load more), Library, Settings, a list page (card header, sort chips,
      Select / Download all), select mode (top bar count, Select all, the floating Queue / Playlist / Download bar).
- [ ] Album / playlist page: art on the left of the header, Play and Shuffle buttons beside it work.
- [ ] Full player: art square on the left, volume under it; on the right title, artist, UP NEXT / LYRICS /
      RELATED strip, the list, seek bar with times, one row: shuffle, previous, play, next, repeat, like.
      Nothing overlaps, nothing off screen. UP NEXT shows when no tab is picked; Back from LYRICS goes to
      UP NEXT, Back again closes the player. Seek drag, queue row tap / long press, lyrics follow the song.
- [ ] Settings > Display > Screen rotation: Auto / Portrait / Landscape. The choice stays after a restart.
      Switching while music plays: the music keeps playing, the page keeps its place, the player keeps its tab.
- [ ] QWERTY keys (letters, Enter, Backspace) do not crash; Backspace = Back, Enter = play/pause.
- [ ] 808: default stays portrait and looks exactly like 0.2.15; with Screen rotation = Landscape or Auto
      (turned sideways, 640x360) the same landscape layouts appear.


## 0.2.36 (tester fixes, local branch tester-603-fixes)
Host tests cover only the request builders (region); everything else here needs the phone.
- [ ] Online on the 808: log shows "net: connection up" at start. If Start fails the log shows
      "net: start attempt N failed -4", then "starting connection ... again" or "attached to the active
      connection", and the app still goes online (before: every request failed for 60 s). Back-off is now 15 s.
- [ ] Local music scroll after a fresh start: no lag while covers load. Log: "perf: cover extract N ms" lines
      (one per slice, only for songs without a cached cover). Second start: no "cover extract" lines for the same
      songs (cache reused when newer than the song file; songs without a cover get a .no marker next to the cache).
      Not done: pausing the extraction while a finger is down (it runs at low priority, one song per slice).
- [ ] Settings > Display > Size: Normal / Large / Larger (x1.0 / 1.15 / 1.3), applies at once and after restart.
      Look at 360x640, 640x360 (808 rotated), 240x320 and 320x240 (small screens take at most Large):
      Home, a list, Now Playing, Settings, the bottom bar. Nothing cut off or overlapping.
- [ ] Settings > Display > Volume bar: Always (as before) / When changing volume. Hidden: a small "VOL" label
      where the bar was; a volume key or the label shows the bar for about 2 s, then it goes away. Check
      portrait and landscape Now Playing; the +/- buttons work while it shows.
- [ ] Settings > Network > Region: Auto (phone locale) or a country. Log: "region: gl XX hl yy (auto/chosen)".
      After a change Home reloads. Whether YouTube then stops showing Bollywood shelves outside India is NOT
      known: it may still follow the IP address. Check Home with Region = United Kingdom / United States.
- [ ] Stuck network service (cannot be forced; only if it happens again): log "net: RConnection::Open failed -4",
      then either "Open worked on a new socket-server session" (the retry helped) or "failed again ... looks stuck"
      and Home says "Phone network service stuck. Restart the phone". Normal starts: no such lines.

### 0.2.36 feedback round (tester)
- [ ] Now Playing: the volume slider (- bar +) is always on screen under the controls (808 portrait and landscape).
      Tap - / + = one step; tap or drag the bar = set the level; volume keys move it too. No Volume bar setting.
- [ ] Settings > Display > Status bar: Shown (default) / Hidden. Hidden = full screen, the view fills the screen;
      the choice survives a restart.
- [ ] Settings > Minimize (above Exit) and the app menu "Minimize": the app goes to the background, the music keeps
      playing, the app comes back from the task switcher.
- [ ] Ogg Vorbis (.ogg / .oga) on the phone: the files appear under Library > On this phone (title / artist / album
      from the Vorbis comments, language and genre grouping too), play through the own PCM player (log "pcm ogg 44100
      Hz 16-bit 2 ch"), seek and pause/play work, the end of a song goes to the next. Check CPU: no stutter on the
      808 (the decoder is plain C, software float); note a long song's "perf:" lines. Not supported: Opus in Ogg
      (.opus), files over 12 MB, more than 2 channels: the log says why ("pcm open failed (ogg): ...").
      Host tests: tests/test_vorbisdec.cpp (decode within 1 LSB of ffmpeg, exact seek, tags).

### 0.2.36 Now Playing format pill and volume card
- [ ] Every song shows a small pill above the cover: local FLAC "FLAC 24-bit / 48 kHz" (16-bit / 44.1 for CD rips),
      OGG "OGG 44.1 kHz", MP3 / M4A the file type; an online song "AAC" + blue dot "Streaming"; a finished
      download or a file on the phone: green dot "Offline". Check portrait and landscape (rotate the 808) and a
      240x320 screen: the pill is cut with ".." rather than overlapping.
- [ ] Pill: the dot sits centred between the format text and the Streaming / Offline label, same gap each side.
- [ ] Open the top-right 3-dot menu on Now Playing (and any other sheet menu): the player stays visible behind it,
      blurred and darkened, not black. Close = player redraws clean. Check it opens without a visible delay.
- [ ] The cover is a little smaller on the 808 (260 px at 360x640) to make room for the pill.

## 0.2.40: lyrics seek, quality labels, offline switch, Song / Video switch

Phone checks (Nokia 808). Pull `E:\retroytmn_log.txt` after each part.

### Lyrics: tap a line to play from it
1. Play a song with synced lyrics (the lines light up as it plays), open the Lyrics tab.
2. Tap a line further down: the song jumps to that line, the line lights up, the list follows again.
3. Scroll the lyrics, then tap a line: the same. A drag must not jump the song.
4. Unsynced lyrics (all lines white): a tap does nothing.

### Quality labels on every song of the phone
1. Library > On this phone > All songs, Artists > one artist, Albums > one album, Folders, Languages,
   Recently added, Hi-Res Audio > all three lists, Search this phone: every row's second line is
   "Artist • FLAC 24-bit / 96 kHz", "Artist • MP3 320 kbps / 44.1 kHz", "Artist • AAC 256 kbps / 44.1 kHz" ...
2. Downloads and Kept on the phone: "Artist • AAC 128 kbps" (from the file size and the song length).
3. Now Playing pill: the same label for a file on the phone; "AAC 128 kbps • Offline" for a download.
4. First start after the update: the log says "boot: localscan bitrate refresh 0", then a while later
   "localscan: bitrates read for N songs"; MP3 rows get their kbps then (FLAC rows have their label at once).
   The lists stay usable meanwhile.
5. Fling a long list: no stutter compared with 0.2.38.

### Offline switch in the top bar
1. Home: the chip right of "RetroYTM" says "Online" (green dot). Tap it: toast "Offline: only the music
   on this phone", the start page is On this phone, the Home / Explore / Library tabs are gone, the
   mini player sits at the bottom. Downloads and Kept on the phone are rows at the end of the hub.
2. Search (top bar) searches the phone. The ... menu opens Settings (Offline mode shows On).
3. Restart the app: it starts offline, same page. Tap the chip ("Offline", amber): Home comes back and loads.
4. Settings > Offline mode on / off: the same switch (Back from Settings lands on the right start page).
5. Landscape (Settings > Screen rotation > Landscape): the chip and the bar without tabs look right.

### Song / Video switch (needs the network)
1. Now Playing: a pill at the top centre, headphones (lit) | video. Tap the video half: three dots while
   it looks, then the video screen opens and plays from 0:00 (Settings > Playback > Video starts). Set to
   "At the song's moment", it plays from the same moment of the song instead (the log: "video mode:
   song at N ms -> video at M ms"). A music video with an intro starts later in the video than the song.
2. Under the picture: the switch (video lit), title, artist. Tap the headphones (or the down arrow, or Back):
   the song plays on from where it was paused ("At the song's moment": from the moment the video was at).
   Paused video -> the song stays paused there.
   Swipe down on the video screen: the video plays on in a bar over the tabs, on the page you came from
   (in full screen the swipe leaves full screen first). A tap on it: the whole screen again, no reload.
   Pause works in the bar; X closes it and the song stays paused; playing any song closes it. A menu
   or Now Playing hides the bar, the sound goes on.
3. A song with no video (many art-track only songs), or a file on the phone: toast "Video not available",
   the song keeps playing.
4. Next on the video screen, or the video's end: the next song plays as sound.
5. ... on the video screen: Back to the song / Video quality (360p default; 480p and up are heavy on the 808).
6. Full screen button: landscape video; back, then the app's own rotation again.
7. The volume slider under the buttons (full screen: in the bottom strip) works like Now Playing's: drag,
   or tap - / +. The song has the same volume after. Volume keys move it too: they change the video's volume while it shows and the song's after.
8. Memory: watch three videos in a row, then stream songs again: no "Cannot play" / -4 in the log that
   0.2.38 did not have.
