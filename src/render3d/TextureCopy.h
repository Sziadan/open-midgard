#pragma once
#include <cstddef>
#include <cstring>
#include <algorithm>
#include <vector>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace ro::texture {
// Pack source alpha into the same low-bit-first words used by CoversUV.
// The last word may have fewer than 32 pixels, including on odd-sized maps.
inline unsigned coverageWord(const unsigned* pixels, std::size_t count, unsigned threshold)
{
#if defined(__SSE2__) || defined(_M_X64)
    if (count == 32 && threshold <= 255) {
        const auto limit = _mm_set1_epi32(static_cast<int>(threshold) - 1);
        auto mask4 = [&](const unsigned* p) {
            const auto v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
            return _mm_cmpgt_epi32(_mm_srli_epi32(v, 24), limit);
        };
        auto mask16 = [&](const unsigned* p) {
            const auto low = _mm_packs_epi32(mask4(p), mask4(p + 4));
            const auto high = _mm_packs_epi32(mask4(p + 8), mask4(p + 12));
            return static_cast<unsigned>(_mm_movemask_epi8(_mm_packs_epi16(low, high)));
        };
        return mask16(pixels) | (mask16(pixels + 16) << 16);
    }
#endif
    unsigned word = 0;
    for (std::size_t bit = 0; bit < count; ++bit)
        word |= static_cast<unsigned>((pixels[bit] >> 24) >= threshold) << bit;
    return word;
}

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

inline void buildCoverage(std::vector<unsigned>& words, const unsigned* pixels,
                          std::size_t count, unsigned threshold)
{
    words.resize((count + 31) / 32);
    for (std::size_t i = 0; i < count; i += 32)
        words[i / 32] = coverageWord(pixels + i, (std::min)(std::size_t{32}, count - i), threshold);
}

// A job may straddle the base image and its already keyed mip chain.
// Offsets are in pixels, and [first, last) belongs exclusively to this job.
inline void copyMapRange(unsigned* dst, const unsigned* src, int baseCount, const unsigned* mips,
                         bool skipColorKey, int first, int last)
{
    if (first < baseCount) {
        const int n = (std::min)(last, baseCount) - first;
        if (skipColorKey) std::memcpy(dst + first, src + first, n * sizeof(unsigned));
        else copyKeyed(dst + first, src + first, n);
    }
    if (last > baseCount) {
        const int start = (std::max)(first, baseCount);
        std::memcpy(dst + start, mips + (start - baseCount), (last - start) * sizeof(unsigned));
    }
}
}
