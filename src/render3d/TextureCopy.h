#pragma once
#include <cstddef>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace ro::texture {
// Exact magenta key, irrespective of source alpha. Both buffers may
// begin at subrectangle offsets, including unaligned staging addresses.
inline void copyKeyed(unsigned* dst, const unsigned* src, std::size_t count)
{
#if defined(__SSE2__) || defined(_M_X64)
    const auto rgb = _mm_set1_epi32(0x00ffffff);
    const auto key = _mm_set1_epi32(0x00ff00ff);
    while (count >= 4) {
        const auto pixels = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
        const auto masked = _mm_cmpeq_epi32(_mm_and_si128(pixels, rgb), key);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), _mm_andnot_si128(masked, pixels));
        src += 4;
        dst += 4;
        count -= 4;
    }
#endif
    for (std::size_t i = 0; i < count; ++i)
        dst[i] = (src[i] & 0x00ffffffu) == 0x00ff00ffu ? 0u : src[i];
}
}
