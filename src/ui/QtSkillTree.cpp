#include "QtSkillTree.h"
#if RO_ENABLE_QT6_UI
#include "UISkillListWnd.h"
#include "qtui/SkillTreeGeometry.h"
#include "UIWindowMgr.h"
#include "UiScale.h"
#include "session/Session.h"
#include "skill/Skill.h"
#include "skill/SkillInfoz.h"
#include "lua/LuaBridge.h"
#include "DebugLog.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <windows.h>

namespace {
std::uint64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
QString Text(const std::string& value) { return QString::fromStdString(value); }
const QJsonObject& Catalog()
{
    static const QJsonObject catalog = [] {
        QFile file(QStringLiteral(":/qtui/data/skill_tree_catalog.json"));
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject{};
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    return catalog;
}

struct CatalogJob {
    std::string name;
    std::vector<skilltree::Skill> skills;
};

bool SupplementJob(int jobId, CatalogJob& result)
{
    const auto nodes = skillinfoz::Tree(jobId);
    if (nodes.empty()) return false;
    auto merged = result.skills;
    std::map<int,size_t> indices;
    for (size_t i = 0; i < merged.size(); ++i) indices.emplace(merged[i].id,i);

    for (const auto& node : nodes) {
        const auto& row = *node.entry;
        const auto [pos,added] = indices.emplace(row.id,merged.size());
        if (added) {
            // Play Dead is a Novice-only quest, not inherited by later classes.
            if (row.id == 143 && jobId != 0 && jobId != 4001) {
                indices.erase(pos);
                continue;
            }
            skilltree::Skill skill;
            skill.id = row.id;
            skill.symbol = row.symbol;
            skill.name = row.name.empty() ? row.symbol : row.name;
            skill.accessGroup = node.group;
            skill.passive = row.passive;
            skill.quest = row.quest;
            merged.push_back(std::move(skill));
        }
        auto& skill = merged[pos->second];
        // Keep server-specific level gates, grants and quest restrictions.
        // Never reinterpret an ID that the server uses for another skill.
        if (!added && (skill.quest || skill.grantedOnly || !skillinfoz::MatchesSymbol(row,skill.symbol))) continue;
        skill.cap = row.cap;
        skill.requires.clear();
        for (const auto& req : *node.needs) skill.requires.push_back({req.first,req.second});
    }
    // Never hand the planner a partial graph or an impossible prerequisite.
    skilltree::Model check;
    if (!check.Load(skilltree::VisibleSkills(merged,{}))) {
        DbgLog("[SkillInfoz] job=%d retaining catalog: %s\n",jobId,check.message.c_str());
        return false;
    }
    result.skills = std::move(merged);
    return true;
}

const CatalogJob& JobDefinition(int jobId)
{
    // Only immutable catalog entries can be shared across character switches.
    static std::map<int, CatalogJob> jobs;
    const auto [it, inserted] = jobs.try_emplace(jobId);
    auto& result = it->second;
    if (!inserted) return result;
    for (const auto& value : Catalog().value("jobs").toArray()) {
        auto job = value.toObject();
        if (job.value("id").toInt() != jobId) continue;
        result.name = job.value("name").toString().toStdString();
        for (const auto& entry : job.value("skills").toArray()) {
            const auto item = entry.toObject();
            skilltree::Skill skill;
            skill.id = item.value("id").toInt(); skill.cap = item.value("cap").toInt();
            skill.name = item.value("name").toString().toStdString(); skill.symbol = item.value("symbol").toString().toStdString();
            skill.baseLevel = item.value("baseLevel").toInt(); skill.jobLevel = item.value("jobLevel").toInt();
            skill.accessGroup = item.value("accessGroup").toInt(-1);
            skill.passive = item.value("passive").toBool(); skill.quest = item.value("quest").toBool();
            skill.grantedOnly = item.value("grantedOnly").toBool();
            for (const auto& requirement : item.value("requires").toArray()) {
                auto req = requirement.toObject(); skill.requires.push_back({req.value("id").toInt(), req.value("level").toInt()});
            }
            result.skills.push_back(std::move(skill));
        }
        break;
    }
    g_skillMgr.EnsureLoaded();
    if (SupplementJob(jobId,result) && result.name.empty()) {
        if (const char* name = g_session.GetJobName(jobId)) result.name = name;
    }
    return result;
}
}

// Several English labels are also run together in SkillInfoList. Accept
// only whitespace and case changes so translations and renames stay intact.
std::string skilltree::CatalogSpelling(int id, const std::string& archiveName)
{
    static const auto spellings = [] {
        std::map<int,std::string> names;
        for (const auto& job : Catalog().value("jobs").toArray()) {
            for (const auto& entry : job.toObject().value("skills").toArray()) {
                const auto item = entry.toObject();
                names.try_emplace(item.value("id").toInt(),item.value("name").toString().toStdString());
            }
        }
        return names;
    }();
    const auto it = spellings.find(id);
    if (it == spellings.end() || it->second == archiveName) return archiveName;
    auto key = [](const std::string& text) {
        auto result = QString::fromStdString(text).toCaseFolded();
        result.remove(QLatin1Char(' '));
        return result;
    };
    return key(it->second) == key(archiveName) ? it->second : archiveName;
}

void QtSkillTree::CheckArchiveTrees()
{
    int checked = 0, invalid = 0;
    std::map<int,std::string> modern;
    for (const auto& value : Catalog().value("jobs").toArray()) {
        const int job = value.toObject().value("id").toInt();
        const auto& def = JobDefinition(job);
        skilltree::Model model;
        if (!model.Load(skilltree::VisibleSkills(def.skills,{}))) ++invalid;
        ++checked;
        for (const auto& skill : def.skills) {
            if (skill.id >= 2001 && skill.id < 8000)
                modern.emplace(skill.id,skill.symbol);
        }
        if (job == 4254 || job == 4054 || job == 4068 || job == 4069 || job == 11 || job == 4011) {
            for (int id : {131,387,2001,2022,2414,5289,6511}) {
                if (!model.skills.count(id)) continue;
                const auto& s = model.skills.at(id);
                const auto* row = skillinfoz::Find(id);
                DbgAlways("[SkillPreview] job=%d skill=%d cap=%d prereqs=%zu first=%d cost=%d range=%d\n",
                    job,id,s.cap,s.requires.size(),s.requires.empty()?0:s.requires.front().id,
                    row?row->cost(s.cap):-1,row?row->range(s.cap):-1);
            }
        }
    }
    int missing = 0, conflicts = 0;
    for (const auto& [id,symbol] : modern) {
        const auto* meta = g_skillMgr.GetSkillMetadata(id);
        const auto* row = skillinfoz::Find(id);
        const bool empty = !meta || meta->descriptionLines.empty();
        const bool mismatch = row ? !skillinfoz::MatchesSymbol(*row,symbol) || (meta && meta->skillIdName != row->symbol)
                                  : meta && meta->skillIdName != symbol;
        if (std::getenv("RO_SKILL_AUDIT_DETAILS")) {
            const auto* fx = skillinfoz::Effect(id);
            auto ids = [](const std::vector<int>& list) {
                std::string result;
                for (int tag : list) result += std::to_string(tag) + ",";
                return result;
            };
            DbgAlways("[SkillInventory] %d|%s|%d|%d|%d|%d|%s|%s|%s|%s|%s\n",id,symbol.c_str(),
                int(row != nullptr),int(empty),int(fx != nullptr),fx ? fx->beginEffectId : 0,
                fx ? ids(fx->effectIds).c_str() : "",fx ? ids(fx->targetIds).c_str() : "",
                fx ? ids(fx->groundIds).c_str() : "",fx ? fx->wave.c_str() : "",fx ? fx->targetWave.c_str() : "");
        }
        missing += empty;
        conflicts += mismatch;
        if (mismatch || (empty && std::getenv("RO_SKILL_AUDIT_DETAILS")))
            DbgAlways("[SkillAudit] %d %s archive=%s metadata=%s missing=%d\n",id,symbol.c_str(),
                row ? row->symbol.c_str() : "-",meta ? meta->skillIdName.c_str() : "-",int(empty));
    }
    DbgAlways("[SkillPreview] modern=%zu missing=%d conflicts=%d\n",modern.size(),missing,conflicts);
    DbgAlways("[SkillPreview] checked=%d invalid=%d\n",checked,invalid);
}

QtSkillTree::QtSkillTree(UISkillListWnd& owner) : m_owner(owner) { Tick(); }
void QtSkillTree::LoadJob()
{
    m_cachedData.clear();
    m_firstClick = 0;
    m_catalogError.clear(); m_jobName.clear(); m_positions.clear();
    if (Catalog().value("schema").toInt() != 1) m_catalogError = "Skill tree catalog is missing or incompatible.";
    const auto& job = JobDefinition(m_job);
    m_jobName = job.name;
    auto definitions = job.skills;
    if (definitions.empty() && m_catalogError.empty()) m_catalogError = "No skill tree is defined for this job in the server catalog.";
    std::set<int> defined;
    for (const auto& skill : definitions) defined.insert(skill.id);
    for (const auto& learned : g_session.GetSkillItems()) {
        if (learned.level <= 0 || defined.count(learned.SKID)) continue;
        skilltree::Skill granted;
        granted.id = learned.SKID; granted.cap = learned.level; granted.quest = true; granted.grantedOnly = true;
        granted.passive = learned.type == 0; granted.symbol = learned.skillIdName; granted.name = learned.skillName;
        definitions.push_back(std::move(granted));
    }
    std::map<int,int> levels;
    for (const auto& skill : g_session.GetSkillItems()) levels[skill.SKID] = skill.level;
    if (!m_model.Load(skilltree::VisibleSkills(definitions,levels))) m_catalogError = m_model.message;
    RECT client{}; GetClientRect(g_hMainWnd, &client);
    const float scale = GetConfiguredUiScaleFactor();
    const int width = std::clamp(static_cast<int>((client.right - client.left) / scale) - 24, 280, 780);
    m_fullHeight = std::clamp(static_cast<int>((client.bottom - client.top) / scale) - 24, 220, 580);
    m_owner.Resize(width, m_collapsed ? 17 : m_fullHeight);
    int x = m_owner.m_x, y = m_owner.m_y;
    g_windowMgr.ClampWindowToClient(&x, &y, m_owner.m_w, m_owner.m_h); m_owner.Move(x, y);
    m_scrollX = m_scrollY = m_hover = m_pressed = 0;
    Layout();
}
void QtSkillTree::Layout()
{
    m_positions = skilltree::Layout(m_model, m_owner.m_w - 16);
    m_contentWidth = m_contentHeight = 0;
    for (const auto& [id, position] : m_positions) {
        m_contentWidth = std::max(m_contentWidth, position.x + skilltree::Geometry::width + skilltree::Geometry::margin);
        m_contentHeight = std::max(m_contentHeight, position.y + skilltree::Geometry::height + skilltree::Geometry::margin);
    }
    // Small job trees should not leave several empty columns in a wide frame.
    m_owner.Resize(std::max(std::min(480,m_owner.m_w),m_contentWidth+16),m_owner.m_h);
    ClampScroll();
}
void QtSkillTree::ClampScroll()
{
    m_scrollX = std::clamp(m_scrollX, 0, std::max(0, m_contentWidth - (m_owner.m_w - 16)));
    m_scrollY = std::clamp(m_scrollY, 0, std::max(0, m_contentHeight - (m_fullHeight - 142)));
}
void QtSkillTree::Stop(const std::string& message, bool clear)
{
    m_apply.Stop(m_model, message, clear);
}
void QtSkillTree::Tick()
{
    const auto* character = g_session.GetSelectedCharacterInfo();
    const int job = character ? character->job : g_session.m_playerJob;
    if (m_job != job || m_character != static_cast<int>(g_session.m_gid)) {
        const bool changed = m_job != -1;
        m_job = job; m_character = static_cast<int>(g_session.m_gid);
        m_apply = {};
        LoadJob();
        if (changed) m_model.message = "Character/job changed. Unapplied points cleared.";
    }
    // New quest/equipment/copy skills can arrive after the window was opened.
    // Rebuild their read-only nodes without accepting a draft based on old state.
    bool grantsChanged = false;
    for (const auto& [id, definition] : m_model.skills) {
        const auto* learned = g_session.GetSkillItemBySkillId(id);
        if (definition.grantedOnly && (!learned || learned->level <= 0)) grantsChanged = true;
    }
    for (const auto& skill : g_session.GetSkillItems()) {
        if (skill.level > 0 && !m_model.skills.count(skill.SKID)) grantsChanged = true;
    }
    if (grantsChanged) {
        const bool hadDraft = m_apply.active || !m_model.draft.empty();
        m_apply = {};
        LoadJob();
        if (hadDraft) m_model.message = "Granted skills changed. Unapplied points cleared.";
    }
    const auto& learnedSkills = g_session.GetSkillItems();
    const auto& confirmed = m_model.confirmed;
    // LoadJob resets confirmed, including enforceServerGroups. Always
    // resync after a reload even when the new job has the same skill IDs.
    const bool unchanged = confirmed.enforceServerGroups
        && confirmed.points == g_session.GetPlayerSkillPointCount()
        && confirmed.baseLevel == (character ? character->level : 0)
        && confirmed.jobLevel == (character ? character->joblevel : 0)
        && std::equal(learnedSkills.begin(), learnedSkills.end(), m_lastSkills.begin(), m_lastSkills.end(),
            [](const auto& skill, const SkillState& last) {
                return skill.SKID == last.id && skill.level == last.level && skill.upgradable == last.upgradable;
            });
    // A settled tree has no animation or clock-based labels. Keep polling
    // pending upgrades, and rebuild the projection for any server changes.
    if (!unchanged || m_apply.active || m_apply.balanceUncertain) m_cachedData.clear();
    if (unchanged) {
        // Draft changes still affect which levels the user can select.
        m_model.RefreshSelection();
    } else {
        skilltree::Snapshot snapshot;
        snapshot.points = g_session.GetPlayerSkillPointCount();
        snapshot.baseLevel = character ? character->level : 0; snapshot.jobLevel = character ? character->joblevel : 0;
        snapshot.enforceServerGroups = true;
        m_lastSkills.clear();
        m_upgradeable.clear();
        for (const auto& skill : learnedSkills) {
            m_lastSkills.push_back({skill.SKID, skill.level, skill.upgradable});
            if (skill.upgradable) m_upgradeable.insert(skill.SKID);
            snapshot.levels[skill.SKID] = skill.level;
            const auto definition = m_model.skills.find(skill.SKID);
            if (definition != m_model.skills.end() && !definition->second.quest && !definition->second.grantedOnly
                && (skill.upgradable || skill.level >= definition->second.cap))
                snapshot.availableGroups.insert(definition->second.accessGroup);
            if (skill.level > 0 && !skill.upgradable && definition != m_model.skills.end() && skill.level < definition->second.cap)
                snapshot.blocked.insert(skill.SKID);
        }
        if (!m_apply.active && !m_model.draft.empty()
            && (snapshot.levels != m_model.confirmed.levels || snapshot.points != m_model.confirmed.points
                || snapshot.baseLevel != m_model.confirmed.baseLevel || snapshot.jobLevel != m_model.confirmed.jobLevel))
            Stop("Server skill state changed. Unapplied points reset.");
        m_model.Sync(snapshot);
    }
    const int next = m_apply.Poll(m_model, m_upgradeable, Now());
    if (next && !g_modeMgr.SendMsg(CGameMode::GameMsg_RequestUpgradeSkillLevel, next, 0, 0))
        Stop("Unable to send skill upgrade. Remaining draft cleared.");
}
void QtSkillTree::Apply()
{
    m_apply.Begin(m_model, Now());
}
bool QtSkillTree::InViewport(int x, int y) const
{
    return !m_collapsed && x >= m_owner.m_x + 8 && x < m_owner.m_x + m_owner.m_w - 8
        && y >= m_owner.m_y + 50 && y < m_owner.m_y + m_owner.m_h - 92;
}
int QtSkillTree::Hit(int x, int y, int* part) const
{
    if (!InViewport(x,y)) return 0;
    x = x - m_owner.m_x - 8 + m_scrollX; y = y - m_owner.m_y - 50 + m_scrollY;
    for (const auto& [id, position] : m_positions) {
        const int localX = x - position.x, localY = y - position.y;
        if (localX < 0 || localX >= skilltree::Geometry::width || localY < 0 || localY >= skilltree::Geometry::height) continue;
        if (part) {
            *part = skilltree::HitPart(localX,localY);
        }
        return id;
    }
    return 0;
}
bool QtSkillTree::Press(int x, int y)
{
    const int localX=x-m_owner.m_x, localY=y-m_owner.m_y;
    m_firstClick = 0;
    m_pressed = 0; m_dragged = false; m_pan = false;
    if (localY < 17 && localX >= m_owner.m_w - 34) { m_pressedPart = localX >= m_owner.m_w - 18 ? 10 : 11; return true; }
    if (m_collapsed) return false;
    if (localY >= m_owner.m_h - 31 && localY < m_owner.m_h - 7) {
        if (localX >= m_owner.m_w-164 && localX < m_owner.m_w-88) { m_pressedPart=12; return true; }
        if (localX >= m_owner.m_w-84 && localX < m_owner.m_w-8) { m_pressedPart=13; return true; }
    }
    m_pressedPart = 0; m_pressed = Hit(x,y,&m_pressedPart);
    m_startX=x; m_startY=y; m_originX=m_scrollX; m_originY=m_scrollY;
    if (m_pressed) return true;
    if (InViewport(x,y)) { m_pan = true; return true; }
    return false;
}
bool QtSkillTree::Release(int x, int y)
{
    m_cachedData.clear();
    const int part=m_pressedPart, pressed=m_pressed;
    m_pressed=0; m_pressedPart=0;
    if (m_pan) { m_pan=false; return true; }
    if (m_dragged) { m_dragged=false; return true; }
    if (part >= 10) {
        const int localX=x-m_owner.m_x, localY=y-m_owner.m_y;
        if (part==10 && localY<17 && localX>=m_owner.m_w-18) m_owner.SetShow(0);
        else if (part==11 && localY<17 && localX>=m_owner.m_w-34 && localX<m_owner.m_w-18) {
            m_collapsed=!m_collapsed; m_owner.Resize(m_owner.m_w,m_collapsed?17:m_fullHeight);
        } else if (localY>=m_owner.m_h-31 && localY<m_owner.m_h-7) {
            if (part==12 && localX>=m_owner.m_w-164 && localX<m_owner.m_w-88) Apply();
            else if (part==13 && !m_apply.active && localX>=m_owner.m_w-84 && localX<m_owner.m_w-8) m_model.Reset();
        }
        return true;
    }
    int releasePart=0;
    if (pressed && Hit(x,y,&releasePart)==pressed && part==releasePart && !m_apply.active) {
        if (part==-1 || part==1) m_model.Select(pressed,part);
        else if (part==2 && !m_apply.balanceUncertain) {
            m_firstClick = pressed;
            m_previousMessage = m_model.message;
            m_addedPoint = m_model.Stage(pressed);
        }
        return true;
    }
    return pressed != 0;
}
void QtSkillTree::DoubleClick(int x, int y)
{
    int part = 0;
    const int id = Hit(x, y, &part);
    if (!id || part != 2 || m_dragged || m_pan || m_apply.active) return;
    const auto& skill = m_model.skills.at(id);
    if (skill.passive || m_model.Learned(id) <= 0) return;

    m_cachedData.clear();
    const int level = m_model.Selected(id);
    // Stage appends at most one entry, possibly a prerequisite. Preserve
    // everything the player had planned before this gesture.
    if (m_firstClick == id) {
        if (m_addedPoint && !m_model.draft.empty()) {
            m_model.draft.pop_back();
            m_model.RefreshSelection();
        }
        m_model.message = m_previousMessage;
    }
    m_firstClick = m_pressed = m_pressedPart = 0;
    if (level <= 0 || level > m_model.Learned(id)) {
        m_model.message = "Apply these points before using this level.";
        return;
    }
    if (auto* mode = g_modeMgr.GetCurrentGameMode())
        mode->UseSelectedPlayerSkill(id, level);
}

bool QtSkillTree::Move(int x, int y)
{
    const int hover = Hit(x,y);
    if (m_pan) m_cachedData.clear();
    if (m_hover != hover) m_cachedHover.clear();
    m_hover = hover;
    if (m_pan) { m_scrollX=m_originX-(x-m_startX); m_scrollY=m_originY-(y-m_startY); ClampScroll(); return true; }
    if (m_pressed && m_pressedPart==2 && !m_dragged && (x-m_startX)*(x-m_startX)+(y-m_startY)*(y-m_startY)>=16) {
        m_cachedData.clear();
        m_dragged=true;
        const auto& definition=m_model.skills.at(m_pressed);
        const int level=m_model.Selected(m_pressed);
        if (definition.passive) m_model.message="Passive skills cannot be assigned to a shortcut.";
        else if (level<=0 || level>m_model.Learned(m_pressed)) m_model.message="Apply these points before using this level.";
        else if (CGameMode* mode=g_modeMgr.GetCurrentGameMode()) {
            mode->m_dragType=static_cast<int>(DragType::ShortcutSkill); mode->m_dragInfo=DRAG_INFO{};
            mode->m_dragInfo.type=mode->m_dragType; mode->m_dragInfo.source=static_cast<int>(DragSource::SkillListWindow);
            mode->m_dragInfo.skillId=m_pressed; mode->m_dragInfo.skillLevel=level;
        }
    }
    return m_pressed!=0;
}
void QtSkillTree::CancelCapture() { m_cachedData.clear(); m_firstClick=0; m_pressed=0; m_pressedPart=0; m_pan=false; m_dragged=false; m_hover=0; }
void QtSkillTree::Wheel(int delta) { m_cachedData.clear(); m_scrollY-=delta>0?70:-70; ClampScroll(); }
void QtSkillTree::Describe(int x, int y)
{
    const int id=Hit(x,y); if (!id) return;
    PLAYER_SKILL_INFO info{};
    const auto* learned = g_session.GetSkillItemBySkillId(id);
    if (learned) info = *learned;
    const auto& skill=m_model.skills.at(id);
    info.SKID=id; info.m_isValid=1; info.skillName=skill.name; info.skillIdName=skill.symbol;
    info.level=m_model.Learned(id); info.skillMaxLv=skill.cap;
    g_skillMgr.EnsureLoaded();
    if (const auto* metadata=g_skillMgr.GetSkillMetadata(id)) info.descriptionLines=metadata->descriptionLines;
    if (const auto* row = skillinfoz::Find(id); row && skillinfoz::MatchesSymbol(*row,skill.symbol)) {
        // Preview the selected level, or level one before learning a skill.
        // Keep the authoritative packet values for the actual learned level.
        const int level = std::max(1,m_model.Selected(id));
        const int cost = row->cost(level), range = row->range(level);
        if (!learned || level != info.level) {
            if (cost >= 0) info.spcost = cost;
            if (range >= 0) info.attackRange = range;
            if (info.level > 0) info.level = level;
            if (!skill.passive && !info.type) info.type = 1;
        }
    }
    g_windowMgr.ShowSkillDescribeWindow(info,x+12,y+12);
}
QVariantMap QtSkillTree::Data() const
{
    if (!m_cachedData.isEmpty()) return m_cachedData;
    QVariantMap data;
    const int reservation = m_apply.active && m_apply.waitingSkill && m_apply.frontConfirmed
        && m_model.confirmed.points >= m_apply.startPoints ? 1 : 0;
    data[QStringLiteral("geometry")]=SkillTreeGeometryForQt();
    data[QStringLiteral("windowWidth")] = m_owner.m_w;
    data[QStringLiteral("windowHeight")] = m_owner.m_h;
    data[QStringLiteral("treeMode")]=true; data[QStringLiteral("title")]=QStringLiteral("Skill Tree - ")+Text(m_jobName);
    data[QStringLiteral("collapsed")]=m_collapsed; data[QStringLiteral("points")]=std::max(0,m_model.Remaining()-reservation); data[QStringLiteral("pending")]=static_cast<int>(m_model.draft.size());
    data[QStringLiteral("applying")]=m_apply.active; data[QStringLiteral("canApply")]=!m_apply.active&&!m_apply.balanceUncertain&&!m_model.draft.empty();
    data[QStringLiteral("canReset")]=!m_apply.active&&!m_model.draft.empty();
    data[QStringLiteral("status")]=Text(!m_catalogError.empty()?m_catalogError:m_apply.balanceUncertain?"Waiting for the server point balance. Reopen after synchronization.":m_model.message);
    if (m_apply.active) data[QStringLiteral("status")]=QString("Applying %1 / %2 - waiting for server confirmation").arg(m_apply.applied).arg(m_apply.total);
    data[QStringLiteral("jobWarning")] = !m_apply.active && !m_apply.balanceUncertain
        && m_catalogError.empty() && m_model.message == skilltree::Model::earlierJobMessage;
    data[QStringLiteral("viewHeight")]=std::max(1,m_fullHeight-142); data[QStringLiteral("contentWidth")]=m_contentWidth; data[QStringLiteral("contentHeight")]=m_contentHeight;
    data[QStringLiteral("scrollX")]=m_scrollX; data[QStringLiteral("scrollY")]=m_scrollY;
    QVariantList nodes, edges;
    nodes.reserve(m_model.skills.size());
    const bool canSpend = !m_apply.active && !m_apply.balanceUncertain && m_model.Remaining() > 0;
    for (const auto& [id, skill] : m_model.skills) {
        const auto position=m_positions.at(id);
        QVariantMap node;
        node[QStringLiteral("id")]=id; node[QStringLiteral("name")]=Text(skill.name); node[QStringLiteral("symbol")]=Text(skill.symbol);
        node[QStringLiteral("x")]=position.x-m_scrollX; node[QStringLiteral("y")]=position.y-m_scrollY;
        const int learned = m_model.Learned(id);
        const int projected = m_model.Projected(id);
        const bool unlocked = (learned == 0 || canSpend) && m_model.Unlocked(id);
        node[QStringLiteral("learned")]=learned; node[QStringLiteral("level")]=projected; node[QStringLiteral("selected")]=m_model.Selected(id);
        node[QStringLiteral("pending")]=m_model.Pending(id)>0; node[QStringLiteral("locked")]=learned==0 && !unlocked;
        node[QStringLiteral("available")]=canSpend && unlocked && projected<skill.cap;
        node[QStringLiteral("passive")]=skill.passive; node[QStringLiteral("cap")]=skill.cap;
        node[QStringLiteral("jobBlocked")]=!m_model.GroupAvailable(id);
        nodes.push_back(node);
        for (const auto& req : skill.requires) {
            const auto parent=m_positions.at(req.id);
            edges.push_back(QVariantMap{{QStringLiteral("x1"),parent.x+skilltree::Geometry::width/2-m_scrollX},{QStringLiteral("y1"),parent.y+skilltree::Geometry::height-m_scrollY},
                {QStringLiteral("x2"),position.x+skilltree::Geometry::width/2-m_scrollX},{QStringLiteral("y2"),position.y-m_scrollY},
                {QStringLiteral("detour"),position.y-parent.y>skilltree::Geometry::height+skilltree::Geometry::rowGap},
                {QStringLiteral("childId"),id},{QStringLiteral("parentId"),req.id},
                {QStringLiteral("met"),m_model.Projected(req.id)>=req.level},{QStringLiteral("level"),req.level}});
        }
    }
    data[QStringLiteral("nodes")]=nodes; data[QStringLiteral("edges")]=edges;
    m_cachedData = data;
    // A changed level, job or draft can change the tooltip without mouse motion.
    m_cachedHover.clear();
    return data;
}

QVariantMap QtSkillTree::HoverData() const
{
    if (m_cachedData.isEmpty()) Data();
    if (!m_hover || !m_model.skills.count(m_hover)) return {};
    if (!m_cachedHover.isEmpty()) return m_cachedHover;
    const auto requirements = m_model.Requirements(m_hover);
    QVariantMap levels;
    for (const auto& [id, level] : requirements) levels.insert(QString::number(id), level);
    QString tooltip;
    const auto& skill=m_model.skills.at(m_hover);
    tooltip=Text(skill.name)+QString(" | Learned %1 / cap %2").arg(m_model.Learned(m_hover)).arg(skill.cap);
    if (skill.quest || skill.grantedOnly) tooltip+=" | Quest/granted skill";
    if (skill.passive) tooltip+=" | Passive";
    if (skill.baseLevel) tooltip+=QString(" | Base Lv. %1").arg(skill.baseLevel);
    if (skill.jobLevel) tooltip+=QString(" | Job Lv. %1").arg(skill.jobLevel);
    const bool jobBlocked = !m_model.GroupAvailable(m_hover);
    for (const auto& [id, level] : requirements) tooltip+=QString("\n%1: %2 / %3 required").arg(Text(m_model.skills.at(id).name)).arg(m_model.Projected(id)).arg(level);
    const int next = m_apply.active || m_apply.balanceUncertain ? 0 : m_model.NextPoint(m_hover);
    const QString preview = next ? QString("Next point: %1 Lv. %2")
        .arg(Text(m_model.skills.at(next).name)).arg(m_model.Projected(next) + 1) : QString();
    m_cachedHover = {{"id", m_hover}, {"levels", levels}, {"tooltip", tooltip}, {"preview", preview}, {"jobBlocked", jobBlocked}};
    return m_cachedHover;
}
#endif
