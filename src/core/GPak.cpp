//===========================================================================
// GPak.cpp  –  GRF archive reader implementation
// Clean C++17 rewrite.
//
// Supported GRF layouts:
//   0x100  – Original Gravity format (DES-based encryption, byte-swapped names)
//   0x101–0x103 – Extended format (DES encrypted, numeric seed key)
//   0x200  – Modern format (zlib compressed file table)
//
//   0x300  - Event Horizon (64-bit table and entry offsets)
//===========================================================================
#include "GPak.h"
#include "Hash.h"
#include "Types.h"
#include "File.h"
#include <algorithm>
#include <string.h>
#include <cstdlib>  // itoa
#include <cassert>
#include <climits>
#include <vector>
#include "platform/WindowsCompat.h"
#include <zlib.h>
#include "../DebugLog.h"

#include "../cipher/CDec.h"
#include "GrfCodec.h"

// Version 1 infers header-only encoding from the extension.
static const char* const k_headerOnlyExt[] = {
    ".gnd", ".gat", ".act", ".str", nullptr
};

// "Magic" marker found at the start of .grf files
static const char k_GrfHeader[16] = "Master of Magic";

// ---------------------------------------------------------------------------

CGPak::CGPak()  { Init(); }
CGPak::~CGPak() = default;

void CGPak::Init()
{
    m_FileVer       = 0;
    m_FileCount     = 0;
    m_PakInfoOffset = 0;
    m_PakInfoSize   = 0;
    m_PakPack.clear();
    m_pDecBuf.clear();
    m_memFile       = nullptr;
}

// ---------------------------------------------------------------------------
// Open  –  Entry point.  Read the GRF header, detect version, dispatch.
// ---------------------------------------------------------------------------
// GRF integers are little-endian and may start at unaligned addresses.
template<class T> static T ReadField(const unsigned char* data)
{
    T value;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

bool CGPak::Open(CMemFile* memFile)
{
    Init();
    if (!memFile) return false;
    const auto* hdr = memFile->read(0, 46);
    if (!hdr) return false;
    m_FileVer = ReadField<uint32_t>(hdr + 42);
    const bool wide = m_FileVer == 0x300;
    const bool legacy = (m_FileVer & 0xFF00u) == 0x100;
    if (!wide && !legacy && (m_FileVer & 0xFF00u) != 0x200) return false;
    if (std::memcmp(hdr, k_GrfHeader, 15) != 0 &&
        !(wide && std::memcmp(hdr, "Event Horizon", 14) == 0)) return false;

    const auto offset = wide ? ReadField<uint64_t>(hdr + 30) : ReadField<uint32_t>(hdr + 30);
    if (offset > memFile->size() - 46) return false;
    m_PakInfoOffset = offset + 46;
    m_FileCount = ReadField<uint32_t>(hdr + 38);
    if (!wide) {
        const auto bias = uint64_t(ReadField<uint32_t>(hdr + 34)) + 7;
        if (m_FileCount < bias) return false;
        m_FileCount -= static_cast<uint32_t>(bias);
    }
    m_memFile = memFile;
    DbgLog("[GPak::Open] GRF version: 0x%X, files: %u, pakInfoOffset: %llu\n",
           m_FileVer, m_FileCount, static_cast<unsigned long long>(m_PakInfoOffset));

    if (legacy ? OpenPak01() : OpenCompressedIndex(wide)) {
        // Folder records use sentinel sizes/offsets and have no payload.
        // Type 0 is also used for genuine stored files, including PNGs.
        m_PakPack.erase(std::remove_if(m_PakPack.begin(), m_PakPack.end(), [](const PakPack& entry) {
            return !(entry.m_type & 1) && entry.m_compressSize == 1097 && entry.m_dataSize == 1812 &&
                   entry.m_size == 1372 && entry.m_Offset == 1372;
        }), m_PakPack.end());
        std::sort(m_PakPack.begin(), m_PakPack.end(), PakPrtLess{});
        return true;
    }
    Init();
    return false;
}

// ---------------------------------------------------------------------------
static bool UsesHeaderEncoding(const char* fileName)
{
    const char* ext = std::strrchr(fileName, '.');
    if (!ext) return false;
    for (int i = 0; k_headerOnlyExt[i]; ++i)
        if (_stricmp(ext, k_headerOnlyExt[i]) == 0) return true;
    return false;
}

// ---------------------------------------------------------------------------
// MakeSeed  –  Derive the 8-byte DES key from the filename base.
// Key format: 'n'  [first 6 chars of basename]  'k'
// ---------------------------------------------------------------------------
char* CGPak::MakeSeed(const char* fileName, char* seed) const
{
    const char* base = fileName;
    const char* end  = fileName + std::strlen(fileName);
    for (const char* p = fileName; p < end; ++p)
        if (*p == '\\' || *p == '/') base = p + 1;

    int baseLen = static_cast<int>(end - base);

    seed[0] = 'n';
    seed[7] = 'k';
    if (baseLen >= 6)
    {
        std::memcpy(seed + 1, base, 6);
    }
    else
    {
        std::memcpy(seed + 1, base, baseLen);
        std::memcpy(seed + 1 + baseLen, base, 6 - baseLen);
    }
    return seed;
}

// ---------------------------------------------------------------------------
// ModifyString  –  Nibble-swap each byte of src into dst (GRF obfuscation)
// ---------------------------------------------------------------------------
/*static*/ void CGPak::ModifyString(char* dst, const char* src, int len)
{
    int n = (len < 0) ? static_cast<int>(std::strlen(src) + 1) : len;
    for (int i = 0; i < n; ++i)
        dst[i] = ChangeLHBit_BYTE(src[i]);
}

// ---------------------------------------------------------------------------
// OpenPak01  –  Parse GRF 0x100–0x103 file table (DES-encrypted names)
// ---------------------------------------------------------------------------
bool CGPak::OpenPak01()
{
    // The file entry table starts at m_PakInfoOffset.
    // Each entry: [nameLen:4][encryptedName:nameLen][meta:17]
    // meta layout: compressSize:4  dataSize:4  size:4  type:1  offset:4

    const unsigned char* iter = m_memFile->read(m_PakInfoOffset,
        m_memFile->size() - m_PakInfoOffset);
    if (!iter) return false;

    const auto length = m_memFile->size() - m_PakInfoOffset;
    if (m_FileCount > length / 21 || m_FileCount > (512u << 20) / sizeof(PakPack)) return false;
    m_PakPack.resize(m_FileCount);
    const auto* end = iter + length;

    std::vector<char> nameBuf(256);
    std::vector<char> decBuf(256);

    for (unsigned int i = 0; i < m_FileCount && i < m_PakPack.size(); ++i)
    {
        if (end - iter < 21) return false;
        unsigned int nameLen = ReadField<uint32_t>(iter);
        iter += 4;
        if (nameLen > end - iter - 17) return false;

        if (m_FileVer >= 0x101)
        {
            // Version 1.1+ stores a padded name between two flag bytes and four reserved bytes.
            if (nameLen < 6 || nameLen - 6 >= decBuf.size()) return false;
            iter += 2;  // skip 2-byte flags
            int plainLen = static_cast<int>(nameLen) - 6;

            ModifyString(decBuf.data(), reinterpret_cast<const char*>(iter), plainLen);
            grfCodec::grf_decode(reinterpret_cast<unsigned char*>(decBuf.data()), plainLen, 2, 0);
            // Retain the old keyed name layout for custom archives. Standard
            // GRF names have a zero terminator inside the padded field.
            if (plainLen && !std::memchr(decBuf.data(), 0, plainLen)) {
                unsigned seedNum = m_FileVer == 0x101 ? 95001 - 2 * i : 3 * (31669 - ((1 + 5 * i) >> 1));
                if (seedNum < 10000) seedNum += 85000;
                char digits[12]{};
                _itoa_s(seedNum, digits, sizeof(digits), 10);
                char seed[9] = "Pr00000e";
                std::memcpy(seed + 2, digits, 5);
                ModifyString(nameBuf.data(), reinterpret_cast<const char*>(iter), plainLen);
                CDec dec;
                dec.MakeKey(seed);
                int decLen = 0;
                dec.DataDecrypt(nameBuf.data(), plainLen, decBuf.data(), &decLen, 1);
            }
            decBuf[plainLen] = 0;
            nameLen -= 2;
        }
        else
        {
            // 0x100: nibble-swap only
            const auto* nul = static_cast<const unsigned char*>(std::memchr(iter, 0, nameLen));
            if (!nul) return false;
            int rawLen = static_cast<int>(nul - iter + 1);
            if (nameBuf.size() < static_cast<size_t>(rawLen))
                nameBuf.resize(rawLen);
            ModifyString(nameBuf.data(), reinterpret_cast<const char*>(iter), rawLen);
            decBuf = nameBuf;
        }

        // Skip past the (encrypted) name data
        const unsigned char* meta = iter + nameLen;
        iter = meta + 17;

        PakPack& pp = m_PakPack[i];
        pp.m_compressSize = ReadField<uint32_t>(meta)     - ReadField<uint32_t>(meta + 8) - 715;
        pp.m_dataSize     = ReadField<uint32_t>(meta + 4) - 37579;
        pp.m_size         = ReadField<uint32_t>(meta + 8);
        pp.m_type         = meta[12];
        pp.m_Offset       = ReadField<uint32_t>(meta + 13);
        pp.m_fName.SetString(decBuf.data());

        if (pp.m_type & 1) pp.m_type |= UsesHeaderEncoding(decBuf.data()) ? 0x04 : 0x02;
    }

    return true;
}

// ---------------------------------------------------------------------------
// GRF 3 adds a reserved word before the zlib sizes and widens each offset.
bool CGPak::OpenCompressedIndex(bool wideOffsets)
{
    const auto table = m_PakInfoOffset + (wideOffsets ? 4 : 0);
    const auto* header = m_memFile->read(table, 8);
    if (!header) return false;
    const auto compSz = ReadField<uint32_t>(header);
    const auto plainSz = ReadField<uint32_t>(header + 4);
    const size_t metaSize = wideOffsets ? 21 : 17;
    if (!m_FileCount) return plainSz == 0;
    // Bound allocations from untrusted header fields before inflating or indexing.
    constexpr size_t maxIndexBytes = 512u << 20;
    if (m_FileCount > plainSz / (metaSize + 1) || plainSz > maxIndexBytes ||
        m_FileCount > maxIndexBytes / sizeof(PakPack)) return false;
    const auto* compressed = m_memFile->read(table + 8, compSz);
    if (!compressed) return false;
    std::vector<uint8_t> plain(plainSz);
    uLongf destLen = plainSz;
    if (uncompress(plain.data(), &destLen, compressed, compSz) != Z_OK || destLen != plainSz)
        return false;

    m_PakPack.resize(m_FileCount);
    const unsigned char* iter = plain.data();
    const auto* end = plain.data() + plainSz;
    for (auto& pp : m_PakPack)
    {
        const size_t remaining = end - iter;
        if (remaining <= metaSize) return false;
        const auto* nul = static_cast<const unsigned char*>(std::memchr(iter, 0, remaining - metaSize));
        if (!nul) return false;
        pp.m_fName.SetString(reinterpret_cast<const char*>(iter));
        const auto* meta = nul + 1;
        pp.m_compressSize = ReadField<uint32_t>(meta);
        pp.m_dataSize = ReadField<uint32_t>(meta + 4);
        pp.m_size = ReadField<uint32_t>(meta + 8);
        pp.m_type = meta[12];
        pp.m_Offset = wideOffsets ? ReadField<uint64_t>(meta + 13) : ReadField<uint32_t>(meta + 13);
        iter = meta + metaSize;
    }
    return true;
}

// ---------------------------------------------------------------------------
// GetInfo  –  Binary search for a filename hash
// ---------------------------------------------------------------------------
bool CGPak::GetInfo(const CHash& key, PakPack* out) const
{
    // Build a dummy PakPack with just the key set for comparison
    PakPack probe{};
    probe.m_fName = key;

    auto it = std::lower_bound(m_PakPack.begin(), m_PakPack.end(), probe, PakPrtLess{});
    if (it == m_PakPack.end() || it->m_fName != key)
        return false;

    if (out) *out = *it;
    return true;
}

void CGPak::CollectFileNamesByExtension(const char* ext, std::vector<std::string>& out) const
{
    if (!ext || !*ext) {
        return;
    }

    char normalizedExt[32] = {};
    if (ext[0] == '.') {
        std::strncpy(normalizedExt, ext, sizeof(normalizedExt) - 1);
    } else {
        normalizedExt[0] = '.';
        std::strncpy(normalizedExt + 1, ext, sizeof(normalizedExt) - 2);
    }

    for (const PakPack& pack : m_PakPack) {
        const char* name = pack.m_fName.m_String;
        if (!name || !*name) {
            continue;
        }

        const char* dot = std::strrchr(name, '.');
        if (!dot) {
            continue;
        }
        if (_stricmp(dot, normalizedExt) == 0) {
            out.emplace_back(name);
        }
    }
}

// ---------------------------------------------------------------------------
// GetData  –  Read, decrypt and decompress one file entry
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// GetData  –  Read, decrypt and decompress one file entry
//
// Three-branch logic per the reference decompiled binary (0x520150):
//   type & 0x02 -> full DES (DataDecrypt), then check type & 0x01 for zlib
//   type & 0x04 -> header DES (DataDecryptHeader), then check type & 0x01
//   else        -> raw bytes, then check type & 0x01 for zlib
// ---------------------------------------------------------------------------
bool CGPak::GetData(const PakPack& pack, void* buffer)
{
    if (!m_memFile || !buffer || m_memFile->size() < 46 || pack.m_Offset > m_memFile->size() - 46 ||
        pack.m_dataSize > INT_MAX || pack.m_compressSize > pack.m_dataSize ||
        (!(pack.m_type & 1) && pack.m_size > pack.m_dataSize)) return false;
    const unsigned char* raw = m_memFile->read(pack.m_Offset + 46, pack.m_dataSize);
    if (!raw) return false;

    // Plain and zlib-only entries read directly from the mapped archive.
    if (pack.m_type & (0x02 | 0x04)) {
        const size_t required = static_cast<size_t>(pack.m_dataSize) + 8;
        if (m_pDecBuf.size() < required) m_pDecBuf.resize(required);
        if (pack.m_type & 1) {
            // Standard GRF encoding. Keep the existing keyed reader as a
            // fallback for older custom archives if the stream does not match.
            std::memcpy(m_pDecBuf.data(), raw, pack.m_dataSize);
            grfCodec::grf_decode(m_pDecBuf.data(), pack.m_dataSize, pack.m_type, pack.m_compressSize);
            uLongf length = pack.m_size;
            if (uncompress(static_cast<Bytef*>(buffer), &length, m_pDecBuf.data(),
                           pack.m_compressSize) == Z_OK && length == pack.m_size) return true;
        }
    }

    unsigned char*       dst   = static_cast<unsigned char*>(buffer);
    const uint8_t        mtype = pack.m_type;
    const unsigned char* First = raw;
    int dataLen = static_cast<int>(pack.m_compressSize);

    if (mtype & 0x02)
    {
        // Full DES block cipher decryption
        int rounds = 1;
        if (pack.m_compressSize > 0)
        {
            unsigned int tmp = pack.m_compressSize;
            rounds = 0;
            while (tmp) { ++rounds; tmp /= 10; }
            if (rounds <= 0) rounds = 1;
        }
        char seed[8];
        MakeSeed(pack.m_fName.m_String, seed);
        CDec dec;
        dec.MakeKey(seed);
        int decLen = 0;
        dec.DataDecrypt(
            reinterpret_cast<char*>(const_cast<unsigned char*>(raw)),
            static_cast<int>(pack.m_dataSize),
            reinterpret_cast<char*>(m_pDecBuf.data()),
            &decLen, rounds);
        First   = m_pDecBuf.data();
        dataLen = decLen;
    }
    else if (mtype & 0x04)
    {
        // Header-only variant
        char seed[8];
        MakeSeed(pack.m_fName.m_String, seed);
        CDec dec;
        dec.MakeKey(seed);
        int decLen = 0;
        dec.DataDecryptHeader(
            reinterpret_cast<char*>(const_cast<unsigned char*>(raw)),
            static_cast<int>(pack.m_dataSize),
            reinterpret_cast<char*>(m_pDecBuf.data()),
            &decLen);
        First   = m_pDecBuf.data();
        dataLen = decLen;
    }
    // else: First = raw, dataLen = compressSize (set above)

    if (mtype & 0x01)
    {
        // zlib-compressed: decompress First[dataLen] -> dst[pack.m_size]
        uLongf outLen = static_cast<uLongf>(pack.m_size);
        const uLong srcLen = static_cast<uLong>(dataLen);
        if (uncompress(dst, &outLen, First, srcLen) != Z_OK || outLen != pack.m_size)
            return false;
    }
    else
    {
        std::memcpy(dst, First, pack.m_size);
    }

    return true;
}
