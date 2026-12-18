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

// Static map surfaces arrive as complete images. Pack every smaller level
// consecutively so one transfer can upload the chain without GPU readback.
// Use alpha-weighted RGB to keep keyed edges free of magenta and black halos.
inline std::vector<unsigned> build(const unsigned* src, unsigned w, unsigned h,
                                   unsigned pitch, bool key) {
    size_t count = 0;
    for (unsigned a = w, b = h; a > 1 || b > 1;) {
        a = (std::max)(1u, a / 2);
        b = (std::max)(1u, b / 2);
        count += size_t(a) * b;
    }
    std::vector<unsigned> pixels(count);
    size_t offset = 0;
    while (w > 1 || h > 1) {
        const unsigned nw = (std::max)(1u, w / 2), nh = (std::max)(1u, h / 2);
        auto* dst = pixels.data() + offset;
        for (unsigned y = 0; y < nh; ++y) {
            const unsigned lastY = y + 1 == nh ? h : 2 * y + 2;
            for (unsigned x = 0; x < nw; ++x) {
                const unsigned lastX = x + 1 == nw ? w : 2 * x + 2;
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
