// Streaming windowed-sinc resampler + TPDF dither to 16-bit PCM (portable C++98).
// Used only when DevSound rejects the source rate or depth (on the 808: 88.2/96/192
// kHz and any 24-bit FLAC).  Same-rate input bypasses the FIR and just dithers.
#ifndef YT_RESAMPLE_H
#define YT_RESAMPLE_H

namespace yt {

class Resampler {
public:
    Resampler();
    ~Resampler();

    // aInBits: source sample bit depth (16, 20, 24) - input samples are int32
    // right-justified.  Output is always interleaved signed 16-bit PCM at
    // aOutRate.  Channels: 1..8.
    bool Init(unsigned int aInRate, unsigned int aOutRate, int aChannels, int aInBits);
    void Reset();
    void SetDither(bool aOn);           // default true
    void SetSeed(unsigned int aSeed);   // deterministic TPDF noise for tests

    // Feed interleaved input frames; write up to aOutCap output frames into
    // aOut.  When aFlush is true and no more input follows, the filter tail is
    // drained (call with aInFrames=0 to retrieve any remaining output).
    // Returns output frames written, or -1 if not initialised / bad args.
    int Process(const int* aIn, int aInFrames, short* aOut, int aOutCap, bool aFlush);

    // Number of output frames a finite input of aInFrames will produce.
    static int OutputFrames(int aInFrames, unsigned int aInRate, unsigned int aOutRate);

    int Channels() const;
    unsigned int InRate() const;
    unsigned int OutRate() const;

private:
    Resampler(const Resampler&);
    Resampler& operator=(const Resampler&);
    struct Impl;
    Impl* iImpl;
};

}  // namespace yt

#endif
