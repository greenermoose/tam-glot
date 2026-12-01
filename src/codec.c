#include "glot.h"
#include <miniz.h>
#include <string.h>

bool decompress(Buffer *out, const unsigned char *in, size_t size,
                size_t max, bool zlib)
{
    if (size > UINT32_MAX || max > GLOT_EXPANDED)
        return false;
    mz_stream s = {0};
    if (mz_inflateInit2(&s, zlib ? 15 : -15) != MZ_OK)
        return false;
    unsigned char chunk[65536];
    s.next_in = in;
    s.avail_in = (unsigned)size;
    int code;
    do {
        s.next_out = chunk;
        s.avail_out = sizeof chunk;
        code = mz_inflate(&s, MZ_NO_FLUSH);
        size_t n = sizeof chunk - s.avail_out;
        if (n > max - out->len || !append(out, chunk, n)) {
            code = MZ_MEM_ERROR;
            break;
        }
    } while (code == MZ_OK);
    bool ok = code == MZ_STREAM_END && !s.avail_in;
    mz_inflateEnd(&s);
    return ok;
}
