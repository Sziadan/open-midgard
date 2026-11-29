#pragma once

#include "GuildState.h"

namespace ro::guild {
class MemberRankEdits {
public:
    static bool CanEdit(const WindowState& state, std::uint32_t guildId, bool isMaster)
    {
        return guildId != 0 && guildId == state.id && isMaster && (state.menuFlags & 0x02u) != 0;
    }

    void Clear()
    {
        m_guildId = 0;
        m_changes.clear();
    }

    void Stage(const WindowState& state, std::uint32_t guildId, bool isMaster,
        std::uint32_t character, std::uint32_t position)
    {
        if (!CanEdit(state, guildId, isMaster)) return;
        if (m_guildId != guildId) {
            Clear();
            m_guildId = guildId;
        }
        const auto member = std::find_if(state.members.begin(), state.members.end(),
            [&](const auto& entry) { return entry.character == character; });
        if (member == state.members.end() || !member->position || member->name == state.master
            || !IsAssignable(state, position)) return;
        if (member->position == position) {
            m_changes.erase(character);
        } else {
            m_changes[character] = {member->account, position};
        }
    }

    std::uint32_t Position(const WindowState& state, std::uint32_t guildId, const Member& member) const
    {
        const auto pending = m_changes.find(member.character);
        if (m_guildId == guildId && pending != m_changes.end() && pending->second.account == member.account
            && member.position && member.name != state.master && IsAssignable(state, pending->second.position)) {
            return pending->second.position;
        }
        return member.position;
    }

    std::vector<unsigned char> BuildPacket(const WindowState& state, std::uint32_t guildId, bool isMaster) const
    {
        if (m_guildId != guildId || !CanEdit(state, guildId, isMaster) || m_changes.empty()) return {};
        std::vector<unsigned char> packet{0x55, 0x01, 0, 0};
        const auto append = [&](std::uint32_t value) {
            for (int byte = 0; byte < 4; ++byte) packet.push_back(static_cast<unsigned char>(value >> (8 * byte)));
        };
        for (const auto& [character, change] : m_changes) {
            const auto member = std::find_if(state.members.begin(), state.members.end(),
                [&](const auto& entry) { return entry.character == character && entry.account == change.account; });
            if (member == state.members.end() || Position(state, guildId, *member) == member->position) continue;
            append(change.account);
            append(character);
            append(change.position);
        }
        if (packet.size() == 4 || packet.size() > 2048) return {};
        packet[2] = static_cast<unsigned char>(packet.size());
        packet[3] = static_cast<unsigned char>(packet.size() >> 8);
        return packet;
    }

private:
    static bool IsAssignable(const WindowState& state, std::uint32_t position)
    {
        return position > 0 && position < kMaxPositions && state.positions.find(position) != state.positions.end();
    }

    struct Change { std::uint32_t account, position; };
    std::uint32_t m_guildId = 0;
    std::map<std::uint32_t, Change> m_changes;
};
}
