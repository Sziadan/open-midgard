// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL v3 (see LICENSE).
// Adapted for Open Midgard from rAthena src/common/des.cpp and grfio.cpp.
// https://github.com/rathena/rathena/tree/master/src/common
// Local changes: namespace, standard types, array sizes, decode-only functions,
// and bounded decimal digit counting for large archive entries.
#pragma once
#include <cstdint>
#include <iterator>

namespace grfCodec {
struct BIT64 { std::uint8_t b[8]; };
constexpr int FILELIST_TYPE_ENCRYPT_MIXED = 2;
constexpr int FILELIST_TYPE_ENCRYPT_HEADER = 4;
using int32 = std::int32_t;
using std::uint8_t;
using std::size_t;

/// Bitmask for accessing individual bits of a byte.
static const uint8_t mask[8] = {
    0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01
};


/// Initial permutation (IP).
static void IP(BIT64* src)
{
    BIT64 tmp = {{0}};

    static const uint8_t ip_table[64] = {
        58, 50, 42, 34, 26, 18, 10,  2,
        60, 52, 44, 36, 28, 20, 12,  4,
        62, 54, 46, 38, 30, 22, 14,  6,
        64, 56, 48, 40, 32, 24, 16,  8,
        57, 49, 41, 33, 25, 17,  9,  1,
        59, 51, 43, 35, 27, 19, 11,  3,
        61, 53, 45, 37, 29, 21, 13,  5,
        63, 55, 47, 39, 31, 23, 15,  7,
    };

    size_t i;
    for( i = 0; i < std::size(ip_table); ++i )
    {
        uint8_t j = ip_table[i] - 1;
        if( src->b[(j >> 3) & 7] &  mask[j & 7] )
            tmp .b[(i >> 3) & 7] |= mask[i & 7];
    }

    *src = tmp;
}


/// Final permutation (IP^-1).
static void FP(BIT64* src)
{
    BIT64 tmp = {{0}};

    static const uint8_t fp_table[64] = {
        40,  8, 48, 16, 56, 24, 64, 32,
        39,  7, 47, 15, 55, 23, 63, 31,
        38,  6, 46, 14, 54, 22, 62, 30,
        37,  5, 45, 13, 53, 21, 61, 29,
        36,  4, 44, 12, 52, 20, 60, 28,
        35,  3, 43, 11, 51, 19, 59, 27,
        34,  2, 42, 10, 50, 18, 58, 26,
        33,  1, 41,  9, 49, 17, 57, 25,
    };

    size_t i;
    for( i = 0; i < std::size(fp_table); ++i )
    {
        uint8_t j = fp_table[i] - 1;
        if( src->b[(j >> 3) & 7] &  mask[j & 7] )
            tmp .b[(i >> 3) & 7] |= mask[i & 7];
    }

    *src = tmp;
}


/// Expansion (E).
/// Expands upper four 8-bits (32b) into eight 6-bits (48b).
static void E(BIT64* src)
{
    BIT64 tmp = {{0}};

    tmp.b[0] = ((src->b[7]<<5) | (src->b[4]>>3)) & 0x3f;    // ..0 vutsr
    tmp.b[1] = ((src->b[4]<<1) | (src->b[5]>>7)) & 0x3f;    // ..srqpo n
    tmp.b[2] = ((src->b[4]<<5) | (src->b[5]>>3)) & 0x3f;    // ..o nmlkj
    tmp.b[3] = ((src->b[5]<<1) | (src->b[6]>>7)) & 0x3f;    // ..kjihg f
    tmp.b[4] = ((src->b[5]<<5) | (src->b[6]>>3)) & 0x3f;    // ..g fedcb
    tmp.b[5] = ((src->b[6]<<1) | (src->b[7]>>7)) & 0x3f;    // ..cba98 7
    tmp.b[6] = ((src->b[6]<<5) | (src->b[7]>>3)) & 0x3f;    // ..8 76543
    tmp.b[7] = ((src->b[7]<<1) | (src->b[4]>>7)) & 0x3f;    // ..43210 v

    *src = tmp;
}


/// Transposition (P-BOX).
static void TP(BIT64* src)
{
    BIT64 tmp = {{0}};

    static const uint8_t tp_table[32] = {
        16,  7, 20, 21,
        29, 12, 28, 17,
         1, 15, 23, 26,
         5, 18, 31, 10,
         2,  8, 24, 14,
        32, 27,  3,  9,
        19, 13, 30,  6,
        22, 11,  4, 25,
    };

    size_t i;
    for( i = 0; i < std::size(tp_table); ++i )
    {
        uint8_t j = tp_table[i] - 1;
        if( src->b[(j >> 3) + 0] &  mask[j & 7] )
            tmp .b[(i >> 3) + 4] |= mask[i & 7];
    }

    *src = tmp;
}


/// Substitution boxes (S-boxes).
/// NOTE: This implementation was optimized to process two nibbles in one step (twice as fast).
static void SBOX(BIT64* src)
{
    BIT64 tmp = {{0}};

    static const uint8_t s_table[4][64] = {
          {
            0xef, 0x03, 0x41, 0xfd, 0xd8, 0x74, 0x1e, 0x47,  0x26, 0xef, 0xfb, 0x22, 0xb3, 0xd8, 0x84, 0x1e,
            0x39, 0xac, 0xa7, 0x60, 0x62, 0xc1, 0xcd, 0xba,  0x5c, 0x96, 0x90, 0x59, 0x05, 0x3b, 0x7a, 0x85,
            0x40, 0xfd, 0x1e, 0xc8, 0xe7, 0x8a, 0x8b, 0x21,  0xda, 0x43, 0x64, 0x9f, 0x2d, 0x14, 0xb1, 0x72,
            0xf5, 0x5b, 0xc8, 0xb6, 0x9c, 0x37, 0x76, 0xec,  0x39, 0xa0, 0xa3, 0x05, 0x52, 0x6e, 0x0f, 0xd9,
        },{
            0xa7, 0xdd, 0x0d, 0x78, 0x9e, 0x0b, 0xe3, 0x95,  0x60, 0x36, 0x36, 0x4f, 0xf9, 0x60, 0x5a, 0xa3,
            0x11, 0x24, 0xd2, 0x87, 0xc8, 0x52, 0x75, 0xec,  0xbb, 0xc1, 0x4c, 0xba, 0x24, 0xfe, 0x8f, 0x19,
            0xda, 0x13, 0x66, 0xaf, 0x49, 0xd0, 0x90, 0x06,  0x8c, 0x6a, 0xfb, 0x91, 0x37, 0x8d, 0x0d, 0x78,
            0xbf, 0x49, 0x11, 0xf4, 0x23, 0xe5, 0xce, 0x3b,  0x55, 0xbc, 0xa2, 0x57, 0xe8, 0x22, 0x74, 0xce,
        },{
            0x2c, 0xea, 0xc1, 0xbf, 0x4a, 0x24, 0x1f, 0xc2,  0x79, 0x47, 0xa2, 0x7c, 0xb6, 0xd9, 0x68, 0x15,
            0x80, 0x56, 0x5d, 0x01, 0x33, 0xfd, 0xf4, 0xae,  0xde, 0x30, 0x07, 0x9b, 0xe5, 0x83, 0x9b, 0x68,
            0x49, 0xb4, 0x2e, 0x83, 0x1f, 0xc2, 0xb5, 0x7c,  0xa2, 0x19, 0xd8, 0xe5, 0x7c, 0x2f, 0x83, 0xda,
            0xf7, 0x6b, 0x90, 0xfe, 0xc4, 0x01, 0x5a, 0x97,  0x61, 0xa6, 0x3d, 0x40, 0x0b, 0x58, 0xe6, 0x3d,
        },{
            0x4d, 0xd1, 0xb2, 0x0f, 0x28, 0xbd, 0xe4, 0x78,  0xf6, 0x4a, 0x0f, 0x93, 0x8b, 0x17, 0xd1, 0xa4,
            0x3a, 0xec, 0xc9, 0x35, 0x93, 0x56, 0x7e, 0xcb,  0x55, 0x20, 0xa0, 0xfe, 0x6c, 0x89, 0x17, 0x62,
            0x17, 0x62, 0x4b, 0xb1, 0xb4, 0xde, 0xd1, 0x87,  0xc9, 0x14, 0x3c, 0x4a, 0x7e, 0xa8, 0xe2, 0x7d,
            0xa0, 0x9f, 0xf6, 0x5c, 0x6a, 0x09, 0x8d, 0xf0,  0x0f, 0xe3, 0x53, 0x25, 0x95, 0x36, 0x28, 0xcb,
        }
    };

    size_t i;
    for( i = 0; i < std::size(s_table); ++i )
    {
        tmp.b[i] = (s_table[i][src->b[i*2+0]] & 0xf0)
                 | (s_table[i][src->b[i*2+1]] & 0x0f);
    }

    *src = tmp;
}


/// DES round function.
/// XORs src[0..3] with TP(SBOX(E(src[4..7]))).
static void RoundFunction(BIT64* src)
{
    BIT64 tmp = *src;
    E(&tmp);
    SBOX(&tmp);
    TP(&tmp);

    src->b[0] ^= tmp.b[4];
    src->b[1] ^= tmp.b[5];
    src->b[2] ^= tmp.b[6];
    src->b[3] ^= tmp.b[7];
}


static void des_decrypt_block(BIT64* block)
{
    IP(block);
    RoundFunction(block);
    FP(block);
}


/// Substitutes some specific values for others, leaves rest intact. Obfuscation.
/// NOTE: Operation is symmetric (calling it twice gives back the original input).
static uint8_t grf_substitution(uint8_t in)
{
    uint8_t out;

    switch( in )
    {
    case 0x00: out = 0x2B; break;
    case 0x2B: out = 0x00; break;
    case 0x6C: out = 0x80; break;
    case 0x01: out = 0x68; break;
    case 0x68: out = 0x01; break;
    case 0x48: out = 0x77; break;
    case 0x60: out = 0xFF; break;
    case 0x77: out = 0x48; break;
    case 0xB9: out = 0xC0; break;
    case 0xC0: out = 0xB9; break;
    case 0xFE: out = 0xEB; break;
    case 0xEB: out = 0xFE; break;
    case 0x80: out = 0x6C; break;
    case 0xFF: out = 0x60; break;
    default:   out = in;   break;
    }

    return out;
}

/* this is not used anywhere, is it ok to delete?  */
static void grf_shuffle_dec(BIT64* src)
{
    BIT64 out;

    out.b[0] = src->b[3];
    out.b[1] = src->b[4];
    out.b[2] = src->b[6];
    out.b[3] = src->b[0];
    out.b[4] = src->b[1];
    out.b[5] = src->b[2];
    out.b[6] = src->b[5];
    out.b[7] = grf_substitution(src->b[7]);

    *src = out;
}


static void grf_decode_header(unsigned char* buf, size_t len)
{
    BIT64* p = (BIT64*)buf;
    size_t nblocks = len / sizeof(BIT64);
    size_t i;

    // first 20 blocks are all des-encrypted
    for( i = 0; i < 20 && i < nblocks; ++i )
        des_decrypt_block(&p[i]);

    // the rest is plaintext, done.
}


static void grf_decode_full(unsigned char* buf, size_t len, int32 cycle)
{
    BIT64* p = (BIT64*)buf;
    size_t nblocks = len / sizeof(BIT64);
    int32 dcycle, scycle;
    size_t i, j;

    // first 20 blocks are all des-encrypted
    for( i = 0; i < 20 && i < nblocks; ++i )
        des_decrypt_block(&p[i]);

    // after that only one of every 'dcycle' blocks is des-encrypted
    dcycle = cycle;

    // and one of every 'scycle' plaintext blocks is shuffled (starting from the 0th but skipping the 0th)
    scycle = 7;

    // so decrypt/de-shuffle periodically
    j = -1; // 0, adjusted to fit the ++j step
    for( i = 20; i < nblocks; ++i )
    {
        if( i % dcycle == 0 )
        {// decrypt block
            des_decrypt_block(&p[i]);
            continue;
        }

        ++j;
        if( j % scycle == 0 && j != 0 )
        {// de-shuffle block
            grf_shuffle_dec(&p[i]);
            continue;
        }

        // plaintext, do nothing.
    }
}


/// Decodes grf data.
/// @param buf data to decode (in-place)
/// @param len length of the data
/// @param entry_type flags associated with the data
/// @param entry_len true (unaligned) length of the data
static void grf_decode(unsigned char* buf, size_t len, char entry_type, int32 entry_len)
{
    if( entry_type & FILELIST_TYPE_ENCRYPT_MIXED )
    {// fully encrypted
        int32 digits;
        int32 cycle;
        digits = 1;
        for (auto size = entry_len; size >= 10; size /= 10)
            ++digits;

        // choose size of gap between two encrypted blocks
        // digits:  0  1  2  3  4  5  6  7  8  9 ...
        //  cycle:  1  1  1  4  5 14 15 22 23 24 ...
        cycle = ( digits < 3 ) ? 1
              : ( digits < 5 ) ? digits + 1
              : ( digits < 7 ) ? digits + 9
              :                  digits + 15;

        grf_decode_full(buf, len, cycle);
    }
    else
    if( entry_type & FILELIST_TYPE_ENCRYPT_HEADER )
    {// header encrypted
        grf_decode_header(buf, len);
    }
    else
    {// plaintext
        ;
    }
}


} // namespace grfCodec
