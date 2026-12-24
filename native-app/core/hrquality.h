// hrquality.h: Hi-Res Streaming Mode, audio formats, the three quality preferences and the labels
// shown on Now Playing. Portable C++98 (no Symbian headers), host tested in tests/test_hrquality.cpp.
//
// Rules this file keeps:
// - A preference (Highest / Medium / Low) only orders what a provider really offers; it never asks
//   for a format that is not there, and nothing here converts audio.
// - "Hi-Res" means lossless AND (24-bit or more, or a rate above 48 kHz), from the stream's own
//   header (verified) or, before the probe, from the provider's word (claimed). The UI says which.
// - The phone's output path is reported separately (DeviceOutput): the 808 DevSound takes 16-bit
//   PCM at 48 kHz at most, so a 24-bit / 96 kHz stream is played as 16-bit / 48 kHz after the
//   resampler and TPDF dither. The label never claims more than that for the output.
#ifndef YT_HRQUALITY_H
#define YT_HRQUALITY_H
#include "ytstr.h"

namespace yt {
namespace hr {

enum Codec { CodecUnknown = 0, CodecFlac, CodecAlac, CodecWav, CodecAac, CodecMp3, CodecOpus, CodecVorbis };
enum Tier { TierHighest = 0, TierMedium = 1, TierLow = 2 };

struct AudioFormat {
    int codec;              // Codec
    unsigned bits;          // 0 = unknown (lossy codecs have none)
    unsigned rate;          // Hz, 0 = unknown
    unsigned channels;      // 0 = unknown
    unsigned kbps;          // average bitrate, 0 = unknown
    bool verified;          // read from the stream's own header, not only the provider's listing
    int index;              // the provider's own index for this offer (file, variant), -1 = none
    bool lossyLook;         // lossless container, but the analyser found a lossy file's band limit
    bool upsampled;         // the analyser found nothing above the original rate's band: not Hi-Res
    unsigned long long bytes;   // file size from the provider's listing, 0 = unknown
    AudioFormat() : codec(CodecUnknown), bits(0), rate(0), channels(0), kbps(0), verified(false), index(-1),
                    lossyLook(false), upsampled(false), bytes(0) {}
};

const char* CodecName(int aCodec);          // "FLAC", "AAC", ...
bool CodecLossless(int aCodec);
bool IsLossless(const AudioFormat& f);     // lossless codec and not lossyLook
bool IsHiRes(const AudioFormat& f);         // lossless, not upsampled, and (bits >= 24 or rate > 48000)

// "FLAC · 24-bit / 96 kHz", "FLAC · 16-bit / 44.1 kHz", "AAC · 256 kbps", "FLAC" (nothing known).
// UTF-8 (the dot is U+00B7).
Str FormatLabel(const AudioFormat& f);
Str RateLabel(unsigned aRate);              // "44.1 kHz", "192 kHz"

// Index into aOffers of the best offer for the preference, or -1 when aOffers is empty.
// aMaxKbps > 0 drops offers above that bitrate when a lower one exists (a slow network);
// offers with an unknown bitrate are kept.
int PickFormat(const Vec<AudioFormat>& aOffers, int aTier, unsigned aMaxKbps);
// The order PickFormat uses: higher is better for aTier (lossless above lossy).
long FormatRank(const AudioFormat& f, int aTier);

// What the preference asked for, for the "you asked for X, got Y" line: "24-bit / 192 kHz".
Str TierWanted(int aTier);
const char* TierName(int aTier);            // "Highest", "Medium", "Low"

// The phone's output path.
struct DeviceCaps {
    unsigned maxBits;       // 16 on the 808 (S60 3.2 DevSound: EMMFSoundEncoding16BitPCM only)
    unsigned maxRate;       // 48000 on the 808
    DeviceCaps() : maxBits(16), maxRate(48000) {}
};
// Output rate the PCM backend uses for a source rate (same rule as symbian/pcm_audio.cpp
// ChooseOutRate): rates the device takes pass through, higher ones go to 48 kHz or 44.1 kHz
// (whole-number family), lower odd ones up to 44.1 / 48 kHz.
unsigned OutputRate(unsigned aSrcRate, const DeviceCaps& aCaps);
// Output format for a source format: bits min(src, maxBits), rate OutputRate().
AudioFormat DeviceOutput(const AudioFormat& aSrc, const DeviceCaps& aCaps);
// true when the phone changes the samples on the way out (resample or dither to fewer bits).
bool OutputConverts(const AudioFormat& aSrc, const DeviceCaps& aCaps);

}  // namespace hr
}  // namespace yt
#endif
