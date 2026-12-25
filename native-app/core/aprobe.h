// aprobe: what a music file on the phone is, for the quality label on every song row
// ("MP3 320 kbps / 44.1 kHz", "AAC 256 kbps / 44.1 kHz", "ALAC 16-bit / 44.1 kHz", "OGG 192 kbps").
// FLAC, Ogg Vorbis and Opus specs come from flac.h / vorbisdec.h / opusdec.h already; this reads
// the rest from a few small reads at scan time (no decoding):
//   MP3  the first frame header after the ID3v2 tag, and its Xing / Info / VBRI header when the
//        file is VBR (frame count -> average bitrate)
//   AAC  (.aac, ADTS) the first frames: sample rate and the average frame size -> bitrate
//   M4A  (.m4a / .mp4) moov > trak > mdia: mdhd (timescale, duration) and stsd (mp4a or alac,
//        sample size and rate); the bitrate is the file size over the duration
//   WAV  the fmt chunk
// Portable C++98 over yt::FlacInput, no allocation beyond small stack buffers.
#ifndef YT_APROBE_H
#define YT_APROBE_H
#include "flac.h"

namespace yt {

enum Codec { CodecUnknown = 0, CodecFlac, CodecMp3, CodecAac, CodecAlac, CodecVorbis, CodecOpus, CodecWav };

struct AudioSpec {
    int codec;          // Codec
    int rate;           // Hz, 0 unknown
    int bits;           // bits per sample (lossless / PCM only), 0 unknown
    int channels;
    int kbps;           // average bitrate, 0 unknown
    bool vbr;
    AudioSpec() : codec(CodecUnknown), rate(0), bits(0), channels(0), kbps(0), vbr(false) {}
};

// aStart: where the audio frames may begin (after an ID3v2 tag; 0 when none).
bool ProbeMp3(FlacInput* aIn, unsigned long long aStart, unsigned long long aFileSize, AudioSpec& aOut);
bool ProbeAdts(FlacInput* aIn, unsigned long long aStart, unsigned long long aFileSize, AudioSpec& aOut);
bool ProbeMp4(FlacInput* aIn, unsigned long long aFileSize, AudioSpec& aOut);
bool ProbeWav(FlacInput* aIn, AudioSpec& aOut);
// Ogg Vorbis identification header (the packet starting "\x01vorbis"): nominal bitrate in kbps, 0 none
int VorbisNominalKbps(const unsigned char* aId, size_t aLen);
// Ogg: the average bitrate from the file size and the last page's granule position (aRate: 48000
// for Opus, the Vorbis rate; aSkip: Opus pre-skip), 0 when unknown
unsigned long long OggLastGranule(FlacInput* aIn, unsigned long long aFileSize);
int OggAvgKbps(FlacInput* aIn, unsigned long long aFileSize, int aRate, unsigned long long aSkip);
// size of the ID3v2 tag at the start of aHead (10-byte header + body + footer), 0 when none
unsigned long Id3v2Size(const unsigned char* aHead, size_t aLen);
// average kbps of aBytes over aMs, snapped to the usual rates (128, 192, 256, 320 ...) when within 4%
int AvgKbps(unsigned long long aBytes, unsigned long long aMs);
int SnapKbps(int aKbps);

} // namespace yt
#endif
