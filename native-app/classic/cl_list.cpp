// cl_list: the list pages of Symbian Classic, see cl_pages.h
#include <aknsconstants.h>
#include <coemain.h>
#include <eikenv.h>
#include <eiklabel.h>
#include <eiklbv.h>
#include <eikclbd.h>
#include <aknlists.h>
#include <akniconarray.h>
#include <akniconutils.h>
#include <aknutils.h>
#include <aknsutils.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include <gulicon.h>
#include <gulutil.h>
#include <avkon.mbg>
#include <aknsfld.h>
#include <eikedwin.h>
#include <eikon.hrh>
#include "cl_pages.h"
#include "ui_gfx.h"
#include "ui_sort.h"

CGulIcon* ClIconL(const TAknsItemID& aId, TInt aSize)
    {
    // the 808's theme does not have these two: they come from Avkon's own file
    TInt bmp = EMbmAvkonQgn_menu_unknown_lst;
    if (aId == KAknsIIDQgnPropFolderLarge) bmp = EMbmAvkonQgn_prop_folder_large;
    else if (aId == KAknsIIDQgnPropPhoneMemcLarge) bmp = EMbmAvkonQgn_prop_phone_memc_large;
    CGulIcon* ic = AknsUtils::CreateGulIconL(AknsUtils::SkinInstance(), aId, AknIconUtils::AvkonIconFileName(), bmp, bmp + 1);
    if (aSize > 0) AknIconUtils::SetSize(ic->Bitmap(), TSize(aSize, aSize));
    return ic;
    }

void ClTextColorL(CEikLabel* const* aLabels, TInt aCount)
    {
    TRgb c;
    if (AknsUtils::GetCachedColor(AknsUtils::SkinInstance(), c, KAknsIIDQsnTextColors, EAknsCIQsnTextColorsCG6) != KErrNone) return;
    for (TInt i = 0; i < aCount; i++) AknLayoutUtils::OverrideControlColorL(*aLabels[i], EColorLabelText, c);
    }

void ClTime(TInt aSecs, TDes& aOut)
    {
    if (aSecs < 0) aSecs = 0;
    if (aSecs >= 3600) aOut.Format(_L("%d:%02d:%02d"), aSecs / 3600, aSecs / 60 % 60, aSecs % 60);
    else aOut.Format(_L("%d:%02d"), aSecs / 60, aSecs % 60);
    }

// ------------------------------------------------------------------ a page
CClPage* CClPage::NewLC(TInt aType, const TDesC& aTitle)
    {
    CClPage* p = new (ELeave) CClPage;
    CleanupStack::PushL(p);
    p->iType = aType;
    p->iTitle = aTitle.AllocL();
    return p;
    }

CClPage::~CClPage()
    {
    delete iTitle;
    delete iEmpty;
    delete iItem;
    delete iKeep;
    delete iQuery;
    iOwn.ResetAndDestroy();
    }

TInt CClPage::Feed() const
    {
    switch (iType)
        {
    case EPageHome: return EFeedHome;
    case EPageExplore: return EFeedExplore;
    case EPageDetail: return EFeedDetail;
    case EPageSearch: return iOnline ? EFeedSearch : -1;
    default: return -1;
        }
    }

TBool ClAccountLikes(const CClPage& aPage) { return aPage.iItem && *aPage.iItem->iId == _L8("VLLM"); }

TInt ClSortKey(const CClPage& aPage)
    {
    if (ClAccountLikes(aPage) || aPage.iKey == KListKeyLiked) return ESetSortLiked;
    return aPage.iKey == KListKeyLocal || aPage.iKey == KListKeyHires ? ESetSortSongs : ESetSortOther;
    }

void CClPage::SetTextL(HBufC*& aWhere, const TDesC& aText)
    {
    HBufC* t = aText.AllocL();
    delete aWhere;
    aWhere = t;
    }

// ------------------------------------------------------------------ cover and text
void CCoverPane::ConstructL(CCoeControl& aParent)
    {
    SetContainerWindowL(aParent);
    SetMopParent(&aParent);
    iUrl = KNullDesC8().AllocL();
    for (TInt i = 0; i < KLines; i++)
        {
        iText[i] = KNullDesC().AllocL();
        iLabel[i] = new (ELeave) CEikLabel;
        iLabel[i]->SetContainerWindowL(*this);
        iLabel[i]->SetMopParent(this);
        iLabel[i]->SetTextL(KNullDesC);
        iLabel[i]->SetFont(AknLayoutUtils::FontFromId(i ? EAknLogicalFontSecondaryFont : EAknLogicalFontPrimaryFont));
        }
    ThemeL();
    }

CCoverPane::~CCoverPane()
    {
    delete iUrl;
    delete iNone;
    for (TInt i = 0; i < KLines; i++) { delete iText[i]; delete iLabel[i]; }
    }

CCoeControl* CCoverPane::ComponentControl(TInt aI) const { return iLabel[aI]; }

void CCoverPane::ThemeL()
    {
    CGulIcon* ic = ClIconL(KAknsIIDQgnPropMupAlbumLarge, iCover.Width());
    delete iNone;
    iNone = ic;
    ClTextColorL(iLabel, KLines);
    }

void CCoverPane::SetL(const TDesC8& aUrl, const TDesC& a1, const TDesC& a2, const TDesC& a3, const TDesC& a4)
    {
    const TDesC* t[KLines] = { &a1, &a2, &a3, &a4 };
    TBool same = *iUrl == aUrl;
    for (TInt i = 0; i < KLines; i++) if (*iText[i] != *t[i]) same = EFalse;
    if (same) return;
    HBufC8* u = aUrl.AllocL();
    delete iUrl;
    iUrl = u;
    for (TInt i = 0; i < KLines; i++)
        {
        HBufC* b = t[i]->AllocL();
        delete iText[i];
        iText[i] = b;
        }
    SizeChanged();
    if (IsActivated()) DrawDeferred();
    }

TBool CCoverPane::CoverReady(const TDesC8& aUrl)
    {
    if (aUrl != *iUrl) return EFalse;
    if (IsVisible()) DrawDeferred();
    return ETrue;
    }

void CCoverPane::SizeChanged()
    {
    if (!iLabel[KLines - 1]) return;
    TRect r = Rect();
    TInt h[KLines], all = 0;
    for (TInt i = 0; i < KLines; i++)
        {
        h[i] = iText[i]->Length() ? iLabel[i]->Font()->HeightInPixels() * 5 / 4 : 0;
        all += h[i];
        }
    TInt gap = iLabel[1]->Font()->HeightInPixels() / 2, y;
    TRect t;
    if (iBeside)
        {
        TInt s = Min(r.Height() - gap, r.Width() * 45 / 100);
        TInt wide = iVideo ? r.Width() * 55 / 100 : s;
        if (iVideo) s = wide * 9 / 16;
        iCover = TRect(TPoint(r.iTl.iX + gap / 2, r.iTl.iY + (r.Height() - s) / 2), TSize(wide, s));
        t = TRect(iCover.iBr.iX + gap, r.iTl.iY, r.iBr.iX - gap / 2, r.iBr.iY - iRoom);
        y = t.iTl.iY + Max(0, (t.Height() - all) / 2);
        iRest = TRect(t.iTl.iX, t.iBr.iY, r.iBr.iX - gap / 2, r.iBr.iY);
        }
    else
        {
        TInt s = Max(0, Min(r.Width(), r.Height() - iRoom - all - gap));
        TInt wide = s;
        if (iVideo) { wide = Min(r.Width(), s * 16 / 9); s = wide * 9 / 16; }
        TInt spare = Max(0, r.Height() - iRoom - all - gap - s);
        iCover = TRect(TPoint(r.iTl.iX + (r.Width() - wide) / 2, r.iTl.iY + spare / 2), TSize(wide, s));
        t = TRect(r.iTl.iX + gap, iCover.iBr.iY, r.iBr.iX - gap, r.iBr.iY - iRoom);
        y = iCover.iBr.iY + gap / 2;
        iRest = TRect(r.iTl.iX, r.iBr.iY - iRoom, r.iBr.iX, r.iBr.iY);
        }
    for (TInt i = 0; i < KLines; i++)
        {
        TBuf<200> s(iText[i]->Left(190));
        TextUtils::ClipToFit(s, *iLabel[i]->Font(), Max(0, t.Width()));
        TBool fits = y + h[i] <= t.iBr.iY;
        TRAP_IGNORE(iLabel[i]->SetTextL(fits ? s : KNullDesC()));
        iLabel[i]->SetLabelAlignment(iBeside ? ELayoutAlignLeft : ELayoutAlignCenter);
        iLabel[i]->SetRect(TRect(t.iTl.iX, y, t.iBr.iX, fits ? y + h[i] : y));
        y += h[i];
        }
    if (iNone && !iVideo) AknIconUtils::SetSize(iNone->Bitmap(), iCover.Size());
    }

void CCoverPane::Draw(const TRect&) const
    {
    if (iCover.IsEmpty() || iVideo) return;
    CWindowGc& gc = SystemGc();
    CFbsBitmap* b = iUrl->Length() ? iHost.ClassicCover(*iUrl, iCover.Width()) : NULL;
    if (b) gc.BitBlt(iCover.iTl, b);
    else if (iNone) gc.BitBltMasked(iCover.iTl, iNone->Bitmap(), TRect(iCover.Size()), iNone->Mask(), ETrue);
    }

// ------------------------------------------------------------------ the list
// the theme's icons, in the order of the "ico:N" names the model gives its library rows
enum TClIcon { EClSong = 0, EClArtist, EClAlbum, EClFolder, EClShuffle, EClDownload, EClNew, EClLiked, EClHistory, EClList, EClPlaying, EClSaved, EClSearch, EClIcons };
static const TAknsItemID* const KIcons[EClIcons] =
    {
    &KAknsIIDQgnPropMupSongsLarge, &KAknsIIDQgnPropMupArtistLarge, &KAknsIIDQgnPropMupAlbumLarge, &KAknsIIDQgnPropFolderLarge,
    &KAknsIIDQtgToolbarShuffle, &KAknsIIDQgnPropPhoneMemcLarge, &KAknsIIDQgnPropMupSongsLarge, &KAknsIIDQtgToolbarFavourites,
    &KAknsIIDQtgToolbarAgain, &KAknsIIDQgnPropMupPlaylistLarge, &KAknsIIDQgnIndiMupPlay,
    &KAknsIIDQgnPropPhoneMemcLarge, &KAknsIIDQtgToolbarSearch
    };

void CListPage::ConstructL(const TRect& aRect, MObjectProvider* aParent)
    {
    SetMopParent(aParent);
    CreateWindowL();
    iBg = CAknsBasicBackgroundControlContext::NewL(KAknsIIDQsnBgAreaMain, aRect, EFalse);
    iList = new (ELeave) CAknDoubleLargeStyleListBox;
    iList->SetContainerWindowL(*this);
    iList->ConstructL(this, EAknListBoxSelectionList);
    iList->CreateScrollBarFrameL(ETrue);
    iList->ScrollBarFrame()->SetScrollBarVisibilityL(CEikScrollBarFrame::EOff, CEikScrollBarFrame::EAuto);
    iList->Model()->SetItemTextArray(this);                 // deletes the one it came with
    iList->Model()->SetOwnershipType(ELbmDoesNotOwnItemArray);
    iList->SetListBoxObserver(this);
    iHead = new (ELeave) CCoverPane(iHost);
    iHead->ConstructL(*this);
    iHead->SetStyle(ETrue, 0);
    iTap = CAknLongTapDetector::NewL(this);
    SetRect(aRect);
    IconsL();
    iHead->ActivateL();                 // it is not among the components while no page has a head
    ActivateL();
    }

CListPage::~CListPage()
    {
    delete iTap;
    delete iList;
    delete iHead;
    delete iFind;
    delete iBg;
    iRows.Close();
    iSorted.Close();
    iLib.ResetAndDestroy();
    iTexts.ResetAndDestroy();
    for (TInt i = 0; i < KCovers; i++) delete iSlotUrl[i];
    }

CCoeControl* CListPage::ComponentControl(TInt aI) const { return aI == 0 ? (CCoeControl*)iList : (iFindOn ? (CCoeControl*)iFind : (CCoeControl*)iHead); }

void CListPage::IconsL()
    {
    iIconSize = iList->ItemHeight() * 5 / 6;
    CArrayPtr<CGulIcon>* ic = new (ELeave) CAknIconArray(EClIcons + KCovers);
    CleanupStack::PushL(ic);
    // the last one is the theme's album picture, for songs without a cover; CoverIcon adds the covers after it
    for (TInt i = 0; i <= EClIcons; i++)
        {
        CGulIcon* g = ClIconL(i < EClIcons ? *KIcons[i] : KAknsIIDQgnPropMupAlbumLarge,
                              i == EClPlaying || i == EClSaved ? iIconSize / 3 : iIconSize);
        CleanupStack::PushL(g);
        ic->AppendL(g);
        CleanupStack::Pop(g);
        }
    CFormattedCellListBoxData* d = iList->ItemDrawer()->FormattedCellData();
    CArrayPtr<CGulIcon>* old = d->IconArray();
    d->SetIconArrayL(ic);
    CleanupStack::Pop(ic);
    if (old) { old->ResetAndDestroy(); delete old; }
    for (TInt i = 0; i < KCovers; i++) { delete iSlotUrl[i]; iSlotUrl[i] = NULL; }
    d->EnableMarqueeL(ETrue);
    }

// the icon that shows this cover: made from the exe's bitmap when the row is drawn, the one not drawn
// for the longest time goes. EClIcons: the theme's picture, the cover is on its way.
TInt CListPage::CoverIcon(const TDesC8& aUrl) const
    {
    iClock++;
    TInt old = 1;
    for (TInt i = 1; i < KCovers; i++)
        {
        if (iSlotUrl[i] && *iSlotUrl[i] == aUrl) { iSlotUsed[i] = iClock; return EClIcons + i; }
        if (!iSlotUrl[i]) { if (iSlotUrl[old]) old = i; }
        else if (iSlotUrl[old] && iSlotUsed[i] < iSlotUsed[old]) old = i;
        }
    CFbsBitmap* b = iHost.ClassicCover(aUrl, iIconSize);
    CArrayPtr<CGulIcon>* ic = iList->ItemDrawer()->FormattedCellData()->IconArray();
    if (!b || !ic) return EClIcons;
    // a second handle to the same picture: the exe may drop its own
    CFbsBitmap* mine = new CFbsBitmap;
    if (!mine) return EClIcons;
    CGulIcon* g = NULL;
    TInt err = mine->Duplicate(b->Handle());
    if (err == KErrNone) { TRAP(err, g = CGulIcon::NewL(mine)); }
    if (err != KErrNone) { delete mine; return EClIcons; }
    HBufC8* u = aUrl.Alloc();
    if (!u) { delete g; return EClIcons; }
    TInt at = EClIcons + old;
    // places are filled in order, so a new one is always the next of the array
    if (at < ic->Count()) { delete (*ic)[at]; (*ic)[at] = g; }
    else
        {
        TRAP(err, ic->AppendL(g));
        if (err != KErrNone) { delete g; delete u; return EClIcons; }
        at = ic->Count() - 1;
        old = at - EClIcons;
        }
    delete iSlotUrl[old];
    iSlotUrl[old] = u;
    iSlotUsed[old] = iClock;
    return at;
    }

TInt CListPage::IconOf(const TClRow& aRow) const
    {
    if (aRow.iKind != ERowItem) return aRow.iKind == ERowHead || aRow.iKind == ERowMore || aRow.iKind == ERowError ? -1 : aRow.iIndex;
    const CUiItem& it = *aRow.iItem;
    const TDesC8& u = *it.iThumb;
    if (u.Length() == 5 && u.Left(4) == _L8("ico:"))
        {
        TInt n = u[4] - '0';
        return n >= 0 && n <= EClHistory ? n : (TInt)EClSong;
        }
    if (u.Length()) return CoverIcon(u);
    if (it.iKind == EKindArtist) return EClArtist;
    if (it.iKind == EKindPlaylist || it.iKind == EKindMood) return EClList;
    return EClIcons;
    }

static void AppendText(TDes& aOut, const TDesC& aText)
    {
    for (TInt i = 0; i < aText.Length() && aOut.Length() < aOut.MaxLength(); i++)
        aOut.Append(aText[i] == '\t' || aText[i] == '\n' ? TChar(' ') : TChar(aText[i]));
    }

// "icon \t first line \t second line \t icon at the end"
TPtrC16 CListPage::MdcaPoint(TInt aI) const
    {
    iRowText.Zero();
    if (aI < 0 || aI >= iRows.Count()) return iRowText;
    const TClRow& r = iRows[aI];
    TInt ic = IconOf(r);
    if (ic >= 0) iRowText.Num(ic);
    iRowText.Append('\t');
    if (r.iKind != ERowItem)
        {
        AppendText(iRowText, r.iText->Left(100));
        iRowText.Append('\t');
        if (r.iSub) AppendText(iRowText, r.iSub->Left(100));
        iRowText.Append('\t');
        if (r.iKind == ERowMore) iObs.WantMore();
        return iRowText;
        }
    const CUiItem& it = *r.iItem;
    AppendText(iRowText, it.iTitle->Left(100));
    iRowText.Append('\t');
    TInt saved = iModel ? iModel->DownloadMark(it) : 0;
    if (saved == 1) iRowText.Append(_L("Downloading \x2022 "));
    AppendText(iRowText, it.iSub->Length() ? it.iSub->Left(90) : it.iArtist->Left(90));
    if (it.iDurSecs > 0)
        {
        TBuf<16> d;
        ClTime(it.iDurSecs, d);
        if (iRowText[iRowText.Length() - 1] != '\t') iRowText.Append(_L(", "));
        iRowText.Append(d);
        }
    iRowText.Append('\t');
    if (iPlayingBuf.Length() && *it.iId == iPlayingBuf) iRowText.AppendNum((TInt)EClPlaying);
    else if (saved == 2) iRowText.AppendNum((TInt)EClSaved);
    return iRowText;
    }

void CListPage::SetPlaying(const CUiItem* aItem)
    {
    TPtrC8 id(aItem ? aItem->iId->Left(iPlayingBuf.MaxLength()) : KNullDesC8());
    if (id == iPlayingBuf) return;
    iPlayingBuf.Copy(id);
    if (IsVisible()) iList->DrawDeferred();
    }

void CListPage::AddL(TInt aKind, const CUiItem* aItem, const RPointerArray<CUiItem>* aList, TInt aIndex)
    {
    TClRow r;
    Mem::FillZ(&r, sizeof(r));
    r.iKind = aKind;
    r.iItem = aItem;
    r.iList = aList;
    r.iIndex = aIndex;
    iRows.AppendL(r);
    }

void CListPage::Drop()
    {
    TRAP_IGNORE(iTap->CancelAnimationL());
    iRows.Reset();
    iSorted.Reset();
    iSortable = EFalse;
    iLib.ResetAndDestroy();
    iTexts.ResetAndDestroy();
    }

static TBool OnlySongs(const RPointerArray<CUiItem>& aItems)
    {
    for (TInt i = 0; i < aItems.Count(); i++) if (!aItems[i]->IsTrack()) return EFalse;
    return aItems.Count() > 0;
    }

// a row that is no item; aText and aSub are copied
void CListPage::LineL(TInt aKind, const TDesC& aText, const TDesC& aSub, TInt aIcon)
    {
    const TDesC* in[2] = { &aText, &aSub };
    const TDesC* out[2] = { NULL, NULL };
    for (TInt i = 0; i < 2; i++)
        {
        if (!in[i]->Length()) continue;
        HBufC* t = in[i]->AllocLC();
        iTexts.AppendL(t);
        CleanupStack::Pop(t);
        out[i] = t;
        }
    AddL(aKind, NULL);
    TClRow& r = iRows[iRows.Count() - 1];
    r.iText = out[0] ? out[0] : &KNullDesC();
    r.iSub = out[1];
    r.iIndex = aIcon;
    }

// the songs of a page in the order chosen; EFalse: a time order of Liked music waits for all its pages
TBool CListPage::SongsL(CClPage& aPage, const RPointerArray<CUiItem>& aSrc, MUiModel& aModel)
    {
    const TInt KMaxLikes = 2000;        // as in Modern
    TInt sort = aModel.Setting(ClSortKey(aPage));
    TBool likes = ClAccountLikes(aPage);
    iSortable = ETrue;
    if (likes && sort <= ESortOldest && aSrc.Count() < KMaxLikes && (aModel.CanMore(EFeedDetail) || aModel.MoreBusy(EFeedDetail)))
        {
        if (aModel.CanMore(EFeedDetail)) aModel.More(EFeedDetail);
        return EFalse;
        }
    if (sort <= ESortRecent && !likes)
        {
        for (TInt i = 0; i < aSrc.Count(); i++) AddL(ERowItem, aSrc[i], &aSrc, i);
        return ETrue;
        }
    RArray<TInt> order;
    CleanupClosePushL(order);
    UiSortOrderL(aSrc, sort, likes, order);
    iSorted.ReserveL(order.Count());
    for (TInt i = 0; i < order.Count(); i++) iSorted.AppendL(aSrc[order[i]]);
    CleanupStack::PopAndDestroy(&order);
    for (TInt i = 0; i < iSorted.Count(); i++) AddL(ERowItem, iSorted[i], &iSorted, i);
    return ETrue;
    }

// Home and Explore: each shelf as a heading and its first rows, the heading opens all of it
void CListPage::ShelvesL(CClPage& aPage, const RPointerArray<CUiShelf>& aShelves, MUiModel& aModel)
    {
    TBool sort = aPage.iType == EPageDetail && aPage.iItem && (aPage.iItem->iKind == EKindAlbum || aPage.iItem->iKind == EKindPlaylist);
    const TInt KFirst = 4;
    for (TInt s = 0; s < aShelves.Count(); s++)
        {
        const CUiShelf* sh = aShelves[s];
        TInt n = sh->iItems.Count();
        if (!n) continue;
        TBool all = n <= KFirst || aPage.iType == EPageSearch || sh->iItems[0]->iKind == EKindMood ||
                    (aPage.iType == EPageDetail && (sh->iStyle == EShelfList || OnlySongs(sh->iItems)));
        if (sh->iTitle->Length() && (iRows.Count() || aPage.iType != EPageDetail))
            {
            AddL(ERowHead, NULL);
            TClRow& h = iRows[iRows.Count() - 1];
            h.iText = sh->iTitle;
            if (!all)
                {
                HBufC* t = HBufC::NewLC(24);
                t->Des().Format(_L("Show all %d"), n);
                iTexts.AppendL(t);
                CleanupStack::Pop(t);
                iRows[iRows.Count() - 1].iSub = t;
                iRows[iRows.Count() - 1].iShelf = sh;
                }
            else if (sh->iStrap && sh->iStrap->Length()) h.iSub = sh->iStrap;
            }
        if (sort && all && OnlySongs(sh->iItems))
            {
            sort = EFalse;                  // one sorted list a page
            if (!SongsL(aPage, sh->iItems, aModel)) return;
            }
        else for (TInt i = 0; i < (all ? n : KFirst); i++) AddL(ERowItem, sh->iItems[i], &sh->iItems, i);
        }
    }

// the rows of a feed of the model that was asked for
void CListPage::FeedL(CClPage& aPage, MUiModel& aModel, TInt aFeed, TDes& aEmpty)
    {
    const RPointerArray<CUiShelf>* sh = NULL;
    TInt st = aModel.Feed(aFeed, sh);
    if (st == ELoadError) LineL(ERowError, aModel.FeedError(aFeed), _L("Tap to try again"));
    else if (st == ELoadOk && sh)
        {
        TInt n = iRows.Count();
        ShelvesL(aPage, *sh, aModel);
        if (iRows.Count() > n && (aModel.CanMore(aFeed) || aModel.MoreBusy(aFeed))) LineL(ERowMore, _L("Loading more..."), KNullDesC);
        aEmpty.Copy(iSortable && iRows.Count() == n ? _L("Loading your likes...") : _L("Nothing here."));
        }
    else if (iRows.Count()) LineL(ERowHead, _L("Searching..."), KNullDesC);
    else aEmpty.Copy(_L("Loading..."));
    }

// typing: what matches on this phone; the keyboard closed: YouTube Music
void CListPage::SearchL(CClPage& aPage, MUiModel& aModel, TDes& aEmpty)
    {
    aPage.iOwn.ResetAndDestroy();
    TPtrC q(aPage.iQuery ? TPtrC(*aPage.iQuery) : TPtrC());
    const RPointerArray<HBufC>* s = NULL;
    TBool offline = aModel.Setting(ESetOfflineMode);
    if (!q.Length())
        {
        aModel.Strings(EStrRecent, s);
        if (s && s->Count()) LineL(ERowHead, _L("Recent searches"), KNullDesC);
        for (TInt i = 0; s && i < s->Count() && i < 10; i++) LineL(ERowWords, *(*s)[i], KNullDesC, EClHistory);
        aEmpty.Copy(_L("Type a song, an artist or an album."));
        return;
        }
    if (offline || !aPage.iOnline)
        {
        aModel.LocalFindL(q, 100, aPage.iOwn);
        if (!offline) LineL(ERowOnline, _L("Search YouTube Music"), q, EClSearch);
        if (!offline && aPage.iOwn.Count()) LineL(ERowHead, _L("On this phone"), KNullDesC);
        for (TInt i = 0; i < aPage.iOwn.Count(); i++) AddL(ERowItem, aPage.iOwn[i], &aPage.iOwn, i);
        aEmpty.Copy(_L("Nothing on this phone matches."));
        return;
        }
    if (!aPage.iAsked)
        {
        aPage.iAsked = ETrue;
        aModel.Request(EFeedSearch, NULL, q, aPage.iFilter);
        }
    TInt here = aModel.LocalMatches(q);
    if (here)
        {
        TBuf<24> n;
        n.Format(here == 1 ? _L("%d song") : _L("%d songs"), here);
        LineL(ERowFound, _L("On this phone"), n, EClSong);
        }
    aModel.Strings(EStrSuggest, s);
    if (s && s->Count())
        {
        // one row for all of them: they would push the songs off the screen
        TBuf<100> t;
        for (TInt i = 0; i < s->Count() && t.Length() + (*s)[i]->Length() + 2 <= t.MaxLength(); i++)
            { if (i) t.Append(_L(", ")); t.Append(*(*s)[i]); }
        LineL(ERowSimilar, _L("Similar searches"), t, EClSearch);
        }
    FeedL(aPage, aModel, EFeedSearch, aEmpty);
    }

void CListPage::FillL(CClPage& aPage, MUiModel& aModel)
    {
    iModel = &aModel;
    FindOnL(aPage.iType == EPageSearch);
    Drop();
    TBuf<160> empty;
    TBool head = EFalse;
    TInt feed = aPage.Feed();
    if (aPage.iType == EPageLibrary)
        {
        aPage.iOwn.ResetAndDestroy();
        aModel.LibraryItemsL(EPvCount, EFalse, aPage.iOwn, empty);      // songs, artists, albums, folders...
        TInt n = aPage.iOwn.Count();
        TBuf<160> none;
        aModel.LibraryItemsL(EPvPlaylists, EFalse, aPage.iOwn, none);   // liked songs, downloads, history...
        for (TInt i = 0; i < aPage.iOwn.Count(); i++)
            if (i < n || *aPage.iOwn[i]->iId != _L8("lx:recent")) AddL(ERowItem, aPage.iOwn[i], &aPage.iOwn, i);
        aModel.RowsL(EPageLibrary, iLib);
        for (TInt i = 0; i < iLib.Count(); i++)
            {
            // the account's part: Modern's other rows are in the list above
            const CUiRow& r = *iLib[i];
            if (r.iIcon < 0 || (r.iArg < 20 && r.iArg != ELibMyPlaylists && r.iArg != ELibNewPlaylist)) continue;
            AddL(ERowLib, NULL);
            TClRow& row = iRows[iRows.Count() - 1];
            row.iText = r.iTitle;
            row.iSub = r.iSub;
            row.iArg = r.iArg;
            row.iIndex = r.iIcon == EIcPerson ? EClArtist : EClList;
            }
        }
    else if (aPage.iType == EPageSearch) SearchL(aPage, aModel, empty);
    else if (aPage.iKey == KListKeyQueue)
        {
        const RPointerArray<CUiItem>* q = NULL;
        aModel.Queue(q);
        for (TInt i = 0; q && i < q->Count(); i++) AddL(ERowItem, (*q)[i], q, i);
        empty.Copy(_L("The queue is empty."));
        }
    else if (feed >= 0)
        {
        const RPointerArray<CUiShelf>* sh = NULL;
        TInt st = aModel.Feed(feed, sh);
        if (!aPage.iAsked && (st == ELoadNone || feed == EFeedDetail))
            {
            aPage.iAsked = ETrue;
            aModel.Request(feed, aPage.iItem, KNullDesC, 0);
            sh = NULL;
            st = aModel.Feed(feed, sh);
            }
        head = feed == EFeedDetail;
        FeedL(aPage, aModel, feed, empty);
        }
    else
        {
        if (OnlySongs(aPage.iOwn)) SongsL(aPage, aPage.iOwn, aModel);
        else for (TInt i = 0; i < aPage.iOwn.Count(); i++) AddL(ERowItem, aPage.iOwn[i], &aPage.iOwn, i);
        empty.Copy(aPage.iEmpty ? aPage.iEmpty->Left(160) : TPtrC(_L("Nothing here yet.")));
        head = aPage.iKey == KListKeyLocalSel && OnlySongs(aPage.iOwn);
        }
    if (head)
        {
        TBuf<40> n;
        const RPointerArray<CUiItem>* t = Tracks();
        if (t && feed < 0) n.Format(t->Count() == 1 ? _L("%d song") : _L("%d songs"), t->Count());
        if (aPage.iItem)
            iHead->SetL(*aPage.iItem->iThumb, *aPage.iItem->iTitle,
                        aPage.iItem->iSub->Length() ? *aPage.iItem->iSub : *aPage.iItem->iArtist, n, KNullDesC);
        else iHead->SetL(*aPage.iOwn[0]->iThumb, *aPage.iTitle, *aPage.iOwn[0]->iArtist, n, KNullDesC);
        }
    if (head != iHeadOn) { iHeadOn = head; iHead->MakeVisible(head); SizeChanged(); }
    iList->View()->SetListEmptyTextL(empty);
    // a new page starts at its top; the same one, filled again, stays where it is
    iList->Reset();
    iList->HandleItemAdditionL();
    if (iRows.Count())
        {
        TInt top = Min(aPage.iTop, iRows.Count() - 1);
        iList->SetTopItemIndex(top);
        iList->SetCurrentItemIndex(top);
        iList->UpdateScrollBarsL();
        }
    if (IsActivated()) DrawDeferred();
    }

TInt CListPage::TopRow() const { return iRows.Count() ? iList->TopItemIndex() : 0; }

const RPointerArray<CUiItem>* CListPage::Tracks() const
    {
    for (TInt i = 0; i < iRows.Count(); i++)
        if (iRows[i].iKind == ERowItem && iRows[i].iItem->IsTrack()) return iRows[i].iList;
    return NULL;
    }

void CListPage::CoverReady(const TDesC8& aUrl)
    {
    if (iHeadOn) iHead->CoverReady(aUrl);
    if (!IsVisible() || !iRows.Count()) return;
    TInt last = Min(iList->BottomItemIndex() + 1, iRows.Count() - 1);
    for (TInt i = Max(0, iList->TopItemIndex()); i <= last; i++)
        if (iRows[i].iKind == ERowItem && *iRows[i].iItem->iThumb == aUrl) { iList->DrawDeferred(); return; }
    }

// ------------------------------------------------------------------ the search field
void CListPage::FindOnL(TBool aOn)
    {
    if (aOn && !iFind)
        {
        CAknSearchField* f = CAknSearchField::NewL(*this, CAknSearchField::ESearch, NULL, 100);
        CleanupStack::PushL(f);
        f->SetMopParent(this);
        // the keyboard that leaves the list in view, where the phone has it
        f->Editor().SetAknEditorFlags(EAknEditorFlagEnablePartialScreen | EAknEditorFlagNoT9);
        f->Editor().AddEdwinObserverL(this);
        f->ActivateL();
        CleanupStack::Pop(f);
        iFind = f;
        }
    if (aOn == iFindOn) return;
    iFindOn = aOn;
    iFind->MakeVisible(aOn);
    iFind->SetFocus(aOn);
    SizeChanged();
    }

void CListPage::FindText(TDes& aOut) const { aOut.Zero(); if (iFind) iFind->GetSearchText(aOut); }

void CListPage::SetFindTextL(const TDesC& aText)
    {
    if (!iFind) return;
    TBuf<100> t;
    iFind->GetSearchText(t);
    if (t != aText) iFind->SetSearchTextL(aText.Left(100));
    }

void CListPage::HandleEdwinEventL(CEikEdwin*, TEdwinEvent aEvent)
    {
    if (!iFindOn) return;
    if (aEvent == EEventTextUpdate) iObs.Typed(EFalse);
    }

void CListPage::Redraw() { if (IsVisible()) iList->DrawDeferred(); }

void CListPage::SizeChanged()
    {
    TRect r = Rect();
    if (iBg) iBg->SetRect(r);
    if (!iList || !iTap) return;
    if (iFindOn)
        {
        // the field says it needs no height at all
        TInt h = Max(iFind->MinimumSize().iHeight, AknLayoutUtils::FontFromId(EAknLogicalFontPrimaryFont)->HeightInPixels() * 9 / 4);
        iFind->SetRect(TRect(r.iTl, TSize(r.Width(), h)));
        r.iTl.iY += h;
        }
    if (iHeadOn)
        {
        // a quarter of the page; sideways that is too low for the title and the artist
        TInt h = Max(r.Height() / 4, (AknLayoutUtils::FontFromId(EAknLogicalFontPrimaryFont)->HeightInPixels() +
                                      AknLayoutUtils::FontFromId(EAknLogicalFontSecondaryFont)->HeightInPixels()) * 3 / 2);
        iHead->SetRect(TRect(r.iTl, TSize(r.Width(), h)));
        r.iTl.iY += h;
        }
    iList->SetRect(r);
    }

void CListPage::FocusChanged(TDrawNow aDrawNow) { if (iList) iList->SetFocus(IsFocused(), aDrawNow); }

void CListPage::Draw(const TRect&) const { AknsDrawUtils::Background(AknsUtils::SkinInstance(), iBg, this, SystemGc(), Rect()); }

TTypeUid::Ptr CListPage::MopSupplyObject(TTypeUid aId)
    {
    if (iBg && aId.iUid == MAknsControlContext::ETypeId) return MAknsControlContext::SupplyMopObject(aId, iBg);
    return CCoeControl::MopSupplyObject(aId);
    }

TKeyResponse CListPage::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    if (!IsVisible() || (!iFindOn && (aKey.iCode == EKeyLeftArrow || aKey.iCode == EKeyRightArrow))) return EKeyWasNotConsumed;
    if (iFindOn && aKey.iCode != EKeyUpArrow && aKey.iCode != EKeyDownArrow && aKey.iCode != EKeyDevice3)
        {
        if (aKey.iCode == EKeyEnter) { iObs.Typed(ETrue); return EKeyWasConsumed; }
        return iFind->OfferKeyEventL(aKey, aType);
        }
    return iList->OfferKeyEventL(aKey, aType);
    }

void CListPage::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    if (aEvent.iType == TPointerEvent::EButton1Down) iHeld = EFalse;
    iTap->PointerEventL(aEvent);
    CCoeControl::HandlePointerEventL(aEvent);
    }

void CListPage::HandleResourceChange(TInt aType)
    {
    CCoeControl::HandleResourceChange(aType);
    if (aType == KAknsMessageSkinChange || aType == KEikDynamicLayoutVariantSwitch)
        {
        TRAP_IGNORE(IconsL(); iHead->ThemeL());
        DrawDeferred();
        }
    }

void CListPage::HandleListBoxEventL(CEikListBox* aList, TListBoxEvent aEvent)
    {
    if (iHeld && aEvent == EEventItemSingleClicked) return;     // the finger of a long press went up
    if (aEvent == EEventEnterKeyPressed || aEvent == EEventItemSingleClicked) iObs.RowTapped(aList->CurrentItemIndex());
    }

void CListPage::HandleLongTapEventL(const TPoint& aAt, const TPoint& aScreen)
    {
    TInt i = -1;
    if (!iList->Rect().Contains(aAt) || !iList->View()->XYPosToItemIndex(aAt, i)) return;
    iHeld = ETrue;
    iObs.RowHeld(i, aScreen);
    }
