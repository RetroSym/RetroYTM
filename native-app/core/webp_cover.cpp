// webp_cover.cpp: WebP -> stored-deflate PNG conversion, see webp_cover.h.
#include "webp_cover.h"
#include "webp/src/webp/decode.h"
#include <string.h>

namespace yt {

static void Push32BE(Vec<unsigned char>& aOut, unsigned int aV)
{
    aOut.push_back((unsigned char)(aV >> 24));
    aOut.push_back((unsigned char)(aV >> 16));
    aOut.push_back((unsigned char)(aV >> 8));
    aOut.push_back((unsigned char)aV);
}

static void PushBytes(Vec<unsigned char>& aOut, const unsigned char* aSrc, size_t aLen)
{
    aOut.reserve(aOut.size() + aLen);
    for (size_t i = 0; i < aLen; i++) aOut.push_back(aSrc[i]);
}

static unsigned int Crc32(const unsigned char* aP, size_t aLen)
{
    static unsigned int table[256];
    static bool made = false;
    if (!made) {
        for (unsigned int i = 0; i < 256; i++) {
            unsigned int c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320U ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        made = true;
    }
    unsigned int c = 0xFFFFFFFFU;
    for (size_t i = 0; i < aLen; i++) c = table[(c ^ aP[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFU;
}

static unsigned int Adler32(const unsigned char* aP, size_t aLen)
{
    unsigned int a = 1, b = 0;
    size_t i = 0;
    while (i < aLen) {
        size_t n = aLen - i;
        if (n > 5552) n = 5552;
        for (size_t k = 0; k < n; k++) {
            a += aP[i + k];
            b += a;
        }
        a %= 65521U;
        b %= 65521U;
        i += n;
    }
    return (b << 16) | a;
}

static void PngChunk(Vec<unsigned char>& aOut, const char* aType,
                     const unsigned char* aData, size_t aLen)
{
    Push32BE(aOut, (unsigned int)aLen);
    size_t start = aOut.size();
    for (int i = 0; i < 4; i++) aOut.push_back((unsigned char)aType[i]);
    if (aLen > 0) PushBytes(aOut, aData, aLen);
    // CRC covers type + data (contiguous in aOut)
    unsigned int crc = Crc32(&aOut[start], 4 + aLen);
    Push32BE(aOut, crc);
}

bool WebpToPng(const unsigned char* aData, size_t aLen, Vec<unsigned char>& aOut, bool aSquare)
{
    aOut.clear();
    if (!aData || aLen < 12) return false;
    int w = 0, h = 0;
    if (!WebPGetInfo(aData, aLen, &w, &h)) return false;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;
    size_t pixels = (size_t)w * (size_t)h;
    if (pixels > 8U * 1024U * 1024U) return false;
    unsigned char* rgb = WebPDecodeRGB(aData, aLen, &w, &h);
    if (!rgb) return false;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        WebPFree(rgb);
        return false;
    }
    int outW = w, outH = h, ox = 0, oy = 0;
    if (aSquare && w != h) {
        int side = w > h ? w : h;
        if (side > 4096 || (size_t)side * (size_t)side > 8U * 1024U * 1024U) {
            WebPFree(rgb);
            return false;
        }
        outW = outH = side;
        ox = (side - w) / 2;
        oy = (side - h) / 2;
    }
    size_t stride = 1U + (size_t)outW * 3U;
    size_t rawLen = stride * (size_t)outH;
    unsigned char* raw = new unsigned char[rawLen];
    if (!raw) {
        WebPFree(rgb);
        return false;
    }
    for (int y = 0; y < outH; y++) {
        unsigned char* dst = raw + (size_t)y * stride;
        dst[0] = 0;   // filter type: none
        memset(dst + 1, 0, (size_t)outW * 3U);
        if (y >= oy && y < oy + h)
            memcpy(dst + 1 + (size_t)ox * 3U, rgb + (size_t)(y - oy) * (size_t)w * 3U, (size_t)w * 3U);
    }
    WebPFree(rgb);

    // IHDR
    unsigned char ihdr[13];
    ihdr[0] = (unsigned char)(outW >> 24); ihdr[1] = (unsigned char)(outW >> 16);
    ihdr[2] = (unsigned char)(outW >> 8);  ihdr[3] = (unsigned char)outW;
    ihdr[4] = (unsigned char)(outH >> 24); ihdr[5] = (unsigned char)(outH >> 16);
    ihdr[6] = (unsigned char)(outH >> 8);  ihdr[7] = (unsigned char)outH;
    ihdr[8] = 8;    // bit depth
    ihdr[9] = 2;    // colour type: RGB
    ihdr[10] = 0;   // compression
    ihdr[11] = 0;   // filter
    ihdr[12] = 0;   // interlace

    // IDAT: zlib stream with stored deflate blocks
    size_t idatHint = rawLen + (rawLen / 65535U + 1U) * 5U + 8U;
    Vec<unsigned char> idat;
    idat.reserve(idatHint);
    idat.push_back(0x78);
    idat.push_back(0x01);
    size_t pos = 0;
    while (pos < rawLen) {
        size_t len = rawLen - pos;
        if (len > 65535U) len = 65535U;
        bool last = pos + len >= rawLen;
        idat.push_back(last ? 1 : 0);
        idat.push_back((unsigned char)(len & 0xFF));
        idat.push_back((unsigned char)((len >> 8) & 0xFF));
        unsigned int nlen = (~(unsigned int)len) & 0xFFFFU;
        idat.push_back((unsigned char)(nlen & 0xFF));
        idat.push_back((unsigned char)((nlen >> 8) & 0xFF));
        PushBytes(idat, raw + pos, len);
        pos += len;
    }
    Push32BE(idat, Adler32(raw, rawLen));
    delete[] raw;

    const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    aOut.reserve(8 + 25 + idat.size() + 16 + 12);
    PushBytes(aOut, sig, 8);
    PngChunk(aOut, "IHDR", ihdr, 13);
    PngChunk(aOut, "IDAT", idat.empty() ? 0 : &idat[0], idat.size());
    PngChunk(aOut, "IEND", 0, 0);
    return true;
}

}  // namespace yt
