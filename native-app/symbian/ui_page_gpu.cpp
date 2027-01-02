// ui_page_gpu: a CUiPage as rows for the graphics-chip screens (MGpuPage, gpu_if.h). The page keeps
// building its blocks as before; what the chip's screens draw themselves (headers, sort pills) is left out.
#include <badesca.h>
#include "ui_page.h"
#include "ui_view.h"
#include "ui_log.h"

// the words for the order in the line under the title
static const TDesC& OrderText(TInt aSort, TBool aLiked)
    {
    _LIT(KNew, "newest first"); _LIT(KOld, "oldest first"); _LIT(KAz, "A to Z"); _LIT(KArtist, "by artist");
    _LIT(KAlbum, "by album"); _LIT(KTime, "by length"); _LIT(KQuality, "best quality first");
    switch (aSort)
        {
        case ESortRecent: return aLiked ? KNew() : KNullDesC();
        case ESortOldest: return aLiked ? KOld() : KNullDesC();
        case ESortTitle: return KAz;
        case ESortArtist: return KArtist;
        case ESortAlbum: return KAlbum;
        case ESortQuality: return KQuality;
        default: return KTime;
        }
    }

static void CountText(TInt aN, const TDesC& aOne, const TDesC& aMany, TDes& aOut)
    {
    aOut.Num(aN);
    aOut.Append(' ');
    aOut.Append(aN == 1 ? aOne : aMany);
    }

// after every build: which blocks are rows, and the line under the title
void CUiPage::GpuBuilt()
    {
    iGpuGen++;
    iGpuMap.Reset();
    iGpuFlags = 0;
    iGpuArtist.Set(KNullDesC);
    for (TInt i = 0; i < iBlocks.Count(); i++)
        {
        TInt k = iBlocks[i].iKind;
        if (k == EBListHead || k == EBHeader || k == EBActions || k == EBGap || (k == EBChips && iSortChips)) continue;
        if (iGpuMap.Append(i) != KErrNone) break;
        }
    const RPointerArray<CUiItem>* t = Tracks();
    TInt n = t ? t->Count() : 0;
    TBool pivot = iKey >= KListKeyPivot;
    if (NoDownload()) iGpuFlags |= EGfNoDl;
    if (iType == EPageSearch) iGpuFlags |= EGfQuery;
    if (iType == EPageDetail || (iType == EPageList && n && !pivot && iKey != KListKeyLocalFind && iKey != KListKeyVideos)) iGpuFlags |= EGfHead;
    if (n && (iType == EPageDetail || iType == EPageList)) iGpuFlags |= EGfShuffle;
    if (iSortable && iSort >= ESortTitle && iSort <= ESortAlbum) iGpuFlags |= EGfLetters;
    if (iSortable) iGpuFlags |= EGfSort;
    if (iType == EPageDetail && iItem)
        {
        if (iItem->iKind == EKindArtist) iGpuFlags |= EGfRound;
        if (iItem->iKind == EKindAlbum) iGpuFlags |= EGfNumbers;
        if (iItem->iArtist) iGpuArtist.Set(*iItem->iArtist);
        }
    else if ((iGpuFlags & EGfHead) && iTitle)
        {
        // one album or one artist: say so
        TBool art = ETrue, alb = (*t)[0]->iAlbum->Length() > 0;
        for (TInt i = 1; i < n && (art || alb); i++)
            {
            if (art && (*t)[i]->iArtist->CompareF(*(*t)[0]->iArtist)) art = EFalse;
            if (alb && (*t)[i]->iAlbum->CompareF(*(*t)[0]->iAlbum)) alb = EFalse;
            }
        if (alb && (*t)[0]->iAlbum->CompareF(*iTitle) == 0) iGpuFlags |= EGfNumbers;
        if (art && (*t)[0]->iArtist->CompareF(*iTitle) == 0) iGpuFlags |= EGfRound;
        else if (art) iGpuArtist.Set(*(*t)[0]->iArtist);
        }
    if (iKey == KListKeyPivot + EPvHires) iGpuFlags |= EGfHires;
    GpuLine();
    iView.GpuRefresh();
    }

void CUiPage::GpuLine()
    {
    TBuf<100>& l = iGpuLine;
    l.Zero();
    const RPointerArray<CUiItem>* t = Tracks();
    TInt n = t ? t->Count() : 0;
    if (iType == EPageSearch) { l.Copy(Query().Left(l.MaxLength())); return; }
    if (iType == EPageSettings) { if (iSub) l.Copy(iSub->Left(l.MaxLength())); return; }
    if (iSelect)
        {
        l.Copy(_L("Tap songs to choose them"));
        return;
        }
    if (iType == EPageDetail)
        {
        if (iItem && iItem->iSub) l.Copy(iItem->iSub->Left(70));
        if (!l.Length() && n) CountText(n, _L("song"), _L("songs"), l);
        }
    else if (iType == EPageList && n)
        {
        if (iKey == KListKeyVideos) CountText(n, _L("video"), _L("videos"), l);
        else
            {
            TInt v = 0;                         // Downloads: videos among them
            for (TInt i = 0; i < n; i++) if ((*t)[i]->iId->Left(3) == _L8("vd:")) v++;
            CountText(n - v, _L("song"), _L("songs"), l);
            if (v) l.AppendFormat(v == 1 ? _L(", %d video") : _L(", %d videos"), v);
            }
        if (iGpuFlags & EGfHead)
            {
            TInt sum = 0;
            for (TInt i = 0; i < n && sum >= 0; i++) sum = (*t)[i]->iDurSecs > 0 ? sum + (*t)[i]->iDurSecs : -1;
            if (sum >= 5400) l.AppendFormat(_L(" \x00B7 %d h %d min"), sum / 3600, sum / 60 % 60);
            else if (sum > 0) l.AppendFormat(_L(" \x00B7 %d min"), Max(1, (sum + 30) / 60));
            }
        }
    else if (iKey >= KListKeyPivot && iOwn.Count())
        switch (iKey == KListKeyPivot + EPvHires ? iView.HiresPivot() : iKey - KListKeyPivot)
            {
            case EPvAlbums: CountText(iOwn.Count(), _L("album"), _L("albums"), l); break;
            case EPvArtists: CountText(iOwn.Count(), _L("artist"), _L("artists"), l); break;
            case EPvFolders: CountText(iOwn.Count(), _L("folder"), _L("folders"), l); break;
            case EPvLangs: CountText(iOwn.Count(), _L("language"), _L("languages"), l); break;
            default: break;
            }
    if (iSortable)
        {
        const TDesC& o = OrderText(iSort, LikedPage());
        if (o.Length() && l.Length() + o.Length() + 4 < l.MaxLength()) { if (l.Length()) l.Append(_L(" \x00B7 ")); l.Append(o); }
        }
    }

void CUiPage::GpuHead(TGpuHead& aOut)
    {
    aOut.iFlags = iGpuFlags | (iSelect ? EGfSelect : 0);
    aOut.iTitle.Set(Title());
    if (iType == EPageSearch && iView.Model().Setting(ESetOfflineMode)) aOut.iTitle.Set(_L("Search this phone"));
    if (iSelect)
        {
        iGpuSel.Format(_L("%d chosen"), iSelN);
        aOut.iTitle.Set(iGpuSel);
        }
    aOut.iKind = iView.HiresKind();
    aOut.iArtist.Set(iGpuArtist);
    aOut.iLine.Set(iGpuLine);
    aOut.iCover.Set(KNullDesC8);
    if (iType == EPageDetail && iItem) aOut.iCover.Set(*iItem->iThumb);
    else if (iGpuFlags & EGfHead)
        {
        _LIT8(KHeart, "ico:7"); _LIT8(KClock, "ico:8");
        if (iKey == KListKeyLiked) aOut.iCover.Set(KHeart);
        else if (iKey == KListKeyHistory) aOut.iCover.Set(KClock);
        else if (iOwn.Count()) aOut.iCover.Set(*iOwn[0]->iThumb);
        }
    }

// the short value of a setting ("On" of "On: related songs after the queue"); a longer text stays whole
static TPtrC ValueOf(const TDesC& aText)
    {
    TInt c = aText.Locate(':'), b = aText.Find(_L(" (")), e = aText.Length();
    if (c > 0) e = Min(e, c);
    if (b > 0) e = Min(e, b);
    return e <= 22 ? aText.Left(e) : TPtrC(aText);
    }

void CUiPage::GpuRow(TInt aRow, TGpuRow& aOut)
    {
    Mem::FillZ(&aOut, sizeof(aOut));
    aOut.iText.Set(KNullDesC);
    aOut.iText2.Set(KNullDesC);
    aOut.iSel = -1;
    aOut.iKind = EGrSkel;
    if (aRow < 0 || aRow >= iGpuMap.Count()) return;
    const TUiBlock& b = iBlocks[iGpuMap[aRow]];
    aOut.iItem = b.iItem;
    aOut.iItem2 = b.iItem2;
    aOut.iList = b.iList;
    aOut.iIcon = b.iIcon;
    if (b.iText) aOut.iText.Set(*b.iText);
    if (b.iText2) aOut.iText2.Set(*b.iText2);
    switch (b.iKind)
        {
        case EBTitle: aOut.iKind = EGrTitle; aOut.iMore = b.iShelf != NULL; break;
        case EBStrap: aOut.iKind = EGrStrap; break;
        case EBText: aOut.iKind = EGrText; break;
        case EBError: aOut.iKind = EGrError; break;
        case EBItem:
            if (!b.iItem->iId->Length() && !b.iItem->IsTrack()) { aOut.iKind = EGrTitle; aOut.iText.Set(*b.iItem->iTitle); break; }
            aOut.iKind = EGrItem;
            if (iSelect && b.iAct == 1 && b.iArg < iSel.Count()) aOut.iSel = iSel[b.iArg];
            break;
        case EBRow: aOut.iKind = EGrCards; break;
        case EBChips: aOut.iKind = EGrChips; break;
        case EBLib:
            aOut.iKind = b.iAct == EActSetting ? EGrSet : EGrLib;
            if (aOut.iKind == EGrSet) aOut.iText2.Set(ValueOf(aOut.iText2));
            break;
        case EBMoods: aOut.iKind = EGrMoods; break;
        case EBRecent: aOut.iKind = EGrRecent; break;
        case EBMore: aOut.iKind = EGrMore; aOut.iMore = iFeed >= 0 && iView.Model().MoreBusy(iFeed); break;
        default: break;
        }
    }

TInt CUiPage::GpuChips(TInt& aOn)
    {
    aOn = ChipOn();
    return ChipCount();
    }

const TDesC& CUiPage::GpuChip(TInt aI) { return ChipName(aI); }

void CUiPage::GpuSortL()
    {
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
    CleanupStack::PushL(o);
    TBool pivot = iKey >= KListKeyPivot;
    for (TInt i = pivot ? ESortTitle : ESortRecent; i < ESortCount; i++) o->AppendL(SortName(i));
    TInt k = iView.HostChoose(_L("Order"), *o);
    CleanupStack::PopAndDestroy(o);
    if (k < 0) return;
    TUiAction a;
    a.iType = EActSort;
    a.iArg = k + (pivot ? ESortTitle : ESortRecent);
    HandleAction(a);
    }

void CUiPage::GpuAct(TInt aAct, TInt aRow, TInt aSub)
    {
    TUiAction a;
    switch (aAct)
        {
    case EGaSort: TRAP_IGNORE(GpuSortL()); return;
    case EGaHires: iView.SetHiresKind(aRow); return;
    case EGaQuery: a.iType = EActQuery; iView.DoAction(a); return;
    case EGaShuffle: case EGaPlay: a.iType = EActPlayAll; a.iArg = aAct == EGaShuffle; HandleAction(a); return;
    case EGaSelAll: a.iType = EActSelect; a.iArg = 1; HandleAction(a); return;
    case EGaBulk: a.iType = EActBulk; a.iArg = aRow; HandleAction(a); return;
    default: break;
        }
    if (aRow < 0 || aRow >= iGpuMap.Count()) return;
    const TUiBlock& b = iBlocks[iGpuMap[aRow]];
    a.iArg = b.iArg;
    switch (b.iKind)
        {
        case EBTitle: if (!b.iShelf) return; a.iType = EActShelfMore; a.iShelf = b.iShelf; break;
        case EBError: a.iType = EActRetry; break;
        case EBItem:
            if (iSelect && b.iAct == 1) { if (aAct == EGaMenu) return; a.iType = EActSelRow; break; }
            a.iType = aAct == EGaMenu ? EActItemMenu : EActOpen;
            a.iItem = b.iItem; a.iList = b.iList; a.iArg = b.iIndex;
            break;
        case EBRow:
            if (aSub < 0 || aSub >= b.iList->Count()) return;
            a.iType = aAct == EGaMenu ? EActItemMenu : EActOpen;
            a.iItem = (*b.iList)[aSub]; a.iList = b.iList; a.iArg = aSub;
            break;
        case EBChips: a.iType = iHomeChips ? EActChip : EActFilter; a.iArg = aSub; break;
        case EBLib: a.iType = b.iAct; break;
        case EBMoods: a.iType = EActOpen; a.iItem = aSub ? b.iItem2 : b.iItem; if (!a.iItem) return; break;
        case EBRecent: a.iType = EActRecent; break;
        case EBMore: a.iType = EActMore; break;
        default: return;
        }
    if (aAct == EGaMenu && a.iType != EActItemMenu) return;
    if (a.iType == EActItemMenu && !a.iItem->iId->Length()) return;
    if (!HandleAction(a)) iView.DoAction(a);
    }

TBool CUiPage::SelectItem(const CUiItem* aItem, TBool aDo)
    {
    if (!iSortable || iSelect) return EFalse;
    for (TInt k = 0; k < iSorted.Count(); k++)
        if (*iSorted[k]->iId == *aItem->iId)
            {
            if (aDo) { TInt src = iOrder[k]; SetSelect(ETrue); ToggleRow(src); }
            return ETrue;
            }
    return EFalse;
    }
