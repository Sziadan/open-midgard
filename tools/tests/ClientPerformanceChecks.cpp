// Standalone: g++ -O3 -std=c++17 -pthread -Isrc tools/tests/ClientPerformanceChecks.cpp
#ifdef NDEBUG
#undef NDEBUG // Keep verification enabled in release test builds.
#endif
#include "core/WorkerPool.h"
#include "ui/ItemGridOrder.h"
#include "world/MapVisibilityGrid.h"
#include "world/SpritePixels.h"
#include "world/StatusStateIconMap.h"
#include <atomic>
#include <cassert>
#include <iostream>
#include <random>

struct Matrix { float m[4][3]; };
struct Object { float x, y, z, radius; };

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
    size_t queries = 0, visible = 0;
    for (int frame = 0; frame < 500; ++frame) {
        const float yaw = 3.14f*f(rng), pitch = 1.4f*std::fabs(f(rng));
        const float c = std::cos(yaw), s = std::sin(yaw), u = std::cos(pitch), v = std::sin(pitch);
        Matrix view{{{c,s*v,-s*u},{0,u,v},{s,-c*v,c*u},{p(rng),p(rng)*0.2f,p(rng)}}};
        float hpc = 1500.f + 1000*f(rng), vpc = (frame % 2 ? -1 : 1)*hpc;
        const auto* ids = grid.query(objects.size(), view, hpc, vpc, 640, 360, 1280, 720, 32, 10, 6000);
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

int main() {
    checkStatusLookup();
    checkItemOrder();
    checkWorkers();
    checkSpritePixels();
    checkGrid();
}
