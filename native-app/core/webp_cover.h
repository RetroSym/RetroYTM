// webp_cover.h: decode a WebP image (embedded FLAC picture) and encode it as
// an uncompressed PNG so Symbian CImageDecoder (which has no WebP codec) can
// display it. Portable C++98, uses the vendored libwebp decoder.
#ifndef YT_WEBP_COVER_H
#define YT_WEBP_COVER_H
#include "ytstr.h"
#include <stddef.h>

namespace yt {

// aData/aLen: a complete WebP file (RIFF....WEBP). Writes a PNG into aOut
// (cleared first). aSquare pads non-square art (e.g. 16:9 FLAC covers) with
// black bars into a square canvas, so a square artwork view shows the whole
// picture without cropping it up to a larger square. Returns false on
// invalid/oversized data or out of memory.
bool WebpToPng(const unsigned char* aData, size_t aLen, Vec<unsigned char>& aOut, bool aSquare = false);

}  // namespace yt

#endif
