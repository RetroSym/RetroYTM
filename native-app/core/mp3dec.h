// mp3dec.h: MP3 decoder over the CC0 minimp3 (core/mp3/), same shape as FlacDecoder
// so the PCM player can use either. Output is 16-bit PCM, interleaved, as ints.
// Duration/seek use the Xing/Info or VBRI header when present, else the CBR bitrate.
#ifndef YT_MP3DEC_H
#define YT_MP3DEC_H
#include "flac.h"   // FlacInput, FlacInfo

namespace yt {

class Mp3Decoder {
public:
    Mp3Decoder();
    ~Mp3Decoder();
    // Call before Open: use the hardware-FPU build of the decoder (Symbian build only).
    void SetHardFloat(bool aOn);
    bool Open(FlacInput* aIn);                 // skips ID3v2, finds the first frame
    const FlacInfo& Info() const;              // 16-bit, maxBlockSize = 1152
    // Next frame into aOut (>= 1152 * channels ints). Returns samples per
    // channel (> 0), 0 at the end, -1 on error.
    int DecodeFrame(int* aOut);
    unsigned long long DecodedFrames() const;
    bool Rewind();
    // Lands at or before aSample; DecodedFrames() is then the real start.
    bool SeekSample(unsigned long long aSample);
    const char* Error() const;

private:
    Mp3Decoder(const Mp3Decoder&);
    Mp3Decoder& operator=(const Mp3Decoder&);
    struct Impl;
    Impl* iImpl;
};

}
#endif
