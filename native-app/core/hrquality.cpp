// hrquality.cpp: see hrquality.h.
#include "hrquality.h"
#include <stdio.h>

namespace yt {
namespace hr {

const char* CodecName(int aCodec)
{
    switch (aCodec) {
    case CodecFlac: return "FLAC";
    case CodecAlac: return "ALAC";
    case CodecWav: return "WAV";
    case CodecAac: return "AAC";
    case CodecMp3: return "MP3";
    case CodecOpus: return "Opus";
    case CodecVorbis: return "Vorbis";
    default: return "Unknown";
    }
}

bool CodecLossless(int aCodec)
{
    return aCodec == CodecFlac || aCodec == CodecAlac || aCodec == CodecWav;
}

bool IsLossless(const AudioFormat& f) { return CodecLossless(f.codec) && !f.lossyLook; }

bool IsHiRes(const AudioFormat& f)
{
    if (!IsLossless(f) || f.upsampled) return false;
    return f.bits >= 24 || f.rate > 48000;
}

Str RateLabel(unsigned aRate)
{
    char b[24];
    unsigned khz = aRate / 1000, frac = (aRate % 1000) / 100;
    if (frac) sprintf(b, "%u.%u kHz", khz, frac);
    else sprintf(b, "%u kHz", khz);
    return Str(b);
}

static const char kDot[] = " \xC2\xB7 ";   // " · "

Str FormatLabel(const AudioFormat& f)
{
    Str s(CodecName(f.codec));
    char b[32];
    if (IsLossless(f)) {
        if (f.bits && f.rate) {
            sprintf(b, "%u-bit / ", f.bits);
            s += kDot; s += b; s += RateLabel(f.rate);
        } else if (f.bits) {
            sprintf(b, "%u-bit", f.bits);
            s += kDot; s += b;
        } else if (f.rate) {
            s += kDot; s += RateLabel(f.rate);
        }
        return s;
    }
    if (f.kbps) {
        sprintf(b, "%u kbps", f.kbps);
        s += kDot; s += b;
    }
    return s;
}

const char* TierName(int aTier)
{
    switch (aTier) {
    case TierMedium: return "Medium";
    case TierLow: return "Low";
    default: return "Highest";
    }
}

Str TierWanted(int aTier)
{
    switch (aTier) {
    case TierMedium: return Str("24-bit / 96 kHz");
    case TierLow: return Str("24-bit / 48 kHz");
    default: return Str("24-bit / 192 kHz");
    }
}

// Rank of an offer for a preference: higher is better. Lossless always beats lossy, so a lossy
// offer is only picked when nothing lossless is there (the resolver never calls that Hi-Res).
long FormatRank(const AudioFormat& f, int aTier)
{
    long r;
    if (!IsLossless(f)) return (long)(f.kbps > 0 ? f.kbps : 1);           // 1 .. ~1000
    unsigned rate = f.rate ? f.rate : 44100;                            // unknown rate: assume CD
    unsigned bits = f.bits ? f.bits : 16;
    bool deep = bits >= 24;
    const long kLossless = 1000000L;
    switch (aTier) {
    case TierLow:
        // 24-bit at <= 48 kHz first (48 before 44.1), then 16-bit at <= 48 kHz, then the
        // higher rates (lowest first: least bandwidth), then anything else lossless.
        if (deep && rate <= 48000) r = 40000 + rate / 10;
        else if (!deep && rate <= 48000) r = 30000 + rate / 10;
        else if (deep) r = 20000 - rate / 100;
        else r = 10000 - rate / 100;
        break;
    case TierMedium:
        // 24-bit closest to 96 kHz without going over (96, 88.2, 48, 44.1), then 24-bit above
        // 96 kHz (176.4 before 192), then 16-bit.
        if (deep && rate <= 96000) r = 40000 + rate / 10;
        else if (deep) r = 30000 - rate / 100;
        else r = 20000 + rate / 10;
        break;
    default:
        // Highest: most bits, then the highest rate up to 192 kHz (rates above that sort
        // below 192 kHz, the 808 gains nothing from them).
        {
            unsigned eff = rate > 192000 ? 192000 - (rate - 192000) / 100 : rate;
            r = (deep ? 40000 : 20000) + (long)(eff / 10);
            if (bits > 24) r += 5;
        }
        break;
    }
    if (f.verified) r += 1;     // ties: the one whose header was read
    return kLossless + r;
}

int PickFormat(const Vec<AudioFormat>& aOffers, int aTier, unsigned aMaxKbps)
{
    int best = -1;
    long bestRank = -1;
    bool anyUnderCap = false;
    if (aMaxKbps) {
        for (size_t i = 0; i < aOffers.size(); i++)
            if (aOffers[i].kbps == 0 || aOffers[i].kbps <= aMaxKbps) anyUnderCap = true;
    }
    for (size_t i = 0; i < aOffers.size(); i++) {
        const AudioFormat& f = aOffers[i];
        if (aMaxKbps && anyUnderCap && f.kbps > aMaxKbps) continue;
        long r = FormatRank(f, aTier);
        if (r > bestRank) { bestRank = r; best = (int)i; }
    }
    return best;
}

unsigned OutputRate(unsigned aSrcRate, const DeviceCaps& aCaps)
{
    static const unsigned kRates[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
    unsigned maxRate = aCaps.maxRate ? aCaps.maxRate : 48000;
    for (size_t i = 0; i < sizeof(kRates) / sizeof(kRates[0]); i++)
        if (kRates[i] == aSrcRate && aSrcRate <= maxRate) return aSrcRate;
    if (aSrcRate > maxRate) {
        if (aSrcRate % 48000 == 0 && 48000 <= maxRate) return 48000;
        if (aSrcRate % 44100 == 0 && 44100 <= maxRate) return 44100;
        return maxRate >= 48000 ? 48000 : maxRate;
    }
    return aSrcRate < 44100 ? 44100 : (maxRate >= 48000 ? 48000 : 44100);
}

AudioFormat DeviceOutput(const AudioFormat& aSrc, const DeviceCaps& aCaps)
{
    AudioFormat o;
    o.codec = CodecWav;          // PCM to the phone's audio server
    o.channels = aSrc.channels;
    unsigned maxBits = aCaps.maxBits ? aCaps.maxBits : 16;
    unsigned srcBits = aSrc.bits ? aSrc.bits : 16;
    o.bits = srcBits < maxBits ? srcBits : maxBits;
    o.rate = OutputRate(aSrc.rate ? aSrc.rate : 44100, aCaps);
    o.verified = aSrc.verified;
    return o;
}

bool OutputConverts(const AudioFormat& aSrc, const DeviceCaps& aCaps)
{
    AudioFormat o = DeviceOutput(aSrc, aCaps);
    unsigned srcBits = aSrc.bits ? aSrc.bits : 16;
    unsigned srcRate = aSrc.rate ? aSrc.rate : 44100;
    return o.bits != srcBits || o.rate != srcRate;
}

}  // namespace hr
}  // namespace yt
