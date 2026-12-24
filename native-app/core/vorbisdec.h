// vorbisdec.h: Ogg Vorbis decoder (.ogg / .oga) over the public-domain stb_vorbis (core/vorbis/),
// same shape as Mp3Decoder / FlacDecoder so the PCM player can use any of them.
// Output is 16-bit PCM, interleaved, as ints. The whole file is read into memory (limit below).
#ifndef YT_VORBISDEC_H
#define YT_VORBISDEC_H
#include "flac.h"   // FlacInput, FlacInfo, Tags

namespace yt {

class VorbisDecoder {
public:
    VorbisDecoder();
    ~VorbisDecoder();
    bool Open(FlacInput* aIn);                 // false: not Vorbis (Opus: OpusDecoder, FLAC-in-Ogg), too big, > 2 channels
    const FlacInfo& Info() const;              // 16-bit, maxBlockSize = 2048
    // Next block into aOut (>= 2048 * channels ints). Returns samples per
    // channel (> 0), 0 at the end, -1 on error.
    int DecodeFrame(int* aOut);
    unsigned long long DecodedFrames() const;  // sample position of the next sample to decode
    bool Rewind();
    bool SeekSample(unsigned long long aSample);   // exact
    const char* Error() const;
    static const unsigned long KMaxFileBytes = 12ul * 1024 * 1024;

private:
    VorbisDecoder(const VorbisDecoder&);
    VorbisDecoder& operator=(const VorbisDecoder&);
    struct Impl;
    Impl* iImpl;
};

// Title / artist / album / genre / language of an .ogg / .oga file (the Vorbis comment header is in the
// first pages: only the first 64 KB are read) and its stream format. False when it is not Ogg Vorbis.
bool OggReadTags(FlacInput* aIn, Tags& aTags, FlacInfo* aInfoOut = 0);
// The first two packets of an Ogg stream (from its first 64 KB): identification and comment headers.
// False when there is no first packet; aComments stays empty when it does not fit.
bool OggHeadPackets(FlacInput* aIn, Vec<unsigned char>& aId, Vec<unsigned char>& aComments);

}
#endif
