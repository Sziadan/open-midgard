#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace ro::mips {
inline unsigned levels(unsigned w, unsigned h) {
    unsigned n = 1;
    for (unsigned edge = (std::max)(w, h); edge > 1; edge >>= 1) ++n;
    return n;
}

inline size_t pixelCount(unsigned w, unsigned h) {
    size_t count = 0;
    for (unsigned a = w, b = h; a > 1 || b > 1;) {
        a = (std::max)(1u, a / 2);
        b = (std::max)(1u, b / 2);
        count += size_t(a) * b;
    }
    return count;
}

// Static map surfaces arrive as complete images. Pack every smaller level
// consecutively so one transfer can upload the chain without GPU readback.
// Use alpha-weighted RGB to keep keyed edges free of magenta and black halos.
inline std::vector<unsigned> build(const unsigned* src, unsigned w, unsigned h,
                                   unsigned pitch, bool key) {
    std::vector<unsigned> pixels(pixelCount(w, h));
    size_t offset = 0;
    while (w > 1 || h > 1) {
        const unsigned nw = (std::max)(1u, w / 2), nh = (std::max)(1u, h / 2);
        auto* dst = pixels.data() + offset;
        for (unsigned y = 0; y < nh; ++y) {
            const unsigned lastY = y + 1 == nh ? h : 2 * y + 2;
            for (unsigned x = 0; x < nw; ++x) {
                const unsigned lastX = x + 1 == nw ? w : 2 * x + 2;
                // Opaque 2x2 blocks have equal weights. Sum two channels per
                // word with room for carries and the same half-up rounding.
                if (lastX == 2*x + 2 && lastY == 2*y + 2) {
                    const auto* top = src + 2*y*pitch + 2*x;
                    const unsigned p = top[0], q = top[1], r = top[pitch], t = top[pitch+1];
                    if (((p | q | r | t) >> 24) == 0) continue;
                    const auto opaque = [key](unsigned v) { return !key || v != 0xffff00ffu; };
                    if ((p & q & r & t) >= 0xff000000u && opaque(p) && opaque(q) && opaque(r) && opaque(t)) {
                        constexpr unsigned rb = 0x00ff00ffu, green = 0x0000ff00u;
                        const unsigned sumRB = (p & rb) + (q & rb) + (r & rb) + (t & rb);
                        const unsigned sumG = (p & green) + (q & green) + (r & green) + (t & green);
                        dst[y*nw+x] = 0xff000000u | (((sumRB + 0x20002u) >> 2) & rb)
                            | (((sumG + 0x200u) >> 2) & green);
                        continue;
                    }
                }
                unsigned a = 0, r = 0, g = 0, b = 0;
                for (unsigned j = 2 * y; j < lastY; ++j) {
                    for (unsigned i = 2 * x; i < lastX; ++i) {
                        const unsigned p = src[j * pitch + i];
                        if (key && (p & 0xffffffu) == 0xff00ffu) continue;
                        const unsigned alpha = p >> 24;
                        a += alpha;
                        r += ((p >> 16) & 255) * alpha;
                        g += ((p >> 8) & 255) * alpha;
                        b += (p & 255) * alpha;
                    }
                }
                const unsigned n = (lastX - 2 * x) * (lastY - 2 * y);
                if (a) dst[y * nw + x] = ((a + n / 2) / n << 24) |
                    ((r + a / 2) / a << 16) | ((g + a / 2) / a << 8) | ((b + a / 2) / a);
            }
        }
        src = dst;
        offset += size_t(nw) * nh;
        pitch = w = nw;
        h = nh;
        key = false;
    }
    return pixels;
}
}
