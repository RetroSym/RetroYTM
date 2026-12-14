// ui_page: see ui_page.h. Geometry follows pys60/ui.py (360 px wide units).
#include <e32keys.h>
#include "ui_page.h"
#include "ui_view.h"
#include "ui_log.h"

const TInt KTileH = 256;
const TInt KTileSlots = 18;       // 18 x 256 px = 4608 px of content kept painted
const TInt KMaxRowItems = 20;

_LIT(KSep, " \x2022 ");

static const TDesC& FilterName(TInt i)
    {
    _LIT(K0, "Songs"); _LIT(K1, "Videos"); _LIT(K2, "Albums"); _LIT(K3, "Artists"); _LIT(K4, "Playlists");
    switch (i) { case 0: return K0; case 1: return K1; case 2: return K2; case 3: return K3; default: return K4; }
    }
const TInt KFilters = 5;

static const TDesC& KindName(TInt aKind)
    {
    _LIT(KSong, "Song"); _LIT(KVideo, "Video"); _LIT(KAlbum, "Album"); _LIT(KPl, "Playlist");
    _LIT(KArtist, "Artist"); _LIT(KMood, "");
    switch (aKind)
        {
        case EKindSong: return KSong;
        case EKindVideo: return KVideo;
        case EKindAlbum: return KAlbum;
        case EKindPlaylist: return KPl;
        case EKindArtist: return KArtist;
        default: return KMood;
        }
    }

static void Songs(TInt n, TDes& aOut)
    {
    if (n == 1) aOut.Copy(_L("1 song"));
    else aOut.Format(_L("%d songs"), n);
    }

static void CleanupRows(TAny* aRows)
    {
    static_cast<RPointerArray<CUiRow>*>(aRows)->ResetAndDestroy();
    }

// ------------------------------------------------------------------ life
CUiPage* CUiPage::NewL(CUiView& aView, TInt aType, const CUiItem* aItem, const TDesC* aTitle)
    {
    CUiPage* self = new (ELeave) CUiPage(aView, aType);
    CleanupStack::PushL(self);
    self->ConstructL(aItem, aTitle);
    CleanupStack::Pop(self);
    return self;
    }

CUiPage::CUiPage(CUiView& aView, TInt aType)
    : CUiScreen(aView), iType(aType), iFeed(-1)
    {
    }

void CUiPage::ConstructL(const CUiItem* aItem, const TDesC* aTitle)
    {
    if (aItem) iItem = aItem->CloneL();
    if (aTitle) iTitle = aTitle->AllocL();
    else if (iItem) iTitle = iItem->iTitle->AllocL();
    iTiles = CUiTiles::NewL(iView.W(), KTileH, KTileSlots, iView.Mode(), iView.Fonts(), *this);
    switch (iType)
        {
        case EPageHome: iFeed = EFeedHome; break;
        case EPageExplore: iFeed = EFeedExplore; break;
        case EPageSearch: iFeed = EFeedSearch; break;
        case EPageDetail: iFeed = EFeedDetail; break;
        default: iFeed = -1; break;
        }
    }

CUiPage::~CUiPage()
    {
    ClearBlocks();
    iBlocks.Close();
    iStrips.Close();
    iTexts.Close();
    iChipX.Close();
    iOwn.ResetAndDestroy();
    delete iTiles;
    delete iItem;
    delete iTitle;
    delete iSub;
    delete iQuery;
    delete iEmpty;
    }

void CUiPage::ResetItems()
    {
    ClearBlocks();
    iOwn.ResetAndDestroy();
    }

void CUiPage::SetEmptyL(const TDesC& aText)
    {
    HBufC* t = aText.AllocL();
    delete iEmpty;
    iEmpty = t;
    }

void CUiPage::AdoptItemL(CUiItem* aItem)
    {
    iOwn.AppendL(aItem);
    iBuilt = EFalse;
    }

void CUiPage::SetSubL(const TDesC& aSub)
    {
    delete iSub;
    iSub = NULL;
    iSub = aSub.AllocL();
    }

void CUiPage::SetQueryL(const TDesC& aQuery)
    {
    HBufC* q = aQuery.AllocL();
    delete iQuery;
    iQuery = q;
    iScroll.SetPos(0);
    if (iQuery->Length() > 0)
        {
        iView.Model().Request(EFeedSearch, NULL, *iQuery, iFilter);
        iRequested = ETrue;
        }
    Rebuild();
    }

const TDesC& CUiPage::Title() const
    {
    _LIT(KHome, "Home"); _LIT(KExplore, "Explore"); _LIT(KLibrary, "Library"); _LIT(KSearch, "Search");
    _LIT(KSettings, "Settings");
    switch (iType)
        {
        case EPageHome: return KHome;
        case EPageExplore: return KExplore;
        case EPageLibrary: return KLibrary;
        case EPageSearch: return KSearch;
        case EPageSettings: return KSettings;
        default: return iTitle ? *iTitle : KNullDesC();
        }
    }

// ------------------------------------------------------------------ blocks
void CUiPage::ClearBlocks()
    {
    iBlocks.Reset();
    iStrips.ResetAndDestroy();
    iTexts.ResetAndDestroy();
    iChipX.Reset();
    iDragStrip = NULL;
    iFlingStrip = NULL;
    iPress.iType = EActNone;
    iTotal = 0;
    iBuilt = EFalse;
    }

void CUiPage::Rebuild()
    {
    HB_STAGE("page rebuild");
    if (iBuilding) { iPending = ETrue; return; }   // a model callback inside BuildL
    iBuilding = ETrue;
    do
        {
        iPending = EFalse;
        DoRebuild();
        }
    while (iPending);
    iBuilding = EFalse;
    }

void CUiPage::DoRebuild()
    {
    // keep the sideways scroll of rows across a rebuild (same order of strips)
    RArray<TInt> keep;
    for (TInt i = 0; i < iStrips.Count(); i++)
        keep.Append(iStrips[i]->iScroll.Pos());
    TInt pos = iScroll.Pos();
    ClearBlocks();
    TRAPD(err, BuildL());
    if (err != KErrNone) UiLog(_L("page %d: build failed %d"), iType, err);
    for (TInt i = 0; i < iStrips.Count() && i < keep.Count(); i++)
        iStrips[i]->iScroll.SetPos(keep[i]);
    keep.Close();
    iBuilt = ETrue;
    iTiles->InvalidateAll();
    UpdateMax();
    iScroll.SetPos(pos);
    iView.Redraw();
    }

TUiBlock& CUiPage::AddL(TInt aKind, TInt aH)
    {
    TUiBlock b;
    Mem::FillZ(&b, sizeof(b));
    b.iKind = aKind;
    b.iY = iTotal;
    b.iH = aH;
    iBlocks.AppendL(b);
    iTotal += aH;
    return iBlocks[iBlocks.Count() - 1];
    }

const TDesC* CUiPage::TextL(const TDesC& aText)
    {
    HBufC* t = aText.AllocLC();
    iTexts.AppendL(t);
    CleanupStack::Pop(t);
    return t;
    }

void CUiPage::LibRowL(TInt aAct, TInt aArg, const TDesC& aTitle, const TDesC& aSub, TInt aIcon)
    {
    TUiBlock& b = AddL(EBLib, iView.U(64));
    b.iAct = aAct;
    b.iArg = aArg;
    b.iIcon = aIcon;
    b.iText = TextL(aTitle);
    b.iText2 = TextL(aSub);
    }

void CUiPage::RowL(const CUiShelf* aShelf)
    {
    TInt n = Min(aShelf->iItems.Count(), KMaxRowItems);
    TInt card = iView.U(140), gap = iView.U(12), x0 = iView.U(16);
    TInt w = x0 * 2 + n * (card + gap) - gap;
    TInt h = iView.U(206);
    CUiStrip* s = new (ELeave) CUiStrip(iBlocks.Count(), w, h);
    CleanupStack::PushL(s);
    iStrips.AppendL(s);
    CleanupStack::Pop(s);
    s->iScroll.SetMax(w - iView.W());
    TUiBlock& b = AddL(EBRow, h);
    b.iShelf = aShelf;
    b.iList = &aShelf->iItems;
    b.iStrip = s;
    }

TInt CUiPage::ChipCount() const
    {
    if (!iHomeChips) return KFilters;
    const RPointerArray<HBufC>* s = NULL;
    iView.Model().Strings(EStrChips, s);
    return s ? s->Count() : 0;
    }

const TDesC& CUiPage::ChipName(TInt i) const
    {
    if (!iHomeChips) return FilterName(i);
    const RPointerArray<HBufC>* s = NULL;
    iView.Model().Strings(EStrChips, s);
    if (!s || i < 0 || i >= s->Count()) return KNullDesC;
    return *(*s)[i];
    }

TInt CUiPage::ChipOn() const
    {
    if (!iHomeChips) return iFilter;
    const RPointerArray<HBufC>* s = NULL;
    return iView.Model().Strings(EStrChips, s);
    }

void CUiPage::StringRowsL(TInt aWhich, TInt aMax)
    {
    const RPointerArray<HBufC>* s = NULL;
    iView.Model().Strings(aWhich, s);
    if (!s) return;
    for (TInt i = 0; i < s->Count() && i < aMax; i++)
        {
        TUiBlock& b = AddL(EBRecent, iView.U(48));
        b.iText = TextL(*(*s)[i]);
        b.iArg = aWhich * 1000 + i;
        b.iIcon = aWhich == EStrRecent ? EIcQueue : EIcSearch;
        }
    }

// rows from the model (real library / settings); EFalse: none
void CUiPage::ModelRowsL()
    {
    RPointerArray<CUiRow> rows;
    CleanupStack::PushL(TCleanupItem(CleanupRows, &rows));
    if (iView.Model().RowsL(iType, rows))
        {
        if (iType == EPageSettings)
            {
            TUiBlock& h = AddL(EBListHead, iView.U(72));
            h.iText = TextL(Title());
            if (iSub) h.iText2 = iSub;
            }
        for (TInt i = 0; i < rows.Count(); i++)
            {
            const CUiRow& r = *rows[i];
            if (r.iIcon < 0) AddL(EBTitle, iView.U(46)).iText = TextL(*r.iTitle);
            else LibRowL(iType == EPageSettings ? EActSetting : EActLib, r.iArg, *r.iTitle, *r.iSub, r.iIcon);
            }
        }
    CleanupStack::PopAndDestroy();     // rows
    }

void CUiPage::ChipsL()
    {
    CFont* f = iView.Fonts().Font(iView.U(13), EFalse);
    TInt x = iView.U(16);
    iChipX.AppendL(x);
    TInt n = ChipCount();
    for (TInt i = 0; i < n; i++)
        {
        x += f->TextWidthInPixels(ChipName(i)) + iView.U(24);
        iChipX.AppendL(x);            // end of chip i; next starts 8 px later
        x += iView.U(8);
        }
    TInt w = x - iView.U(8) + iView.U(16);
    TInt h = iView.U(50);
    CUiStrip* s = new (ELeave) CUiStrip(iBlocks.Count(), w, h);
    CleanupStack::PushL(s);
    iStrips.AppendL(s);
    CleanupStack::Pop(s);
    s->iScroll.SetMax(w - iView.W());
    TUiBlock& b = AddL(EBChips, h);
    b.iStrip = s;
    }

void CUiPage::StatusBlocksL(TInt aState, TInt aFeed)
    {
    if (aState == ELoadBusy)
        {
        for (TInt i = 0; i < 7; i++)
            AddL(EBSkel, iView.U(60)).iArg = i;
        }
    else if (aState == ELoadError)
        {
        TUiBlock& b = AddL(EBError, iView.U(96));
        b.iText = TextL(iView.Model().FeedError(aFeed));
        }
    }

void CUiPage::FeedBlocksL(TInt aFeed, TBool aDetail)
    {
    MUiModel& m = iView.Model();
    const RPointerArray<CUiShelf>* shelves = NULL;
    TInt state = m.Feed(aFeed, shelves);
    if (state == ELoadNone && !iRequested && aFeed != EFeedSearch)
        {
        m.Request(aFeed, iItem, KNullDesC, 0);
        iRequested = ETrue;
        state = m.Feed(aFeed, shelves);
        }
    StatusBlocksL(state, aFeed);
    if (state != ELoadOk || !shelves) return;
    TBool first = ETrue;
    for (TInt s = 0; s < shelves->Count(); s++)
        {
        const CUiShelf* sh = (*shelves)[s];
        const RPointerArray<CUiItem>& items = sh->iItems;
        TInt n = items.Count();
        if (n == 0) continue;
        if (items[0]->iKind == EKindMood)
            {
            if (sh->iTitle->Length()) AddL(EBTitle, iView.U(46)).iText = sh->iTitle;
            for (TInt k = 0; k < n; k += 2)
                {
                TUiBlock& b = AddL(EBMoods, iView.U(52));
                b.iItem = items[k];
                b.iItem2 = k + 1 < n ? items[k + 1] : NULL;
                }
            continue;
            }
        if (sh->iStrap && sh->iStrap->Length())
            AddL(EBStrap, iView.U(20)).iText = sh->iStrap;
        TBool songsOnly = ETrue;
        for (TInt k = 0; k < n; k++)
            if (!items[k]->IsTrack()) { songsOnly = EFalse; break; }
        if (sh->iStyle == EShelfList || (songsOnly && sh->iStyle != EShelfRow))
            {
            if (aDetail)
                {
                if (sh->iTitle->Length() && !first) AddL(EBTitle, iView.U(46)).iText = sh->iTitle;
                for (TInt k = 0; k < n; k++)
                    {
                    TUiBlock& b = AddL(EBItem, iView.U(60));
                    b.iItem = items[k]; b.iList = &items; b.iIndex = k;
                    }
                }
            else
                {
                TUiBlock& t = AddL(EBTitle, iView.U(42));
                t.iText = sh->iTitle;
                if (n > 4) t.iShelf = sh;
                for (TInt k = 0; k < n && k < 4; k++)
                    {
                    TUiBlock& b = AddL(EBItem, iView.U(60));
                    b.iItem = items[k]; b.iList = &items; b.iIndex = k;
                    }
                }
            }
        else
            {
            AddL(EBTitle, iView.U(46)).iText = sh->iTitle;
            RowL(sh);
            }
        first = EFalse;
        }
    }

void CUiPage::BuildL()
    {
    TBuf<64> b;
    switch (iType)
        {
    case EPageHome:
    case EPageExplore:
        {
        iHomeChips = EFalse;
        if (iType == EPageHome)
            {
            const RPointerArray<HBufC>* chips = NULL;
            iView.Model().Strings(EStrChips, chips);
            if (chips && chips->Count()) { iHomeChips = ETrue; ChipsL(); }
            }
        FeedBlocksL(iFeed, EFalse);
        const RPointerArray<CUiShelf>* sh = NULL;
        if (iView.Model().Feed(iFeed, sh) == ELoadOk && iView.Model().CanMore(iFeed))
            AddL(EBMore, iView.U(64));
        break;
        }
    case EPageLibrary:
        {
        ModelRowsL();
        if (iBlocks.Count()) break;
        AddL(EBTitle, iView.U(46)).iText = TextL(_L("Your library"));
        LibRowL(EActLib, ELibLiked, _L("Liked songs"), _L("On this phone"), EIcHeartOn);
        LibRowL(EActLib, ELibHistory, _L("History"), _L("Recently played"), EIcQueue);
        LibRowL(EActLib, ELibLocal, _L("On this phone"), _L("Music files"), EIcNote);
        LibRowL(EActLib, ELibDownloads, _L("Downloads"), _L("Saved songs"), EIcDl);
        LibRowL(EActLib, ELibCached, _L("Recently played"), _L("Cached"), EIcNote);
        AddL(EBTitle, iView.U(46)).iText = TextL(_L("Playlists"));
        LibRowL(EActLib, ELibNewPlaylist, _L("New playlist"), KNullDesC, EIcPlus);
        LibRowL(EActLib, ELibSettings, _L("Settings"), _L("Playback, text"), EIcGear);
        LibRowL(EActLib, ELibBench, _L("Scroll test"), _L("60 rows, frame stats in the log"), EIcQueue);
        AddL(EBTitle, iView.U(46)).iText = TextL(_L("About"));
        AddL(EBText, iView.U(80)).iText = TextL(_L("RetroYTM native. Unofficial music client. "
                                                   "The library here stays on this phone; sign-in is optional."));
        break;
        }
    case EPageSettings:
        {
        ModelRowsL();
        if (iBlocks.Count()) break;
        TUiBlock& h = AddL(EBListHead, iView.U(72));
        h.iText = TextL(Title());
        MUiModel& m = iView.Model();
        AddL(EBTitle, iView.U(46)).iText = TextL(_L("Text"));
        LibRowL(EActSetting, ESetRomanize, _L("Romanise titles"),
                m.Setting(ESetRomanize) ? _L("On: Indic scripts in Latin letters") : _L("Off"), EIcNote);
        AddL(EBTitle, iView.U(46)).iText = TextL(_L("Playback"));
        LibRowL(EActSetting, ESetAutoplay, _L("Autoplay"),
                m.Setting(ESetAutoplay) ? _L("On: related songs after the queue") : _L("Off"), EIcQueue);
        LibRowL(EActSetting, ESetHighQuality, _L("High quality"),
                m.Setting(ESetHighQuality) ? _L("On") : _L("Off"), EIcGear);
        AddL(EBTitle, iView.U(46)).iText = TextL(_L("App"));
        LibRowL(EActSetting, KSetBench, _L("Scroll test"), _L("60 rows, frame stats in the log"), EIcQueue);
        LibRowL(EActSetting, KSetExit, _L("Exit"), _L("Close RetroYTM"), EIcClose);
        break;
        }
    case EPageSearch:
        {
        ChipsL();
        if (!iQuery || iQuery->Length() == 0)
            {
            AddL(EBText, iView.U(60)).iText = TextL(_L("Tap the search field to type."));
            const RPointerArray<HBufC>* rec = NULL;
            iView.Model().Strings(EStrRecent, rec);
            if (rec && rec->Count())
                {
                AddL(EBTitle, iView.U(46)).iText = TextL(_L("Recent searches"));
                StringRowsL(EStrRecent, 10);
                }
            break;
            }
        StringRowsL(EStrSuggest, 4);
        FeedBlocksL(EFeedSearch, ETrue);
        {
        const RPointerArray<CUiShelf>* sh = NULL;
        if (iView.Model().Feed(EFeedSearch, sh) == ELoadOk && iView.Model().CanMore(EFeedSearch))
            AddL(EBMore, iView.U(64));
        }
        break;
        }
    case EPageDetail:
        AddL(EBHeader, iView.U(236));
        FeedBlocksL(EFeedDetail, ETrue);
        break;
    case EPageList:
        {
        TUiBlock& h = AddL(EBListHead, iView.U(72));
        h.iText = iTitle;
        if (iSub) h.iText2 = iSub;
        else if (iOwn.Count() == 0 || iOwn[0]->IsTrack()) { Songs(iOwn.Count(), b); h.iText2 = TextL(b); }
        if (iOwn.Count() == 0) AddL(EBText, iView.U(60)).iText = iEmpty ? iEmpty : TextL(_L("Nothing here yet."));
        for (TInt k = 0; k < iOwn.Count(); k++)
            {
            TUiBlock& r = AddL(EBItem, iView.U(60));
            r.iItem = iOwn[k]; r.iList = &iOwn; r.iIndex = k;
            }
        break;
        }
    default:
        break;
        }
    }

const RPointerArray<CUiItem>* CUiPage::Tracks() const
    {
    if (iType == EPageList) return (iOwn.Count() && !iOwn[0]->IsTrack()) ? NULL : &iOwn;
    for (TInt i = 0; i < iBlocks.Count(); i++)
        if (iBlocks[i].iKind == EBItem && iBlocks[i].iList && iBlocks[i].iItem->IsTrack())
            return iBlocks[i].iList;
    return NULL;
    }

TInt CUiPage::ViewH() const
    {
    return iView.ContentRect().Height();
    }

void CUiPage::UpdateMax()
    {
    iScroll.SetMax(iTotal + iView.U(12) - ViewH());
    }

// ------------------------------------------------------------------ painting
void CUiPage::PaintContent(TUiPainter& aP, TInt aY0, TInt aY1)
    {
    for (TInt i = 0; i < iBlocks.Count(); i++)
        {
        const TUiBlock& b = iBlocks[i];
        if (b.iY >= aY1) break;
        if (b.iY + b.iH <= aY0) continue;
        DrawBlock(aP, b);
        }
    }

void CUiPage::TileBegin(TBool aFetchThumbs)
    {
    HB_STAGE("tile paint");
    iView.BeginThumbScope(aFetchThumbs);
    }

TBool CUiPage::TileEnd()
    {
    TBool missed = iView.ThumbMissed();
    iView.SetThumbFetch(ETrue);
    return missed;
    }

void CUiPage::DrawRoundBtn(TUiPainter& aP, TInt cx, TInt cy, TInt aSize, TInt aIcon, TBool aFilled)
    {
    if (aFilled)
        {
        aP.Circle(cx, cy, aSize / 2, KUiFg);
        aP.Icon(aIcon, cx + (aIcon == EIcPlay ? aSize * 4 / 100 : 0), cy, aSize * 42 / 100, 0x111111);
        }
    else
        {
        aP.Circle(cx, cy, aSize / 2, KUiChip);
        aP.Icon(aIcon, cx, cy, aSize / 2, KUiFg);
        }
    }

void CUiPage::DrawItem(TUiPainter& aP, const CUiItem& aIt, TInt y, TInt bh)
    {
    TInt w = iView.W();
    const CUiItem* cur = iView.Model().Current();
    TBool playing = cur && *cur->iId == *aIt.iId && aIt.iId->Length() > 0;
    TInt a = iView.U(48);
    iView.Art(aP, &aIt, iView.U(16), y + (bh - a) / 2, a, aIt.iKind != EKindArtist);
    TInt tx = iView.U(16) + a + iView.U(12);
    TInt tw = w - tx - iView.U(44);
    aP.TextFit(tx, y + (bh - iView.U(36)) / 2, *aIt.iTitle, playing ? KUiAcc : KUiFg, iView.U(15), tw);
    TBuf<200> sub;
    if (aIt.iSub->Length()) sub.Copy(aIt.iSub->Left(120));
    else if (aIt.iArtist->Length()) sub.Copy(aIt.iArtist->Left(120));
    if (sub.Length() == 0 && !aIt.IsTrack()) sub.Copy(KindName(aIt.iKind));
    if (aIt.iDurSecs > 0)
        {
        TBuf<16> d;
        UiFmtTime(aIt.iDurSecs, d);
        if (sub.Length()) sub.Append(KSep);
        sub.Append(d);
        }
    aP.TextFit(tx, y + (bh - iView.U(36)) / 2 + iView.U(21), sub, KUiSub, iView.U(12), tw);
    aP.Icon(EIcMore, w - iView.U(24), y + bh / 2, iView.U(18), KUiSub);
    }

void CUiPage::DrawBlock(TUiPainter& aP, const TUiBlock& aB)
    {
    TInt w = iView.W();
    TInt y = aB.iY;
    TInt bh = aB.iH;
    switch (aB.iKind)
        {
    case EBTitle:
        {
        TInt tw = w - iView.U(32);
        if (aB.iShelf)
            {
            _LIT(KMore, "More");
            TInt mw = aP.Width(KMore, iView.U(12)) + iView.U(24);
            aP.Frame(w - iView.U(16) - mw, y + iView.U(10), w - iView.U(16), y + iView.U(36), 0x3A3A3A);
            aP.Text(w - iView.U(16) - mw + iView.U(12), y + iView.U(16), KMore, KUiFg, iView.U(12));
            tw -= mw + iView.U(8);
            }
        if (aB.iText) aP.TextFit(iView.U(16), y + iView.U(10), *aB.iText, KUiFg, iView.U(22), tw, ETrue);
        break;
        }
    case EBStrap:
        {
        TBuf<80> t;
        t.Copy(aB.iText->Left(80));
        t.UpperCase();
        aP.TextFit(iView.U(16), y + iView.U(4), t, KUiSub, iView.U(12), w - iView.U(32));
        break;
        }
    case EBText:
        aP.Wrap(*aB.iText, iView.U(16), y + iView.U(12), w - iView.U(32), iView.U(14), KUiSub, 3, EFalse, 0, ETrue);
        break;
    case EBError:
        {
        aP.Wrap(*aB.iText, iView.U(16), y + iView.U(8), w - iView.U(32), iView.U(14), KUiErr, 2, EFalse, 0, ETrue);
        TInt bx = iView.U(16);
        aP.RRect(bx, y + iView.U(52), bx + iView.U(96), y + iView.U(86), iView.U(17), KUiChip);
        aP.Text(bx + iView.U(28), y + iView.U(61), _L("Retry"), KUiFg, iView.U(14), ETrue);
        break;
        }
    case EBItem:
        DrawItem(aP, *aB.iItem, y, bh);
        break;
    case EBRecent:
        aP.Icon(aB.iIcon, iView.U(32), y + bh / 2, iView.U(18), KUiSub);
        aP.TextFit(iView.U(60), y + (bh - iView.U(16)) / 2, *aB.iText, KUiFg, iView.U(15), w - iView.U(76));
        break;
    case EBMore:
        {
        _LIT(KMore, "Load more");
        TInt mw = aP.Width(KMore, iView.U(14)) + iView.U(40);
        TInt bx = (w - mw) / 2;
        aP.RRect(bx, y + iView.U(14), bx + mw, y + iView.U(50), iView.U(18), KUiChip);
        aP.TextCentre(w / 2, y + iView.U(23), KMore, KUiFg, iView.U(14));
        break;
        }
    case EBSkel:
        {
        TInt d = aB.iArg;
        aP.RRect(iView.U(16), y + iView.U(6), iView.U(64), y + iView.U(54), iView.U(4), KUiCard2);
        aP.RRect(iView.U(76), y + iView.U(14), w - iView.U(60 + 18 * (d % 3)), y + iView.U(26), iView.U(5), KUiChip);
        aP.RRect(iView.U(76), y + iView.U(34), w - iView.U(140 + 14 * (d % 2)), y + iView.U(44), iView.U(5), KUiCard2);
        break;
        }
    case EBLib:
        {
        aP.RRect(iView.U(16), y + iView.U(8), iView.U(64), y + iView.U(56), iView.U(4), KUiChip);
        aP.Icon(aB.iIcon, iView.U(40), y + iView.U(32), iView.U(22), aB.iArg == ELibLiked && aB.iAct == EActLib ? KUiAcc : KUiFg);
        aP.TextFit(iView.U(78), y + iView.U(12), *aB.iText, KUiFg, iView.U(16), w - iView.U(100));
        if (aB.iText2 && aB.iText2->Length())
            aP.TextFit(iView.U(78), y + iView.U(34), *aB.iText2, KUiSub, iView.U(13), w - iView.U(100));
        break;
        }
    case EBMoods:
        {
        TInt cw = (w - iView.U(16) * 2 - iView.U(10)) / 2;
        TInt x = iView.U(16);
        const CUiItem* its[2] = { aB.iItem, aB.iItem2 };
        for (TInt k = 0; k < 2; k++)
            {
            if (!its[k]) continue;
            aP.RRect(x, y + iView.U(4), x + cw, y + bh - iView.U(4), iView.U(8), KUiChip);
            aP.Rect(x, y + iView.U(12), x + iView.U(4), y + bh - iView.U(12), its[k]->iColor ? its[k]->iColor : KUiAcc);
            aP.TextFit(x + iView.U(16), y + iView.U(17), *its[k]->iTitle, KUiFg, iView.U(14), cw - iView.U(24), ETrue);
            x += cw + iView.U(10);
            }
        break;
        }
    case EBHeader:
        {
        if (!iItem) break;
        TInt a = iView.U(150);
        iView.Art(aP, iItem, (w - a) / 2, y + iView.U(8), a);
        TInt ty = y + a + iView.U(16);
        aP.TextFit(iView.U(16), ty, *iItem->iTitle, KUiFg, iView.U(20), w - iView.U(130), ETrue);
        const TDesC& sub = iItem->iSub->Length() ? *iItem->iSub : *iItem->iArtist;
        aP.TextFit(iView.U(16), ty + iView.U(26), sub, KUiSub, iView.U(12), w - iView.U(130));
        if (Tracks())
            {
            DrawRoundBtn(aP, w - iView.U(42), ty + iView.U(22), iView.U(48), EIcPlay, ETrue);
            DrawRoundBtn(aP, w - iView.U(98), ty + iView.U(22), iView.U(40), EIcShuffle, EFalse);
            }
        break;
        }
    case EBListHead:
        {
        if (aB.iText) aP.TextFit(iView.U(16), y + iView.U(6), *aB.iText, KUiFg, iView.U(22), w - iView.U(140), ETrue);
        if (aB.iText2) aP.TextFit(iView.U(16), y + iView.U(38), *aB.iText2, KUiSub, iView.U(13), w - iView.U(140));
        if (iType == EPageList && Tracks())
            {
            DrawRoundBtn(aP, w - iView.U(46), y + iView.U(30), iView.U(48), EIcPlay, ETrue);
            DrawRoundBtn(aP, w - iView.U(102), y + iView.U(30), iView.U(40), EIcShuffle, EFalse);
            }
        break;
        }
    default:
        break;     // rows / chips: strips drawn on top every frame
        }
    }

void CUiPage::PaintStrip(TUiPainter& aP, TInt aId, TInt aW, TInt aH)
    {
    if (aId < 0 || aId >= iBlocks.Count()) return;
    const TUiBlock& b = iBlocks[aId];
    if (b.iKind == EBChips)
        {
        TInt n = ChipCount(), sel = ChipOn();
        for (TInt i = 0; i < n && i + 1 < iChipX.Count(); i++)
            {
            TInt x1 = i == 0 ? iChipX[0] : iChipX[i] + iView.U(8);
            TInt x2 = iChipX[i + 1];
            TBool on = i == sel;
            aP.RRect(x1, iView.U(8), x2, aH - iView.U(8), iView.U(8), on ? KUiFg : KUiChip);
            aP.Text(x1 + iView.U(12), (aH - iView.U(13)) / 2 - iView.U(1), ChipName(i), on ? 0x000000 : KUiFg, iView.U(13));
            }
        return;
        }
    if (b.iKind != EBRow || !b.iList) return;
    HB_STAGE("strip paint");
    const RPointerArray<CUiItem>& items = *b.iList;
    TInt card = iView.U(140), gap = iView.U(12), x0 = iView.U(16);
    TInt n = Min(items.Count(), KMaxRowItems);
    // thumbnails only for the cards on screen and about a screen to the right
    CUiStrip* st = b.iStrip;
    TInt sx = st ? st->iScroll.Pos() : 0;
    TInt fx0 = sx - iView.W() / 2, fx1 = sx + iView.W() * 2;
    if (st) { st->iFetchX0 = fx0; st->iFetchX1 = fx1; }
    TBool missed = EFalse;
    for (TInt i = 0; i < n; i++)
        {
        const CUiItem& it = *items[i];
        TInt x = x0 + i * (card + gap);
        if (x >= aW) break;
        iView.BeginThumbScope(x + card > fx0 && x < fx1);
        iView.Art(aP, &it, x, iView.U(4), card, it.iKind != EKindArtist);
        if (iView.ThumbMissed()) missed = ETrue;
        iView.SetThumbFetch(ETrue);
        if (it.iKind == EKindAlbum || it.iKind == EKindPlaylist)
            {
            TInt bx = x + card - iView.U(22), by = iView.U(4) + card - iView.U(22);
            aP.Circle(bx, by, iView.U(15), 0x000000);
            aP.Icon(EIcPlay, bx + iView.U(1), by, iView.U(13), KUiFg);
            }
        aP.TextFit(x, card + iView.U(12), *it.iTitle, KUiFg, iView.U(14), card, ETrue);
        const TDesC& sub = it.iSub->Length() ? *it.iSub : (it.iArtist->Length() ? *it.iArtist : KindName(it.iKind));
        aP.TextFit(x, card + iView.U(32), sub, KUiSub, iView.U(12), card);
        }
    if (st) st->iMissing = missed;
    }

void CUiPage::Draw(TUiPainter& aP, const TRect& aArea)
    {
    if (!iBuilt) Rebuild();
    iArea = aArea;
    UpdateMax();
    CFbsBitGc& gc = aP.Gc();
    gc.SetClippingRect(aArea);
    TInt scroll = iScroll.Pos();
    iTiles->Blit(gc, scroll, aArea);
    TInt vh = aArea.Height();
    for (TInt i = 0; i < iBlocks.Count(); i++)
        {
        const TUiBlock& b = iBlocks[i];
        if (!b.iStrip) continue;
        if (b.iY + b.iH <= scroll || b.iY >= scroll + vh) continue;
        CUiStrip* st = b.iStrip;
        if (st->iMissing && !st->iDirty && !st->iScroll.Moving() && st != iDragStrip &&
            (st->iScroll.Pos() < st->iFetchX0 + iView.W() / 2 || st->iScroll.Pos() + iView.W() > st->iFetchX1 - iView.W() / 2))
            st->iDirty = ETrue;      // scrolled sideways to cards painted without thumbnails
        b.iStrip->Prepare(iView.Mode(), iView.Fonts(), *this, iView.W(), KUiBg);
        b.iStrip->Blit(gc, aArea.iTl.iX, aArea.iTl.iY + b.iY - scroll, iView.W());
        }
    if (iDown && iDrag == 0 && !iStopped && iPress.iType != EActNone)
        iView.Veil(gc, iPress.iBox);
    // scroll bar
    TInt mx = iScroll.Max();
    if (mx > 0 && iTotal > 0)
        {
        TInt bar = Max(iView.U(30), vh * vh / (iTotal + 1));
        TInt by = aArea.iTl.iY + (TInt)((TInt64)(vh - bar) * scroll / mx);
        TBool fast = iTotal > 3 * vh;       // long list: the bar can be dragged
        aP.Rect(aArea.iBr.iX - iView.U(fast ? 6 : 3), by, aArea.iBr.iX, by + bar, iBarDrag ? KUiFg : KUiCard2);
        if (iBarDrag)
            {
            // first letter of the row at the top of the view
            TInt i = BlockAt(scroll + iView.U(4));
            for (; i >= 0 && i < iBlocks.Count() && iBlocks[i].iKind != EBItem; i++) {}
            if (i >= 0 && i < iBlocks.Count())
                {
                TBuf<1> l;
                const TDesC& t = *iBlocks[i].iItem->iTitle;
                if (t.Length()) { l.Append(t[0]); l.UpperCase(); }
                TInt s2 = iView.U(64);
                TInt bx = aArea.iBr.iX - iView.U(24) - s2, bcy = Min(Max(by + bar / 2, aArea.iTl.iY + s2 / 2), aArea.iBr.iY - s2 / 2);
                aP.RRect(bx, bcy - s2 / 2, bx + s2, bcy + s2 / 2, iView.U(12), KUiChip);
                aP.TextCentre(bx + s2 / 2, bcy - iView.U(16), l, KUiFg, iView.U(32), ETrue);
                }
            }
        }
    gc.CancelClippingRect();
    }

// ------------------------------------------------------------------ input
TInt CUiPage::BlockAt(TInt aY) const
    {
    TInt lo = 0, hi = iBlocks.Count() - 1;
    while (lo <= hi)
        {
        TInt mid = (lo + hi) / 2;
        const TUiBlock& b = iBlocks[mid];
        if (aY < b.iY) hi = mid - 1;
        else if (aY >= b.iY + b.iH) lo = mid + 1;
        else return mid;
        }
    return -1;
    }

TBool CUiPage::HitTest(const TPoint& aPt, TUiAction& aAct)
    {
    aAct = TUiAction();
    if (!iArea.Contains(aPt)) return EFalse;
    TInt cy = aPt.iY - iArea.iTl.iY + iScroll.Pos();
    TInt i = BlockAt(cy);
    if (i < 0) return EFalse;
    const TUiBlock& b = iBlocks[i];
    TInt w = iView.W();
    TInt top = iArea.iTl.iY + b.iY - iScroll.Pos();     // screen y of the block
    TInt x = aPt.iX;
    aAct.iBox = TRect(0, top, w, top + b.iH);
    switch (b.iKind)
        {
    case EBTitle:
        if (b.iShelf && x >= w - iView.U(100))
            { aAct.iType = EActShelfMore; aAct.iShelf = b.iShelf; aAct.iBox.iTl.iX = w - iView.U(100); return ETrue; }
        return EFalse;
    case EBError:
        aAct.iType = EActRetry;
        return ETrue;
    case EBItem:
        if (x >= w - iView.U(44))
            { aAct.iType = EActItemMenu; aAct.iBox.iTl.iX = w - iView.U(44); }
        else
            { aAct.iType = EActOpen; aAct.iBox.iBr.iX = w - iView.U(44); }
        aAct.iItem = b.iItem; aAct.iList = b.iList; aAct.iArg = b.iIndex;
        return ETrue;
    case EBRow:
        {
        TInt sx = x + b.iStrip->iScroll.Pos();
        TInt card = iView.U(140), gap = iView.U(12), x0 = iView.U(16);
        if (sx < x0) return EFalse;
        TInt k = (sx - x0) / (card + gap);
        TInt inCard = (sx - x0) % (card + gap);
        if (inCard >= card || k >= Min(b.iList->Count(), KMaxRowItems)) return EFalse;
        aAct.iType = EActOpen;
        aAct.iItem = (*b.iList)[k]; aAct.iList = b.iList; aAct.iArg = k;
        TInt cx = x0 + k * (card + gap) - b.iStrip->iScroll.Pos();
        aAct.iBox = TRect(cx, top, cx + card, top + b.iH);
        return ETrue;
        }
    case EBChips:
        {
        TInt sx = x + b.iStrip->iScroll.Pos();
        TInt n = ChipCount();
        for (TInt k = 0; k < n && k + 1 < iChipX.Count(); k++)
            {
            TInt x1 = k == 0 ? iChipX[0] : iChipX[k] + iView.U(8);
            if (sx >= x1 && sx < iChipX[k + 1])
                {
                aAct.iType = iHomeChips ? EActChip : EActFilter; aAct.iArg = k;
                TInt ox = b.iStrip->iScroll.Pos();
                aAct.iBox = TRect(x1 - ox, top + iView.U(8), iChipX[k + 1] - ox, top + b.iH - iView.U(8));
                return ETrue;
                }
            }
        return EFalse;
        }
    case EBLib:
        aAct.iType = b.iAct; aAct.iArg = b.iArg;
        return ETrue;
    case EBRecent:
        aAct.iType = EActRecent; aAct.iArg = b.iArg;
        return ETrue;
    case EBMore:
        aAct.iType = EActMore;
        aAct.iBox = TRect(iView.U(60), top + iView.U(10), w - iView.U(60), top + iView.U(54));
        return ETrue;
    case EBMoods:
        {
        TInt cw = (w - iView.U(16) * 2 - iView.U(10)) / 2;
        TBool right = x >= iView.U(16) + cw + iView.U(5);
        const CUiItem* it = right ? b.iItem2 : b.iItem;
        if (!it) return EFalse;
        aAct.iType = EActOpen; aAct.iItem = it;
        TInt bx = iView.U(16) + (right ? cw + iView.U(10) : 0);
        aAct.iBox = TRect(bx, top + iView.U(4), bx + cw, top + b.iH - iView.U(4));
        return ETrue;
        }
    case EBHeader:
    case EBListHead:
        {
        TInt cy0 = b.iKind == EBHeader ? top + iView.U(188) : top + iView.U(30);
        TInt px = b.iKind == EBHeader ? w - iView.U(42) : w - iView.U(46);
        TInt sx = b.iKind == EBHeader ? w - iView.U(98) : w - iView.U(102);
        if (!Tracks()) return EFalse;
        if (aPt.iY >= cy0 - iView.U(28) && aPt.iY < cy0 + iView.U(28))
            {
            if (x >= px - iView.U(28))
                { aAct.iType = EActPlayAll; aAct.iArg = 0; aAct.iBox = TRect(px - iView.U(28), cy0 - iView.U(28), px + iView.U(28), cy0 + iView.U(28)); return ETrue; }
            if (x >= sx - iView.U(24) && x < sx + iView.U(24))
                { aAct.iType = EActPlayAll; aAct.iArg = 1; aAct.iBox = TRect(sx - iView.U(24), cy0 - iView.U(24), sx + iView.U(24), cy0 + iView.U(24)); return ETrue; }
            }
        return EFalse;
        }
    default:
        return EFalse;
        }
    }

TBool CUiPage::BarHit(const TPoint& aPt) const
    {
    TInt vh = iArea.Height();
    TInt mx = iScroll.Max();
    if (mx <= 0 || iTotal <= 3 * vh || aPt.iX < iArea.iBr.iX - iView.U(26)) return EFalse;
    TInt bar = Max(iView.U(30), vh * vh / (iTotal + 1));
    TInt by = iArea.iTl.iY + (TInt)((TInt64)(vh - bar) * iScroll.Pos() / mx);
    return aPt.iY >= by - iView.U(36) && aPt.iY < by + bar + iView.U(36);
    }

void CUiPage::BarTo(TInt aY)
    {
    TInt vh = iArea.Height();
    TInt bar = Max(iView.U(30), vh * vh / (iTotal + 1));
    TInt range = vh - bar;
    if (range <= 0) return;
    TInt y = aY - iArea.iTl.iY - bar / 2;
    iScroll.SetPos((TInt)((TInt64)iScroll.Max() * Max(0, Min(range, y)) / range));
    }

void CUiPage::PointerDown(const TPoint& aPt, TInt64 aT)
    {
    if (BarHit(aPt))
        {
        iBarDrag = ETrue;
        iDown = ETrue;
        iScroll.Stop();
        iPress.iType = EActNone;
        BarTo(aPt.iY);
        iView.Redraw();
        return;
        }
    iDown = ETrue;
    iDownPt = aPt;
    iDownT = aT;
    iDrag = 0;
    iDragStrip = NULL;
    iStopped = iScroll.Down(aT, aPt.iY);
    if (iFlingStrip)
        {
        if (iFlingStrip->iScroll.Down(aT, aPt.iX)) iStopped = ETrue;
        iFlingStrip = NULL;
        }
    HitTest(aPt, iPress);
    iView.Redraw();
    }

void CUiPage::PointerDrag(const TPoint& aPt, TInt64 aT)
    {
    if (!iDown) return;
    if (iBarDrag) { BarTo(aPt.iY); iView.Redraw(); return; }
    if (iDrag == 0)
        {
        TInt tx = Abs(aPt.iX - iDownPt.iX);
        TInt ty = Abs(aPt.iY - iDownPt.iY);
        if (tx < iView.U(10) && ty < iView.U(10)) return;
        iDrag = 1;
        if (tx > ty)
            {
            TInt i = BlockAt(iDownPt.iY - iArea.iTl.iY + iScroll.Pos());
            if (i >= 0 && iBlocks[i].iStrip && iBlocks[i].iStrip->iScroll.Max() > 0)
                {
                iDrag = 2;
                iDragStrip = iBlocks[i].iStrip;
                iDragStrip->iScroll.Down(iDownT, iDownPt.iX);
                }
            }
        }
    if (iDrag == 1) iScroll.Drag(aT, aPt.iY);
    else if (iDragStrip) iDragStrip->iScroll.Drag(aT, aPt.iX);
    iView.Redraw();
    }

void CUiPage::PointerUp(const TPoint& aPt, TInt64 aT)
    {
    if (!iDown) return;
    iDown = EFalse;
    if (iBarDrag) { iBarDrag = EFalse; iView.Redraw(); return; }
    if (iDrag == 1)
        iScroll.Up(aT, aPt.iY);
    else if (iDrag == 2 && iDragStrip)
        {
        iDragStrip->iScroll.Up(aT, aPt.iX);
        if (iDragStrip->iScroll.Moving()) iFlingStrip = iDragStrip;
        }
    else if (!iStopped && iPress.iType != EActNone)
        {
        TUiAction a = iPress;
        // long press on a song = its menu (pys60)
        if (aT - iDownT > 600000 && a.iType == EActOpen && a.iItem && a.iItem->IsTrack())
            a.iType = EActItemMenu;
        iPress.iType = EActNone;
        iDrag = 0;
        iDragStrip = NULL;
        CUiView& view = iView;       // the action may pop (delete) this page: touch nothing of ours after it
        if (!HandleAction(a))
            view.DoAction(a);
        view.Redraw();
        return;
        }
    iDrag = 0;
    iDragStrip = NULL;
    iView.Redraw();
    }

TBool CUiPage::Animate(TInt64 aNow)
    {
    TBool more = iScroll.Step(aNow);
    if (iFlingStrip)
        {
        if (iFlingStrip->iScroll.Step(aNow)) more = ETrue;
        else iFlingStrip = NULL;
        }
    return more;
    }

TBool CUiPage::Busy() const
    {
    return iDown || iScroll.Moving() || iFlingStrip != NULL;
    }

TBool CUiPage::Key(TInt aScan)
    {
    if (aScan == EStdKeyUpArrow || aScan == EStdKeyDownArrow)
        {
        TInt step = iView.U(120) * (aScan == EStdKeyDownArrow ? 1 : -1);
        iScroll.AnimateTo(iScroll.Pos() + step, UiNowUs());
        iView.Redraw();
        return ETrue;
        }
    return EFalse;
    }

TBool CUiPage::HandleAction(const TUiAction& aAct)
    {
    switch (aAct.iType)
        {
    case EActFilter:
        if (aAct.iArg != iFilter)
            {
            iFilter = aAct.iArg;
            if (iQuery && iQuery->Length())
                {
                iView.Model().Request(EFeedSearch, NULL, *iQuery, iFilter);
                iRequested = ETrue;
                }
            Rebuild();
            }
        return ETrue;
    case EActRecent:
        {
        const RPointerArray<HBufC>* s = NULL;
        iView.Model().Strings(aAct.iArg / 1000, s);
        TInt i = aAct.iArg % 1000;
        if (s && i < s->Count() && iType == EPageSearch)
            {
            TBuf<128> q;
            q.Copy((*s)[i]->Left(128));
            TRAPD(err, SetQueryL(q));
            if (err != KErrNone) UiLog(_L("recent search failed %d"), err);
            iView.ChromeChanged();
            }
        return ETrue;
        }
    case EActMore:
        if (iFeed >= 0) iView.Model().More(iFeed);
        return ETrue;
    case EActRetry:
        if (iFeed >= 0)
            {
            iView.Model().Request(iFeed, iItem, Query(), iFilter);
            iRequested = ETrue;
            Rebuild();
            }
        return ETrue;
    case EActPlayAll:
        {
        const RPointerArray<CUiItem>* t = Tracks();
        if (t && t->Count())
            {
            TRAPD(err, iView.Model().PlayItemsL(*t, 0, aAct.iArg != 0));
            if (err != KErrNone) UiLog(_L("play all failed %d"), err);
            }
        return ETrue;
        }
    default:
        return EFalse;
        }
    }

// ------------------------------------------------------------------ updates
void CUiPage::ModelChanged(TInt aWhat, TInt aFeed)
    {
    if ((aWhat & EChgFeed) && iFeed >= 0 && (aFeed == iFeed || aFeed < 0))
        {
        if (iBuilding) { iPending = ETrue; return; }
        // the model replaced the shelves: drop every pointer into them at once
        if (iActive) Rebuild();
        else ClearBlocks();
        return;
        }
    if ((aWhat & EChgPlayer) && iBuilt)
        {
        // the playing row is drawn in the accent colour
        iTiles->InvalidateAll();
        for (TInt i = 0; i < iStrips.Count(); i++) iStrips[i]->iDirty = ETrue;
        }
    if ((aWhat & EChgLibrary) && (iType == EPageSettings || iType == EPageLibrary) && iActive)
        Rebuild();
    }

void CUiPage::ThumbReady(const TDesC8& aUrl)
    {
    if (!iBuilt) return;
    if (iItem && *iItem->iThumb == aUrl)
        for (TInt i = 0; i < iBlocks.Count(); i++)
            if (iBlocks[i].iKind == EBHeader)
                iTiles->Invalidate(iBlocks[i].iY, iBlocks[i].iY + iBlocks[i].iH);
    for (TInt i = 0; i < iBlocks.Count(); i++)
        {
        const TUiBlock& b = iBlocks[i];
        if (b.iKind == EBItem && *b.iItem->iThumb == aUrl)
            iTiles->Invalidate(b.iY, b.iY + b.iH);
        else if (b.iKind == EBRow && b.iStrip && !b.iStrip->iDirty)
            {
            TInt n = Min(b.iList->Count(), KMaxRowItems);
            for (TInt k = 0; k < n; k++)
                if (*(*b.iList)[k]->iThumb == aUrl) { b.iStrip->iDirty = ETrue; break; }
            }
        }
    }

TBool CUiPage::Idle()
    {
    if (!iBuilt) return EFalse;
    TInt vh = ViewH();
    if (iTiles->Prerender(iScroll.Pos(), vh, iTotal + iView.U(12))) return ETrue;
    // strips within a screen of the view
    TInt scroll = iScroll.Pos();
    for (TInt i = 0; i < iBlocks.Count(); i++)
        {
        const TUiBlock& b = iBlocks[i];
        if (!b.iStrip || !(b.iStrip->iDirty || !b.iStrip->iCanvas)) continue;
        if (b.iY + b.iH <= scroll - vh || b.iY >= scroll + 2 * vh) continue;
        b.iStrip->Prepare(iView.Mode(), iView.Fonts(), *this, iView.W(), KUiBg);
        return ETrue;
        }
    return EFalse;
    }

void CUiPage::Activated()
    {
    iActive = ETrue;
    if (iType == EPageDetail && iBuilt == EFalse)
        {
        // the detail feed is shared: ask again for this page's item
        iView.Model().Request(EFeedDetail, iItem, KNullDesC, 0);
        iRequested = ETrue;
        }
    if (!iBuilt) Rebuild();
    }

void CUiPage::Deactivated()
    {
    iActive = EFalse;
    iDown = EFalse;
    iBarDrag = EFalse;
    iScroll.Stop();
    iFlingStrip = NULL;
    // free the wide strip bitmaps of pages under the stack
    for (TInt i = 0; i < iStrips.Count(); i++) iStrips[i]->Free();
    }
