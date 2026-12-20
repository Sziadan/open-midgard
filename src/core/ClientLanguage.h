#pragma once
#include <cstdint>
#if RO_PLATFORM_WINDOWS
#include "platform/WindowsCompat.h"
#endif

namespace ro {
// Legacy data directories and chat packets use Windows language IDs.
inline std::uint16_t clientLanguage = 9;
inline std::uint16_t UserLanguage()
{
#if RO_PLATFORM_WINDOWS
    return GetUserDefaultLangID();
#else
    return clientLanguage;
#endif
}
}
