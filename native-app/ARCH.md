# RetroYTM native (Avkon C++), target Nokia 808 (Belle, S60 3.2 SDK, gcce urel)

Goal: 60 fps scrolling, instant taps. Port of ../pys60 (the reference behaviour; read its .py files).
App UID 0xE7A3D505 (UIDS.md). Toolchain: see ~/Dev/symbian/retrokeys/camkey (Avkon exe template:
build.sh, group/*.mmp, data/*.rss) and ../../retrotls (core/rtls.*, BearSSL, symbian/src/retrotls.cpp).
Old GCC (3.4/4.x gcce): no in-class member initialisers, no C++11, no STL exceptions, no templates tricks.
Use only: plain C++98, own small containers. No Python anywhere in this app.

## Layout (each agent owns ONLY its files; never edit another agent's files)
- core/    PORTABLE C++98, NO Symbian headers, builds with host g++ and gcce. Namespace `yt`.
    json.h/.cpp     JSON DOM + parser + helpers (agent core-json-ytm)
    ytm.h/.cpp      request body builders + response parsers (agent core-json-ytm)
    translit.h/.cpp Indic romanisation (agent core-misc)
    id3.h/.cpp      ID3v1/v2 read, ID3v2.3 write, name_parts, song_filename (agent core-misc)
    hls.h/.cpp      m3u8 parse, ADTS/ID3 segment filter (agent core-misc)
    aa.h/.cpp       smooth (anti-aliased) shape fill, round-cornered artwork blit, area-average
                    resize on 32-bit 0x00RRGGBB memory (from RetroGallery core/aa)
- symbian/ Symbian-only code:
    net.h/.cpp      async HTTPS over the RetroTLS core on a worker thread (agent net)
    player.h/.cpp   MMF playback, queue, cache, RemCon volume keys (agent player)
    ui*.h/.cpp, app*.h/.cpp  Avkon shell + UI engine + screens (agent ui)
- tests/   host tests per module (tests/test_<module>.cpp, run via tests/run.sh, g++ -std=gnu++98 -Wall)
    test_gfx runs the real painter (symbian/ui_gfx.cpp) on tests/symbian_mock (a tiny stand-in
    for the Symbian bitmap and gc), so drawing changes can be checked without the SDK
- Smooth UI: every canvas is EColor16MU (KUiMode) and registered with the painter; TUiPainter
  draws round rects, pills, circles, rings, lines, icons and artwork corners anti-aliased.
  Code that changes a canvas gc's origin or clip must use UiGcSetOrigin / UiGcSetClip /
  UiGcNoClip / UiGcReset (ui_gfx.h), never the gc's own calls, or smooth shapes land wrong.
- build: one shared flock: `flock /tmp/symbian-build.lock <build command>` around EVERY abld/bldmake run
  (the laptop has 7.5 GB RAM and one toolchain). Only the coordinator uses the phone (symdb): do NOT touch it.

## Interfaces (agree on these exact signatures; extend only by adding)
core/json.h:
  namespace yt { class Json { public: enum Type {Null,Bool,Num,Str,Arr,Obj};
    Type type() const; bool isNull() const; double num() const; int toInt() const; bool b() const;
    const std::string& str() const; // UTF-8
    size_t size() const; const Json& at(size_t i) const; const Json& get(const char* key) const; // missing -> shared Null
    const Json& path(const char* dotted) const; // "a.b.0.c" numeric = array index
    const char* key(size_t i) const; // object member i
    static bool parse(const char* data, size_t len, Json& out); }; }
  std::string used for text (UTF-8). (std::string/vector are allowed from libstdcpp/Open C++; if gcce
  link fails use the minimal own string class named yt::Str with the same methods - agent core-json-ytm decides and documents.)
core/ytm.h: structs yt::Item {kind(song|video|album|playlist|artist), id, title, artist, album, sub, thumb, durSecs}
  yt::Shelf {title, std::vector<Item>}; builders return the POST body+endpoint+headers; parsers: ParseHome,
  ParseSearch, ParseNext (queue/related), ParsePlayer (-> HlsUrl/streamUrl, secs), ParseLyrics, ParseBrowse (album/artist/playlist).
core/hls.h: bool ParseM3u8(const std::string&, std::vector<Segment>&); size_t FilterSegment(const unsigned char* in, size_t n, unsigned char* out) (drop ID3, keep ADTS).
symbian/net.h: class MNetObserver { virtual void NetDone(TInt aId, TInt aErr, TInt aHttp, const TDesC8& aBody)=0; };
  class CNet { static CNet* NewL(MNetObserver&); TInt Get(const TDesC8& aUrl, const TDesC8& aHeaders, TInt aPrio);
  TInt Post(url, headers, body, prio); TInt GetToFile(url, headers, const TDesC& aPath, TBool aAppend, TInt aPrio, TInt aRangeFrom=0);
  void Cancel(TInt aId); ... } callbacks arrive on the UI thread active scheduler (CAsyncCallBack/RThread::RequestComplete), never on the worker.
symbian/player.h: class CPlayer { Play(path), Pause, Resume, Seek(ms), PositionMs, DurationMs, SetVolumeStep(+/-1), state callbacks via MPlayerObserver,
  volume keys via RemCon target re-registered when playback starts (see ../pys60 notes: must re-register on every play) }.
ui: single full-screen CCoeControl, 360x640 logical, double-buffered offscreen CFbsBitmap, 16 ms CPeriodic only while animating,
  cached row/tile bitmaps (render once, blit when scrolling), kinetic fling like pys60/ui.py, dark theme, tinted player screen, lyrics tab.

## Milestones (all agents report at the end: files, what builds/passes, what is missing)
M1 each module compiles + host tests (core) / compiles for gcce urel (symbian). M2 coordinator integrates + installs on phone.

## Keypad mode (0.2.34, S60 3rd Edition phones without touch)
- core/kfocus.{h,cpp}: portable picker (FocusPick / FocusFirst) for the box an arrow goes to; host test tests/test_kfocus.cpp.
- CUiScreen keypad virtuals (ui_engine.h): Probe (what a tap at a point would do), KeyActivate, KeyAdjustable /
  KeyAdjust / KeyAdjustDone (sliders), KeyScrollArea / KeyScroll / KeyReveal, KeyFirstType. Pages, the player
  and the equaliser implement them from their own hit tests, so no screen has separate key logic.
- CUiView (keypad part of ui_view.cpp): probes a grid over the screen (chrome first), keeps each action once
  (TUiKeyTarget), draws the amber frame and the softkey bar (iSize is the window minus the bar; the back
  buffer is the whole window), and routes keys: arrows, centre, softkeys (EKeyDevice0 / 1), 5 4 6 0 *.
- On when HAL EPen is 0 or E:\Data\RetroYTMN\keypad.txt exists; E:\Data\RetroYTMN\touch.txt forces it off.
