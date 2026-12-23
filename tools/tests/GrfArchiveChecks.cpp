#include "core/File.h"
#include "core/GPak.h"
#include "core/AssetReadAhead.h"
#include "res/GameMasterPalette.h"
#include "res/PaletteRes.h"
#include "render3d/Device.h"
#include "session/Session.h"
#include "item/Item.h"
#include "lua/LuaBridge.h"
#include "res/GndRes.h"
#include "res/ModelRes.h"
#include <set>
#include "res/Sprite.h"
#include "res/ActRes.h"
#include "session/ModernJobs.h"
#include "res/WorldRes.h"
#include "world/World.h"
#include "world/3dActor.h"
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
void require(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

// A virtual hole puts both the payload and the index above 4 GiB without
// creating a multi-gigabyte file on CI runners.
struct Fixture : CMemFile {
    std::array<u8, 46> header{};
    std::vector<u8> tail;
    u64 base;
    u64 size() override { return base + tail.size(); }
    const u8* read(u64 offset, u64 length) override {
        if (offset == 0 && length <= header.size()) return header.data();
        if (offset < base || offset > size() || length > size() - offset) return nullptr;
        return tail.data() + (offset - base);
    }
    Fixture(bool wide, bool brokenName = false) {
        const u64 hole = wide ? (1ull << 32) : 0;
        base = 46 + hole;
        std::memcpy(header.data(), wide ? "Event Horizon" : "Master of Magic", wide ? 14 : 15);
        header[43] = wide ? 3 : 2;
        header[38] = wide ? 1 : 8;
        tail = {1, 2, 3};
        const u64 table = hole + tail.size();
        std::memcpy(header.data() + 30, &table, 8);
        std::vector<u8> index = {'a', 0};
        index.resize(index.size() + (wide ? 21 : 17));
        index[2] = index[6] = index[10] = 3;
        std::memcpy(index.data() + 15, &hole, wide ? 8 : 4);
        if (brokenName) index[1] = 'b';
        const auto start = tail.size() + (wide ? 4 : 0);
        uLongf bytes = compressBound(index.size());
        tail.resize(start + 8 + bytes);
        require(compress(tail.data() + start + 8, &bytes, index.data(), index.size()) == Z_OK, "fixture");
        tail.resize(start + 8 + bytes);
        tail[start] = static_cast<u8>(bytes);
        tail[start + 4] = static_cast<u8>(index.size());
    }
};

void checkModelLayouts()
{
    for (bool extended : {false, true}) {
        std::vector<u8> bytes(79);
        std::memcpy(bytes.data(), "GRSM\x01\x05", 6);
        bytes[75] = 2;
        for (const char* name : {"Lamp", "Object153"}) {
            const size_t start = bytes.size();
            bytes.resize(start + 184); // two names, textures, transform, three mesh counts
            std::memcpy(bytes.data() + start, name, std::strlen(name));
            if (extended) bytes.resize(bytes.size() + 4);
            bytes.insert(bytes.end(), {1, 0, 0, 0, 42, 0, 0, 0});
            bytes.resize(bytes.size() + 16);
            if (extended) bytes.resize(bytes.size() + 4);
        }
        bytes.resize(bytes.size() + (extended ? 4 : 12));
        C3dModelRes model;
        require(model.LoadFromBuffer("test.rsm", bytes.data(), int(bytes.size())), "model layout");
        const auto* node = model.FindNode("Object153");
        require(node && node->rotanim.m_animdata.size() == 1 &&
            node->rotanim.m_animdata[0].frame == 42, "model rotation track misaligned");
    }
    std::vector<u8> single(79 + 184);
    std::memcpy(single.data(), "GRSM\x01\x05", 6);
    single[75] = 1;
    single.insert(single.end(), {0,0,0,0, 1,0,0,0, 42,0,0,0});
    single.resize(single.size() + 16 + 8);
    C3dModelRes singleModel;
    require(singleModel.LoadFromBuffer("single.rsm", single.data(), int(single.size())) &&
        singleModel.m_objectList.front()->rotanim.m_animdata.at(0).frame == 42,
        "single extended rotation confused with model scale");
    const u8 count[] = {0x4f, 0x62, 0x6a, 0x65};
    C3dRotAnim rot;
    size_t offset = 0;
    require(!rot.LoadFromBuffer(count, sizeof(count), &offset) && rot.m_animdata.empty(),
            "oversized keyframe array accepted");
}

void checkModernLayouts()
{
    std::vector<u8> bytes;
    const auto put = [&](const auto& value) {
        const auto* p = reinterpret_cast<const u8*>(&value);
        bytes.insert(bytes.end(), p, p + sizeof(value));
    };
    const auto str = [&](std::string value) {
        put(int(value.size()));
        bytes.insert(bytes.end(), value.begin(), value.end());
    };
    for (u8 version : {1, 2, 3}) {
        bytes = {'G','R','S','M',2,version};
        put(30); put(2); put(u8(128)); put(30.0f);
        if (version < 3) { put(1); str("leaf.tga"); }
        put(1); str("Tree"); put(1);
        str("Tree"); str(""); put(1);
        if (version == 3) str("leaf.tga"); else put(0);
        put(vector3d{1,0,0}); put(vector3d{0,1,0}); put(vector3d{0,0,1});
        put(vector3d{10,3,7});
        put(3); put(vector3d{}); put(vector3d{1,0,0}); put(vector3d{0,1,0});
        put(3); put(tvertex3d{}); put(tvertex3d{0,1,0}); put(tvertex3d{0,0,1});
        put(1);
        if (version >= 2) put(28);
        put(face3d{{0,1,2},{0,1,2},0,1,2});
        if (version >= 2) put(3);
        put(0); put(0); put(2);
        put(posKeyframe{0,10,3,7}); put(0);
        put(posKeyframe{30,12,3,7}); put(0);
        if (version == 3) {
            put(1); put(0); put(1); put(1); put(2);
            put(-1); put(-1.0f); put(30); put(30.0f);
        }
        C3dModelRes model;
        require(model.LoadFromBuffer("test.rsm2", bytes.data(), int(bytes.size())), "modern model");
        require(model.m_materialNames == std::vector<std::string>{"leaf.tga"} &&
            model.m_animLen == 6000 && model.m_alpha == 128, "modern material and timing");
        C3dActor actor;
        const std::vector<CTexture*> textures{nullptr};
        require(actor.AssignModel(*model.m_objectList.front(), model, &textures), "modern actor");
        actor.SetFrame(3000);
        const auto& node = *actor.m_node->m_children.at(0);
        require(node.m_ltm.m[3][0] == 11 && actor.m_posOffset.x == 0 &&
            actor.m_node->m_ltm.m[1][1] == -1 && node.m_mesh->m_face.at(0).twoSide, "modern pose");
        if (version == 3)
            require(node.m_uvTransforms.at(0).v == 15.5f, "texture animation pre-roll");
        C3dModelRes truncated;
        require(!truncated.LoadFromBuffer("bad.rsm2", bytes.data(), int(bytes.size()) - 1),
                "truncated animation accepted");
    }

    for (int build : {220, 221, 280}) {
        const u8 minor = build == 280 ? 8 : 7;
        bytes = {'G','R','S','W',2,minor};
        put(build); put(u8(0));
        bytes.resize(bytes.size() + 160 + 36 + 16); // names, lighting, bounds
        if (build >= 221) { put(1); put(42); }
        put(2);
        for (int i = 0; i < 2; ++i) {
            put(1);
            bytes.resize(bytes.size() + 52);
            put(u8(0)); put(7);
            if (minor == 8) put(u8(1));
            put("tree.rsm2");
            bytes.resize(bytes.size() + 196 - sizeof("tree.rsm2"));
        }
        C3dWorldRes world;
        require(world.LoadFromBuffer("test.rsw", bytes.data(), int(bytes.size())) &&
            world.m_3dActors.size() == 2 &&
            !std::strcmp(world.m_3dActors.back()->modelName, "tree.rsm2"), "RSW placement alignment");
        require(!world.LoadFromBuffer("bad.rsw", bytes.data(), int(bytes.size()) - 1),
            "truncated placement accepted");
    }

    bytes = {'G','R','A','T',1,3};
    put(2); put(1);
    for (u32 flag : {0x80000000u, 0x80000001u}) {
        bytes.resize(bytes.size()+16);
        put(flag);
    }
    C3dAttr attr;
    require(attr.LoadFromBuffer("test.gat", bytes.data(), int(bytes.size())) &&
        attr.m_waterTiles.at(0) && attr.m_cells[0].flag == 0 && attr.m_cells[1].flag == 1,
        "GAT water changed walkability");

    for (u8 version : {8,9}) {
        bytes = {'G','R','G','N',1,version};
        put(2); put(1); put(10.0f); put(0); put(80);
        put(1); put(8); put(8); put(1);
        bytes.resize(bytes.size()+256, 127);
        put(0); put(GndCellFmt17{}); put(GndCellFmt17{});
        put(CGndRes::Water{1,2,3,4,5,6}); put(2); put(1);
        for (int i : {7,8}) {
            if (version == 8) put(float(i));
            else put(CGndRes::Water{float(i),i,3,4,5,6});
        }
        CGndRes ground;
        require(ground.LoadFromBuffer("test.gnd", bytes.data(), int(bytes.size())) &&
            ground.m_lminfoRaw.size() == 256 && ground.waterZones.at(1).level == 8 &&
            ground.waterZones.at(1).type == (version == 8 ? 2 : 8), "GND zones");
        require(!ground.LoadFromBuffer("bad.gnd", bytes.data(), int(bytes.size())-1),
            "truncated water zone accepted");
    }
}

void checkWorldAssets(const char* archive)
{
    g_fileMgr.AddPak(archive);
    unsigned failed = 0;
    for (const char* ext : {"rsm2", "rsw", "gnd", "gat", "rsm"}) {
        std::vector<std::string> names;
        g_fileMgr.CollectDataNamesByExtension(ext, names);
        unsigned loaded = 0;
        for (const auto& path : names) {
            int size = 0;
            std::unique_ptr<u8[]> raw(g_fileMgr.GetData(path.c_str(), &size));
            C3dModelRes model;
            CGndRes ground;
            C3dAttr attr;
            C3dWorldRes world;
            CRes* res = &model;
            if (!std::strcmp(ext, "rsw")) res = &world;
            if (!std::strcmp(ext, "gat")) res = &attr;
            if (!std::strcmp(ext, "gnd")) res = &ground;
            if (!raw || size < 6 || !res->LoadFromBuffer(path.c_str(), raw.get(), size)) {
                if (failed < 20) std::printf("failed %s (%d bytes)\n", path.c_str(), size);
                ++failed;
                continue;
            }
            if (model.m_rsm2) {
                std::vector<CTexture*> slots(model.m_materialNames.size(), nullptr);
                C3dActor actor;
                require(actor.AssignModel(*model.m_objectList.front(), model, &slots), "RSM2 actor");
                actor.SetFrame(model.m_animLen / 2);
                actor.UpdateBound();
                require(std::isfinite(actor.m_boundRadius), "invalid animated model bounds");
            }
            ++loaded;
        }
        std::printf("%s: %u/%zu loaded\n", ext, loaded, names.size());
        std::fflush(stdout);
    }
    require(!failed, "world archive scan");
}

void checkMapModels(const char* archive)
{
    g_fileMgr.AddPak(archive);
    C3dWorldRes world;
    require(world.Load("data\\prt_in.rsw"), "Prontera interior map");
    std::set<std::string> paths;
    for (const auto* actor : world.m_3dActors)
        paths.emplace(std::string("data\\model\\") + actor->modelName);
    unsigned failed = 0;
    for (const auto& path : paths) {
        C3dModelRes model;
        if (!model.Load(path.c_str())) {
            if (++failed <= 5) std::printf("failed %s\n", path.c_str());
        }
    }
    std::printf("prt_in: %zu objects, %zu distinct models, %u failed\n",
                world.m_3dActors.size(), paths.size(), failed);
    require(!paths.empty() && !failed, "map model load");
    std::vector<std::string> names;
    g_fileMgr.CollectDataNamesByExtension("rsm", names);
    unsigned tested = 0;
    for (const auto& name : names) {
        int size = 0;
        std::unique_ptr<u8[]> raw(g_fileMgr.GetData(name.c_str(), &size));
        if (!raw || size < 6 || std::memcmp(raw.get(), "GRSM\x01\x05", 6)) continue;
        C3dModelRes model;
        require(model.LoadFromBuffer(name.c_str(), raw.get(), size), name.c_str());
        ++tested;
    }
    std::printf("Loaded %u RSM 1.5 files out of %zu models\n", tested, names.size());
}

void synthetic()
{
    CGPak pak;
    // 1.0 uses a nibble-swapped name, biased lengths and an uncompressed index.
    Fixture legacy(false);
    legacy.header[43] = 1;
    legacy.tail.resize(3);
    legacy.tail.insert(legacy.tail.end(), {2,0,0,0, 0x16,0, 0xd1,2,0,0, 0xce,0x92,0,0,
                                            3,0,0,0, 0, 0,0,0,0});
    PakPack old{};
    u8 stored[3]{};
    require(pak.Open(&legacy) && pak.GetInfo(CHash("a"), &old) && pak.GetData(old, stored)
        && stored[2] == 3, "GRF 1.0 stored file");
    for (bool wide : {false, true}) {
        Fixture file(wide);
        PakPack entry{};
        u8 data[3]{};
        require(pak.Open(&file) && pak.GetInfo(CHash("A"), &entry) &&
            pak.GetData(entry, data) && data[0] == 1 && data[2] == 3, "archive lookup");
        entry.m_Offset = UINT64_MAX;
        require(!pak.GetData(entry, data), "wrapped payload");
        file.tail.pop_back();
        require(!pak.Open(&file) && !pak.GetInfo(CHash("A"), nullptr), "truncated index");
        Fixture invalid(wide, true);
        require(!pak.Open(&invalid), "unterminated name");
        Fixture wrongMagic(wide);
        wrongMagic.header[0] = 0;
        require(!pak.Open(&wrongMagic), "signature");
    }
}

// Optional local integration check. Run once per archive, passing --assets
// for base data.grf files which include the Prontera map and cursor.
struct Scan : CGPak {
    bool run(const char* path) {
        CMemMapFile file;
        require(file.open(path) && Open(&file), "open archive");
        for (const auto& entry : m_PakPack) {
            PakPack found{};
            require(GetInfo(CHash(entry.m_fName.m_String), &found), "entry lookup");
        }
        std::sort(m_PakPack.begin(), m_PakPack.end(),
            [](const PakPack& a, const PakPack& b) { return a.m_Offset < b.m_Offset; });
        std::vector<u8> data;
        unsigned errors = 0, high = 0;
        std::array<unsigned, 256> types{};
        for (const auto& entry : m_PakPack) {
            require(entry.m_size < (512u << 20), "oversized test entry");
            data.resize(size_t(entry.m_size) + 1);
            if (!GetData(entry, data.data())) {
                if (++errors <= 5) std::printf("failed %s type=%u size=%u offset=%llu\n", entry.m_fName.m_String, entry.m_type,
                    entry.m_size, static_cast<unsigned long long>(entry.m_Offset));
            } else {
                ++types[entry.m_type];
                if (entry.m_Offset + 46 > UINT32_MAX) ++high;
            }
        }
        std::printf("%s v%x entries=%u files=%zu high=%u errors=%u\n", path, m_FileVer, m_FileCount, m_PakPack.size(), high, errors);
        for (unsigned i = 0; i < types.size(); ++i)
            if (types[i]) std::printf("type %u: %u\n", i, types[i]);
        return errors == 0;
    }
};

void checkModernJobs(const char* archive, bool modern)
{
    g_fileMgr.AddPak(archive);
    require(g_buabridge.Initialize(), "Lua initialization");
    if (modern) {
        require(g_buabridge.LoadRagnarokScriptOnce("lua files\\datainfo\\jobname.lub"), "jobname.lub execution");
        int id = -1;
        require(g_buabridge.GetGlobalTableIntegerByStringKey("jobtbl", "JT_SHADOW_CROSS", &id)
            && id == 4254, "Shadow Cross Lua identity");
        require(g_buabridge.GetGlobalTableIntegerByStringKey("jobtbl", "JT_IRO_Atroce", &id) &&
            id > 0 && id < 65536, "mixed-case NPC identity");
    }
    unsigned pairs = 0, dyes = 0;
    for (const auto& job : ro::jobs::identities) {
        const auto* look = ro::jobs::appearance(job.id);
        const auto* label = g_session.GetJobDisplayName(job.id);
        require(look && label && *label && g_session.GetJobDisplayName(job.id) == label, "modern job label cache");
        if (!look->message) require(!std::strcmp(label, look->label), "incorrect fourth job name");
        require(!std::strcmp(g_session.GetJobName(job.id), job.symbol), "modern job symbol");
        for (int sex : {0, 1}) {
            if ((!sex && (look->id == 4211 || look->id == 4068 || look->id == 4263 || look->id == 4304)) ||
                (sex && (look->id == 4212 || look->id == 4069 || look->id == 4264 || look->id == 4305))) continue;
            char path[260]{};
            const std::string action = g_session.GetJobActName(job.id, sex, path);
            const std::string sprite = g_session.GetJobSprName(job.id, sex, path);
            CActRes act;
            CSprRes spr;
            if (!act.Load(action.c_str()) || !spr.Load(sprite.c_str()) ||
                (modern && sprite.find(look->body) == std::string::npos)) {
                std::printf("Body failure %d sex %d\n", job.id, sex);
                throw std::runtime_error(job.symbol);
            }
            ++pairs;
            CPaletteRes pal;
            if (pal.Load(g_session.GetBodyPaletteName(job.id, sex, 1, path))) ++dyes;
            else require(!modern, "missing modern palette");
            if (job.id == 4254) {
                require(!std::strcmp(label, "Shadow Cross"), "Shadow Cross label");
                require(sprite == g_session.GetPlayerBodySprName(job.id, sex, 1266, path), "katar body mismatch");
                if (modern) {
                    require(pal.Load(g_session.GetBodyPaletteName(job.id, sex, 2, path)), "Shadow Cross dye");
                    require(g_fileMgr.IsExist(g_session.GetImfName(job.id, 1, sex, path)), "Shadow Cross IMF");
                } else require(sprite == g_session.GetJobSprName(12, sex, path), "classic Assassin fallback");
            }
        }
    }
    std::printf("Resolved %zu jobs, %u body pairs, %u dyes\n", std::size(ro::jobs::identities), pairs, dyes);
}

// Keep the base GRF and the GM custom palette overlay separate.
void checkAppearance(const char* base, const char* custom)
{
    g_fileMgr.AddPak(base);
    g_fileMgr.AddPak(custom);
    require(std::strcmp(g_session.GetJobDisplayName(4009), "High Priest") == 0, "job display name");
    require(std::strcmp(g_session.GetJobName(4009), "PRIEST_H") == 0, "job resource token");
    for (int sex : {0, 1}) {
        char path[260]{};
        CSprRes body;
        require(body.Load(g_session.GetJobSprName(JT_G_MASTER, sex, path)), "GM body");
        std::array<bool, 256> used{};
        for (auto* image : body.m_sprites[0])
            for (auto index : image->indices) used[index] = true;
        require(used[123], "GM body indices");
        unsigned stock = 0, adapted = 0, extra = 0;
        for (int id = 1; id <= 27; ++id) {
            CPaletteRes pal;
            if (!pal.Load(g_session.GetBodyPaletteName(JT_G_MASTER, sex, id, path))) {
                require(id >= 5 && id <= 7, "missing dye");
                continue;
            }
            std::array<unsigned int, 256> colors{};
            g_3dDevice.ConvertPalette(colors.data(), pal.m_pal, 256);
            const auto before = colors;
            AdaptGameMasterPalette(body.m_pal, colors);
            for (int i = 1; i < 256; ++i)
                require(!used[i] || colors[i] != 0xffff00ffu, "visible GM pixel uses magenta");
            if (id >= 8) {
                require(colors == before, "custom dye changed");
                ++extra;
            } else {
                if (before[123] != 0xffff00ffu) require(colors == before, "classic dye changed");
                ++stock;
                if (colors != before) ++adapted;
            }
        }
        std::printf("GM sex=%d stock=%u adapted=%u custom=%u\n", sex, stock, adapted, extra);
    }
}

template<class T> void checkResource(const char* name)
{
    int size = 0, stagedSize = 0;
    std::unique_ptr<u8[]> raw(g_fileMgr.GetData(name, &size));
    require(raw && size > 0, name);
    AssetReadAhead batch;
    batch.request(name, 32u << 20);
    std::unique_ptr<u8[]> staged(g_fileMgr.GetData(name, &stagedSize));
    require(staged && stagedSize == size && !std::memcmp(raw.get(), staged.get(), size), "read-ahead mismatch");
    auto resource = std::make_unique<T>();
    require(resource->LoadFromBuffer(name, raw.get(), size), name);
    std::printf("loaded %s (%d bytes)\n", name, size);
}
}

int main(int argc, char** argv)
{
    try {
        synthetic();
        checkModelLayouts();
        checkModernLayouts();
        if (argc == 3 && !std::strcmp(argv[1], "--world-assets")) {
            checkWorldAssets(argv[2]);
            return 0;
        }
        if (argc == 3 && std::strcmp(argv[1], "--map-models") == 0) {
            checkMapModels(argv[2]);
            return 0;
        }
        if (argc >= 2 && std::strcmp(argv[1], "--item-descriptions") == 0) {
            if (argc >= 3) g_fileMgr.AddPak(argv[2]);
            const auto card = g_ttemmgr.GetDescription(4001);
            const auto potion = g_ttemmgr.GetDescription(501);
            const auto cat = g_ttemmgr.GetDescription(5058);
            std::printf("Poring Card:\n%s\n", card.c_str());
            require(card.find("Perfect Dodge +1\n") != std::string::npos &&
                    card.find("^777777Card^000000") != std::string::npos &&
                    card.find("Weight") != std::string::npos, "Poring Card description");
            require(potion.find("A potion made from") != std::string::npos &&
                    (potion.find("^FFFFFF") != std::string::npos || potion.find("^ffffff") != std::string::npos),
                    "Red Potion description or color");
            require(cat.find("MDEF +15") != std::string::npos, "Drooping Cat description");
            if (argc == 2) {
                require(g_ttemmgr.GetDescription(502) == "Plain fallback", "plain description changed");
                require(g_ttemmgr.GetRecipeDescription(998) == "1 Iron Ore", "recipe changed");
            }
            return 0;
        }
        if (argc >= 2 && std::strcmp(argv[1], "--job-names") == 0) {
            if (argc >= 3) g_fileMgr.AddPak(argv[2]);
            require(g_buabridge.Initialize(), "Lua initialization");
            for (int id : {0, 8, 4001, 4008, 4009, 4010, 4011, 4014, 4017, 4020, 4021, 4022, 1002}) {
                const auto* name = g_session.GetJobDisplayName(id);
                require(name && *name, "missing job label");
                std::printf("%d=%s\n", id, name);
            }
            require(std::strcmp(g_session.GetJobName(4009), "PRIEST_H") == 0, "job resource token changed");
            return 0;
        }
        if (argc == 4 && std::strcmp(argv[1], "--modern-jobs") == 0) {
            checkModernJobs(argv[2], std::strcmp(argv[3], "modern") == 0);
            return 0;
        }
        if (argc == 4 && std::strcmp(argv[1], "--appearance") == 0) {
            checkAppearance(argv[2], argv[3]);
            return 0;
        }
        const bool passed = argc <= 1 || Scan{}.run(argv[1]);
        if (argc > 2 && std::strcmp(argv[2], "--assets") == 0) {
            g_fileMgr.AddPak(argv[1]);
            checkResource<CSprRes>("data\\sprite\\cursors.spr");
            checkResource<C3dAttr>("data\\prontera.gat");
            checkResource<CGndRes>("data\\prontera.gnd");
            checkResource<C3dWorldRes>("data\\prontera.rsw");
        }
        return passed ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "GRF check failed: %s\n", e.what());
        return 1;
    }
}
