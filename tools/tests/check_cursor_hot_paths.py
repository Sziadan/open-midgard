"""Check production cursor motion selection and per-ray terrain overlap handling."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def extract(path, start, end):
    text = (Path(__file__).resolve().parents[2] / "src/gamemode" / path).read_text(encoding="utf-8")
    first = text.index(start)
    return text[first:text.index(end, first)]


harness = r"""
#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>

using u32 = unsigned;
struct CMotion {};
struct CActRes {
    std::vector<std::vector<CMotion>> actions{{CMotion{}}, {CMotion{}, CMotion{}, CMotion{}}, {}};
    int GetMotionCount(int action) const { return static_cast<int>(actions.at(action).size()); }
    float GetDelay(int) const { return 1.0f; }
    const CMotion* GetMotion(int action, int index) const { return &actions.at(action).at(index); }
};

struct matrix {};
struct C3dAttr { int m_width = 12, m_height = 10; };
static int probes;
static float depths[10][12];
bool TestAttrCellHit(const C3dAttr*, const matrix&, int x, int y, float, float, float* depth) {
    assert(x >= 0 && x < 12 && y >= 0 && y < 10);
    ++probes;
    *depth = depths[y][x];
    return *depth != 0;
}
"""

checks = r"""
int main() {
    CActRes act;
    u32 key = 123;
    assert(!ResolveCursorMotion(nullptr, 1, 0, key) && key == 0);
    assert(!ResolveCursorMotion(&act, 2, 0, key) && key == 2);
    for (int action : {-1, 0, 3})
        assert(ResolveCursorMotion(&act, action, 100, key) == act.GetMotion(0, 0) && key == 0);
    for (unsigned tick = 0; tick < 720; ++tick) {
        const unsigned frame = tick / 24 % 3;
        assert(ResolveCursorMotion(&act, 1, tick, key) == act.GetMotion(1, frame));
        assert(key == (65536u | frame));
    }

    C3dAttr attr;
    MissedCellRegion miss;
    float depth = 1;
    int x = -1, y = -1;
    auto search = [&](int cx, int cy, int radius) {
        probes = 0;
        return SearchAttrCellRegion(&attr, matrix{}, cx, cy, radius, 0, 0, &depth, &x, &y, miss);
    };
    assert(!search(0, 0, 1) && probes == 4); // Map boundary.
    assert(!search(1, 0, 1) && probes == 2);
    assert(!search(2, 1, 1) && probes == 5);
    assert(!search(5, 5, 4) && probes == 75);
    assert(!search(5, 5, 1) && probes == 0);

    // All newly exposed cells still participate in closest-depth selection.
    // Equal depths keep the first cell in traversal order.
    depths[4][7] = .8f;
    depths[5][7] = depths[6][7] = .3f;
    assert(search(6, 5, 1) && probes == 3 && x == 7 && y == 5);
    miss = {}; // The next pick must reconsider the same terrain.
    depths[5][5] = .1f;
    assert(search(5, 5, 1) && probes == 9 && x == 5 && y == 5);
    std::cout << "Cursor motion and terrain overlap checks passed\n";
}
"""

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default="g++")
    args = parser.parse_args()
    motion = extract("CursorRenderer.cpp", "const CMotion* ResolveCursorMotion(", "bool DrawResolvedCursorActionAt(")
    region = extract("View.cpp", "struct MissedCellRegion", "} // namespace")
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory) / "cursor.cpp"
        binary = Path(directory) / "cursor.exe"
        source.write_text(harness + motion + region + checks, encoding="utf-8")
        subprocess.run([args.cxx, "-std=c++17", "-O2", str(source), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
