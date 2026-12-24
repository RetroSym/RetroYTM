# RetroYTM native 0.2.15: phone test list

Install `dist/RetroYTMn.sis` (upgrades the 0xE7A3D505 UI spike). Log: `E:\retroytmn_log.txt`.
Data: `E:\Data\RetroYTMN\` (settings, likes, history, cache\, thumbs\). Cookie: `E:\Data\RetroYTM\cookie.txt`.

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

## Hi-Res Streaming Mode (branch hires-streaming)
See HIRES-STREAMING.md. Log lines start with `hires:`.
- [ ] Settings > Online streaming > Hi-Res Mode: On. Toast "Hi-Res Mode on: from the next song". The quality and
      "When a song has no Hi-Res" rows and "Hi-Res sources" appear. Off again: rows go, the song in play goes on
      as the standard stream from where it was.
- [ ] Hi-Res sources: Internet Archive works, TIDAL catalogue only (asks for developer keys), Qobuz not built.
- [ ] A chart song (e.g. Skyfall, Adele): Now Playing shows "Hi-Res: looking for a lossless match...", then
      "AAC · N kbps · YouTube Music (no Hi-Res)" and plays the standard stream. Log: `hires: musicbrainz: ...`,
      `hires: Internet Archive: N hits` (no accepted match), `hires: failed: Hi-Res is not available ...`.
- [ ] Same with "When a song has no Hi-Res: Ask": the player stops at "No Hi-Res for this song: Play for the
      standard stream"; Play starts the standard stream; nothing else plays by itself.
- [ ] An openly licensed song that exists on archive.org in FLAC (search YouTube Music for the artist of an
      archive.org netlabel / live recording): line "FLAC · 24-bit / 48 kHz · Internet Archive" (accent colour),
      playback starts within ~10 s on Wi-Fi, keeps playing while the file comes in (log: `pcm out 48000 Hz,
      resample 1`), seek inside the downloaded part works, the seek bar's grey part grows.
- [ ] Player ... > Audio quality: source, format, bit depth, sample rate, bitrate, "Lossless: Yes (read from
      the stream's own header)", Hi-Res yes / no, the analysis line after ~10 s, "Output: Plays as 16-bit / 48 kHz
      on this phone".
- [ ] Wi-Fi off for 20 s during a Hi-Res song: "· waiting for the network", the position stops (no skip to the
      next song, no "stalled" reopen in the log), Wi-Fi on: it carries on from the same place.
- [ ] Next song / Back: `E:\Data\RetroYTMN\cache\hires_stream.hrs` is gone or replaced (temporary only);
      it never shows in the Music player or Gallery.
- [ ] Highest / Medium / Low: on a source with several files the log `hires: streaming ...` names the file the
      preference picked; the label always shows the real format.
- [ ] Standard Streaming (Hi-Res Mode off): nothing changes from 0.2.33 (Now Playing shows "AAC · N kbps · YouTube Music").
