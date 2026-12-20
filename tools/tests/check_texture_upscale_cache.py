"""Compile production scaler functions in isolation; check cache correctness and timing."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--compiler", default="g++")
parser.add_argument("--optimization", default="-O3")
parser.add_argument("--build-dir", type=Path, help="Configured CMake build containing the fetched LZ4 sources")
parser.add_argument("--qt", type=Path, help="Qt 6 prefix to also test the character preview path")
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
build = (args.build_dir or root / "build-mingw-preset") / "upscale-check"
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
#include <fstream>
#include <functional>
#include "render3d/TextureCopy.h"
#include "res/MapPixelCache.h"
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
struct Settings { TextureUpscaleAlgorithm textureUpscaleAlgorithm; int textureUpscaleFactor = 1; } settings{};
const Settings& GetCachedGraphicsSettings() { return settings; }
bool IsLightmapAtlasName(const char* name) { return name && std::strncmp(name, "__lightmap_atlas_", 17) == 0; }
'''
scale_header = (root / "src/res/MapScale.h").read_text()
body += "\nnamespace ro::maptex {\n" + scale_header[scale_header.index("struct Prepared"):scale_header.index("Result PrepareLightmap")]
body += source[source.index("void PackedAtlas::store"):source.index("// Keep derived terrain data")]
body += "static Cache& TerrainCache() { static Cache cache(std::filesystem::path{}); return cache; }\n"
body += source[source.index("bool GroundColor("):source.index("void UploadLightmap(")] + "\n}\n"
game = (root / "src/gamemode/GameMode.cpp").read_text(encoding="utf-8")
file_source = (root / "src/core/File.cpp").read_text(encoding="utf-8")
ground_cache = file_source[file_source.index("class GroundReadCache {"):file_source.index("thread_local GroundReadCache")]
ground = r'''
namespace ground_test {
''' + ground_cache + r'''
void verifyArchiveReads() {
    GroundReadCache cache;
    const unsigned char image[] = {7,8,9};
    std::vector<unsigned char> packed{4,5};
    cache.insert("tile.bmp",packed,image,3);
    auto a = cache.lookup("tile.bmp", packed.data(),2,3);
    if (!a || std::memcmp(a.get(),image,3) || a[3] != 0)
        throw std::runtime_error("ground archive hit");
    a[0] = 0;
    auto b = cache.lookup("tile.bmp",packed.data(),2,3);
    if (!b || b[0] != 7 || cache.lookup("alias.bmp",packed.data(),2,3) ||
        cache.lookup("tile.bmp",packed.data(),1,3) || cache.lookup("tile.bmp",packed.data(),2,4))
        throw std::runtime_error("ground archive ownership or size");
    packed[0] ^= 1;
    if (cache.lookup("tile.bmp",packed.data(),2,3)) throw std::runtime_error("stale ground sample");
    cache.insert("tile.bmp",packed,image,3);
    if (!cache.lookup("tile.bmp",packed.data(),2,3)) throw std::runtime_error("ground replacement");
    for (int i=0; i<512; ++i) cache.insert(std::to_string(i).c_str(),packed,image,3);
    if (cache.lookup("tile.bmp",packed.data(),2,3)) throw std::runtime_error("ground eviction");
}
using u32 = unsigned int;
using COLORREF = unsigned int;
#ifndef RGB
unsigned RGB(unsigned r, unsigned g, unsigned b) { return r | (g << 8) | (b << 16); }
#endif
struct {
    unsigned char value = 5;
    unsigned char* GetData(const char*, int* size) {
        *size = 2;
        return new unsigned char[2]{3, value};
    }
} g_fileMgr;
int decodes = 0;
bool LoadBgraPixelsFromMemory(const unsigned char* bytes, int, u32** pixels, int* w, int* h) {
    ++decodes;
    *w = 2;
    *h = 1;
    *pixels = new u32[2]{0xff123400u | bytes[0], 0x00567800u | bytes[1]};
    return true;
}
''' + game[game.index("bool ComputeBitmapAverageColor("):game.index("bool LoadRswWorldInfo(")] + r'''
void verify() {
    size_t hits = 0;
    COLORREF color = 0;
    const auto sample = [&](const char* path, int blue) {
        if (!LoadAverageBitmapColorFromGameData(path, &color, hits) || color != RGB(0x34,0x56,blue))
            throw std::runtime_error("ground average differs");
    };
    sample("ground.bmp",4);
    sample("alias.bmp",4);
    g_fileMgr.value = 8;
    sample("ground.bmp",5);
    for (int i=0; i<256; ++i) {
        g_fileMgr.value = i;
        sample("ground.bmp",(i+3)/2);
    }
    if (hits != 3 || decodes != 256) throw std::runtime_error("ground reuse mismatch");
    std::cout << "Ground average, identical bytes and replaced file: PASS\n";
}
}
'''
checks = r'''
void check(const std::vector<unsigned int>& src, int w, int h, int pitch, int scale, bool key, const char* name = "asset") {
    std::vector<unsigned int> expected, first, second;
    if (!BuildTextureUpscaleUncached(src.data(), w, h, pitch, scale, name, key, &expected)
        || !BuildTextureUpscale(src.data(), w, h, pitch, scale, name, key, &first)
        || !BuildTextureUpscale(src.data(), w, h, pitch, scale, name, key, &second)
        || expected != first || expected != second) throw std::runtime_error("cached output differs");
}
void checkTerrainRestart(const std::filesystem::path& dir) {
    using namespace ro::maptex;
    const Key sample{Key::sample, 3, 0, 0, 0, 0};
    const Key atlas{Key::lightmap, 256, 256, 2, 0, 0};
    Pixels encoded{0x3421}, tile(256 * 256, 0xff223344);
    for (bool restart : {false, true}) {
        Cache cache(dir / "terrain", 8u << 20);
        for (auto k : {sample, atlas}) {
            Pixels input = k.revision == Key::sample ? encoded : tile;
            Hit hit;
            auto result = cache.get(k, input, hit, [&] {
                if (restart) throw std::runtime_error("missing terrain restart hit");
                return std::make_shared<Pixels>(k.output(), 42);
            });
            if (!result || *result != Pixels(k.output(), 42) || hit != (restart ? Hit::Disk : Hit::Miss))
                throw std::runtime_error("terrain restart mismatch");
            input.back() ^= 1;
            if (restart && (cache.get(k, input, hit, [] { return Result{}; }) || hit != Hit::Miss))
                throw std::runtime_error("stale terrain hit");
        }
        cache.finishWrites();
    }
    std::cout << "Terrain sample and atlas restart, changed content: PASS\n";
}
void checkMapCache(const std::filesystem::path& dir) {
    using namespace ro::maptex;
    Pixels src(128*128);
    unsigned seed = 42;
    for (auto& pixel : src) pixel = seed = seed * 1664525u + 1013904223u;
    auto verify = [&](Cache& cache, Key key, Hit expected) {
        settings.textureUpscaleAlgorithm = static_cast<TextureUpscaleAlgorithm>(key.algorithm);
        Pixels reference;
        BuildTextureUpscaleUncached(src.data(), 128, 128, 512, key.scale, "asset", key.masked, &reference);
        Hit hit;
        auto actual = ro::WorkerPool::instance().submit([&] {
            return cache.get(key, src, hit, [&] {
                auto pixels = std::make_shared<Pixels>();
                BuildTextureUpscaleUncached(src.data(), 128, 128, 512, key.scale, "asset", key.masked, pixels.get());
                return pixels;
            });
        }).get();
        if (!actual || *actual != reference || hit != expected) throw std::runtime_error("map cache mismatch");
    };
    for (bool flat : {false,true}) {
        auto image = std::make_shared<Pixels>(512*512, 0xffaa33ccu);
        if (!flat) for (auto& pixel : *image) pixel = seed = seed * 1664525u + 1013904223u;
        PackedAtlas atlas;
        atlas.store(image);
        auto restored = atlas.restore(image->size());
        if (!restored || *restored != *image || (flat && atlas.bytes() >= image->size()*4))
            throw std::runtime_error("lightmap storage");
    }
    for (auto algorithm : {TextureUpscaleAlgorithm::Automatic, TextureUpscaleAlgorithm::Xbrz}) {
        settings.textureUpscaleAlgorithm = algorithm;
        for (unsigned factor : {2,3,4}) {
            Prepared a, b;
            a.source = b.source = src;
            a.algorithm = b.algorithm = algorithm;
            a.factor = b.factor = factor;
            ro::WorkerPool::instance().submit([&] { FilterBillboard(a,128,128); }).get();
            FilterBillboard(b,128,128,true);
            if (!a.scaled || !b.scaled || *a.scaled != *b.scaled)
                throw std::runtime_error("worker billboard mismatch");
        }
    }
    std::cout << "Lightmap round trips and worker billboard parity: PASS\n";
    Key key{1,128,128,2,1,1};
    {
        Cache cache(dir);
        verify(cache,key,Hit::Miss);
        verify(cache,key,Hit::Memory);
    }
    {
        Cache cache(dir);
        verify(cache,key,Hit::Disk);
        if (cache.previousRunHits() != 1 || cache.totalDiskHits() != 1)
            throw std::runtime_error("disk restart accounting");
    }
    // Distinct uploads may complete in any order. Reopen without RAM
    // storage to check the index and payload for every concurrent writer.
    for (int pass = 0; pass < 2; ++pass) {
        Cache shared(dir/"parallel", 8u << 20, 0, true);
        // A slow disk may legitimately make the client compute before
        // indexing finishes. Test disk hits only after the index is ready.
        if (pass) {
            bool opening = true;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (opening && std::chrono::steady_clock::now() < deadline) {
                shared.reportIndex([&](bool pending, double, unsigned){ opening = pending; });
                if (opening) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            if (opening) throw std::runtime_error("cache startup timeout");
        }
        std::vector<std::future<void>> tasks;
        for (unsigned i = 0; i < 12; ++i) {
            tasks.push_back(ro::WorkerPool::mapFilters().submit([&, i] {
                auto source = src;
                source.front() = i;
                Hit hit;
                auto result = shared.get(key, source, hit, [=] {
                    return std::make_shared<Pixels>(key.output(), i);
                });
                if (hit != (pass ? Hit::Disk : Hit::Miss) || !result || *result != Pixels(key.output(), i))
                    throw std::runtime_error("parallel cache mismatch");
            }));
        }
        for (auto& task : tasks) task.get();
        shared.finishWrites();
        bool drained = false;
        shared.report([&](bool enabled, auto writes, auto, auto, auto queued, auto skipped, auto, auto) {
            drained = enabled && !queued && !skipped && writes == (pass ? 0u : 12u);
        });
        if (!drained) throw std::runtime_error("incomplete final cache report");
    }
    // A previous-format cache is disposable. New compressed entries
    // must survive shutdown and exact validation on the next launch.
    const auto legacy = dir/"legacy";
    std::filesystem::create_directories(legacy);
    {
        const uint64_t header[] = {0x315845544d524fULL, 2, 24};
        std::ofstream(legacy/"map-a.bin", std::ios::binary).write(
            reinterpret_cast<const char*>(header), sizeof(header));
    }
    // With room to promote, retain a hit when the older generation rotates.
    {
        Cache promotion(dir/"promotion", 1400000, 0);
        auto saved = src.front();
        for (int i=0; i<5; ++i) {
            src[0] = i;
            verify(promotion,key,Hit::Miss);
        }
        src[0] = 0;
        verify(promotion,key,Hit::Disk);
        promotion.report([](bool, auto, auto, auto, auto, auto, auto promotions, auto evicted) {
            if (promotions != 1 || evicted) throw std::runtime_error("cache promotion");
        });
        for (int i=5; i<8; ++i) {
            src[0] = i;
            verify(promotion,key,Hit::Miss);
        }
        src[0] = 0;
        verify(promotion,key,Hit::Disk);
        src[0] = saved;
    }
    // Eight files with one incompressible entry each. Reuse the oldest
    // entry twice and ensure the next rotation evicts a colder file.
    {
        const auto root = dir/"segments";
        const auto saved = src.front();
        {
            Cache cache(root, 330000, 0, false, 8);
            for (int i=0; i<8; ++i) {
                src[0] = i;
                verify(cache,key,Hit::Miss);
            }
            src[0] = 0;
            verify(cache,key,Hit::Disk);
            verify(cache,key,Hit::Disk);
            src[0] = 8;
            verify(cache,key,Hit::Miss);
        }
        {
            Cache cache(root, 330000, 0, false, 8);
            auto checkRetention = [&](size_t expected) {
                bool reported = false;
                cache.reportRetention([&](const auto& s) {
                    reported = s.initial == 8 && s.surviving == expected && s.live == 8 &&
                               s.initialBytes && s.liveBytes && !s.indexTimeouts && !s.lockTimeouts;
                });
                if (!reported) throw std::runtime_error("segment retention accounting");
            };
            checkRetention(8);
            for (int i : {0,2,3,4,5,6,7,8}) {
                src[0] = i;
                verify(cache,key,Hit::Disk);
            }
            src[0] = 1;
            verify(cache,key,Hit::Miss);
            checkRetention(7);
        }
        // Shrinking a configured cache must not disable writes or
        // accept a partially truncated compressed record.
        {
            Cache cache(root, 210000, 0, false, 8);
            verify(cache,key,Hit::Miss);
            cache.report([](bool enabled, auto...){ if (!enabled) throw std::runtime_error("cache resize"); });
        }
        for (const auto& file : std::filesystem::directory_iterator(root))
            if (file.file_size() > 210000) throw std::runtime_error("cache limit");
        src.front() = saved;
    }
    const auto original = src;
    std::fill(src.begin(), src.end(), 0xffaa0055u);
    {
        Cache cache(legacy);
        verify(cache,key,Hit::Miss);
        cache.report([](bool enabled, auto writes, auto raw, auto packed, auto, auto, auto, auto) {
            if (!enabled || writes != 1 || packed >= raw) throw std::runtime_error("cache compression");
        });
    }
    {
        Cache cache(legacy);
        verify(cache,key,Hit::Disk);
    }
    src = original;
    const auto file = dir/"map-a.bin";
    {
        std::fstream f(file, std::ios::in | std::ios::out | std::ios::binary);
        f.seekg(-1, std::ios::end);
        auto byte = f.get();
        f.seekp(-1, std::ios::end);
        f.put(char(byte ^ 1));
    }
    {
        Cache cache(dir);
        verify(cache,key,Hit::Miss);
    }
    std::filesystem::resize_file(file, 64);
    {
        Cache cache(dir);
        verify(cache,key,Hit::Miss);
        verify(cache,{1,128,128,2,0,1},Hit::Miss);
        verify(cache,{1,128,128,3,1,1},Hit::Miss);
        verify(cache,{1,128,128,2,1,0},Hit::Miss);
        src[0] ^= 1;
        verify(cache,key,Hit::Miss);
    }
    {
        Cache disabled({}, 0, 0);
        verify(disabled,key,Hit::Miss);
        verify(disabled,key,Hit::Miss);
        Cache tiny(dir/"tiny",330000,1);
        for (int i=0; i<3; ++i) {
            src[0] = i;
            verify(tiny,key,Hit::Miss);
        }
        src[0] = 1;
        verify(tiny,key,Hit::Disk);
        tiny.report([](bool enabled, auto, auto, auto, auto, auto skipped, auto promotions, auto evicted) {
            if (!enabled || skipped || promotions || !evicted)
                throw std::runtime_error("cache promotion or eviction accounting");
        });
        src[0] = 0;
        verify(tiny,key,Hit::Miss);
    }
    std::cout << "Map cache parity, invalidation, corruption, truncation and rotation: PASS\n";
}
int main(int argc, char** argv) {
#ifdef CHECK_QT_PREVIEW
    if (argc == 3) {
        checkFirstPreview(argv[1], argv[2]);
        return 0;
    }
#endif
    if (argc != 2) return 1;
    ground_test::verifyArchiveReads();
    ground_test::verify();
    checkTerrainRestart(argv[1]);
    checkMapCache(argv[1]);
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
    preview = '#define DebugLogEnabled(flag) true\n#define DbgAlways std::printf\n#include "res/SpriteUpscale.h"\n' + source[source.index("bool WarmSpriteFilter()"):source.index("float CTexture::m_uOffset")]
    preview += r'''
#include "qtui/SpriteImage.h"
void checkFirstPreview(const char* mode, const char* output) {
    auto& pool = ro::WorkerPool::instance();
    settings.textureUpscaleAlgorithm = TextureUpscaleAlgorithm::Xbrz;
    settings.textureUpscaleFactor = 2;
    if (std::strcmp(mode, "retry") == 0 && pool.concurrency()) {
        // Keep one task queued behind occupied workers to force the initial
        // trySubmit to fail, independent of OS thread startup timing.
        std::promise<void> release;
        auto gate = release.get_future().share();
        std::vector<std::future<void>> tasks;
        for (unsigned i = 0; i <= pool.concurrency(); ++i)
            tasks.push_back(pool.submit([gate] { gate.wait(); }));
        const bool early = WarmSpriteFilter();
        release.set_value();
        for (auto& task : tasks) task.get();
        if (early) throw std::runtime_error("reported warm while pool was busy");
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!WarmSpriteFilter()) {
            if (std::chrono::steady_clock::now() >= limit)
                throw std::runtime_error("missed startup warmup was not retried");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    QImage panel(480, 200, QImage::Format_ARGB32_Premultiplied);
    panel.fill(Qt::transparent);
    for (int slot = 0; slot < 3; ++slot)
        for (int y = 25; y < 175; ++y)
            for (int x = 35 + y/8; x < 118; ++x)
                panel.setPixel(slot*160+x, y, (x+y+slot)%11 ? 0xff613248 : 0x80502614);
    int regions = 0;
    ro::qtui::PreviewTiming timing;
    const auto result = ro::qtui::upscaleSpriteImage(panel, 2, true, &regions, &timing);
    if (regions != 3 || result.size() != panel.size()*2)
        throw std::runtime_error("first preview layout changed");
    std::ofstream(output, std::ios::binary).write(reinterpret_cast<const char*>(result.constBits()), result.sizeInBytes());
    std::cout << mode << " first three-slot filter=" << timing.filter << "ms\n";
}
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
                int regions = 0;
                if (ro::qtui::upscaleSpriteImage(panel, scale, true, &regions) != actual ||
                    (algorithm == TextureUpscaleAlgorithm::Xbrz && regions != slotCount))
                    throw std::runtime_error("split preview differs");
                if (slotCount == 3) {
                    auto translucent = panel;
                    translucent.setPixel(50,53,qPremultiply(qRgba(133,75,201,138)));
                    if (ro::qtui::upscaleSpriteImage(translucent, scale, true) !=
                        ro::qtui::upscaleSpriteImage(translucent.convertToFormat(QImage::Format_ARGB32), scale, true))
                        throw std::runtime_error("row conversion changed preview alpha");
                    auto varied = panel;
                    for (int y=0; y<70; ++y)
                        for (int x=0; x<70; ++x) varied.setPixel(x,y,qPremultiply(qRgba(84,131,222,127)));
                    varied.setPixel(panel.width()-1, panel.height()-1, 0xff1155aau);
                    if (ro::qtui::upscaleSpriteImage(varied, scale, true) !=
                        ro::qtui::upscaleSpriteImage(varied, scale))
                        throw std::runtime_error("soft edges or outer pixels changed");
                }
                ro::qtui::PreviewImageCache cache;
                bool hit = false;
                const auto render = [&](const QImage& image, QSize size, unsigned tag, Qt::TransformationMode mode) {
                    return cache.render(image, size, scale, tag, mode, hit);
                };
                const auto size = panel.size() / 2;
                const auto normal = render(panel, size, 1, Qt::SmoothTransformation);
                if (hit || normal != actual.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation) ||
                    render(panel.copy(), size, 1, Qt::SmoothTransformation) != normal || !hit)
                    throw std::runtime_error("preview cache mismatch");
                auto changed = panel.copy();
                changed.setPixel(42,22,0xff119933);
                render(changed, size, 1, Qt::SmoothTransformation);
                if (hit) throw std::runtime_error("preview pixels");
                render(changed, size, 2, Qt::SmoothTransformation);
                if (hit) throw std::runtime_error("preview algorithm");
                render(changed, size, 2, Qt::FastTransformation);
                if (hit) throw std::runtime_error("preview filter");
                render(changed, panel.size(), 2, Qt::FastTransformation);
                if (hit) throw std::runtime_error("preview resize");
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
cpp.write_text(harness + body + preview + ground + checks)
exe = build / "check.exe"
# The upstream xBRZ debug hooks require MSVC. Keep assertions in the harness.
xbrz = build / "xbrz.o"
subprocess.run([args.compiler, "-std=c++17", args.optimization, "-DNDEBUG", "-c",
                str(root / "third_party/xbrz/xbrz.cpp"), "-o", str(xbrz)], check=True)
subprocess.run([args.compiler, "-std=c++17", args.optimization, str(cpp), "-I", str(root / "src"),
                str(xbrz), "-I", str(root / "third_party/xbrz"),
                "-I", str(build.parent / "_deps/map_lz4-src/lib"),
                str(build.parent / "_deps/map_lz4-src/lib/lz4.c"), *flags, "-o", str(exe)], check=True)
env = os.environ.copy()
env["PATH"] = str(Path(args.compiler).resolve().parent) + os.pathsep + env.get("PATH", "")
if args.qt:
    env["PATH"] = str(args.qt / "bin") + os.pathsep + env["PATH"]
with tempfile.TemporaryDirectory() as directory:
    if args.qt:
        images = []
        for mode in ("cold", "retry"):
            output = Path(directory) / mode
            subprocess.run([str(exe), mode, str(output)], check=True, env=env, timeout=15)
            images.append(output.read_bytes())
        if not images[0] or images[0] != images[1]:
            raise RuntimeError("warmup changed character preview pixels")
        print("Cold and retried character preview bytes match")
    subprocess.run([str(exe), directory], check=True, env=env)
