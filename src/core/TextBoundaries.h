#pragma once
#include <string>
#include <string_view>

namespace ro {
// Scan a bounded source buffer without interpreting a trail byte as markup.
inline std::size_t NextSourceCharacter(std::string_view text, std::size_t at, int page)
{
    if (at >= text.size()) return text.size();
    const auto first = static_cast<unsigned char>(text[at++]);
    if (page == 65001) {
        while (at < text.size() && (text[at] & 0xc0) == 0x80) ++at;
    } else if (at < text.size() && text[at]) {
        const bool lead = page == 932 ? ((first >= 0x81 && first <= 0x9f) || (first >= 0xe0 && first <= 0xfc))
            : (page == 936 || page == 949 || page == 950) && first >= 0x81 && first <= 0xfe;
        if (lead) ++at;
    }
    return at;
}

// Return a complete printable UTF-8 unit. CleanInput owns content validation.
inline std::string CollectInputByte(std::string& pending, char value)
{
    const auto byte = static_cast<unsigned char>(value);
    if (byte < 0x80) {
        pending.clear();
        return byte >= 32 ? std::string(1, value) : std::string{};
    }
    if (byte >= 0xc2 && byte <= 0xf4) {
        pending.assign(1, value);
    } else if (byte <= 0xbf && !pending.empty()) {
        const auto first = static_cast<unsigned char>(pending.front());
        pending += value;
        if (pending.size() == (first < 0xe0 ? 2u : first < 0xf0 ? 3u : 4u)) {
            std::string complete;
            complete.swap(pending);
            return complete;
        }
    } else pending.clear();
    return {};
}
}
