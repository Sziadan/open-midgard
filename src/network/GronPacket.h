#pragma once
//===========================================================================
// GronPacket.h  –  Ragnarok packet-size table and helpers
//===========================================================================
#include "Types.h"

namespace ro::net {

constexpr s16 kVariablePacketSize = -1;

constexpr bool IsValidVariablePacketLength(u16 packetId, int length)
{
    // The selected quest snapshot writers use the full unsigned length field.
    const int limit = (packetId == 0x02B1 || packetId == 0x02B2) ? 0xFFFF : 0x7FFF;
    return length >= 4 && length <= limit;
}

// Initialize the known packet-size tables for the supported receive profiles.
void InitializePacketSize();

// Returns:
//  > 0  fixed packet byte length
// == -1 variable length (size is encoded in bytes 2..3)
// == 0  unknown / unregistered packet id
s16 GetPacketSize(u16 packetId);

bool IsVariableLengthPacket(u16 packetId);

} // namespace ro::net
