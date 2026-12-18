// Test the renderer's actual run builder without a GPU. Expand every
// strip and compare the indexed triangle stream, including all attributes.
#include "render/SceneBatch.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <type_traits>
#include <vector>

using DWORD = unsigned;
constexpr DWORD D3DFVF_TLVERTEX = 1, kLmFvf = 2;
constexpr int D3DPT_TRIANGLELIST = 3, D3DPT_TRIANGLESTRIP = 4;
struct tlvertex3d { unsigned fields[8]; };
struct lmtlvertex3d { unsigned fields[10]; };

static void check(bool ok) {
    if (!ok) throw std::runtime_error("scene run changed geometry or state");
}

struct IRenderDevice {
    std::vector<unsigned> stream;
    int calls = 0, direct = 0;
    void DrawIndexedPrimitive(int type, DWORD format, const void* vertices, DWORD count,
                              const unsigned short* indices, DWORD n, int) {
        check(type == D3DPT_TRIANGLELIST);
        ++calls;
        const auto stride = format == kLmFvf ? 10 : 8;
        for (DWORD i = 0; i < n; ++i) {
            unsigned index = indices ? indices[i] : i;
            check(index < count);
            const auto* v = static_cast<const unsigned*>(vertices) + stride * index;
            stream.insert(stream.end(), v, v + stride);
        }
    }
    void DrawPrimitive(int type, DWORD format, const void* vertices, DWORD count, int) {
        DrawIndexedPrimitive(type, format, vertices, count, nullptr, count, 0);
    }
};
struct RPFace {
    int primType = D3DPT_TRIANGLELIST, numVerts = 3, tex = 1, mtPreset = 0, cullMode = 0;
    tlvertex3d* verts = nullptr;
    unsigned short* indices = nullptr;
    static void DrawPri(RPFace*, IRenderDevice& d) { ++d.direct; }
};
struct RPLmFace {
    int primType = D3DPT_TRIANGLESTRIP, numVerts = 4, tex = 1, tex2 = 2;
    lmtlvertex3d* lmverts = nullptr;
    unsigned short* indices = nullptr;
    static void DrawPri(RPLmFace*, IRenderDevice& d) { ++d.direct; }
};
#include "SceneBatchBodies.inc"

int main() {
    IRenderDevice device;
    constexpr size_t count = ro::scene::maxFaces + 2;
    std::vector<RPLmFace> tiles(count);
    std::vector<lmtlvertex3d> vertices(count * 4);
    std::vector<RPLmFace*> faces;
    std::vector<unsigned> expected;
    unsigned serial = 0;
    for (size_t i = 0; i < count; ++i) {
        auto& f = tiles[i];
        f.lmverts = &vertices[i*4];
        faces.push_back(&f);
        for (int j = 0; j < 4; ++j)
            for (auto& field : f.lmverts[j].fields) field = ++serial;
        for (int j : {0,1,2,1,3,2})
            for (auto field : f.lmverts[j].fields) expected.push_back(field);
    }
    for (size_t i = 0; i < count;) i = DrawSceneRun(device, faces, i, true);
    check(device.calls == 2 && device.direct == 0 && device.stream == expected);
    tiles[1].tex2++;
    check(DrawSceneRun(device, faces, 0, true) == 1 && device.direct == 1);

    RPFace a, b;
    tlvertex3d tri[6]{};
    for (auto& v : tri) for (auto& field : v.fields) field = ++serial;
    a.verts = tri;
    b.verts = tri+3;
    std::vector<RPFace*> objects{&a, &b};
    device.stream.clear();
    check(DrawSceneRun(device, objects, 0, true) == 2 && device.stream.size() == 48);
    check(!std::memcmp(device.stream.data(), tri, sizeof(tri)));
    check(DrawSceneRun(device, objects, 0, false) == 1);
    for (auto field : {&RPFace::tex, &RPFace::mtPreset, &RPFace::cullMode, &RPFace::primType, &RPFace::numVerts}) {
        ++(b.*field);
        check(DrawSceneRun(device, objects, 0, true) == 1);
        --(b.*field);
    }
    struct Blend { RPFace* face; int srcBlend, destBlend; };
    std::vector<Blend> sorted{{&b, 1, 2}, {&a, 1, 2}, {&a, 1, 3}, {&b, 2, 3}};
    device.stream.clear();
    check(DrawSceneRun(device, sorted, 0, true) == 2 && device.stream.size() == 48);
    check(!std::memcmp(device.stream.data(), tri+3, sizeof(tri)/2));
    check(!std::memcmp(device.stream.data()+24, tri, sizeof(tri)/2));
    const auto direct = device.direct;
    check(DrawSceneRun(device, sorted, 2, true) == 3 && device.direct == direct+1);
    unsigned short index = 0;
    b.indices = &index;
    check(DrawSceneRun(device, objects, 0, true) == 1);
    check(DrawSceneRun(device, objects, 1, true) == 2 && device.direct == direct+3);
}
