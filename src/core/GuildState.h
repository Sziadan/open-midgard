#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>

namespace ro::guild {
inline constexpr std::uint32_t kMaxPositions = 20;
struct Member {std::uint32_t account=0,character=0,exp=0,position=0;int job=0,level=0;bool online=false;std::string name;std::uint16_t gender=0,hairStyle=0,hairColor=0;};
struct Position {
    std::uint32_t id=0,mode=0,tax=0;
    std::string name;
    bool modeKnown=false;
};
struct Relation {std::uint32_t id=0;bool hostile=false;std::string name;};
struct Ban {std::string name,reason;};
struct WindowState {
    std::uint32_t id=0,level=0,online=0,capacity=0,averageLevel=0,exp=0,nextExp=0,emblemVersion=0,menuFlags=0;
    bool loaded=false;
    std::string name,master,territory,noticeTitle,notice;
    std::vector<Member> members;
    std::map<std::uint32_t,Position> positions;
    std::vector<Relation> relations;
    std::vector<Ban> bans;
};
inline bool FindLocalPosition(const WindowState& state,std::uint32_t character,std::uint32_t& permissions,std::string& title)
{
    const auto member=std::find_if(state.members.begin(),state.members.end(),[&](const auto& item){return item.character==character;});
    if(member==state.members.end())return false;
    const auto position=state.positions.find(member->position);
    if(position==state.positions.end())return false;
    if (position->second.modeKnown) permissions=position->second.mode;
    title=position->second.name;
    return true;
}
inline std::uint32_t Read(const unsigned char* p){return p[0]|(std::uint32_t(p[1])<<8)|(std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);}
inline unsigned short ReadShort(const unsigned char* p){return p[0]|(p[1]<<8);}
inline std::string Text(const unsigned char* p,std::size_t n){std::size_t i=0;while(i<n && p[i])++i;return {reinterpret_cast<const char*>(p),i};}

// The active pre-Renewal protocol, as laid out in Ref/packet.h and rAthena.
// Reject incomplete record arrays before replacing any previously valid state.
inline bool ReadWindowPacket(WindowState& state,unsigned short op,const unsigned char* p,std::size_t size)
{
    if(!p)return false;
    if(op==0x182 || op==0x176){
        if(size<106)return false;
        const auto* row=p+2;
        Member member{Read(row),Read(row+4),Read(row+18),Read(row+26),ReadShort(row+14),ReadShort(row+16),Read(row+22)!=0,Text(row+80,24)};
        auto existing=std::find_if(state.members.begin(),state.members.end(),[&](const auto& m){return m.account==member.account&&m.character==member.character;});
        if(existing==state.members.end())state.members.push_back(member);else *existing=member;
        state.online=std::count_if(state.members.begin(),state.members.end(),[](const auto& m){return m.online;});return true;
    }
    if (op == 0x0184) {
        if (size != 10) return false;
        const auto id = Read(p + 2);
        const auto flag = Read(p + 6);
        if (!id || flag > 1) return false;
        state.relations.erase(std::remove_if(state.relations.begin(), state.relations.end(), [&](const Relation& relation) {
            return relation.id == id && relation.hostile == (flag == 1);
        }), state.relations.end());
        return true;
    }
    if(op==0x185){if(size<34)return false;Relation relation{Read(p+6),Read(p+2)!=0,Text(p+10,24)};auto old=std::find_if(state.relations.begin(),state.relations.end(),[&](const auto& r){return r.id==relation.id&&r.hostile==relation.hostile;});if(old==state.relations.end())state.relations.push_back(relation);else *old=relation;return true;}
    if(op==0x150 || op==0x1b6) {
        if(size!=(op==0x150?110u:114u))return false;
        state.id=Read(p+2);state.level=Read(p+6);state.online=Read(p+10);state.capacity=Read(p+14);
        state.averageLevel=Read(p+18);state.exp=Read(p+22);state.nextExp=Read(p+26);state.emblemVersion=Read(p+42);
        state.name=Text(p+46,24);state.master=Text(p+70,24);state.territory=Text(p+94,16);state.loaded=true;return true;
    }
    if (op == 0x014e) {
        if (size != 6) return false;
        state.menuFlags = Read(p + 2);
        return true;
    }
    if (op == 0x014c) {
        constexpr std::size_t headerSize = 4;
        constexpr std::size_t rowSize = 32;
        if (size < headerSize || ReadShort(p + 2) != size || (size - headerSize) % rowSize != 0) {
            return false;
        }
        std::vector<Relation> relations;
        relations.reserve((size - headerSize) / rowSize);
        for (std::size_t offset = headerSize; offset < size; offset += rowSize) {
            const auto* row = p + offset;
            const auto opposition = Read(row);
            const auto id = Read(row + 4);
            if (opposition > 1 || id == 0) return false;
            relations.push_back({id, opposition != 0, Text(row + 8, 24)});
        }
        state.relations.swap(relations);
        return true;
    }
    if (op == 0x0154) {
        constexpr std::size_t headerSize = 4;
        constexpr std::size_t rowSize = 104;
        if (size < headerSize || ReadShort(p + 2) != size || (size - headerSize) % rowSize != 0) {
            return false;
        }
        std::vector<Member> members;
        members.reserve((size - headerSize) / rowSize);
        std::uint32_t online = 0;
        for (std::size_t offset = headerSize; offset < size; offset += rowSize) {
            const auto* row = p + offset;
            const auto account = Read(row);
            const auto character = Read(row + 4);
            if (account == 0 || character == 0) return false;
            const bool isOnline = Read(row + 22) != 0;
            Member member{account, character, Read(row + 18), Read(row + 26),
                ReadShort(row + 14), ReadShort(row + 16), isOnline, Text(row + 80, 24)};
            member.hairStyle = ReadShort(row + 8);
            member.hairColor = ReadShort(row + 10);
            member.gender = ReadShort(row + 12);
            members.push_back(std::move(member));
            online += isOnline;
        }
        state.members.swap(members);
        state.online = online;
        return true;
    }
    if (op == 0x0156) {
        constexpr std::size_t headerSize = 4;
        constexpr std::size_t rowSize = 12;
        if (size < headerSize || ReadShort(p + 2) != size || (size - headerSize) % rowSize != 0) {
            return false;
        }
        for (std::size_t offset = headerSize; offset < size; offset += rowSize) {
            const auto* row = p + offset;
            if (Read(row) == 0 || Read(row + 4) == 0 || Read(row + 8) >= kMaxPositions) {
                return false;
            }
        }
        for (std::size_t offset = headerSize; offset < size; offset += rowSize) {
            const auto* row = p + offset;
            const auto account = Read(row);
            const auto character = Read(row + 4);
            const auto member = std::find_if(state.members.begin(), state.members.end(), [&](const Member& entry) {
                return entry.account == account && entry.character == character;
            });
            if (member != state.members.end()) member->position = Read(row + 8);
        }
        return true;
    }
    if (op == 0x0160) {
        constexpr std::size_t headerSize = 4;
        constexpr std::size_t rowSize = 16;
        if (size != headerSize + kMaxPositions * rowSize || ReadShort(p + 2) != size) {
            return false;
        }
        std::map<std::uint32_t, Position> positions;
        for (std::size_t offset = headerSize; offset < size; offset += rowSize) {
            const auto* row = p + offset;
            const auto id = Read(row);
            if (id >= kMaxPositions || positions.count(id)) return false;
            const auto old = state.positions.find(id);
            positions.emplace(id, Position{id, Read(row + 4), Read(row + 12),
                old == state.positions.end() ? std::string{} : old->second.name, true});
        }
        state.positions.swap(positions);
        return true;
    }
    if (op == 0x0166) {
        constexpr std::size_t headerSize = 4;
        constexpr std::size_t rowSize = 28;
        if (size != headerSize + kMaxPositions * rowSize || ReadShort(p + 2) != size) {
            return false;
        }
        std::map<std::uint32_t, Position> positions;
        for (std::size_t offset = headerSize; offset < size; offset += rowSize) {
            const auto* row = p + offset;
            const auto id = Read(row);
            if (id >= kMaxPositions || positions.count(id)) return false;
            const auto old = state.positions.find(id);
            Position position = old == state.positions.end() ? Position{} : old->second;
            position.id = id;
            position.name = Text(row + 4, 24);
            positions.emplace(id, std::move(position));
        }
        state.positions.swap(positions);
        return true;
    }
    if (op == 0x0163) {
        constexpr std::size_t headerSize = 4;
        constexpr std::size_t rowSize = 88;
        if (size < headerSize || ReadShort(p + 2) != size || (size - headerSize) % rowSize != 0) {
            return false;
        }
        std::vector<Ban> bans;
        bans.reserve((size - headerSize) / rowSize);
        for (std::size_t offset = headerSize; offset < size; offset += rowSize) {
            bans.push_back({Text(p + offset, 24), Text(p + offset + 48, 40)});
        }
        state.bans.swap(bans);
        return true;
    }
    if (op == 0x016f) {
        if (size != 182) return false;
        state.noticeTitle = Text(p + 2, 60);
        state.notice = Text(p + 62, 120);
        return true;
    }
    if(op==0x16d || op==0x1f2){
        const bool hasAppearance = op==0x1f2;
        if(size!=(hasAppearance ? 20u : 14u))return false;
        const std::uint32_t account=Read(p+2),character=Read(p+6),status=Read(p+10);
        if(status>1)return false;
        auto member=std::find_if(state.members.begin(),state.members.end(),[&](const auto& m){return m.account==account&&m.character==character;});
        if(member!=state.members.end()){
            member->online=status==1;
            if(hasAppearance){
                member->gender=ReadShort(p+14);
                member->hairStyle=ReadShort(p+16);
                member->hairColor=ReadShort(p+18);
            }
            state.online=std::count_if(state.members.begin(),state.members.end(),[](const auto& m){return m.online;});
        }
        return true;
    }
    if (op != 0x0174 || size != 44 || ReadShort(p + 2) != size) return false;
    const auto id = Read(p + 4);
    if (id >= kMaxPositions) return false;
    state.positions[id] = Position{id, Read(p + 8), Read(p + 16), Text(p + 20, 24), true};
    return true;
}
}
