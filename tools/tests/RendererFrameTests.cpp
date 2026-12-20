#include <cstdio>
#include <cmath>
#include "../../src/render/FogRange.h"
#include <vector>

#define FRAME_QUEUES(X) \
    X(m_actorSprites) X(m_mapFaces) \
    X(m_rpFaceList) X(m_rpLMGroundList) X(m_rpLMLightList) X(m_rpRawList) \
    X(m_rpAlphaDepthList) X(m_rpAlphaList) X(m_rpAlphaNoDepthList) \
    X(m_rpEmissiveDepthList) X(m_rpEmissiveList) X(m_rpEmissiveNoDepthList) \
    X(m_rpAlphaOPSortedList) X(m_rpRawAlphaList) X(m_rpRawEmissiveList) \
    X(m_rpLmList) X(m_rpAlphaOPList) X(m_rpAlphaOPNoDepthList) X(m_vertBuffer)

struct Device {
    bool ready = true;
    bool prepared = false;
    bool beganPrepared = false;
    bool BeginScene() {
        beganPrepared = prepared;
        prepared = false;
        return ready;
    }
    void EndScene() {}
};
struct CRenderer {
    Device* m_renderDevice = nullptr;
#define QUEUE(name) std::vector<int> name;
    FRAME_QUEUES(QUEUE)
#undef QUEUE
    std::vector<int> m_rpNullFaceList{1}, m_rpQuadFaceList{1}, m_rpLmQuadFaceList{1};
    std::vector<int>::iterator m_rpNullFaceListIter = m_rpNullFaceList.end();
    std::vector<int>::iterator m_rpQuadFaceListIter = m_rpQuadFaceList.end();
    std::vector<int>::iterator m_rpLmQuadFaceListIter = m_rpLmQuadFaceList.end();
    int m_waterFaces = 3, m_shadowFaces = 4;
    int drawnAuras = 0;
    void ApplyFogState() {}
    int PrepareRenderList() { m_renderDevice->prepared = true; return 0; }
    void FlushRenderList(int) {
        drawnAuras += static_cast<int>(m_rpAlphaOPSortedList.size());
        DiscardRenderList();
    }
    void DiscardRenderList();
    bool DrawScene();
};
#include "RendererFrameBodies.inc"

int main()
{
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        if (!ok) { std::fprintf(stderr, "FAIL: %s\n", name); ++failures; }
    };
    using ro::fog::PlaneDistance;
    using ro::fog::ZoomOffset;
    check(ZoomOffset(150) == 0 && ZoomOffset(420) == 0 && ZoomOffset(500) == 0,
        "close, indoor and standard zoom preserve Ref fog planes");
    check(PlaneDistance(0, 0) == 10 && PlaneDistance(1, 0) == 1500, "Ref plane conversion");
    // Prontera's white fog should stay at the same strength over the
    // character and a point 120 units farther away during zoom and return.
    for (float distance : {500.f, 550.5f, 700.f, 900.f, 641.2f, 500.f}) {
        const float offset = ZoomOffset(distance);
        const float start = PlaneDistance(0.23f, offset);
        const float end = PlaneDistance(0.9f, offset);
        for (float delta : {0.f, 120.f}) {
            const float amount = (distance + delta - start) / (end - start);
            check(std::fabs(amount - (500.f + delta - 352.7f) / 998.3f) < 1e-6f,
                "zoom preserves fog strength and distance falloff");
        }
    }
    using ro::fog::AdaptRange;
    for (float start : {0.20f, 0.23f, 0.40f}) {
        const auto mild = AdaptRange(start, 0.90f);
        check(mild.start == start && mild.end == 0.90f, "light map fog remains unchanged");
    }
    const auto dungeon = AdaptRange(0.0f, 0.5f);
    check(dungeon.end == 0.5f, "Izlude Dungeon retains its full fog distance");
    for (float distance : {500.f, 550.f, 700.f, 900.f}) {
        const float offset = ZoomOffset(distance);
        const float start = PlaneDistance(dungeon.start, offset);
        const float end = PlaneDistance(dungeon.end, offset);
        const float amount = (distance - start) / (end - start);
        check(amount > 0.32f && amount < 0.34f, "dense fog stays near one-third over the player");
        check((distance + 120 - start) / (end - start) > 0.60f, "distant objects retain strong haze");
    }
    const auto veins = AdaptRange(0.1f, 0.1f);
    check(PlaneDistance(veins.start, 0) < 500 && PlaneDistance(veins.end, 0) > 500,
        "near hard cutoff becomes a visible gradient");
    const auto tower = AdaptRange(0.5f, 0.5f);
    check(tower.start == 0.5f && tower.end == 0.5f, "distant cutoff stays unchanged");
    Device device;
    CRenderer renderer;
    renderer.m_renderDevice = &device;
#define ENQUEUE(name) renderer.name.push_back(1);
    FRAME_QUEUES(ENQUEUE)
#undef ENQUEUE
    device.ready = false;
    check(!renderer.DrawScene(), "failed BeginScene is reported");
#define EMPTY(name) check(renderer.name.empty(), #name " does not survive a failed frame");
    FRAME_QUEUES(EMPTY)
#undef EMPTY
    check(!renderer.m_waterFaces && !renderer.m_shadowFaces, "discard resets transparent counters");
    check(renderer.m_rpNullFaceListIter == renderer.m_rpNullFaceList.begin()
        && renderer.m_rpQuadFaceListIter == renderer.m_rpQuadFaceList.begin()
        && renderer.m_rpLmQuadFaceListIter == renderer.m_rpLmQuadFaceList.begin(),
        "failed frame resets primitive pools");
    renderer.m_rpAlphaOPSortedList.push_back(1);
    device.ready = true;
    check(renderer.DrawScene(), "next frame draws successfully");
    check(device.beganPrepared, "render lists are prepared before the device wait");
    check(renderer.drawnAuras == 1, "next frame draws one aura rather than a doubled additive flash");
    renderer.m_renderDevice = nullptr;
    renderer.m_rpAlphaOPSortedList.push_back(1);
    check(!renderer.DrawScene() && renderer.m_rpAlphaOPSortedList.empty(), "missing device also discards queued aura");
    return failures ? 1 : 0;
}
