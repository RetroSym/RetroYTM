// hrprobe.h: Hi-Res Streaming Mode, checks what a stream really is before RetroYTM calls it
// lossless or Hi-Res. Portable C++98, host tested in tests/test_hrprobe.cpp.
//
// 1. ProbeHeader reads the first bytes of a stream: FLAC (fLaC + STREAMINFO), MP4/M4A (ftyp),
//    MP3 (ID3 / frame sync), ADTS AAC, Ogg, RIFF WAV. For FLAC it gives the real bit depth,
//    sample rate, channels, length and where the audio frames start (all metadata blocks,
//    a big cover picture included, must be in the buffer before playback can open the file).
// 2. Analyser looks at decoded PCM for two signs of a fake: padding (a "24-bit" file whose low
//    bits are always zero is 16-bit audio) and an empty top band (a "96 kHz" file with nothing
//    above ~22 kHz was upsampled from 44.1 / 48 kHz; a "lossless" file with nothing above
//    ~16-19 kHz was likely made from a lossy file). It only flags clear cases; when the music is
//    quiet or too short it says "not sure" and nothing is changed.
#ifndef YT_HRPROBE_H
#define YT_HRPROBE_H
#include "ytstr.h"
#include "hrquality.h"

namespace yt {
namespace hr {

enum ProbeStatus { ProbeNeedMore = 0, ProbeOk, ProbeNotAudio, ProbeBad };

struct ProbeInfo {
    int codec;                          // Codec
    unsigned bits, rate, channels;
    unsigned long long totalSamples;    // FLAC STREAMINFO, 0 = unknown
    unsigned long long audioOffset;     // first audio frame (FLAC)
    bool hasSeekTable;
    unsigned durMs;                     // from totalSamples / rate
    unsigned maxFrameBytes;             // FLAC STREAMINFO max frame size, 0 = unknown
    ProbeInfo() : codec(CodecUnknown), bits(0), rate(0), channels(0), totalSamples(0), audioOffset(0),
                  hasSeekTable(false), durMs(0), maxFrameBytes(0) {}
};

// aNeed: when ProbeNeedMore, the byte count the probe needs at least (0 = unknown, ask for more).
int ProbeHeader(const unsigned char* aData, size_t aLen, ProbeInfo& aOut, unsigned long long* aNeed);

// The verified format for a probe (codec, bits, rate, channels; verified = true; kbps from
// aFileBytes when the length is known).
AudioFormat ProbeFormat(const ProbeInfo& aInfo, unsigned long long aFileBytes);

enum Verdict { VerdictUnsure = 0, VerdictGenuine, VerdictPadded, VerdictUpsampled, VerdictLossySource };

class Analyser {
public:
    Analyser();
    ~Analyser();
    // aBits / aRate / aChannels: the stream's own header values.
    void Begin(unsigned aBits, unsigned aRate, unsigned aChannels);
    // Interleaved samples right-justified in aBits (core/flac output). Analyses up to ~12 s.
    void Feed(const int* aSamples, int aFrames);
    bool Enough() const;                // seen enough audio for a verdict
    // Result (call after Feed). aEffBits / aEffRate: what the audio really carries.
    int Verdict(unsigned* aEffBits, unsigned* aEffRate) const;
    // Format with the analysed values applied: padded -> bits = effective bits, upsampled ->
    // rate = effective rate, lossy source -> codec stays but IsHiRes / lossless labels drop.
    // aNote gets a short reason for the UI ("upsampled from 44.1 kHz").
    static AudioFormat Apply(const AudioFormat& aIn, int aVerdict, unsigned aEffBits, unsigned aEffRate, Str* aNote);
    // Band energies in dB (for the log): low (2-8 kHz), mid (12-16 kHz), air (19.5-21.5 kHz),
    // high (25 kHz .. 0.45 rate).
    void Bands(double* aLow, double* aMid, double* aAir, double* aHigh) const;
private:
    Analyser(const Analyser&);
    Analyser& operator=(const Analyser&);
    void Block();
    unsigned iBits, iRate, iChannels;
    unsigned long iOrBits;              // OR of all |sample| values
    unsigned long long iFrames;
    double* iBuf;                       // mono mix for the FFT
    int iFill;
    int iBlocks, iLoudBlocks;
    double iLow, iMid, iAir, iEdge, iHigh;   // summed band power over loud blocks (edge: 22.6-23.6 kHz)
};

// In-place radix-2 FFT (n a power of two). Exposed for the test.
void Fft(double* aRe, double* aIm, int aN);

}  // namespace hr
}  // namespace yt
#endif
