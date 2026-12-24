// opusdec.h: Ogg Opus decoder (.opus, and Opus inside .ogg / .oga) over fixed-point libopus
// (core/opus/, BSD-3), same shape as VorbisDecoder / Mp3Decoder so the PCM player can use any of them.
// Output is 48 kHz 16-bit PCM, interleaved, as ints. The whole file is read into memory (limit below).
#ifndef YT_OPUSDEC_H
#define YT_OPUSDEC_H
#include "flac.h"   // FlacInput, FlacInfo, Tags

namespace yt {

class OpusDecoder {
public:
    OpusDecoder();
    ~OpusDecoder();
    bool Open(FlacInput* aIn);                 // false: not Ogg Opus, too big, > 2 channels
    const FlacInfo& Info() const;              // 48000 Hz, 16-bit, maxBlockSize = 5760 (120 ms)
    // Next packet into aOut (>= 5760 * channels ints). Returns samples per
    // channel (> 0), 0 at the end, -1 on error.
    int DecodeFrame(int* aOut);
    unsigned long long DecodedFrames() const;  // sample position of the next sample to decode
    bool Rewind();
    bool SeekSample(unsigned long long aSample);   // exact (80 ms pre-roll, discarded in DecodeFrame)
    const char* Error() const;
    static const unsigned long KMaxFileBytes = 12ul * 1024 * 1024;

private:
    OpusDecoder(const OpusDecoder&);
    OpusDecoder& operator=(const OpusDecoder&);
    struct Impl;
    Impl* iImpl;
};

// True when the first Ogg page carries an OpusHead (an .ogg / .oga may hold Vorbis or Opus).
// Reads only the first page; leaves the input position undefined.
bool OggIsOpus(FlacInput* aIn);

// Title / artist / album / genre / language from the OpusTags header and the stream format.
// False when it is not Ogg Opus.
bool OpusReadTags(FlacInput* aIn, Tags& aTags, FlacInfo* aInfoOut = 0);

}
#endif
