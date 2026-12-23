#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

struct LuaSkillEffectInfo;
namespace ro::tables { class State; }

namespace skillinfoz {
using Requirements = std::vector<std::pair<int,int>>;
struct Entry {
    int id = 0, cap = 0;
    std::string symbol, name;
    bool passive = false, quest = false;
    std::vector<int> costs, ranges;
    Requirements needs;
    std::map<int,Requirements> jobNeeds;

    int cost(int level) const;
    int range(int level) const;
};

// The archive uses a SKID_ prefix for this skill and its bitmap. The
// packet ID and the server symbol still refer to the same skill.
inline bool MatchesSymbol(const Entry& row, const std::string& symbol)
{
    return row.symbol == symbol || (row.id == 5068 && row.symbol == "SKID_CG_SPECIALSINGER"
        && symbol == "CG_SPECIALSINGER");
}

struct Node {
    const Entry* entry;
    int group;
    const Requirements* needs;
};

// Called once after loading the base archive's SKID table.
void Load(ro::tables::State& state);
const Entry* Find(int id);
const LuaSkillEffectInfo* Effect(int id);

struct StateIcon {
    std::string label;
    std::string path;
};
const StateIcon* FindStateIcon(const char* symbol);
std::vector<Node> Tree(int job);
}
