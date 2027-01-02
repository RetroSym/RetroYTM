#include "queue.h"
#include <utf.h>
#include <e32math.h>
#include "textconv.h"

static void AppendL(RQItemArray& a, const TQItem& it)
{
    User::LeaveIfError(a.Append(it));
}

CQueue* CQueue::NewL() { return new (ELeave) CQueue; }

CQueue::~CQueue()
{
    iItems.Close();
    iOrig.Close();
}

const TQItem* CQueue::Current() const
{
    if (iIndex >= 0 && iIndex < iItems.Count()) return &iItems[iIndex];
    return NULL;
}

TInt CQueue::CycleRepeat()
{
    iRepeat = (iRepeat + 1) % 3;
    return iRepeat;
}

TBool CQueue::HasId(const TDesC& aId) const
{
    for (TInt i = 0; i < iItems.Count(); i++)
        if (iItems[i].iId == aId) return ETrue;
    return EFalse;
}

// Fisher-Yates over aA[aFrom..end)
void CQueue::ShuffleRange(RQItemArray& aA, TInt aFrom)
{
    for (TInt i = aA.Count() - 1; i > aFrom; i--) {
        TInt j = aFrom + (TInt)(Math::Random() % (TUint32)(i - aFrom + 1));
        if (j != i) {
            TQItem t = aA[i];
            aA[i] = aA[j];
            aA[j] = t;
        }
    }
}

TInt CQueue::SetItemsL(const RQItemArray& aItems, TInt aIndex)
{
    RQItemArray fresh;
    CleanupClosePushL(fresh);
    TInt want = -1, n = 0;
    for (TInt i = 0; i < aItems.Count(); i++) {
        if (aItems[i].iId.Length() == 0) continue;
        if (i == aIndex) want = n;
        AppendL(fresh, aItems[i]);
        n++;
    }
    if (n == 0) { CleanupStack::PopAndDestroy(); return -1; }
    if (want < 0) want = (aIndex < 0) ? 0 : (n - 1 < aIndex ? n - 1 : 0);
    iItems.Close();
    iOrig.Close();
    for (TInt i = 0; i < n; i++) AppendL(iItems, fresh[i]);
    CleanupStack::PopAndDestroy();
    if (iShuffle) {
        for (TInt i = 0; i < n; i++) AppendL(iOrig, iItems[i]);
        TQItem cur = iItems[want];
        iItems.Remove(want);
        ShuffleRange(iItems, 0);
        User::LeaveIfError(iItems.Insert(cur, 0));
        want = 0;
    }
    iIndex = want;
    return iIndex;
}

void CQueue::AddNextL(const TQItem& aItem)
{
    if (iItems.Count() == 0) { iItems.Reset(); AppendL(iItems, aItem); iIndex = 0; return; }
    User::LeaveIfError(iItems.Insert(aItem, iIndex + 1));
    if (iShuffle) AppendL(iOrig, aItem);
}

void CQueue::AddLastL(const TQItem& aItem)
{
    AppendL(iItems, aItem);
    if (iShuffle) AppendL(iOrig, aItem);
    if (iIndex < 0) iIndex = 0;
}

void CQueue::SetTailL(const RQItemArray& aItems)
{
    const TQItem* cur = Current();
    TInt keep = iIndex + 1;
    if (keep > iItems.Count()) keep = iItems.Count();
    while (iItems.Count() > keep) iItems.Remove(iItems.Count() - 1);
    for (TInt i = 0; i < aItems.Count(); i++) {
        if (cur && aItems[i].iId == cur->iId) continue;
        AppendL(iItems, aItems[i]);
    }
}

TInt CQueue::AppendNewL(const RQItemArray& aItems)
{
    TInt n = 0;
    for (TInt i = 0; i < aItems.Count(); i++) {
        if (aItems[i].iId.Length() == 0 || HasId(aItems[i].iId)) continue;
        AppendL(iItems, aItems[i]);
        if (iShuffle) AppendL(iOrig, aItems[i]);
        n++;
    }
    return n;
}

TBool CQueue::Remove(TInt aI)
{
    if (aI < 0 || aI >= iItems.Count() || aI == iIndex) return EFalse;
    TBuf<24> id = iItems[aI].iId;
    iItems.Remove(aI);
    if (aI < iIndex) iIndex--;
    if (iShuffle) {
        for (TInt k = 0; k < iOrig.Count(); k++)
            if (iOrig[k].iId == id) { iOrig.Remove(k); break; }
    }
    return ETrue;
}

TBool CQueue::Move(TInt aI, TInt aD)
{
    TInt j = aI + aD;
    if (aI < 0 || aI >= iItems.Count() || j < 0 || j >= iItems.Count()) return EFalse;
    TQItem t = iItems[aI];
    iItems[aI] = iItems[j];
    iItems[j] = t;
    if (iIndex == aI) iIndex = j;
    else if (iIndex == j) iIndex = aI;
    return ETrue;
}

void CQueue::SetShuffleL(TBool aOn)
{
    if (aOn && !iShuffle) {
        iOrig.Close();
        for (TInt i = 0; i < iItems.Count(); i++) AppendL(iOrig, iItems[i]);
        ShuffleRange(iItems, iIndex + 1);
        iShuffle = ETrue;
    } else if (!aOn && iShuffle) {
        TBuf<24> curId;
        if (Current()) curId = Current()->iId;
        RQItemArray q;
        CleanupClosePushL(q);
        for (TInt i = 0; i < iOrig.Count(); i++) AppendL(q, iOrig[i]);
        for (TInt i = 0; i < iItems.Count(); i++) {      // items added while shuffled
            TBool found = EFalse;
            for (TInt k = 0; k < iOrig.Count() && !found; k++)
                found = (iOrig[k].iId == iItems[i].iId);
            if (!found) AppendL(q, iItems[i]);
        }
        iItems.Close();
        for (TInt i = 0; i < q.Count(); i++) AppendL(iItems, q[i]);
        CleanupStack::PopAndDestroy();
        for (TInt i = 0; i < iItems.Count(); i++)
            if (iItems[i].iId == curId) { iIndex = i; break; }
        iOrig.Close();
        iShuffle = EFalse;
    }
}

// ---------------------------------------------------------------- persistence
static void PutField(RBuf8& aOut, const TDesC& aField)
{
    TBuf<256> clean;
    clean.Copy(aField.Left(clean.MaxLength()));
    for (TInt i = 0; i < clean.Length(); i++)
        if (clean[i] == '\t' || clean[i] == '\n' || clean[i] == '\r') clean[i] = ' ';
    HBufC8* u = CnvUtfConverter::ConvertFromUnicodeToUtf8L(clean);
    CleanupStack::PushL(u);
    if (aOut.Length() + u->Length() + 2 > aOut.MaxLength())
        aOut.ReAllocL(aOut.MaxLength() * 2 + u->Length() + 16);
    aOut.Append(*u);
    aOut.Append('\t');
    CleanupStack::PopAndDestroy();
}

void TItemFile::SaveL(RFs& aFs, const TDesC& aPath, const RQItemArray& aItems)
{
    RBuf8 out;
    out.CreateL(4096);
    CleanupClosePushL(out);
    for (TInt i = 0; i < aItems.Count(); i++) {
        const TQItem& it = aItems[i];
        PutField(out, it.iId);
        PutField(out, it.iTitle);
        PutField(out, it.iArtist);
        PutField(out, it.iAlbum);
        TBuf<192> th;
        th.Copy(it.iThumb);
        PutField(out, th);
        TBuf<16> n;
        n.Num(it.iDurSecs);
        PutField(out, n);
        PutField(out, it.iPath);
        n.Num(it.iKind);
        if (out.Length() + 24 > out.MaxLength()) out.ReAllocL(out.MaxLength() * 2);
        TBuf8<16> n8;
        n8.Copy(n);
        out.Append(n8);
        out.Append('\n');
    }
    RFile f;
    User::LeaveIfError(f.Replace(aFs, aPath, EFileWrite));
    CleanupClosePushL(f);
    User::LeaveIfError(f.Write(out));
    CleanupStack::PopAndDestroy(2);
}

static void FieldFromUtf8L(const TDesC8& aIn, TDes& aOut)
{
    HBufC* u = CnvUtfConverter::ConvertToUnicodeFromUtf8L(aIn);
    aOut.Copy(u->Left(aOut.MaxLength()));
    delete u;
}

static TInt NumFrom(const TDesC8& aS)
{
    TLex8 lex(aS);
    TInt v = 0;
    if (lex.Val(v) != KErrNone) v = 0;
    return v;
}

void TItemFile::LoadL(RFs& aFs, const TDesC& aPath, RQItemArray& aOut)
{
    aOut.Reset();
    RFile f;
    if (f.Open(aFs, aPath, EFileRead | EFileShareAny) != KErrNone) return;
    CleanupClosePushL(f);
    TInt size = 0;
    f.Size(size);
    if (size <= 0 || size > 2 * 1024 * 1024) { CleanupStack::PopAndDestroy(); return; }
    HBufC8* buf = HBufC8::NewLC(size);
    TPtr8 p = buf->Des();
    User::LeaveIfError(f.Read(p));
    TInt pos = 0;
    while (pos < buf->Length()) {
        TPtrC8 rest = buf->Mid(pos);
        TInt nl = rest.Locate('\n');
        TPtrC8 line = (nl < 0) ? rest : rest.Left(nl);
        pos += (nl < 0) ? rest.Length() : nl + 1;
        TPtrC8 fld[8];
        TInt nf = 0;
        TPtrC8 r = line;
        while (nf < 8) {
            TInt t = r.Locate('\t');
            if (t < 0) { fld[nf++].Set(r); break; }
            fld[nf++].Set(r.Left(t));
            r.Set(r.Mid(t + 1));
        }
        if (nf < 8 || fld[0].Length() == 0) continue;
        TQItem it;
        FieldFromUtf8L(fld[0], it.iId);
        FieldFromUtf8L(fld[1], it.iTitle);
        FieldFromUtf8L(fld[2], it.iArtist);
        FieldFromUtf8L(fld[3], it.iAlbum);
        it.iThumb.Copy(fld[4].Left(it.iThumb.MaxLength()));
        it.iDurSecs = NumFrom(fld[5]);
        FieldFromUtf8L(fld[6], it.iPath);
        it.iKind = NumFrom(fld[7]);
        User::LeaveIfError(aOut.Append(it));
    }
    CleanupStack::PopAndDestroy(2);
}

// ---------------------------------------------------------------- history
CHistory* CHistory::NewL(RFs& aFs, const TDesC& aPath, TInt aMax)
{
    CHistory* h = new (ELeave) CHistory(aFs, aMax);
    CleanupStack::PushL(h);
    h->iPath.Copy(aPath);
    TRAPD(e, TItemFile::LoadL(aFs, aPath, h->iItems));
    if (e != KErrNone) h->iItems.Reset();
    CleanupStack::Pop();
    return h;
}

CHistory::~CHistory() { iItems.Close(); }

void CHistory::AddL(const TQItem& aItem)
{
    if (aItem.iId.Length() == 0) return;
    for (TInt i = 0; i < iItems.Count(); i++)
        if (iItems[i].iId == aItem.iId) { iItems.Remove(i); break; }
    User::LeaveIfError(iItems.Insert(aItem, 0));
    while (iItems.Count() > iMax) iItems.Remove(iItems.Count() - 1);
    TItemFile::SaveL(iFs, iPath, iItems);
}

void CHistory::ClearL()
{
    iItems.Reset();
    TItemFile::SaveL(iFs, iPath, iItems);
}

// ---------------------------------------------------------------- play counts
CPlayCounts* CPlayCounts::NewL(RFs& aFs, const TDesC& aPath, TInt aMax)
{
    CPlayCounts* c = new (ELeave) CPlayCounts(aFs, aMax);
    CleanupStack::PushL(c);
    c->iPath.Copy(aPath);
    TFileName p(aPath);
    p.Append(_L(".txt"));
    TRAPD(e, TItemFile::LoadL(aFs, p, c->iItems));
    if (e != KErrNone) c->iItems.Reset();
    // the counts: one number per line; a missing one counts 1
    p.Copy(aPath);
    p.Append(_L("_n.txt"));
    RFile f;
    if (f.Open(aFs, p, EFileRead | EFileShareReadersOnly) == KErrNone) {
        TInt size = 0;
        f.Size(size);
        HBufC8* buf = size > 0 && size < 64 * 1024 ? HBufC8::New(size) : NULL;
        if (buf) {
            TPtr8 b = buf->Des();
            if (f.Read(b) == KErrNone) {
                TLex8 lex(b);
                while (!lex.Eos() && c->iCounts.Count() < c->iItems.Count()) {
                    TInt n = 0;
                    lex.SkipSpace();
                    if (lex.Val(n) != KErrNone) break;
                    c->iCounts.Append(n > 0 ? n : 1);
                }
            }
            delete buf;
        }
        f.Close();
    }
    while (c->iCounts.Count() < c->iItems.Count()) c->iCounts.Append(1);
    CleanupStack::Pop(c);
    return c;
}

CPlayCounts::~CPlayCounts() { iItems.Close(); iCounts.Close(); }

TInt CPlayCounts::CountOf(const TDesC& aId) const
{
    for (TInt i = 0; i < iItems.Count(); i++) if (iItems[i].iId == aId) return iCounts[i];
    return 0;
}

void CPlayCounts::AddL(const TQItem& aItem)
{
    if (aItem.iId.Length() == 0) return;
    TInt n = 1;
    for (TInt i = 0; i < iItems.Count(); i++)
        if (iItems[i].iId == aItem.iId) { n = iCounts[i] + 1; iItems.Remove(i); iCounts.Remove(i); break; }
    // before the first with a lower count (a tie: the one played now first)
    TInt at = 0;
    while (at < iCounts.Count() && iCounts[at] > n) at++;
    User::LeaveIfError(iItems.Insert(aItem, at));
    if (iCounts.Insert(n, at) != KErrNone) { iItems.Remove(at); User::Leave(KErrNoMemory); }
    while (iItems.Count() > iMax) { iItems.Remove(iItems.Count() - 1); iCounts.Remove(iCounts.Count() - 1); }
    SaveL();
}

void CPlayCounts::Remove(const TDesC& aId)
{
    for (TInt i = 0; i < iItems.Count(); i++)
        if (iItems[i].iId == aId) { iItems.Remove(i); iCounts.Remove(i); TRAP_IGNORE(SaveL()); return; }
}

void CPlayCounts::ClearL()
{
    iItems.Reset();
    iCounts.Reset();
    SaveL();
}

void CPlayCounts::SaveL()
{
    TFileName p(iPath);
    p.Append(_L(".txt"));
    TItemFile::SaveL(iFs, p, iItems);
    p.Copy(iPath);
    p.Append(_L("_n.txt"));
    RFile f;
    User::LeaveIfError(f.Replace(iFs, p, EFileWrite));
    CleanupClosePushL(f);
    TBuf8<16> line;
    for (TInt i = 0; i < iCounts.Count(); i++) {
        line.Num(iCounts[i]);
        line.Append('\n');
        User::LeaveIfError(f.Write(line));
    }
    CleanupStack::PopAndDestroy(&f);
}

// ---------------------------------------------------------------- bookmarks
CBookmarks* CBookmarks::NewL(RFs& aFs, const TDesC& aPath)
{
    CBookmarks* b = new (ELeave) CBookmarks(aFs);
    CleanupStack::PushL(b);
    b->iPath.Copy(aPath);
    RFile f;
    if (f.Open(aFs, aPath, EFileRead | EFileShareReadersOnly) == KErrNone) {
        TInt size = 0;
        f.Size(size);
        HBufC8* buf = size > 0 && size < 64 * 1024 ? HBufC8::New(size) : NULL;
        if (buf) {
            TPtr8 p = buf->Des();
            if (f.Read(p) == KErrNone) {
                TInt pos = 0;
                while (pos < p.Length()) {
                    TPtrC8 rest = p.Mid(pos);
                    TInt nl = rest.Locate('\n');
                    TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
                    pos += nl < 0 ? rest.Length() : nl + 1;
                    TInt t = line.Locate('\t');
                    if (t <= 0 || t > 24) continue;
                    TMark m;
                    m.iId.Copy(line.Left(t));
                    TLex8 lex(line.Mid(t + 1));
                    if (lex.Val(m.iMs) != KErrNone || m.iMs < 0) continue;
                    b->iMarks.Append(m);
                }
            }
            delete buf;
        }
        f.Close();
    }
    CleanupStack::Pop(b);
    return b;
}

CBookmarks::~CBookmarks() { iMarks.Close(); }

void CBookmarks::ForL(const TDesC& aId, RArray<TInt>& aMs) const
{
    for (TInt i = 0; i < iMarks.Count(); i++)
        if (iMarks[i].iId == aId) {
            TInt at = 0;
            while (at < aMs.Count() && aMs[at] < iMarks[i].iMs) at++;
            aMs.InsertL(iMarks[i].iMs, at);
        }
}

TInt CBookmarks::AddL(const TDesC& aId, TInt aMs)
{
    if (aId.Length() == 0 || aId.Length() > 24) return KErrArgument;
    TInt n = 0, oldest = -1;
    for (TInt i = 0; i < iMarks.Count(); i++)
        if (iMarks[i].iId == aId) {
            if (Abs(iMarks[i].iMs - aMs) < 2000) return KErrAlreadyExists;
            if (oldest < 0) oldest = i;
            n++;
        }
    if (n >= KMaxPerSong && oldest >= 0) iMarks.Remove(oldest);
    TMark m;
    m.iId.Copy(aId);
    m.iMs = Max(0, aMs);
    iMarks.AppendL(m);
    SaveL();
    return KErrNone;
}

void CBookmarks::RemoveL(const TDesC& aId, TInt aMs)
{
    for (TInt i = 0; i < iMarks.Count(); i++)
        if (iMarks[i].iId == aId && iMarks[i].iMs == aMs) { iMarks.Remove(i); SaveL(); return; }
}

void CBookmarks::SaveL()
{
    RFile f;
    User::LeaveIfError(f.Replace(iFs, iPath, EFileWrite));
    CleanupClosePushL(f);
    TBuf8<48> line;
    for (TInt i = 0; i < iMarks.Count(); i++) {
        line.Copy(iMarks[i].iId);
        line.Append('\t');
        line.AppendNum(iMarks[i].iMs);
        line.Append('\n');
        User::LeaveIfError(f.Write(line));
    }
    CleanupStack::PopAndDestroy(&f);
}

// ---------------------------------------------------------------- listening stats
TInt CListenStats::Today()
{
    TTime now;
    now.HomeTime();
    TTime epoch(TDateTime(2000, EJanuary, 0, 0, 0, 0, 0));
    return now.DaysFrom(epoch).Int();
}

CListenStats* CListenStats::NewL(RFs& aFs, const TDesC& aPath)
{
    CListenStats* st = new (ELeave) CListenStats(aFs);
    CleanupStack::PushL(st);
    st->iPath.Copy(aPath);
    RFile f;
    if (f.Open(aFs, aPath, EFileRead | EFileShareReadersOnly) == KErrNone) {
        TInt size = 0;
        f.Size(size);
        HBufC8* buf = size > 0 && size < 256 * 1024 ? HBufC8::New(size) : NULL;
        if (buf) {
            TPtr8 b = buf->Des();
            if (f.Read(b) == KErrNone) {
                TInt pos = 0;
                while (pos < b.Length()) {
                    TPtrC8 rest = b.Mid(pos);
                    TInt nl = rest.Locate('\n');
                    TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
                    pos += nl < 0 ? rest.Length() : nl + 1;
                    if (line.Length() > 2 && line[0] == 'T' && line[1] == '\t') {
                        TLex8 lex(line.Mid(2));
                        lex.Val(st->iTotal);
                        continue;
                    }
                    TInt t1 = line.Locate('\t');
                    if (t1 <= 0) continue;
                    TPtrC8 r = line.Mid(t1 + 1);
                    TInt t2 = r.Locate('\t');
                    if (t2 <= 0) continue;
                    TDay d;
                    TLex8 l1(line.Left(t1)), l2(r.Left(t2));
                    if (l1.Val(d.iDay) != KErrNone || l2.Val(d.iSecs) != KErrNone) continue;
                    tc::ToUtf16(r.Mid(t2 + 1).Left(120), d.iArtist);
                    st->iDays.Append(d);
                }
            }
            delete buf;
        }
        f.Close();
    }
    CleanupStack::Pop(st);
    return st;
}

CListenStats::~CListenStats()
{
    if (iUnsaved || iPendMs >= 1000) TRAP_IGNORE(SaveL());
    iDays.Close();
}

void CListenStats::AddMs(const TDesC& aArtist, TInt aMs)
{
    if (aMs <= 0) return;
    TPtrC a(aArtist.Length() ? aArtist.Left(60) : TPtrC(_L("Unknown artist")));
    if (iPendArtist != a) { iPendMs = 0; iPendArtist.Copy(a); }
    iPendMs += aMs;
    if (iPendMs < 1000) return;
    TInt secs = iPendMs / 1000;
    iPendMs -= secs * 1000;
    iTotal += secs;
    TInt today = Today();
    TInt i = 0;
    for (; i < iDays.Count(); i++) if (iDays[i].iDay == today && iDays[i].iArtist == a) break;
    if (i < iDays.Count()) iDays[i].iSecs += secs;
    else {
        TDay d;
        d.iDay = today; d.iSecs = secs; d.iArtist.Copy(a);
        if (iDays.Append(d) != KErrNone) return;
    }
    iUnsaved += secs;
    if (iUnsaved >= 60) TRAP_IGNORE(SaveL());
}

void CListenStats::SaveL()
{
    TInt keep = Today() - 35;
    for (TInt i = iDays.Count() - 1; i >= 0; i--) if (iDays[i].iDay < keep) iDays.Remove(i);
    RFile f;
    User::LeaveIfError(f.Replace(iFs, iPath, EFileWrite));
    CleanupClosePushL(f);
    TBuf8<200> line;
    line.Format(_L8("T\t%d\n"), iTotal);
    User::LeaveIfError(f.Write(line));
    for (TInt i = 0; i < iDays.Count(); i++) {
        line.Format(_L8("%d\t%d\t"), iDays[i].iDay, iDays[i].iSecs);
        yt::Str a = tc::ToUtf8(iDays[i].iArtist);
        if (a.size() > 150) a = a.substr(0, 150);
        line.Append(TPtrC8((const TUint8*)a.data(), (TInt)a.size()));
        line.Append('\n');
        User::LeaveIfError(f.Write(line));
    }
    CleanupStack::PopAndDestroy(&f);
    iUnsaved = 0;
}

TInt CListenStats::SecsIn(TInt aFrom, TInt aTo) const
{
    TInt s = 0;
    for (TInt i = 0; i < iDays.Count(); i++) if (iDays[i].iDay >= aFrom && iDays[i].iDay <= aTo) s += iDays[i].iSecs;
    return s;
}

static void HoursText(TInt aSecs, TDes& aOut)
{
    TInt m = aSecs / 60;
    if (m < 60) aOut.Format(_L("%d min"), m);
    else aOut.Format(_L("%d h %d min"), m / 60, m % 60);
}

void CListenStats::ReportL(TDes& aOut)
{
    TInt today = Today();
    TBuf<32> t;
    aOut.Zero();
    HoursText(SecsIn(today - 6, today), t);
    aOut.Append(_L("Last 7 days: "));
    aOut.Append(t);
    aOut.Append('\n');
    HoursText(SecsIn(today - 13, today - 7), t);
    aOut.Append(_L("The 7 days before: "));
    aOut.Append(t);
    aOut.Append('\n');
    HoursText(SecsIn(today, today), t);
    aOut.Append(_L("Today: "));
    aOut.Append(t);
    aOut.Append('\n');
    HoursText(iTotal, t);
    aOut.Append(_L("Since the count began: "));
    aOut.Append(t);
    aOut.Append('\n');
    // top artists of the last 7 days
    RArray<TDay> sums;         // one per artist, its total in iSecs
    CleanupClosePushL(sums);
    for (TInt i = 0; i < iDays.Count(); i++) {
        if (iDays[i].iDay < today - 6) continue;
        TInt k = 0;
        for (; k < sums.Count(); k++) if (sums[k].iArtist == iDays[i].iArtist) break;
        if (k < sums.Count()) sums[k].iSecs += iDays[i].iSecs;
        else sums.AppendL(iDays[i]);
    }
    if (sums.Count()) aOut.Append(_L("Top artists, last 7 days:\n"));
    for (TInt r = 0; r < 5 && sums.Count(); r++) {
        TInt best = 0;
        for (TInt k = 1; k < sums.Count(); k++) if (sums[k].iSecs > sums[best].iSecs) best = k;
        HoursText(sums[best].iSecs, t);
        if (aOut.Length() + sums[best].iArtist.Length() + t.Length() + 8 > aOut.MaxLength()) break;
        aOut.AppendFormat(_L("%d. "), r + 1);
        aOut.Append(sums[best].iArtist);
        aOut.Append(_L(": "));
        aOut.Append(t);
        aOut.Append('\n');
        sums.Remove(best);
    }
    CleanupStack::PopAndDestroy(&sums);
}
