// Skill.cpp - Skill data and usage logic
#include "Skill.h"
#include "SkillInfoz.h"
#include "core/File.h"
#include "lua/ArchiveTables.h"
#include "core/SourceTextCodec.h"
#include "DebugLog.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <memory>
#include <sstream>
#include <vector>

namespace {

#include "SkillEnumIdTable.inc"
#include "SourceSkillNames.inc"

constexpr const char* kUiKorPrefix =
    "texture\\"
    "\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA"
    "\\";

std::string TrimAscii(const std::string& value)
{
    const auto isSpace = [](unsigned char ch) {
        return std::isspace(ch) != 0;
    };

    size_t begin = 0;
    while (begin < value.size() && isSpace(static_cast<unsigned char>(value[begin]))) {
        ++begin;
    }

    size_t end = value.size();
    while (end > begin && isSpace(static_cast<unsigned char>(value[end - 1]))) {
        --end;
    }

    return value.substr(begin, end - begin);
}

std::string ToLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        if (ch >= 'A' && ch <= 'Z') {
            return static_cast<char>(ch - 'A' + 'a');
        }
        return static_cast<char>(ch);
    });
    return value;
}

bool ReadSkillLines(const char* path, std::vector<std::string>& outLines)
{
    outLines.clear();
    int size = 0;
    const std::unique_ptr<unsigned char[]> bytes(g_fileMgr.GetData(path, &size));
    if (!bytes || size <= 0) {
        return false;
    }

    std::istringstream stream(std::string(reinterpret_cast<const char*>(bytes.get()),
        static_cast<std::size_t>(size)));
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        outLines.push_back(line);
    }

    return true;
}

std::vector<std::string> SplitHashTokens(const std::string& line)
{
    std::vector<std::string> out;
    std::string current;
    for (char ch : line) {
        if (ch == '#') {
            out.push_back(current);
            current.clear();
            continue;
        }
        current.push_back(ch);
    }
    if (!current.empty()) {
        out.push_back(current);
    }
    return out;
}

} // namespace

CSkillMgr::CSkillMgr()
    : m_loaded(false)
{
}

CSkillMgr::~CSkillMgr() = default;

bool CSkillMgr::EnsureLoaded()
{
    if (m_loaded) {
        return !m_byId.empty();
    }
    m_loaded = true;
    return LoadSkillMetadata();
}

const SkillMetadata* CSkillMgr::GetSkillMetadata(int skillId) const
{
    const auto it = m_byId.find(skillId);
    if (it == m_byId.end()) {
        return nullptr;
    }
    return &it->second;
}

bool CSkillMgr::IsLevelUseSkill(int skillId) const
{
    if (skillId < 0 || skillId >= SKILL_INFO::kMercenarySkillEnd) {
        return false;
    }

    return m_sourceLevelUseFlags[static_cast<std::size_t>(skillId)];
}

const SkillMetadata* CSkillMgr::GetSkillMetadataByName(const std::string& skillIdName) const
{
    const auto it = m_idBySkillName.find(ToLowerAscii(skillIdName));
    if (it == m_idBySkillName.end()) {
        return nullptr;
    }
    return GetSkillMetadata(it->second);
}

std::string CSkillMgr::GetSkillIconPath(int skillId) const
{
    const SkillMetadata* metadata = GetSkillMetadata(skillId);
    if (!metadata || metadata->skillIdName.empty()) {
        return std::string();
    }

    return std::string(kUiKorPrefix) + "item\\" + ToLowerAscii(metadata->skillIdName) + ".bmp";
}

bool CSkillMgr::LoadSkillMetadata()
{
    m_byId.clear();
    m_idBySkillName.clear();

    if (!BuildSkillIdMapFromNameTable()) {
        return false;
    }

    LoadSkillDisplayNames();
    LoadSkillDescriptions();
    LoadLuaDescriptions();
    LoadSkillLevelSpCosts();
    // Incomplete or absent tables leave the legacy SP source intact.
    for (auto& [id, skill] : m_byId) {
        const auto* entry = skillinfoz::Find(id);
        if (!entry || !skill.levelSpCosts.empty()) continue;
        for (int level = 1; level <= entry->cap; ++level) {
            const int cost = entry->cost(level);
            if (cost < 0) break;
            skill.levelSpCosts.push_back(cost);
        }
    }
    LoadSourceLevelUseFlags();
    return !m_byId.empty();
}

bool CSkillMgr::BuildSkillIdMapFromNameTable()
{
    // Wire-format skill IDs match the server (eAthena `e_skill` / packet SKID), not
    // skillnametable.txt line order. Ref resolves names by ID; we embed the same enum IDs.
    m_byId.clear();
    m_idBySkillName.clear();
    for (size_t i = 0; i < kSkillEnumEntriesCount; ++i) {
        const SkillEnumEntry& e = kSkillEnumEntries[i];
        SkillMetadata metadata;
        metadata.skillId = e.id;
        metadata.skillIdName = e.name;
        if (e.id == SKILL_INFO::kMercenaryMindBlasterSkill) metadata.displayName = "Mind Blaster";
        m_byId[e.id] = std::move(metadata);
        m_idBySkillName[ToLowerAscii(std::string(e.name))] = e.id;
    }
    // Guild skills have a separate ID range outside the player enum table.
    for (int id = 10000; id < 10016; ++id) {
        auto& metadata = m_byId[id];
        metadata.skillId = id;
        metadata.skillIdName = SKILL_INFO::GetSkillIdNameBySkillId(id);
        m_idBySkillName[ToLowerAscii(metadata.skillIdName)] = id;
    }
    return !m_byId.empty();
}

void CSkillMgr::LoadSkillDisplayNames()
{
    std::vector<std::string> lines;
    if (!ReadSkillLines("data\\skillnametable.txt", lines)) {
        return;
    }

    for (const std::string& rawLine : lines) {
        const std::string line = TrimAscii(rawLine);
        if (line.empty()) {
            continue;
        }

        const std::vector<std::string> tokens = SplitHashTokens(line);
        if (tokens.size() < 2) {
            continue;
        }

        const auto it = m_idBySkillName.find(ToLowerAscii(TrimAscii(tokens[0])));
        if (it == m_idBySkillName.end()) {
            continue;
        }

        SkillMetadata& metadata = m_byId[it->second];
        metadata.displayName = tokens[1];
        std::replace(metadata.displayName.begin(), metadata.displayName.end(), '_', ' ');
    }
}

void CSkillMgr::LoadSkillDescriptions()
{
    std::vector<std::string> lines;
    if (!ReadSkillLines("data\\skilldesctable.txt", lines)) {
        return;
    }

    SkillMetadata* currentMetadata = nullptr;
    bool expectTitle = false;
    for (const std::string& rawLine : lines) {
        const std::string trimmed = TrimAscii(rawLine);
        if (trimmed.empty() || trimmed.rfind("//", 0) == 0) {
            continue;
        }

        if (trimmed == "#") {
            currentMetadata = nullptr;
            expectTitle = false;
            continue;
        }

        if (trimmed.size() > 1 && trimmed.back() == '#') {
            const std::string skillIdName = trimmed.substr(0, trimmed.size() - 1);
            const auto it = m_idBySkillName.find(ToLowerAscii(skillIdName));
            currentMetadata = (it == m_idBySkillName.end()) ? nullptr : &m_byId[it->second];
            expectTitle = true;
            continue;
        }

        if (!currentMetadata) {
            continue;
        }

        if (expectTitle) {
            expectTitle = false;
            // Some records combine the title and skill form, or omit the title.
            // Only the name belongs in the header.
            const auto form = trimmed.find("Skill Form:");
            const auto title = TrimAscii(trimmed.substr(0, form));
            if (currentMetadata->displayName.empty() && !title.empty()) {
                currentMetadata->displayName = title;
            }
            if (form != std::string::npos) {
                currentMetadata->descriptionLines.push_back(trimmed.substr(form));
            }
            continue;
        }

        currentMetadata->descriptionLines.push_back(rawLine);
    }
}

void CSkillMgr::LoadLuaDescriptions()
{
    // Only the modern base archive supplies these paired tables.
    const auto ids = g_fileMgr.ReadModernBaseTable("data\\luafiles514\\lua files\\skillinfoz\\skillid.lub");
    if (ids.empty()) return;
    ro::tables::State state;
    if (!state.run(ids.data(),static_cast<int>(ids.size()),"skillid")) return;
    skillinfoz::Load(state);
    lua_settop(state.get(),0);
    const auto descriptions = g_fileMgr.ReadModernBaseTable("data\\luafiles514\\lua files\\skillinfoz\\skilldescript.lub");
    const bool hasDescriptions = state.run(descriptions.data(),static_cast<int>(descriptions.size()),"skilldescript");
    lua_settop(state.get(),0);
    auto* L = state.get();
    lua_getglobal(L,"SKID");
    if (hasDescriptions) lua_getglobal(L,"SKILL_DESCRIPT");
    else lua_newtable(L);
    if (!lua_istable(L,1) || !lua_istable(L,2)) return;

    unsigned added = 0;
    lua_pushnil(L);
    while (lua_next(L,1)) {
        const double value = lua_tonumber(L,-1);
        lua_pop(L,1);
        if (lua_type(L,-1) != LUA_TSTRING || !(value >= 1 && value <= 65535) || int(value) != value) continue;
        const int id = int(value);
        const auto existing = m_byId.find(id);
        if (existing != m_byId.end() && !existing->second.descriptionLines.empty()) continue;
        const std::string symbol = lua_tostring(L,-1);
        const auto key = ToLowerAscii(symbol);
        const auto known = m_idBySkillName.find(key);
        const auto* row = skillinfoz::Find(id);
        if (known != m_idBySkillName.end() && known->second != id) {
            // Some third-job symbols moved (AB_SECRAMENT: 2499 -> 2515).
            // Trust a new ID only when SkillID and SkillInfoList agree and
            // the slot is unused. Keep the legacy numeric entry intact.
            if (existing != m_byId.end() || !row || ToLowerAscii(row->symbol) != key) continue;
            known->second = id;
        }

        if (row) {
            auto& metadata = m_byId[id];
            metadata.skillId = id;
            if (metadata.skillIdName.empty()) metadata.skillIdName = row->symbol;
            if (metadata.displayName.empty()) metadata.displayName = row->name;
            m_idBySkillName.emplace(key,id);
        }
        lua_rawgeti(L,2,id);
        const size_t count = lua_istable(L,-1) ? lua_objlen(L,-1) : 0;
        if (count > 1 && count <= 512) {
            std::string title;
            std::vector<std::string> lines;
            for (size_t i = 1; i <= count; ++i) {
                lua_rawgeti(L,-1,int(i));
                if (lua_type(L,-1) == LUA_TSTRING) {
                    const char* text = lua_tostring(L,-1);
                    if (i == 1) title = ro::DecodeSourceName(text);
                    else lines.emplace_back(ro::DecodeSourceName(text));
                }
                lua_pop(L,1);
            }
            if (!lines.empty()) {
                auto& metadata = m_byId[id];
                metadata.skillId = id;
                if (metadata.skillIdName.empty()) metadata.skillIdName = symbol;
                if (metadata.displayName.empty()) metadata.displayName = std::move(title);
                metadata.descriptionLines = std::move(lines);
                m_idBySkillName.emplace(key,id);
                ++added;
            }
        }
        lua_pop(L,1);
    }
    DbgLog("[SkillInfoz] filled %u descriptions from SkillDescript.lub\n",added);
}

void CSkillMgr::LoadSkillLevelSpCosts()
{
    std::vector<std::string> lines;
    if (!ReadSkillLines("data\\leveluseskillspamount.txt", lines)) {
        return;
    }

    SkillMetadata* currentMetadata = nullptr;
    for (const std::string& rawLine : lines) {
        for(const auto& rawToken:SplitHashTokens(rawLine)){
            const auto token=TrimAscii(rawToken);
            if(token.empty() || token=="@")continue;
            const auto it=m_idBySkillName.find(ToLowerAscii(token));
            if(it!=m_idBySkillName.end())currentMetadata=&m_byId[it->second];
            else if(currentMetadata)currentMetadata->levelSpCosts.push_back(std::atoi(token.c_str()));
        }
    }
}

void CSkillMgr::LoadSourceLevelUseFlags()
{
    const auto lookup=[](const std::string& name,int hint){
        if(hint>=0 && hint<1039 && name==kSourcePlayerSkillNames[hint])return hint;
        for(int i=0;i<16;++i)if(name==kSourceGuildSkillNames[i])return i+10000;
        for(int i=0;i<17;++i)if(name==kSourceHomunSkillNames[i])return i+8000;
        for (int id = SKILL_INFO::kMercenarySkillFirst; id < SKILL_INFO::kMercenarySkillEnd; ++id)
            if (name == kSourceMercSkillNames[id - SKILL_INFO::kMercenarySkillFirst]) return id;
        for(int i=1;i<1039;++i)if(name==kSourcePlayerSkillNames[i])return i;
        return 0;
    };
    std::map<int,bool> descriptors;std::vector<std::string> lines;int hint=1;
    ReadSkillLines("data\\skillnametable.txt", lines);
    for(const auto& line:lines){
        const auto tokens=SplitHashTokens(line);
        if(tokens.size()<2 || TrimAscii(line).rfind("//",0)==0)continue;
        hint=lookup(TrimAscii(tokens[0]),hint);descriptors[hint]=false;
    }
    bool nullHasCost=false;hint=1;
    ReadSkillLines("data\\leveluseskillspamount.txt", lines);
    for(const auto& line:lines){
        if(TrimAscii(line).rfind("//",0)==0)continue;
        for(const auto& raw:SplitHashTokens(line)){
            const auto token=TrimAscii(raw);if(token.empty())continue;
            const int id=lookup(token,hint);
            if(id)hint=id;
            else if(token!="@"){
                auto item=descriptors.find(hint);
                if(item==descriptors.end())nullHasCost=true;else item->second=true;
            }
        }
    }
    // GetDesc(0) can be a real row when the asset contains an unknown name.
    // Initialize that descriptor's SP vector, rather than always the null row.
    auto zero=descriptors.find(0);if(zero==descriptors.end())nullHasCost=true;else zero->second=true;
    for(std::size_t i=0;i<m_sourceLevelUseFlags.size();++i){
        const auto item=descriptors.find(static_cast<int>(i));
        m_sourceLevelUseFlags[i]=item==descriptors.end()?nullHasCost:item->second;
    }
}

CSkillMgr g_skillMgr;

namespace SKILL_INFO {

const char* GetSkillIdNameBySkillId(int id)
{
    if(id>=1 && id<1039)return kSourcePlayerSkillNames[id];
    if(id>=10000 && id<10016)return kSourceGuildSkillNames[id-10000];
    if(id>=8000 && id<8017)return kSourceHomunSkillNames[id-8000];
    if (IsMercenarySkill(id)) return kSourceMercSkillNames[id - kMercenarySkillFirst];
    return kSourcePlayerSkillNames[0];
}

bool IsSkillNotDelayed(int skillId)
{
    if (skillId > 77) {
        if (skillId != 86 && skillId != 340 && skillId != 690) {
            return true;
        }
    } else if (skillId != 77) {
        switch (skillId) {
        case 11:
        case 12:
        case 13:
        case 14:
        case 15:
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
        case 21:
        case 27:
        case 29:
        case 30:
        case 32:
        case 33:
            return false;
        default:
            return true;
        }
    }
    return false;
}

bool IsGoodSkillForActor(int skillId)
{
    if (skillId == kMercenaryDevotionSkill || skillId == 8238 || skillId == 8239 || skillId == 8240) {
        return true;
    }
    if (skillId <= 465) {
        if (skillId < 460) {
            if (skillId > 139) {
                switch (skillId) {
                case 231:
                case 234:
                case 235:
                case 236:
                case 237:
                case 255:
                case 256:
                case 262:
                case 280:
                case 281:
                case 282:
                case 283:
                case 361:
                case 445:
                case 446:
                case 447:
                case 448:
                case 449:
                case 450:
                case 451:
                case 452:
                case 453:
                case 454:
                case 455:
                case 456:
                case 457:
                case 458:
                    return true;
                default:
                    return false;
                }
            }
            if (skillId < 138) {
                switch (skillId) {
                case 4:
                case 28:
                case 29:
                case 34:
                case 35:
                case 53:
                case 54:
                case 66:
                case 67:
                case 68:
                case 71:
                case 72:
                case 73:
                case 108:
                    return true;
                default:
                    return false;
                }
            }
        }
        return true;
    }
    if (skillId <= 626) {
        if (skillId != 626) {
            switch (skillId) {
            case 479:
            case 494:
            case 564:
            case 572:
            case 573:
            case 574:
            case 575:
            case 577:
            case 593:
            case 621:
            case 622:
                return true;
            default:
                return false;
            }
        }
        return true;
    }
    if (skillId <= 691) {
        if (skillId < 688) {
            switch (skillId) {
            case 636:
            case 637:
            case 641:
            case 642:
            case 643:
            case 645:
            case 646:
                return true;
            default:
                return false;
            }
        }
        return true;
    }
    if (skillId > 1015) {
        if (skillId < 8226 || skillId > 8231) {
            return false;
        }
    } else if (skillId != 1015 && skillId != 694) {
        return false;
    }
    return true;
}

}
