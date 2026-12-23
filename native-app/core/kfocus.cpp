// kfocus.cpp: see kfocus.h
#include "kfocus.h"

namespace yt {

static int Abs(int a) { return a < 0 ? -a : a; }

// the box in the arrow's own axis ("major") and across it ("minor"), so that one
// routine serves all four arrows: everything is turned so that the arrow points down
static void Turn(const FRect& r, int aDir, int& m1, int& m2, int& n1, int& n2)
    {
    switch (aDir)
        {
    case KFocusDown:  m1 = r.y1;  m2 = r.y2;  n1 = r.x1; n2 = r.x2; break;
    case KFocusUp:    m1 = -r.y2; m2 = -r.y1; n1 = r.x1; n2 = r.x2; break;
    case KFocusRight: m1 = r.x1;  m2 = r.x2;  n1 = r.y1; n2 = r.y2; break;
    default:          m1 = -r.x2; m2 = -r.x1; n1 = r.y1; n2 = r.y2; break;   // left
        }
    }

int FocusPick(const FRect& aCur, const FRect* aBoxes, int aN, int aDir)
    {
    int c1, c2, cn1, cn2;
    Turn(aCur, aDir, c1, c2, cn1, cn2);
    int bestBeam = -1, bestOut = -1;
    long beamMajor = 0, beamMinor = 0, outScore = 0, outFar = 0;
    for (int i = 0; i < aN; i++)
        {
        const FRect& b = aBoxes[i];
        if (b.x1 == aCur.x1 && b.y1 == aCur.y1 && b.x2 == aCur.x2 && b.y2 == aCur.y2) continue;
        if (b.x2 <= b.x1 || b.y2 <= b.y1) continue;
        int m1, m2, n1, n2;
        Turn(b, aDir, m1, m2, n1, n2);
        // further along the arrow: its centre past ours and its far edge past ours
        if (m1 + m2 <= c1 + c2 || m2 <= c2) continue;
        if (m1 < c1) continue;                      // starts before us: a box that holds us
        long major = m1 >= c2 ? m1 - c2 : 0;        // the gap between the two boxes
        bool beam = n1 < cn2 && n2 > cn1;           // in line with us across the arrow
        if (beam)
            {
            long minor = Abs(n1 - cn1);             // line up the leading edges (lists, card rows)
            if (bestBeam < 0 || major < beamMajor || (major == beamMajor && minor < beamMinor))
                { bestBeam = i; beamMajor = major; beamMinor = minor; }
            }
        else
            {
            long gap = n1 >= cn2 ? n1 - cn2 : cn1 - n2;
            long score = 13 * major * major + gap * gap;
            if (bestOut < 0 || score < outScore) { bestOut = i; outScore = score; outFar = m2 - c2; }
            }
        }
    // in line wins: always sideways (a row of cards or buttons), and up or down unless
    // the other box ends before the one in line even starts
    if (bestBeam >= 0 && (bestOut < 0 || aDir == KFocusLeft || aDir == KFocusRight || beamMajor < outFar))
        return bestBeam;
    return bestOut >= 0 ? bestOut : bestBeam;
    }

int FocusFirst(const FRect* aBoxes, int aN)
    {
    int best = -1;
    for (int i = 0; i < aN; i++)
        {
        const FRect& b = aBoxes[i];
        if (b.x2 <= b.x1 || b.y2 <= b.y1) continue;
        if (best < 0 || b.y1 < aBoxes[best].y1 || (b.y1 == aBoxes[best].y1 && b.x1 < aBoxes[best].x1)) best = i;
        }
    return best;
    }

}
