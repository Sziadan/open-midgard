#pragma once
#include <memory>
#include <vector>

namespace ro::maptex {
using Pixels = std::vector<unsigned int>;
using Result = std::shared_ptr<const Pixels>;
enum class Hit { Miss, Memory, Disk };

}
