// Host test for core/hrquality.cpp: the three preferences, labels, Hi-Res rule, 808 output path.
#include "check.h"
#include "../core/hrquality.h"

using namespace yt::hr;

static AudioFormat F(int codec, unsigned bits, unsigned rate, unsigned kbps = 0)
{
    AudioFormat f;
    f.codec = codec; f.bits = bits; f.rate = rate; f.kbps = kbps; f.channels = 2;
    return f;
}

static unsigned PickRate(const yt::Vec<AudioFormat>& v, int tier, unsigned cap = 0)
{
    int i = PickFormat(v, tier, cap);
    return i < 0 ? 0 : v[(size_t)i].rate;
}
static unsigned PickBits(const yt::Vec<AudioFormat>& v, int tier)
{
    int i = PickFormat(v, tier, 0);
    return i < 0 ? 0 : v[(size_t)i].bits;
}

int main()
{
    // labels
    CHECK_EQ(FormatLabel(F(CodecFlac, 24, 192000)), "FLAC \xC2\xB7 24-bit / 192 kHz");
    CHECK_EQ(FormatLabel(F(CodecFlac, 24, 96000)), "FLAC \xC2\xB7 24-bit / 96 kHz");
    CHECK_EQ(FormatLabel(F(CodecFlac, 16, 44100)), "FLAC \xC2\xB7 16-bit / 44.1 kHz");
    CHECK_EQ(FormatLabel(F(CodecFlac, 24, 88200)), "FLAC \xC2\xB7 24-bit / 88.2 kHz");
    CHECK_EQ(FormatLabel(F(CodecAac, 0, 44100, 256)), "AAC \xC2\xB7 256 kbps");
    CHECK_EQ(FormatLabel(F(CodecAac, 0, 44100, 0)), "AAC");
    CHECK_EQ(FormatLabel(F(CodecFlac, 24, 0)), "FLAC \xC2\xB7 24-bit");
    CHECK_EQ(FormatLabel(F(CodecFlac, 0, 0)), "FLAC");

    // Hi-Res rule
    CHECK(IsHiRes(F(CodecFlac, 24, 44100)));
    CHECK(IsHiRes(F(CodecFlac, 16, 96000)));
    CHECK(!IsHiRes(F(CodecFlac, 16, 44100)));
    CHECK(!IsHiRes(F(CodecFlac, 16, 48000)));
    CHECK(!IsHiRes(F(CodecAac, 24, 96000)));      // lossy is never Hi-Res
    CHECK(!IsHiRes(F(CodecMp3, 0, 48000, 320)));
    AudioFormat up = F(CodecFlac, 24, 96000); up.upsampled = true;
    CHECK(!IsHiRes(up));
    AudioFormat lossy = F(CodecFlac, 16, 44100, 900); lossy.lossyLook = true;
    CHECK(!IsLossless(lossy));
    CHECK_EQ(FormatLabel(lossy), "FLAC \xC2\xB7 900 kbps");   // no "16-bit / 44.1" lossless claim

    // HIGHEST: 24/192 > 24/96 > 16/44.1 > AAC
    {
        yt::Vec<AudioFormat> v;
        v.push_back(F(CodecAac, 0, 44100, 256));
        v.push_back(F(CodecFlac, 16, 44100));
        v.push_back(F(CodecFlac, 24, 96000));
        v.push_back(F(CodecFlac, 24, 192000));
        CHECK(PickRate(v, TierHighest) == 192000);
        v.pop_back();
        CHECK(PickRate(v, TierHighest) == 96000);        // falls back to 24/96
        v.pop_back();
        CHECK(PickBits(v, TierHighest) == 16);           // highest genuine available
        v.pop_back();
        CHECK(PickFormat(v, TierHighest, 0) == 0);       // only AAC left: picked, never Hi-Res
        CHECK(!IsHiRes(v[0]));
    }
    // HIGHEST: 24/176.4 beats 24/96, 24/352.8 sorts below 24/192
    {
        yt::Vec<AudioFormat> v;
        v.push_back(F(CodecFlac, 24, 96000));
        v.push_back(F(CodecFlac, 24, 176400));
        CHECK(PickRate(v, TierHighest) == 176400);
        v.push_back(F(CodecFlac, 24, 352800));
        v.push_back(F(CodecFlac, 24, 192000));
        CHECK(PickRate(v, TierHighest) == 192000);
    }
    // MEDIUM: 24/96 first, then 24/88.2, then 24/48, then 24/192, then 16-bit
    {
        yt::Vec<AudioFormat> v;
        v.push_back(F(CodecFlac, 24, 192000));
        v.push_back(F(CodecFlac, 16, 44100));
        v.push_back(F(CodecFlac, 24, 48000));
        v.push_back(F(CodecFlac, 24, 96000));
        CHECK(PickRate(v, TierMedium) == 96000);
        v.pop_back();
        CHECK(PickRate(v, TierMedium) == 48000);         // other genuine 24-bit
        v.pop_back();
        CHECK(PickRate(v, TierMedium) == 192000);        // still 24-bit before 16-bit
        v.erase(v.begin());
        CHECK(PickBits(v, TierMedium) == 16);
    }
    // LOW: 24/48 first, then 24/44.1, then 16-bit at <= 48 kHz, then higher rates lowest first
    {
        yt::Vec<AudioFormat> v;
        v.push_back(F(CodecFlac, 24, 192000));
        v.push_back(F(CodecFlac, 24, 96000));
        v.push_back(F(CodecFlac, 16, 44100));
        v.push_back(F(CodecFlac, 24, 44100));
        v.push_back(F(CodecFlac, 24, 48000));
        CHECK(PickRate(v, TierLow) == 48000 && PickBits(v, TierLow) == 24);
        v.pop_back();
        CHECK(PickRate(v, TierLow) == 44100 && PickBits(v, TierLow) == 24);
        v.pop_back();
        CHECK(PickBits(v, TierLow) == 16);               // lower bandwidth before 96 / 192
        v.pop_back();
        CHECK(PickRate(v, TierLow) == 96000);            // 96 before 192
    }
    // slow network cap: drops offers above the cap when a lower one exists
    {
        yt::Vec<AudioFormat> v;
        v.push_back(F(CodecFlac, 24, 192000, 7000));
        v.push_back(F(CodecFlac, 24, 96000, 3500));
        v.push_back(F(CodecFlac, 16, 44100, 900));
        CHECK(PickRate(v, TierHighest, 4000) == 96000);
        CHECK(PickRate(v, TierHighest, 1000) == 44100);
        CHECK(PickRate(v, TierHighest, 100) == 192000);  // nothing under the cap: best as usual
    }
    CHECK(PickFormat(yt::Vec<AudioFormat>(), TierHighest, 0) == -1);
    CHECK_EQ(TierWanted(TierHighest), "24-bit / 192 kHz");
    CHECK_EQ(TierWanted(TierMedium), "24-bit / 96 kHz");
    CHECK_EQ(TierWanted(TierLow), "24-bit / 48 kHz");

    // 808 output path (S60 3.2 DevSound: 16-bit PCM, up to 48 kHz)
    DeviceCaps c808;
    CHECK(OutputRate(192000, c808) == 48000);
    CHECK(OutputRate(96000, c808) == 48000);
    CHECK(OutputRate(176400, c808) == 44100);
    CHECK(OutputRate(88200, c808) == 44100);
    CHECK(OutputRate(44100, c808) == 44100);
    CHECK(OutputRate(48000, c808) == 48000);
    CHECK(OutputRate(64000, c808) == 48000);
    AudioFormat o = DeviceOutput(F(CodecFlac, 24, 192000), c808);
    CHECK(o.bits == 16 && o.rate == 48000);
    CHECK(OutputConverts(F(CodecFlac, 24, 96000), c808));
    CHECK(!OutputConverts(F(CodecFlac, 16, 44100), c808));
    CHECK(OutputConverts(F(CodecFlac, 16, 96000), c808));
    TEST_DONE("hrquality");
}
