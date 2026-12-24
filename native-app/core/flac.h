// FLAC decoder (portable C++98, no Symbian headers).
// Decodes 16/24-bit FLAC (mono/stereo/up to 8 channels) to interleaved signed
// samples right-justified in int32_t: 16-bit samples are -32768..32767, 24-bit
// samples are -8388608..8388607.  Streams frame by frame from a FlacInput so the
// phone never needs the whole file in RAM.
#ifndef YT_FLAC_H
#define YT_FLAC_H

#include "ytstr.h"
#include "id3.h"
#include <stddef.h>

namespace yt {

struct FlacInfo {
    unsigned int sampleRate;
    unsigned int channels;
    unsigned int bitsPerSample;
    unsigned long long totalSamples;
    unsigned int minBlockSize;
    unsigned int maxBlockSize;
    unsigned int minFrameSize;
    unsigned int maxFrameSize;
    unsigned char md5[16];
    FlacInfo()
        : sampleRate(0), channels(0), bitsPerSample(0), totalSamples(0),
          minBlockSize(0), maxBlockSize(0), minFrameSize(0), maxFrameSize(0)
    {
        for (int i = 0; i < 16; i++) md5[i] = 0;
    }
};

struct FlacSeekPoint {
    unsigned long long sample;
    unsigned long long streamOffset;
    unsigned int frameSamples;
    FlacSeekPoint() : sample(0), streamOffset(0), frameSamples(0) {}
};

// Sequential byte source. Read returns the number of bytes read (0 at EOF;
// short reads only at EOF). Seek sets the absolute stream position.
class FlacInput {
public:
    virtual ~FlacInput() {}
    virtual size_t Read(unsigned char* aDst, size_t aLen) = 0;
    virtual bool Seek(unsigned long long aPos) = 0;
    virtual unsigned long long Tell() const = 0;
    virtual unsigned long long SizeBytes() const { return 0; }   // 0 = unknown
};

// In-memory input (host tests, small buffers).
class FlacMemoryInput : public FlacInput {
public:
    FlacMemoryInput(const unsigned char* aData, size_t aLen)
        : iData(aData), iLen(aLen), iPos(0) {}
    virtual size_t Read(unsigned char* aDst, size_t aLen)
    {
        if (iPos >= iLen) return 0;
        size_t n = iLen - iPos;
        if (n > aLen) n = aLen;
        for (size_t i = 0; i < n; i++) aDst[i] = iData[iPos + i];
        iPos += n;
        return n;
    }
    virtual bool Seek(unsigned long long aPos)
    {
        if (aPos > (unsigned long long)iLen) return false;
        iPos = (size_t)aPos;
        return true;
    }
    virtual unsigned long long Tell() const { return (unsigned long long)iPos; }
    virtual unsigned long long SizeBytes() const { return (unsigned long long)iLen; }
private:
    const unsigned char* iData;
    size_t iLen;
    size_t iPos;
};

class FlacDecoder {
public:
    FlacDecoder();
    ~FlacDecoder();

    // Reads the FLAC marker and all metadata blocks (STREAMINFO, SEEKTABLE, ...).
    bool Open(FlacInput* aIn);
    const FlacInfo& Info() const;

    // Decodes the next frame into aOut: interleaved, Info().channels samples
    // per frame, right-justified in Info().bitsPerSample. aOut must hold at
    // least Info().maxBlockSize * Info().channels ints.
    // Returns samples per channel (> 0), 0 at end of stream, -1 on error.
    int DecodeFrame(int* aOut);

    // Seek table entries (empty when the file has none; ignored placeholders
    // are skipped).
    const FlacSeekPoint* SeekPoints() const;
    int SeekPointCount() const;

    int LastBlockSize() const;
    int LastBitsPerSample() const;
    int LastSampleRate() const;
    unsigned long long DecodedFrames() const;
    unsigned long long AudioOffset() const;

    bool Rewind();
    // Positions the decoder at or before aSample using the SEEKTABLE when
    // present (else restarts at the first audio frame). DecodedFrames() then
    // tells the actual start sample; the caller decodes and drops frames up
    // to aSample.
    bool SeekSample(unsigned long long aSample);
    const char* Error() const;

private:
    FlacDecoder(const FlacDecoder&);
    FlacDecoder& operator=(const FlacDecoder&);
    struct Impl;
    Impl* iImpl;
};

// Reads VORBIS_COMMENT tags (title/artist/album) and, when aPictureOut is
// non-null, the first PICTURE block (front cover preferred) into it as raw
// JPEG/PNG bytes. aPictureOut is cleared first.
// A Vorbis comment block (vendor string, then count and KEY=value entries) into aTags; also used for Ogg.
void ParseVorbisComment(const unsigned char* aB, size_t aN, Tags& aTags);
bool FlacReadTags(FlacInput* aIn, Tags& aTags, Vec<unsigned char>* aPictureOut, FlacInfo* aInfoOut = 0);

}  // namespace yt

#endif
