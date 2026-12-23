#pragma once

#include "res/WorldRes.h"
#include <unordered_map>

namespace effecttool {
constexpr int effectId = 974;

struct Emitter {
    std::string texture;
    vector3d pos{}, radius{}, dir1{}, dir2{}, gravity{}, angles{};
    float color[4]{255,255,255,255};
    float rate[2]{1,1}, size[2]{1,1}, life[2]{1,1}, scale[2]{1,1};
    float speed = 0;
    int count = 1, src = 5, dest = 2;
    bool fixed = false, depth = true, permanent = false;
    unsigned seed = 0;

    float bounds() const;
};

using Emitters = std::unordered_map<const C3dWorldRes::effectSrcInfo*, Emitter>;
Emitters load(const C3dWorldRes& world);
}
