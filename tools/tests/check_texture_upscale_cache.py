"""Compile production scaler functions in isolation; check cache correctness and timing."""
import argparse
import os
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("--compiler", default="g++")
parser.add_argument("--optimization", default="-O3")
parser.add_argument("--qt", type=Path, help="Qt 6 prefix to also test the character preview path")
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
build = root / "build-mingw-preset" / "upscale-check"
build.mkdir(parents=True, exist_ok=True)
source = (root / "src/res/Texture.cpp").read_text()
body = source[source.index("enum class TextureUpscaleKind"):source.index("void WritePackedPixel")]
mask = source[source.index("void CTexture::SetCoverageMask"):source.index("bool CTexture::CoversUV")]
body += """
struct MaskFixture {
    int m_maskWidth, m_maskHeight;
    std::vector<unsigned> m_coverageMask;
    void SetCoverageMask(const unsigned*, int, int, unsigned);
};
""" + mask.replace("CTexture::", "MaskFixture::")
harness = r'''
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <list>
#include <memory>
#include "core/WorkerPool.h"
#include <mutex>
#include <unordered_map>
#include <vector>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include "xbrz.h"
enum class TextureUpscaleAlgorithm { Automatic, Xbrz };
struct Settings { TextureUpscaleAlgorithm textureUpscaleAlgorithm; } settings{};
const Settings& GetCachedGraphicsSettings() { return settings; }
bool IsLightmapAtlasName(const char* name) { return name && std::strncmp(name, "__lightmap_atlas_", 17) == 0; }
'''
checks = r'''
void check(const std::vector<unsigned int>& src, int w, int h, int pitch, int scale, bool key, const char* name = "asset") {
    std::vector<unsigned int> expected, first, second;
    if (!BuildTextureUpscaleUncached(src.data(), w, h, pitch, scale, name, key, &expected)
        || !BuildTextureUpscale(src.data(), w, h, pitch, scale, name, key, &first)
        || !BuildTextureUpscale(src.data(), w, h, pitch, scale, name, key, &second)
        || expected != first || expected != second) throw std::runtime_error("cached output differs");
}
int main() {
#ifdef CHECK_QT_PREVIEW
    checkPreview();
#endif
    std::vector<unsigned int> pixels(16 * 16);
    unsigned int random = 17;
    for (auto& p : pixels) { random = random * 1664525u + 1013904223u; p = random; }
    // Exercise partial final words and reuse after all bits were set.
    MaskFixture texture;
    for (int w : {32, 31, 33, 1, 7}) {
        for (unsigned threshold : {0u, 1u, 128u, 255u, 256u}) {
            texture.SetCoverageMask(pixels.data(), w, 5, threshold);
            std::vector<unsigned> reference((w * 5 + 31) / 32);
            for (int i = 0; i < w * 5; ++i)
                if ((pixels[i] >> 24) >= threshold) reference[i / 32] |= 1u << (i % 32);
            if (texture.m_coverageMask != reference) throw std::runtime_error("coverage mask differs");
        }
    }
    pixels[0] = 0x00ff00ff; pixels[1] = 0; pixels[2] = 0x80ffffff;
    for (auto algorithm : {TextureUpscaleAlgorithm::Automatic, TextureUpscaleAlgorithm::Xbrz}) {
        settings.textureUpscaleAlgorithm = algorithm;
        for (int scale : {2, 3, 4}) for (bool key : {false, true}) {
            check(pixels, 16, 16, 64, scale, key);
            check(pixels, 12, 16, 64, scale, key); // padded rows
            check(pixels, 16, 16, 64, scale, key, "__lightmap_atlas_0");
            pixels[13] ^= 0x0000ff00; // changing a frame/palette must invalidate
            check(pixels, 16, 16, 64, scale, key);
        }
    }
    // Check parallel output against a single full-height slice, including uneven boundaries.
    std::vector<unsigned int> odd(129 * 101);
    for (auto& p : odd) { random = random * 1664525u + 1013904223u; p = random; }
    for (auto algorithm : {TextureUpscaleAlgorithm::Automatic, TextureUpscaleAlgorithm::Xbrz}) {
        settings.textureUpscaleAlgorithm = algorithm;
        for (int factor : {2,3,4}) for (bool key : {false,true}) {
            std::vector<unsigned int> reference;
            ro::WorkerPool::instance().submit([&] {
                BuildTextureUpscaleUncached(odd.data(), 129, 101, 516, factor, "sprite", key, &reference);
            }).get();
            auto actual = ScaledPixels(odd.data(), 129, 101, 516, factor, "sprite", key);
            if (!actual || *actual != reference) throw std::runtime_error("parallel output differs");
            if (actual != ScaledPixels(odd.data(), 129, 101, 516, factor, "sprite", key))
                throw std::runtime_error("cache did not reuse storage");
        }
    }
    for (unsigned int frame = 0; frame < 600; ++frame) {
        pixels[3] = 0xff000000u | frame;
        check(pixels, 16, 16, 64, 4, true);
    }
    std::vector<unsigned int> large(128 * 128);
    for (auto& p : large) { random = random * 1664525u + 1013904223u; p = 0xff000000u | random; }
    for (auto algorithm : {TextureUpscaleAlgorithm::Automatic, TextureUpscaleAlgorithm::Xbrz}) {
        settings.textureUpscaleAlgorithm = algorithm;
        std::vector<unsigned int> out;
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 20; ++i) BuildTextureUpscaleUncached(large.data(), 128, 128, 512, 4, "asset", false, &out);
        double cold = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 20;
        BuildTextureUpscale(large.data(), 128, 128, 512, 4, "asset", false, &out);
        start = std::chrono::steady_clock::now();
        for (int i = 0; i < 100; ++i) BuildTextureUpscale(large.data(), 128, 128, 512, 4, "asset", false, &out);
        double warm = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 100;
        start = std::chrono::steady_clock::now();
        for (int i = 0; i < 100; ++i) ScaledPixels(large.data(), 128, 128, 512, 4, "asset", false);
        double upload = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 100;
        std::cout << (algorithm == TextureUpscaleAlgorithm::Automatic ? "Automatic" : "xBRZ")
                  << ": uncached=" << cold << "ms cached=" << warm << "ms shared=" << upload << "ms\n";
    }
    std::cout << "Cache equivalence, padded rows, alpha/color-key, frame changes, algorithms, and eviction: PASS\n";
}
'''
preview = ""
flags = []
if args.qt:
    preview = source[source.index("bool UpscaleSpritePixels("):source.index("float CTexture::m_uOffset")]
    preview += r'''
#include "qtui/SpriteImage.h"
void checkPreview() {
    for (auto algorithm : {TextureUpscaleAlgorithm::Automatic, TextureUpscaleAlgorithm::Xbrz}) {
        settings.textureUpscaleAlgorithm = algorithm;
        for (int slotCount : {1, 3}) {
            QImage panel(128 * slotCount, 128, QImage::Format_ARGB32_Premultiplied);
            panel.fill(Qt::transparent);
            for (int slot = 0; slot < slotCount; ++slot)
                for (int y = 16; y < 102; ++y)
                    for (int x = 32 + y/5; x < 82; ++x)
                        panel.setPixel(slot*128+x, y, x < 59 ? 0xff613248 : 0xfff0cf75);
            if (ro::qtui::upscaleSpriteImage(panel, 1) != panel) throw std::runtime_error("1x changed");
            for (int scale : {2,3,4}) {
                std::vector<unsigned int> raw;
                BuildTextureUpscaleUncached(reinterpret_cast<const unsigned int*>(panel.constBits()),
                    panel.width(), panel.height(), panel.bytesPerLine(), scale, "sprite", false, &raw);
                QImage expected(reinterpret_cast<const uchar*>(raw.data()), panel.width()*scale,
                                panel.height()*scale, QImage::Format_ARGB32);
                const auto actual = ro::qtui::upscaleSpriteImage(panel, scale);
                if (actual != expected.convertToFormat(QImage::Format_ARGB32_Premultiplied))
                    throw std::runtime_error("Qt preview differs from world scaling");
            }
        }
    }
    std::cout << "Qt single and three-slot preview scaling, position and alpha: PASS\n";
}
'''
    inc = args.qt / "include"
    flags = ["-DCHECK_QT_PREVIEW", "-I", str(root / "src"), "-I", str(inc),
             "-I", str(inc / "QtCore"), "-I", str(inc / "QtGui"),
             "-L", str(args.qt / "lib"), "-lQt6Gui", "-lQt6Core"]
cpp = build / "TextureUpscaleCacheCheck.cpp"
cpp.write_text(harness + body + preview + checks)
exe = build / "check.exe"
subprocess.run([args.compiler, "-std=c++17", args.optimization, str(cpp), "-I", str(root / "src"),
                str(root / "third_party/xbrz/xbrz.cpp"), "-I", str(root / "third_party/xbrz"),
                *flags, "-o", str(exe)], check=True)
env = os.environ.copy()
env["PATH"] = str(Path(args.compiler).resolve().parent) + os.pathsep + env.get("PATH", "")
if args.qt:
    env["PATH"] = str(args.qt / "bin") + os.pathsep + env["PATH"]
subprocess.run([str(exe)], check=True, env=env)
