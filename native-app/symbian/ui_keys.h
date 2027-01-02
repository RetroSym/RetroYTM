// ui_keys: page types, row keys and action types: what both interfaces and the model name things by.
#ifndef UI_KEYS_H
#define UI_KEYS_H
#include <e32def.h>

enum TUiPageType
    {
    EPageHome = 0, EPageExplore, EPageLibrary, EPageSearch, EPageSettings, EPageDetail, EPageList
    };

// library / settings row keys (EActLib / EActSetting arg)
enum TUiLibKey
    {
    ELibLiked = 1, ELibHistory, ELibLocal, ELibDownloads, ELibCached, ELibMyPlaylists, ELibNewPlaylist,
    ELibSettings, ELibBench, ELibHires, ELibExplore, ELibVideos, ELibMostPlayed, ELibStats
    };
const TInt KSetBench = 100;
const TInt KSetExit = 101;
const TInt KSetMinimize = 102;
const TInt KSetSleep = 103;         // Symbian Classic: Options > Sleep timer
const TInt KListKeyLiked = 1;      // list page key of the phone's Liked songs (real_model EKeyLiked)
const TInt KListKeyHistory = 2;
const TInt KLibSignIn = 24;        // the library row that signs in (EActLib)
const TInt KListKeyLocal = 3;      // real_model EKeyLocal / EKeyDownloads / EKeyCached / local sublists
const TInt KListKeyDownloads = 4;
const TInt KListKeyCached = 5;
const TInt KListKeyLocalHub = 10;
const TInt KListKeyLocalSel = 11;
const TInt KListKeyHires = 12;
const TInt KListKeyHiresHub = 13;
const TInt KListKeyLocalFind = 14;   // search results on the phone (real_model EKeyLocalFind)
const TInt KListKeyMostPlayed = 15;  // play counts, most first (real_model EKeyMostPlayed)
const TInt KListKeyVideos = 20;      // the downloaded videos
const TInt KListKeyPivot = 100;      // + TUiPivot: a list under one of the library's big headers
const TInt KListKeyQueue = 99;       // Symbian Classic: the Queue tab of Now playing
// settings rows (EActSetting arg), beside KSetBench and the others
enum TSetKey
    {
    ESkSignIn = 1, ESkSignOut, ESkLb, ESkAutoplay, ESkSleep, ESkRomanize, ESkMusicDirs, ESkRescan,
    ESkDlDir, ESkRetryDl, ESkClear, ESkAp, ESkFake, ESkAbout, ESkStartOn, ESkRotation, ESkOmtp, ESkOffline, ESkScale, ESkVolBar, ESkRegion, ESkStatusBar, ESkVideoStart, ESkInterface, ESkHoldSkip, ESkButtonTest, ESkLevel, ESkEqProfile, ESkLyricsOffline, ESkClearSearches, ESkXfade, ESkAlarm, ESkBackup, ESkMultiPress
    };
// how a list of songs is sorted (ESetSortLiked, ESetSortOther, ESetSortSongs)
enum TUiSort { ESortRecent = 0, ESortOldest, ESortTitle, ESortArtist, ESortAlbum, ESortTime, ESortQuality, ESortCount };
const TInt KBulkAll = 100;         // EActBulk arg: download the whole list

enum TUiActType
    {
    EActNone = 0, EActBack, EActTab, EActSearch, EActQuery, EActAppMenu, EActOpen, EActItemMenu,
    EActToggle, EActNext, EActPrev, EActNowOpen, EActNowClose, EActNowTab, EActSeek, EActVolBar, EActLike,
    EActDislike, EActShuffle, EActRepeat, EActVol, EActJump, EActQMenu, EActLib, EActChip,
    EActFilter, EActShelfMore, EActPlayAll, EActRetry, EActRecent, EActSetting, EActPlayerMenu,
    EActMore, EActNop,
    EActSort,          // track list sort chip (arg = TUiSort)
    EActSelect,        // arg 0: select mode on/off, 1: select all / none
    EActSelRow,        // select mode: toggle a row (arg = index in the page's own list)
    EActBulk,          // arg = TUiBulk on the selected songs, KBulkAll: download every song
    EActEq,            // the equaliser: arg 0 close, 1 the quick sheet, 2 the full screen
    EActLyric,         // a tap on a synced lyric line: play from it (arg = the line's time in ms)
    EActOffline,       // the Online / Offline chip in the top bar: switch offline mode
    EActAvMode,        // the player's Song / Video switch: arg 0 song, 1 video
    EActFindLocal      // search the music on this phone
    };
#endif
