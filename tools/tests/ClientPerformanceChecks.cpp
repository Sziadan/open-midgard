// Standalone: g++ -O3 -std=c++17 -pthread -Isrc tools/tests/ClientPerformanceChecks.cpp
#ifdef NDEBUG
#undef NDEBUG // Keep verification enabled in release test builds.
#endif
#include "core/WorkerPool.h"
#include "core/MapDirectoryCache.h"
#include <chrono>
#include "core/FrameTimes.h"
#include "render3d/TextureCopy.h"
#include "render3d/MapMipmaps.h"
#include "render3d/ZoomDetail.h"
#include "render3d/SsaoActorTiles.h"
#include "ui/ItemGridOrder.h"
#include "world/ActorSpriteDepth.h"
#include "world/MapVisibilityGrid.h"
#include "world/ModelAnimationClock.h"
#include "world/SpritePixels.h"
#include "world/StatusStateIconMap.h"
#include <atomic>
#include <cassert>
#include <iostream>
#include <random>

struct Matrix { float m[4][3]; };
struct Object { float x, y, z, radius; };

static void checkSsaoActorTiles() {
    ro::ssao::ActorTiles tiles;
    for (auto row : tiles.rows) assert(row == 0);

    // A small actor on a tile boundary must protect taps on both sides.
    tiles.include(959, 539, 961, 541, 1920, 1080, 2880, 1620);
    assert(tiles.rows[7] == 0x18000u && tiles.rows[8] == 0x18000u);
    assert(tiles.rows[6] == 0 && tiles.rows[9] == 0);
    // At half scale a tap 25 scene pixels away spans 50 logical pixels.
    tiles.include(100, 100, 101, 101, 1920, 1080, 960, 540);
    assert((tiles.rows[0] & 7u) == 7u && (tiles.rows[2] & 7u) == 7u);
    assert(tiles.rows[7] == 0x18000u);
    tiles.include(-10, 1070, 1930, 1090, 1920, 1080, 1920, 1080);
    assert(tiles.rows[15] == 0xffffffffu);
    tiles.include(0, 0, 0, 0, 1920, 1080, 0, 0);
    for (auto row : tiles.rows) assert(row == 0xffffffffu);
}

static void checkWorkers() {
    auto& pool = ro::WorkerPool::instance();
    std::array<std::atomic<int>, 103> writes{};
    pool.rows(103, 16, [&](int first, int last) {
        pool.submit([&] {
            for (int i = first; i < last; ++i) ++writes[i];
        }).get();
    });
    for (auto& n : writes) assert(n == 1);
    std::atomic<int> finished{0};
    try {
        pool.rows(101, 16, [&](int first, int last) {
            finished += last - first;
            if (first == 0) throw 42;
        });
        assert(false);
    } catch (int value) {
        assert(value == 42 && finished == 101);
    }
}

static void checkGrid() {
    std::mt19937 rng(31);
    std::uniform_real_distribution<float> p(-4000, 4000), f(-1, 1);
    std::vector<Object> objects;
    ro::MapVisibilityGrid grid;
    for (int i = 0; i < 12000; ++i) {
        Object a{p(rng), p(rng)*0.05f, p(rng), 1.f + 80*std::fabs(f(rng))};
        objects.push_back(a);
        grid.add(a.x, a.y, a.z, a.radius, i % 101 == 0);
    }
    assert(!grid.query(1, Matrix{}, 1, 1, 0, 0, 1, 1, 32, 10, 6000));
    // A changed viewport between preflight and drawing must invalidate the result.
    ro::MapVisibilityGrid test;
    Matrix identity{{{1,0,0},{0,1,0},{0,0,1},{0,0,0}}};
    for (int i = 0; i < 600; ++i) test.add(i ? 5000 : 800, 0, 1000, 1, false);
    auto query = [&](int width, int count) {
        return test.query(count, identity, 1000, 1000, 0, 0, width, 720, 32, 10, 6000);
    };
    assert(query(640, 600)->empty());
    assert(*query(1280, 600) == std::vector<size_t>{0});
    test.add(0, 0, 0, 1, true);
    assert((*query(1280, 601) == std::vector<size_t>{0, 600}));
    size_t queries = 0, visible = 0;
    for (int frame = 0; frame < 500; ++frame) {
        const float yaw = 3.14f*f(rng), pitch = 1.4f*std::fabs(f(rng));
        const float c = std::cos(yaw), s = std::sin(yaw), u = std::cos(pitch), v = std::sin(pitch);
        Matrix view{{{c,s*v,-s*u},{0,u,v},{s,-c*v,c*u},{p(rng),p(rng)*0.2f,p(rng)}}};
        float hpc = 1500.f + 1000*f(rng), vpc = (frame % 2 ? -1 : 1)*hpc;
        const auto* ids = grid.query(objects.size(), view, hpc, vpc, 640, 360, 1280, 720, 32, 10, 6000);
        assert(ids == grid.query(objects.size(), view, hpc, vpc, 640, 360, 1280, 720, 32, 10, 6000));
        if (!ids) continue;
        ++queries;
        assert(std::is_sorted(ids->begin(), ids->end()));
        assert(std::adjacent_find(ids->begin(), ids->end()) == ids->end());
        for (size_t i = 0; i < objects.size(); ++i) {
            const auto& a = objects[i];
            auto clip = [&](int j) {
                return a.x*view.m[0][j]+a.y*view.m[1][j]+a.z*view.m[2][j]+view.m[3][j];
            };
            const float z = clip(2);
            if (z < 10-a.radius || z > 6000+a.radius) continue;
            const float x = 640+clip(0)*hpc/z, y = 360+clip(1)*vpc/z;
            const float r = std::max(32.f,a.radius*(hpc/z));
            if (x >= -r && x <= 1280+r && y >= -r && y <= 720+r) {
                ++visible;
                assert(std::binary_search(ids->begin(),ids->end(),i));
            }
        }
    }
    assert(queries > 100 && visible > 1000);
    std::cout << queries << " grid queries, " << visible << " visible objects preserved\n";
}

static void checkSpritePixels() {
    struct Rect { int left, top, right, bottom; };
    std::mt19937 rng(121);
    for (int w : {1, 17, 128, 512}) {
        const int h = w + 3;
        std::vector<unsigned> pixels(w*h);
        Rect actual{};
        assert(!ro::FindOpaqueBounds(pixels.data(), w, h, &actual));
        Rect expected{w,h,0,0};
        for (int i = 0; i < w*h; ++i) {
            if (rng()%5 && i != w*h/2) continue;
            pixels[i] = rng() | 0x01000000u;
            expected.left = std::min(expected.left, i%w);
            expected.right = std::max(expected.right, i%w+1);
            expected.top = std::min(expected.top, i/w);
            expected.bottom = std::max(expected.bottom, i/w+1);
        }
        assert(ro::FindOpaqueBounds(pixels.data(), w, h, &actual));
        assert(actual.left == expected.left && actual.right == expected.right);
        assert(actual.top == expected.top && actual.bottom == expected.bottom);
        auto reference = pixels;
        for (auto& pixel : reference) {
            const unsigned alpha = pixel >> 24;
            if (!alpha || alpha == 255) continue;
            unsigned result = alpha << 24;
            for (int shift : {0, 8, 16}) {
                const unsigned channel = (pixel >> shift) & 255;
                result |= std::min(255u, (channel*255 + alpha/2)/alpha) << shift;
            }
            pixel = result;
        }
        auto bounded = pixels;
        ro::UnpremultiplySprite(bounded.data(), w, actual);
        assert(bounded == reference);
        ro::UnpremultiplyPixels(pixels);
        assert(pixels == reference);

        // A padded sprite can contain RGB data under fully transparent pixels.
        const int stride = w + 11;
        std::vector<unsigned> padded(stride * (h + 9), 0x00123456u);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                padded[(y + 3) * stride + x + 7] = rng() | 0x01000000u;
        assert(ro::FindOpaqueBounds(padded.data(), stride, h + 9, &actual));
        auto full = padded;
        ro::UnpremultiplyPixels(full);
        ro::UnpremultiplySprite(padded.data(), stride, actual);
        assert(padded == full);
    }
}

static void checkItemOrder() {
    struct Item {
        unsigned m_itemIndex, id;
        bool visible;
        unsigned GetItemId() const { return id; }
    };
    ro::item::ItemGridOrder<Item> cache;
    std::vector<Item> items;
    auto verify = [&] {
        std::vector<const Item*> expected;
        for (auto& item : items) if (item.visible) expected.push_back(&item);
        std::sort(expected.begin(), expected.end(), [](auto a, auto b) {
            if (a->m_itemIndex != b->m_itemIndex) return a->m_itemIndex < b->m_itemIndex;
            return a->id < b->id;
        });
        assert(cache.get(items, [](const Item& item) { return item.visible; }) == expected);
    };
    verify();
    for (unsigned i = 0; i < 600; ++i) items.push_back({599 - i, i, true});
    verify();
    items = std::vector<Item>(items);
    verify();
    std::swap(items[0], items[1]);
    verify();
    items[2].visible = false;
    verify();
    items[2].visible = true;
    items[3].visible = false;
    verify();
    items[0].m_itemIndex = items[1].m_itemIndex;
    verify();
    std::swap(items[0].id, items[1].id);
    verify();
    items.clear();
    verify();
}

static void checkStatusLookup() {
    for (const auto& entry : kStatusStateIconEntries) {
        assert(FindStatusStateIcon(entry.priority, entry.status) == &entry);
        assert(FindStatusStateIconByStatus(entry.status) == &entry);
        for (int p = 0; p < 4; ++p)
            if (p != entry.priority) assert(!FindStatusStateIcon(p, entry.status));
    }
    assert(!FindStatusStateIconByStatus(-1));
    assert(!FindStatusStateIconByStatus(46));
    assert(!FindStatusStateIconByStatus(100000));
}

static void checkModelAnimation() {
    for (unsigned fps : {15, 30, 60, 144, 300, 577}) {
        for (unsigned stride : {1, 2, 4, 8}) {
            ModelAnimationClock clock;
            const unsigned start = 0xffffff00u;
            clock.start(start);
            int pose = 0;
            for (unsigned i = stride; i < fps; i += stride)
                pose = clock.sample(start + i * 1000 / fps, pose, 2, 1000, 1.f / 3);
            assert(clock.sample(start + 1000, pose, 2, 1000, 1.f / 3) == 980);
        }
    }
    ModelAnimationClock clock;
    clock.start(0);
    assert(clock.sample(1000, 3, 1, 100, 1.f / 3) == 69);
    assert(clock.sample(2000, 69, 1, 100, 1.f / 3) == 69);
    assert(clock.sample(3000, 5, 2, 100, 0.f) == 5);
    assert(clock.sample(4000, 5, 2, 100, .001f) == 5);
    assert(clock.sample(5000, 0, 2, 0, 1.f) == 0);
}

static void checkTextureCopies() {
    std::mt19937 random(22);
    for (unsigned n = 0; n <= 259; ++n) {
        unsigned src[264], dst[264];
        std::fill_n(dst, 264, 0xdeadbeefu);
        for (unsigned i = 0; i < n; ++i)
            src[i+1] = i % 2 ? random() : ((i & 255) << 24) | 0x00ff00ffu;
        for (auto threshold : {0u, 1u, 128u, 208u, 255u, 256u}) {
            for (unsigned base = 0; base < n; base += 32) {
                unsigned expected = 0;
                const auto bits = std::min(32u, n - base);
                for (unsigned i = 0; i < bits; ++i)
                    if ((src[base + 1 + i] >> 24) >= threshold) expected |= 1u << i;
                assert(ro::texture::coverageWord(src + base + 1, bits, threshold) == expected);
            }
        }
        // Vary the split across both sides of the base/mip boundary.
        for (bool skip : {false, true}) {
            const int base = int(n * 3 / 4);
            for (int split = 0; split <= int(n); ++split) {
                ro::texture::copyMapRange(dst+3, src+1, base, src+1+base, skip, 0, split);
                ro::texture::copyMapRange(dst+3, src+1, base, src+1+base, skip, split, int(n));
                for (int i = 0; i < int(n); ++i) {
                    const unsigned pixel = src[i+1];
                    const bool keyed = !skip && i < base && (pixel & 0x00ffffffu) == 0x00ff00ffu;
                    assert(dst[i+3] == (keyed ? 0u : pixel));
                }
            }
        }
        ro::texture::copyKeyed(dst+3, src+1, n);
        for (unsigned i = 0; i < n; ++i) {
            const unsigned p = src[i+1];
            assert(dst[i+3] == ((p & 0x00ffffffu) == 0x00ff00ffu ? 0u : p));
        }
        assert(dst[2] == 0xdeadbeefu && dst[n+3] == 0xdeadbeefu);
    }
}

static void checkActorFeet() {
    // Project a point two world units toward the camera on a level floor.
    // Its depth must be behind the toes, including away from screen center.
    constexpr float focal = 900, center = 540;
    for (float distance : {75.f, 180.f, 450.f}) {
        for (float pitch : {0.35f, 0.75f, 1.1f}) {
            const float c = std::cos(pitch), s = std::sin(pitch);
            for (float offset : {-0.12f, 0.f, 0.12f}) {
                const float anchorY = center + focal * offset;
                const UprightSpriteDepth depth(anchorY, 1 / distance, center, focal, c, s);
                const float floorZ = distance - 2 * c;
                const float toesY = center + focal * (distance * offset + 2 * s) / floorZ;
                const float toes = depth.atActorCorner(toesY);
                const float eyeHeight = distance * (s + offset * c);
                const float raisedRingZ = floorZ * (eyeHeight - 1) / eyeHeight;
                const float ring = ActorSpriteDepth(GroundRingDepthScale(eyeHeight, -1) / raisedRingZ, 0.2f);
                assert(toes < ring);
                assert(ring < ActorSpriteDepth(1 / floorZ, 0.1f));
                assert(toes > ActorSpriteDepth(1 / distance, 5));
                assert(depth.atActorCorner(anchorY) == depth.at(anchorY));
                assert(depth.atActorCorner(anchorY - 100) == depth.at(anchorY - 100));
            }
        }
    }
    const UprightSpriteDepth low(center, 0.01f, center, focal, 1, 0.001f);
    assert(low.atActorCorner(center + 100) == ActorSpriteDepth(low.baseOow, 5));
}

static void checkMapDirectoryCache() {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() /
        ("midgard-dir-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    assert(fs::create_directory(root / "Texture"));
    ro::MapDirectoryCache::Snapshot snapshot;
    assert(!ro::MapDirectoryCache::active());
    {
        ro::MapDirectoryCache cache(&snapshot);
        assert(cache.lookup(root, "tExTure") == fs::path("Texture"));
        assert(!cache.lookup(root, "model"));
        assert(fs::create_directory(root / "MODEL"));
        {
            ro::MapDirectoryCache nested;
            assert(ro::MapDirectoryCache::active() == &nested);
            assert(nested.lookup(root, "model") == fs::path("MODEL"));
        }
        assert(ro::MapDirectoryCache::active() == &cache);
        assert(!cache.lookup(root, "model"));
    }
    assert(!ro::MapDirectoryCache::active());
    {
        ro::MapDirectoryCache resumed(&snapshot);
        assert(resumed.lookup(root, "texture") == fs::path("Texture"));
        assert(!resumed.lookup(root, "model"));
    }
    assert(!ro::MapDirectoryCache::active());
    assert(fs::remove(root / "Texture"));
    assert(fs::remove(root / "MODEL"));
    assert(fs::remove(root));
}

int main() {
    checkMapDirectoryCache();
    {
        using namespace ro::zoom;
        assert(detail(150) == 0 && detail(500) == 0 && detail(600) == 0.5f);
        assert(detail(700) == 1 && detail(800) == 1);
        assert(bias(1, 0) == 0 && bias(1, steps) == -0.24f);
        unsigned last = 0;
        for (int distance = 150; distance <= 700; ++distance) {
            const auto step = bucket(detail(float(distance)));
            assert(step <= steps && step >= last && step - last <= 1);
            assert(bias(1, step) <= bias(1, last));
            assert(bias(0, step) == 0.45f && bias(2, step) == -0.45f);
            last = step;
        }
    }
    checkActorFeet();
    checkTextureCopies();
    {
        const unsigned keyed[] = {0xffff00ff, 0xff228844, 0, 0xff228844};
        assert(ro::mips::build(keyed, 2, 2, 2, true) == std::vector<unsigned>{0x80228844});
        // Check the packed opaque average against per-channel arithmetic,
        // including channel carries, padding, and keyed opaque magenta.
        std::mt19937 rng(37);
        for (int i = 0; i < 2048; ++i) {
            unsigned block[6];
            for (auto& pixel : block) pixel = 0xff000000u | rng();
            unsigned expected = 0xff000000u;
            for (unsigned shift : {0u, 8u, 16u}) {
                unsigned sum = 2;
                for (int j : {0, 1, 3, 4}) sum += (block[j] >> shift) & 255u;
                expected |= (sum / 4) << shift;
            }
            assert(ro::mips::build(block, 2, 2, 3, false).front() == expected);
        }
        const unsigned masked[] = {0xffff00ff, 0xff228844, 0xff228844, 0xff228844};
        assert(ro::mips::build(masked, 2, 2, 2, true).front() == 0xbf228844);
        for (unsigned w = 1; w <= 35; ++w) for (unsigned h = 1; h <= 35; ++h) {
            std::vector<unsigned> flat((w+1)*h, 0xffabcdef);
            for (unsigned y = 0; y < h; ++y) flat[y*(w+1)+w] = 0;
            const auto chain = ro::mips::build(flat.data(), w, h, w+1, false);
            size_t pixels = 0;
            for (unsigned i = 1; i < ro::mips::levels(w,h); ++i)
                pixels += (std::max)(1u,w>>i) * (std::max)(1u,h>>i);
            assert(chain.size() == pixels);
            assert(ro::mips::pixelCount(w, h) == pixels);
            for (auto color : chain) assert(color == 0xffabcdef);
        }
    }
    checkSsaoActorTiles();
    checkModelAnimation();
    checkStatusLookup();
    checkItemOrder();
    checkWorkers();
    checkSpritePixels();
    ro::FrameTrace trace;
    trace.start({});
    assert(!trace.active);
    const auto previous = ro::FrameTrace::Clock::now() - std::chrono::milliseconds(25);
    trace.start(previous);
    assert(trace.active && trace.ms[ro::FrameTrace::Loop] >= 25);
    trace.mark(ro::FrameTrace::Events);
    trace.mark(ro::FrameTrace::World);
    double sum = 0;
    for (double ms : trace.ms) sum += ms;
    assert(std::fabs(sum - std::chrono::duration<double, std::milli>(trace.last - previous).count()) < 1e-6);
    trace.packets = 10;
    trace.loading = true;
    trace.start(trace.last);
    assert(!trace.packets && !trace.loading && trace.ms[ro::FrameTrace::World] == 0);
    ro::FrameTimes times;
    for (unsigned i = 1000; i; --i) assert(!times.add(i));
    times.flush([](auto n, auto avg, auto p50, auto p95, auto p99, auto p999, auto peak,
                   auto over8, auto over16, auto over33) {
        assert(n == 1000 && avg == 500.5 && p50 == 500 && p95 == 950 && p99 == 990);
        assert(p999 == 999 && peak == 1000 && over8 == 992 && over16 == 984 && over33 == 967);
    });
    assert(!times.count && !times.sum && !times.over8);
    for (unsigned i = 1; i <= times.capacity; ++i)
        assert(times.add(1.0) == (i == times.capacity));
    times.flush([](auto n, auto avg, auto...){ assert(n == 2048 && avg == 1.0); });
    checkGrid();
}
