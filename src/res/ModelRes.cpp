#include "ModelRes.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <cstring>

namespace {

struct face3d_v11 {
    u16 vertindex[3];
    u16 tvertindex[3];
    u16 meshMtlId;
    int twoSide;
};

struct offsetMatrix34 {
    float v11;
    float v12;
    float v13;
    float v21;
    float v22;
    float v23;
    float v31;
    float v32;
    float v33;
    float v41;
    float v42;
    float v43;
};

static_assert(sizeof(face3d_v11) == 20, "face3d_v11 size mismatch");
static_assert(sizeof(offsetMatrix34) == 48, "offsetMatrix34 size mismatch");

bool ReadU8(const unsigned char* buffer, size_t size, size_t* offset, u8* outValue)
{
    if (!offset || !outValue || *offset + sizeof(u8) > size) {
        return false;
    }

    *outValue = buffer[*offset];
    *offset += sizeof(u8);
    return true;
}

bool ReadI32(const unsigned char* buffer, size_t size, size_t* offset, int* outValue)
{
    if (!offset || !outValue || *offset > size || size - *offset < sizeof(int)) {
        return false;
    }

    std::memcpy(outValue, buffer + *offset, sizeof(int));
    *offset += sizeof(int);
    return true;
}

// Validate the full span before allocating, even when a misaligned count
// looks positive (e.g. the first four bytes of the next node's name).
bool ReadCount(const unsigned char* buffer, size_t size, size_t* offset, int* count, size_t stride)
{
    return ReadI32(buffer, size, offset, count) && *count >= 0
        && static_cast<size_t>(*count) <= (size - *offset) / stride;
}

// Some 1.5 exporters write only rotation keys per node. Check every node
// boundary and the global track and volume tables before allocating.
bool HasRotationOnlyNodes(const unsigned char* buffer, size_t size, size_t offset, int nodes)
{
    auto skipArray = [&](size_t stride) {
        int count;
        if (!ReadCount(buffer, size, &offset, &count, stride)) return false;
        offset += static_cast<size_t>(count) * stride;
        return true;
    };
    size_t rotationStart = offset;
    constexpr size_t transform = sizeof(offsetMatrix34) + 10 * sizeof(float);
    for (int i = 0; i < nodes; ++i) {
        if (size - offset < 80) return false;
        offset += 80; // node and parent names
        if (!skipArray(sizeof(int)) || size - offset < transform) return false;
        offset += transform;
        if (!skipArray(sizeof(vector3d)) || !skipArray(sizeof(tvertex3d)) ||
            !skipArray(sizeof(face3d))) return false;
        rotationStart = offset;
        if (!skipArray(sizeof(rotKeyframe))) return false;
    }
    const size_t globalTrack = offset;
    if (!skipArray(20) || !skipArray(40)) return false;
    // A single extended node with no position or scale samples looks like
    // an empty rotation track followed by global scales and a padding word.
    // Prefer the original extended layout when both interpretations fit.
    if (nodes == 1 && globalTrack == rotationStart + 4 && size - offset == 4) {
        size_t probe = globalTrack;
        int keys;
        if (ReadCount(buffer, size, &probe, &keys, sizeof(rotKeyframe)) && keys > 0 &&
            size - probe == size_t(keys) * sizeof(rotKeyframe) + 8) return false;
    }
    int padding;
    return offset == size || (size - offset == 4 && ReadI32(buffer, size, &offset, &padding) && padding == 0);
}

bool ReadF32(const unsigned char* buffer, size_t size, size_t* offset, float* outValue)
{
    if (!offset || !outValue || *offset + sizeof(float) > size) {
        return false;
    }

    std::memcpy(outValue, buffer + *offset, sizeof(float));
    *offset += sizeof(float);
    return true;
}

bool ReadBytes(const unsigned char* buffer, size_t size, size_t* offset, void* outValue, size_t byteCount)
{
    if (!offset || !outValue || *offset + byteCount > size) {
        return false;
    }

    std::memcpy(outValue, buffer + *offset, byteCount);
    *offset += byteCount;
    return true;
}

std::string ReadFixedString(const unsigned char* buffer, size_t size, size_t* offset, size_t fieldLength)
{
    if (!offset || *offset + fieldLength > size) {
        if (offset) *offset = size + 1;
        return std::string();
    }

    size_t actualLength = 0;
    while (actualLength < fieldLength && buffer[*offset + actualLength] != 0) {
        ++actualLength;
    }

    const std::string result(reinterpret_cast<const char*>(buffer + *offset), actualLength);
    *offset += fieldLength;
    return result;
}

void NormalizeVector(vector3d* value)
{
    if (!value) {
        return;
    }

    const float lengthSq = value->x * value->x + value->y * value->y + value->z * value->z;
    if (lengthSq <= 1.0e-12f) {
        value->x = 0.0f;
        value->y = 1.0f;
        value->z = 0.0f;
        return;
    }

    const float invLength = 1.0f / std::sqrt(lengthSq);
    value->x *= invLength;
    value->y *= invLength;
    value->z *= invLength;
}

vector3d Cross(const vector3d& a, const vector3d& b)
{
    return vector3d{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

vector3d Subtract(const vector3d& a, const vector3d& b)
{
    return vector3d{ a.x - b.x, a.y - b.y, a.z - b.z };
}

vector3d TransformPoint(const offsetMatrix34& matrix, const vector3d& point)
{
    return vector3d{
        matrix.v11 * point.x + matrix.v21 * point.y + matrix.v31 * point.z + matrix.v41,
        matrix.v12 * point.x + matrix.v22 * point.y + matrix.v32 * point.z + matrix.v42,
        matrix.v13 * point.x + matrix.v23 * point.y + matrix.v33 * point.z + matrix.v43,
    };
}

// RSM2 uses frame numbers, variable-length strings and size-prefixed faces.
// Convert authored time once to the actor clock's 6000 units per second.
struct ModelReader {
    const u8* data;
    size_t size;
    size_t pos;
    float fps = 0;

    bool count(int& value, size_t stride) { return ReadCount(data, size, &pos, &value, stride); }

    template<class T> bool read(T& value) {
        return ReadBytes(data, size, &pos, &value, sizeof(value));
    }

    bool string(std::string& value) {
        int n;
        if (!count(n, 1)) return false;
        value = ReadFixedString(data, size, &pos, n);
        return true;
    }

    template<class T> bool array(std::vector<T>& values, int& n) {
        if (!count(n, sizeof(T))) return false;
        values.resize(n);
        return !n || ReadBytes(data, size, &pos, values.data(), n * sizeof(T));
    }

    bool time(int& frame, bool preRoll = false) const {
        const double ticks = frame * 6000.0 / fps;
        if (!(ticks >= (preRoll ? -6000 : 0) && ticks <= (std::numeric_limits<int>::max)())) return false;
        frame = int(std::round(ticks));
        return true;
    }

    bool tracks(C3dNodeRes& node, bool localTextures) {
        int n, extra;
        if (!count(n, 20)) return false;
        for (int i = 0; i < n; ++i) {
            scaleKeyframe key{};
            if (!read(key.frame) || !time(key.frame) || !read(key.sx) || !read(key.sy) ||
                !read(key.sz) || !read(extra)) return false;
            node.scaleanim.m_animdata.push_back(key);
        }
        auto& rotation = node.rotanim.m_animdata;
        if (!array(rotation, n)) return false;
        for (auto& key : rotation) if (!time(key.frame)) return false;
        if (n && rotation.front().frame > 0) rotation.insert(rotation.begin(), rotKeyframe{0,0,0,0,1});
        if (!count(n, 20)) return false;
        for (int i = 0; i < n; ++i) {
            posKeyframe key;
            if (!read(key) || !time(key.frame) || !read(extra)) return false;
            node.posanim.m_animdata.push_back(key);
        }
        if (!localTextures) return true;
        if (!count(n, 8)) return false;
        for (int i = 0; i < n; ++i) {
            int slot, channels;
            if (!read(slot) || size_t(slot) >= node.textureIndices.size() || !count(channels, 8)) return false;
            for (int j = 0; j < channels; ++j) {
                TextureTrack track{};
                track.slot = slot;
                int keys;
                if (!read(track.channel) || track.channel < 0 || track.channel > 4 ||
                    !array(track.keys, keys)) return false;
                for (auto& key : track.keys) if (!time(key.frame, true) || !std::isfinite(key.value)) return false;
                if (keys) node.textureTracks.push_back(std::move(track));
            }
        }
        return true;
    }

    bool mesh(C3dNodeRes& node, C3dModelRes& model, int minor) {
        const bool localTextures = minor == 3;
        int slots;
        if (!string(node.name) || !string(node.parentname) || !count(slots, 4)) return false;
        for (int i = 0; i < slots; ++i) {
            int index;
            if (localTextures) {
                index = int(model.m_materialNames.size());
                if (!string(model.m_materialNames.emplace_back())) return false;
            } else if (!read(index) || size_t(index) >= model.m_materialNames.size()) return false;
            node.textureIndices.push_back(index);
        }
        node.mesh = new C3dMesh();
        auto& m = *node.mesh;
        if (!read(node.basis) || !read(node.pos) || !array(m.m_vert, m.m_numVert) ||
            !array(m.m_tvert, m.m_numTVert) || !count(m.m_numFace, minor == 1 ? 24 : 28)) return false;
        m.m_face.resize(m.m_numFace);
        std::vector<std::pair<size_t,int>> extraGroups;
        for (auto& face : m.m_face) {
            // RSM 2.1 has one smoothing group and no face length prefix.
            int length = 24;
            if ((minor >= 2 && !count(length, 1)) || length < 24 || length % 4 || !read(face) ||
                face.meshMtlId >= slots) return false;
            for (int i = 0; i < 3; ++i)
                if (face.vertindex[i] >= m.m_numVert || face.tvertindex[i] >= m.m_numTVert) return false;
            for (int bytes = 24; bytes < length; bytes += 4) {
                int group;
                if (!read(group)) return false;
                extraGroups.emplace_back(&face - m.m_face.data(), group);
            }
        }
        if (!tracks(node, localTextures)) return false;
        m.UpdateNormal();
        if (model.m_shadeType == 2 && !extraGroups.empty()) {
            // Faces spanning smoothing groups also contribute their normal
            // to neighbouring vertices in each additional group.
            std::map<std::pair<int,u16>, vector3d> sums;
            const auto contribute = [&](size_t i, int group) {
                const auto& normal = m.m_faceNormal[i];
                for (auto v : m.m_face[i].vertindex) {
                    auto& sum = sums[{group,v}];
                    sum.x += normal.x;
                    sum.y += normal.y;
                    sum.z += normal.z;
                }
            };
            for (size_t i = 0; i < m.m_face.size(); ++i) contribute(i, m.m_face[i].smoothGroup);
            for (auto [i, group] : extraGroups) contribute(i, group);
            for (size_t i = 0; i < m.m_face.size(); ++i) {
                const auto& face = m.m_face[i];
                for (int j = 0; j < 3; ++j) {
                    auto normal = sums[{face.smoothGroup,face.vertindex[j]}];
                    NormalizeVector(&normal);
                    m.m_vertNormal[i*3+j] = normal;
                }
            }
        }
        return true;
    }
};

// The bind pose is stored in model space. Convert it once to parent space
// for the existing row-vector scene graph. Animation keys are already local.
bool Localize(C3dNodeRes& node)
{
    if (node.parent) {
        const auto& p = *node.parent;
        const auto& b = p.basis;
        const auto dot = [](vector3d a, vector3d b) { return a.x*b.x + a.y*b.y + a.z*b.z; };
        const auto x = Cross(b[1], b[2]), y = Cross(b[2], b[0]), z = Cross(b[0], b[1]);
        const float det = dot(b[0], x);
        if (!std::isfinite(det) || std::abs(det) < 1e-12f) return false;
        const auto local = [&](vector3d v) {
            return vector3d{dot(v,x)/det, dot(v,y)/det, dot(v,z)/det};
        };
        for (auto& axis : node.basis) axis = local(axis);
        const auto offset = local({node.pos[0]-p.pos[0], node.pos[1]-p.pos[1], node.pos[2]-p.pos[2]});
        node.pos[0] = offset.x;
        node.pos[1] = offset.y;
        node.pos[2] = offset.z;
    }
    auto& positions = node.posanim.m_animdata;
    if (!positions.empty() && positions.front().frame > 0)
        positions.insert(positions.begin(), posKeyframe{0,node.pos[0],node.pos[1],node.pos[2]});
    auto& scales = node.scaleanim.m_animdata;
    if (!scales.empty() && scales.front().frame > 0)
        scales.insert(scales.begin(), scaleKeyframe{0,1,1,1,0,0,0,0});
    return true;
}

bool LoadModern(C3dModelRes& model, ModelReader& r, int minor)
{
    int n;
    if (!r.read(model.m_alpha) || !r.read(r.fps) || !(r.fps > 0 && r.fps <= 1000) ||
        !r.time(model.m_animLen)) return false;
    if (minor < 3) {
        if (!r.count(n, 4)) return false;
        for (int i = 0; i < n; ++i)
            if (!r.string(model.m_materialNames.emplace_back())) return false;
    }
    if (!r.count(n, 4)) return false;
    for (int i = 0; i < n; ++i)
        if (!r.string(model.m_rootObjList.emplace_back())) return false;
    if (!r.count(n, 84) || !n) return false;
    std::map<std::string,C3dNodeRes*> byName;
    for (int i = 0; i < n; ++i) {
        auto node = std::make_unique<C3dNodeRes>();
        node->scene = &model;
        node->alpha = model.m_alpha;
        if (!r.mesh(*node, model, minor)) return false;
        // A child can share its parent's name. Keep the first definition.
        byName.emplace(node->name, node.get());
        model.m_meshList.emplace(node->name, node->mesh);
        model.m_objectList.push_back(node.release());
    }
    model.m_numMaterials = int(model.m_materialNames.size());
    std::vector<C3dNodeRes*> order;
    for (auto* node : model.m_objectList) {
        if (node->parentname.empty()) order.push_back(node);
        else {
            auto parent = byName.find(node->parentname);
            if (parent == byName.end()) return false;
            node->parent = parent->second;
            node->parent->child.push_back(node);
        }
    }
    const size_t roots = order.size();
    for (size_t i = 0; i < order.size(); ++i)
        order.insert(order.end(), order[i]->child.begin(), order[i]->child.end());
    if (order.size() != model.m_objectList.size()) return false; // cyclic graph
    for (auto it = order.rbegin(); it != order.rend(); ++it)
        if (!Localize(**it)) return false;
    // One scene root keeps all independent branches in the actor and converts
    // the authored up direction into the client's downward-positive world.
    auto root = std::make_unique<C3dNodeRes>();
    root->scene = &model;
    root->scale[1] = -1;
    root->child.assign(order.begin(), order.begin() + roots);
    model.m_objectList.push_front(root.release());
    model.m_rsm2 = true;
    return true;
}

} // namespace

void C3dPosAnim::Reset()
{
    m_animdata.clear();
}

bool C3dPosAnim::LoadFromBuffer(const unsigned char* buffer, size_t size, size_t* offset)
{
    Reset();

    int count = 0;
    if (!ReadCount(buffer, size, offset, &count, sizeof(posKeyframe))) {
        return false;
    }

    m_animdata.resize(static_cast<size_t>(count));
    if (count == 0) {
        return true;
    }

    return ReadBytes(buffer, size, offset, m_animdata.data(), sizeof(posKeyframe) * static_cast<size_t>(count));
}

void C3dRotAnim::Reset()
{
    m_animdata.clear();
}

bool C3dRotAnim::LoadFromBuffer(const unsigned char* buffer, size_t size, size_t* offset)
{
    Reset();

    int count = 0;
    if (!ReadCount(buffer, size, offset, &count, sizeof(rotKeyframe))) {
        return false;
    }

    m_animdata.resize(static_cast<size_t>(count));
    if (count == 0) {
        return true;
    }

    return ReadBytes(buffer, size, offset, m_animdata.data(), sizeof(rotKeyframe) * static_cast<size_t>(count));
}

void C3dScaleAnim::Reset()
{
    m_animdata.clear();
}

bool C3dScaleAnim::LoadFromBuffer(const unsigned char* buffer, size_t size, size_t* offset)
{
    Reset();

    int count = 0;
    if (!ReadCount(buffer, size, offset, &count, sizeof(scaleKeyframe))) {
        return false;
    }

    m_animdata.resize(static_cast<size_t>(count));
    if (count == 0) {
        return true;
    }

    return ReadBytes(buffer, size, offset, m_animdata.data(), sizeof(scaleKeyframe) * static_cast<size_t>(count));
}

C3dMesh::C3dMesh()
    : m_numVert(0), m_numFace(0), m_numTVert(0), m_parent(nullptr)
{
}

void C3dMesh::Reset()
{
    m_numVert = 0;
    m_numFace = 0;
    m_numTVert = 0;
    m_vert.clear();
    m_faceNormal.clear();
    m_vertNormal.clear();
    m_tvert.clear();
    m_face.clear();
    m_parent = nullptr;
    for (std::vector<int>& group : m_shadeGroup) {
        group.clear();
    }
}

void C3dMesh::UpdateNormal()
{
    m_faceNormal.assign(static_cast<size_t>(m_numFace), vector3d{ 0.0f, 1.0f, 0.0f });
    m_vertNormal.assign(static_cast<size_t>(m_numFace) * 3u, vector3d{ 0.0f, 1.0f, 0.0f });
    for (std::vector<int>& group : m_shadeGroup) {
        group.clear();
    }

    for (int faceIndex = 0; faceIndex < m_numFace; ++faceIndex) {
        const face3d& face = m_face[static_cast<size_t>(faceIndex)];
        if (face.vertindex[0] >= m_vert.size()
            || face.vertindex[1] >= m_vert.size()
            || face.vertindex[2] >= m_vert.size()) {
            continue;
        }

        // Ref/Mesh.cpp UpdateNormal uses cross(v2-v1, v2-v0), the
        // opposite of cross(v1-v0, v2-v0). Match the authored RSM winding
        // so sun-facing surfaces do not receive underside/ambient shading.
        const vector3d edgeA = Subtract(m_vert[face.vertindex[2]], m_vert[face.vertindex[1]]);
        const vector3d edgeB = Subtract(m_vert[face.vertindex[2]], m_vert[face.vertindex[0]]);
        vector3d normal = Cross(edgeA, edgeB);
        NormalizeVector(&normal);
        m_faceNormal[static_cast<size_t>(faceIndex)] = normal;

        const size_t normalBaseIndex = static_cast<size_t>(faceIndex) * 3u;
        for (size_t corner = 0; corner < 3; ++corner) {
            m_vertNormal[normalBaseIndex + corner] = normal;
        }

        if (face.smoothGroup >= 0 && face.smoothGroup < static_cast<int>(m_shadeGroup.size())) {
            m_shadeGroup[static_cast<size_t>(face.smoothGroup)].push_back(faceIndex);
        }
    }

    for (const std::vector<int>& group : m_shadeGroup) {
        if (group.empty()) {
            continue;
        }

        for (int vertexIndex = 0; vertexIndex < m_numVert; ++vertexIndex) {
            vector3d smoothedNormal{ 0.0f, 0.0f, 0.0f };
            bool found = false;

            for (int faceIndex : group) {
                if (faceIndex < 0 || faceIndex >= m_numFace) {
                    continue;
                }

                const face3d& face = m_face[static_cast<size_t>(faceIndex)];
                if (face.vertindex[0] != static_cast<u16>(vertexIndex)
                    && face.vertindex[1] != static_cast<u16>(vertexIndex)
                    && face.vertindex[2] != static_cast<u16>(vertexIndex)) {
                    continue;
                }

                const vector3d& faceNormal = m_faceNormal[static_cast<size_t>(faceIndex)];
                smoothedNormal.x += faceNormal.x;
                smoothedNormal.y += faceNormal.y;
                smoothedNormal.z += faceNormal.z;
                found = true;
            }

            if (!found) {
                continue;
            }

            NormalizeVector(&smoothedNormal);
            for (int faceIndex : group) {
                if (faceIndex < 0 || faceIndex >= m_numFace) {
                    continue;
                }

                const face3d& face = m_face[static_cast<size_t>(faceIndex)];
                const size_t normalBaseIndex = static_cast<size_t>(faceIndex) * 3u;
                for (size_t corner = 0; corner < 3; ++corner) {
                    if (face.vertindex[corner] == static_cast<u16>(vertexIndex)) {
                        m_vertNormal[normalBaseIndex + corner] = smoothedNormal;
                    }
                }
            }
        }
    }
}

C3dNodeRes::C3dNodeRes()
    : scene(nullptr), parent(nullptr), mesh(nullptr), rotangle(0.0f), alpha(0xFF)
{
    pos[0] = pos[1] = pos[2] = 0.0f;
    rotaxis[0] = 0.0f;
    rotaxis[1] = 1.0f;
    rotaxis[2] = 0.0f;
    scale[0] = scale[1] = scale[2] = 1.0f;
}

C3dNodeRes::~C3dNodeRes()
{
    Reset();
}

void C3dNodeRes::Reset()
{
    child.clear();
    textureIndices.clear();
    textureTracks.clear();
    posanim.Reset();
    rotanim.Reset();
    scaleanim.Reset();
    delete mesh;
    mesh = nullptr;
    parent = nullptr;
    scene = nullptr;
}

C3dModelRes::C3dModelRes()
{
    Reset();
}

C3dModelRes::~C3dModelRes()
{
    Reset();
}

bool C3dModelRes::LoadFromBuffer(const char* fName, const unsigned char* buffer, int size)
{
    Reset();

    if (!buffer || size < 6) {
        return false;
    }

    if (std::memcmp(buffer, "GRSM", 4) != 0) {
        return false;
    }

    size_t offset = 4;
    u8 verMajor = 0;
    u8 verMinor = 0;
    if (!ReadU8(buffer, static_cast<size_t>(size), &offset, &verMajor)
        || !ReadU8(buffer, static_cast<size_t>(size), &offset, &verMinor)) {
        return false;
    }

    const bool modern = verMajor == 2 && verMinor >= 1 && verMinor <= 3;
    if (!modern && (verMajor != 1 || verMinor > 5)) {
        return false;
    }

    if (!ReadI32(buffer, static_cast<size_t>(size), &offset, &m_animLen)
        || !ReadI32(buffer, static_cast<size_t>(size), &offset, &m_shadeType)) {
        return false;
    }

    if (modern) {
        ModelReader reader{buffer, size_t(size), offset};
        if (!LoadModern(*this, reader, verMinor)) {
            Reset();
            return false;
        }
        offset = reader.pos;
    } else {
        if (!LoadClassic(buffer, size, offset, verMinor)) return false;
    }

    int numVol = 0;
    if (!(modern && offset == size_t(size)) &&
        !ReadCount(buffer, size, &offset, &numVol, modern || verMinor >= 3 ? 40 : 36)) {
        return false;
    }

    if (!modern && verMinor == 2) {
        for (int volumeIndex = 0; volumeIndex < numVol; ++volumeIndex) {
            CVolumeBox* volume = new CVolumeBox();
            volume->flag = 0;
            if (!ReadBytes(buffer, static_cast<size_t>(size), &offset, &volume->m_size, sizeof(vector3d))
                || !ReadBytes(buffer, static_cast<size_t>(size), &offset, &volume->m_pos, sizeof(vector3d))
                || !ReadBytes(buffer, static_cast<size_t>(size), &offset, &volume->m_rot, sizeof(vector3d))) {
                delete volume;
                return false;
            }
            m_volumeBoxList.push_back(volume);
        }
    } else if (modern || verMinor >= 3) {
        for (int volumeIndex = 0; volumeIndex < numVol; ++volumeIndex) {
            CVolumeBox* volume = new CVolumeBox();
            if (!ReadBytes(buffer, static_cast<size_t>(size), &offset, &volume->m_size, sizeof(vector3d))
                || !ReadBytes(buffer, static_cast<size_t>(size), &offset, &volume->m_pos, sizeof(vector3d))
                || !ReadBytes(buffer, static_cast<size_t>(size), &offset, &volume->m_rot, sizeof(vector3d))
                || !ReadI32(buffer, static_cast<size_t>(size), &offset, &volume->flag)) {
                delete volume;
                return false;
            }
            if (volume->flag == 0) {
                volume->m_size.x += 3.0f;
                volume->m_size.z += 3.0f;
            }
            m_volumeBoxList.push_back(volume);
        }
    }

    if (modern && offset != size_t(size)) return false;
    std::memset(name, 0, sizeof(name));
    if (fName && *fName) {
        const char* baseName = std::strrchr(fName, '\\');
        baseName = baseName ? baseName + 1 : fName;
        std::strncpy(name, baseName, sizeof(name) - 1);
    }

    return true;
}

bool C3dModelRes::LoadClassic(const u8* buffer, int size, size_t& offset, u8 verMinor)
{
    if (verMinor < 4) {
        m_alpha = 0xFF;
    } else if (!ReadU8(buffer, static_cast<size_t>(size), &offset, &m_alpha)) {
        return false;
    }

    unsigned char reserved[16]{};
    if (!ReadBytes(buffer, static_cast<size_t>(size), &offset, reserved, sizeof(reserved))) {
        return false;
    }

    if (!ReadCount(buffer, size, &offset, &m_numMaterials, 40)) {
        return false;
    }

    m_materialNames.resize(static_cast<size_t>(m_numMaterials));
    for (int materialIndex = 0; materialIndex < m_numMaterials; ++materialIndex) {
        m_materialNames[static_cast<size_t>(materialIndex)] = ReadFixedString(buffer, static_cast<size_t>(size), &offset, 40);
        if (offset > static_cast<size_t>(size)) {
            return false;
        }
    }

    const std::string mainNode = ReadFixedString(buffer, static_cast<size_t>(size), &offset, 40);
    if (offset > static_cast<size_t>(size)) {
        return false;
    }

    int numNodes = 0;
    if (!ReadCount(buffer, size, &offset, &numNodes, 80)) {
        return false;
    }

    const bool extendedTracks = verMinor >= 5 && !HasRotationOnlyNodes(buffer, size, offset, numNodes);
    for (int nodeIndex = 0; nodeIndex < numNodes; ++nodeIndex) {
        C3dNodeRes* node = new C3dNodeRes();
        node->scene = this;
        node->alpha = m_alpha;
        node->name = ReadFixedString(buffer, static_cast<size_t>(size), &offset, 40);
        node->parentname = ReadFixedString(buffer, static_cast<size_t>(size), &offset, 40);
        if (offset > static_cast<size_t>(size)) {
            delete node;
            return false;
        }

        int numTexture = 0;
        if (!ReadCount(buffer, size, &offset, &numTexture, sizeof(int))) {
            delete node;
            return false;
        }
        node->textureIndices.resize(static_cast<size_t>(numTexture));
        for (int textureIndex = 0; textureIndex < numTexture; ++textureIndex) {
            if (!ReadI32(buffer, static_cast<size_t>(size), &offset, &node->textureIndices[static_cast<size_t>(textureIndex)])) {
                delete node;
                return false;
            }
        }

        offsetMatrix34 offsetTM{};
        if (!ReadBytes(buffer, static_cast<size_t>(size), &offset, &offsetTM, sizeof(offsetTM))
            || !ReadBytes(buffer, static_cast<size_t>(size), &offset, node->pos, sizeof(node->pos))
            || !ReadF32(buffer, static_cast<size_t>(size), &offset, &node->rotangle)
            || !ReadBytes(buffer, static_cast<size_t>(size), &offset, node->rotaxis, sizeof(node->rotaxis))
            || !ReadBytes(buffer, static_cast<size_t>(size), &offset, node->scale, sizeof(node->scale))) {
            delete node;
            return false;
        }

        node->mesh = new C3dMesh();
        if (!ReadCount(buffer, size, &offset, &node->mesh->m_numVert, sizeof(vector3d))) {
            delete node;
            return false;
        }
        node->mesh->m_vert.resize(static_cast<size_t>(node->mesh->m_numVert));
        if (node->mesh->m_numVert > 0
            && !ReadBytes(buffer, static_cast<size_t>(size), &offset, node->mesh->m_vert.data(), sizeof(vector3d) * static_cast<size_t>(node->mesh->m_numVert))) {
            delete node;
            return false;
        }
        for (vector3d& vertex : node->mesh->m_vert) {
            vertex = TransformPoint(offsetTM, vertex);
        }

        if (!ReadCount(buffer, size, &offset, &node->mesh->m_numTVert, verMinor == 1 ? sizeof(texCoor) : sizeof(tvertex3d))) {
            delete node;
            return false;
        }
        node->mesh->m_tvert.resize(static_cast<size_t>(node->mesh->m_numTVert));
        if (verMinor == 1) {
            for (int texVertIndex = 0; texVertIndex < node->mesh->m_numTVert; ++texVertIndex) {
                texCoor uv{};
                if (!ReadBytes(buffer, static_cast<size_t>(size), &offset, &uv, sizeof(uv))) {
                    delete node;
                    return false;
                }
                tvertex3d& tvert = node->mesh->m_tvert[static_cast<size_t>(texVertIndex)];
                tvert.color = 0xFFFFFFFFu;
                tvert.u = uv.u;
                tvert.v = uv.v;
            }
        } else if (node->mesh->m_numTVert > 0
            && !ReadBytes(buffer, static_cast<size_t>(size), &offset, node->mesh->m_tvert.data(), sizeof(tvertex3d) * static_cast<size_t>(node->mesh->m_numTVert))) {
            delete node;
            return false;
        }

        if (!ReadCount(buffer, size, &offset, &node->mesh->m_numFace, verMinor == 1 ? sizeof(face3d_v11) : sizeof(face3d))) {
            delete node;
            return false;
        }
        node->mesh->m_face.resize(static_cast<size_t>(node->mesh->m_numFace));
        if (verMinor == 1) {
            for (int faceIndex = 0; faceIndex < node->mesh->m_numFace; ++faceIndex) {
                face3d_v11 legacyFace{};
                if (!ReadBytes(buffer, static_cast<size_t>(size), &offset, &legacyFace, sizeof(legacyFace))) {
                    delete node;
                    return false;
                }
                face3d& face = node->mesh->m_face[static_cast<size_t>(faceIndex)];
                std::memcpy(face.vertindex, legacyFace.vertindex, sizeof(face.vertindex));
                std::memcpy(face.tvertindex, legacyFace.tvertindex, sizeof(face.tvertindex));
                face.meshMtlId = legacyFace.meshMtlId;
                face.twoSide = legacyFace.twoSide;
                face.smoothGroup = 0;
            }
        } else if (node->mesh->m_numFace > 0
            && !ReadBytes(buffer, static_cast<size_t>(size), &offset, node->mesh->m_face.data(), sizeof(face3d) * static_cast<size_t>(node->mesh->m_numFace))) {
            delete node;
            return false;
        }

        std::sort(node->mesh->m_face.begin(), node->mesh->m_face.end(), [](const face3d& a, const face3d& b) {
            if (a.meshMtlId != b.meshMtlId) {
                return a.meshMtlId < b.meshMtlId;
            }
            if (a.twoSide != b.twoSide) {
                return a.twoSide < b.twoSide;
            }
            return a.smoothGroup < b.smoothGroup;
        });
        node->mesh->UpdateNormal();

        if (extendedTracks && !node->posanim.LoadFromBuffer(buffer, static_cast<size_t>(size), &offset)) {
            delete node;
            return false;
        }
        if (!node->rotanim.LoadFromBuffer(buffer, static_cast<size_t>(size), &offset)) {
            delete node;
            return false;
        }
        if (extendedTracks && !node->scaleanim.LoadFromBuffer(buffer, static_cast<size_t>(size), &offset)) {
            delete node;
            return false;
        }

        m_meshList[node->name] = node->mesh;
        m_objectList.push_back(node);
    }

    if (verMinor == 5 && !extendedTracks) {
        int count;
        if (!ReadCount(buffer, size, &offset, &count, 20)) return false;
        auto* root = FindNode(mainNode.c_str());
        if (!root && !m_objectList.empty()) root = m_objectList.front();
        for (int i = 0; i < count; ++i) {
            scaleKeyframe key{};
            if (!ReadBytes(buffer, size, &offset, &key.frame, 4)
                || !ReadF32(buffer, size, &offset, &key.sx)
                || !ReadF32(buffer, size, &offset, &key.sy)
                || !ReadF32(buffer, size, &offset, &key.sz)) return false;
            offset += 4;
            if (root) root->scaleanim.m_animdata.push_back(key);
        }
    }
    if (verMinor < 5) {
        C3dNodeRes* rootNode = FindNode(mainNode.c_str());
        // Some 1.4 exporters append a fourth word to each XYZ sample.
        // Only select that layout when the complete volume table also fits.
        size_t probe = offset;
        int keys, volumes;
        bool padded = false;
        if (verMinor == 4 && ReadCount(buffer, size, &probe, &keys, 20) && keys) {
            probe += size_t(keys) * 20;
            padded = ReadCount(buffer, size, &probe, &volumes, 40) &&
                     size_t(size) - probe == size_t(volumes) * 40;
        }
        if (padded) {
            offset += 4;
            for (int i = 0; i < keys; ++i) {
                posKeyframe key;
                if (!ReadBytes(buffer, size, &offset, &key, sizeof(key))) return false;
                offset += 4;
                if (rootNode) rootNode->posanim.m_animdata.push_back(key);
            }
        } else if (rootNode && !rootNode->posanim.LoadFromBuffer(buffer, size, &offset)) {
            return false;
        }
    }

    for (C3dNodeRes* node : m_objectList) {
        if (node->parentname.empty()) {
            continue;
        }
        node->parent = FindNode(node->parentname.c_str());
        if (node->parent) {
            node->parent->child.push_back(node);
        }
    }

    if (!mainNode.empty()) {
        m_rootObjList.push_back(mainNode);
    }
    return true;
}

CRes* C3dModelRes::Clone()
{
    return new C3dModelRes();
}

void C3dModelRes::Reset()
{
    for (C3dNodeRes* node : m_objectList) {
        delete node;
    }
    m_objectList.clear();

    for (CVolumeBox* volume : m_volumeBoxList) {
        delete volume;
    }
    m_volumeBoxList.clear();

    m_rootObjList.clear();
    m_meshList.clear();
    m_materialNames.clear();
    m_rsm2 = false;
    m_numMaterials = 0;
    m_shadeType = 0;
    m_animLen = 0;
    m_alpha = 0xFF;
    std::memset(name, 0, sizeof(name));
}

C3dNodeRes* C3dModelRes::FindNode(const char* targetName)
{
    if (!targetName || !*targetName) {
        return nullptr;
    }

    for (C3dNodeRes* node : m_objectList) {
        if (node && node->name == targetName) {
            return node;
        }
    }
    return nullptr;
}

const C3dNodeRes* C3dModelRes::FindNode(const char* targetName) const
{
    if (!targetName || !*targetName) {
        return nullptr;
    }

    for (const C3dNodeRes* node : m_objectList) {
        if (node && node->name == targetName) {
            return node;
        }
    }
    return nullptr;
}
