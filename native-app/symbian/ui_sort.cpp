// ui_sort: the order of a list of songs, the same in both interfaces
#include "ui_sort.h"
#include "ui_keys.h"

static const TDesC& ArtistOf(const CUiItem* aIt)
    {
    return aIt->iArtist->Length() ? *aIt->iArtist : *aIt->iSub;
    }

static TInt SortCmp(TInt aSort, const CUiItem* a, const CUiItem* b)
    {
    switch (aSort)
        {
        case ESortTitle: return a->iTitle->CompareF(*b->iTitle);
        case ESortArtist: return ArtistOf(a).CompareF(ArtistOf(b));
        case ESortAlbum:
            {
            // songs without an album go last
            TBool ea = a->iAlbum->Length() == 0, eb = b->iAlbum->Length() == 0;
            if (ea != eb) return ea ? 1 : -1;
            return a->iAlbum->CompareF(*b->iAlbum);
            }
        case ESortQuality:                  // best first; equal quality: A to Z
            if (a->iQuality != b->iQuality) return a->iQuality > b->iQuality ? -1 : 1;
            return a->iTitle->CompareF(*b->iTitle);
        default: return a->iDurSecs - b->iDurSecs;
        }
    }

// rows that are not songs (a "Hi-Res only" row on top of a list) stay first, in their order
static void RowsFirstL(const RPointerArray<CUiItem>& aSrc, RArray<TInt>& aOrder)
    {
    TInt n = aOrder.Count(), rows = 0;
    for (TInt k = 0; k < n; k++) if (!aSrc[aOrder[k]]->IsTrack()) rows++;
    if (rows == 0 || rows == n) return;
    RArray<TInt> out;
    CleanupClosePushL(out);
    out.ReserveL(n);
    for (TInt k = 0; k < n; k++) if (!aSrc[aOrder[k]]->IsTrack()) out.AppendL(aOrder[k]);
    for (TInt k = 0; k < n; k++) if (aSrc[aOrder[k]]->IsTrack()) out.AppendL(aOrder[k]);
    for (TInt k = 0; k < n; k++) aOrder[k] = out[k];
    CleanupStack::PopAndDestroy(&out);
    }

static void SortOrderL(const RPointerArray<CUiItem>& aSrc, TInt aSort, TBool aOldestFirst, RArray<TInt>& aOrder);

void UiSortOrderL(const RPointerArray<CUiItem>& aSrc, TInt aSort, TBool aOldestFirst, RArray<TInt>& aOrder)
    {
    SortOrderL(aSrc, aSort, aOldestFirst, aOrder);
    RowsFirstL(aSrc, aOrder);
    }

// a stable merge sort (insertion sort on runs of 8, then merges)
static void SortOrderL(const RPointerArray<CUiItem>& aSrc, TInt aSort, TBool aOldestFirst, RArray<TInt>& aOrder)
    {
    TInt n = aSrc.Count();
    aOrder.Reset();
    aOrder.ReserveL(n);
    TBool reverse = (aSort == ESortRecent && aOldestFirst) || (aSort == ESortOldest && !aOldestFirst);
    for (TInt k = 0; k < n; k++) aOrder.AppendL(reverse ? n - 1 - k : k);
    if (aSort == ESortRecent || aSort == ESortOldest || n < 2) return;
    TInt* a = &aOrder[0];
    TInt* tmp = (TInt*)User::AllocL(n * sizeof(TInt));
    const TInt KRun = 8;
    for (TInt r = 0; r < n; r += KRun)
        {
        TInt e = Min(n, r + KRun);
        for (TInt i = r + 1; i < e; i++)
            {
            TInt v = a[i], j = i;
            while (j > r && SortCmp(aSort, aSrc[a[j - 1]], aSrc[v]) > 0) { a[j] = a[j - 1]; j--; }
            a[j] = v;
            }
        }
    TInt* src = a;
    TInt* dst = tmp;
    for (TInt w = KRun; w < n; w *= 2)
        {
        for (TInt lo = 0; lo < n; lo += 2 * w)
            {
            TInt mid = Min(n, lo + w), hi = Min(n, lo + 2 * w);
            TInt i = lo, j = mid, k = lo;
            // already in order: copy (early exit for sorted input)
            if (mid < hi && SortCmp(aSort, aSrc[src[mid - 1]], aSrc[src[mid]]) <= 0)
                {
                Mem::Copy(dst + lo, src + lo, (hi - lo) * sizeof(TInt));
                continue;
                }
            while (i < mid && j < hi)
                dst[k++] = SortCmp(aSort, aSrc[src[j]], aSrc[src[i]]) < 0 ? src[j++] : src[i++];
            while (i < mid) dst[k++] = src[i++];
            while (j < hi) dst[k++] = src[j++];
            }
        TInt* t = src; src = dst; dst = t;
        }
    if (src != a) Mem::Copy(a, src, n * sizeof(TInt));
    User::Free(tmp);
    }
