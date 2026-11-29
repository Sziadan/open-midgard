#include "UiSkin.h"

#include "UIChatRoomEntry.h"
#include "core/SettingsIni.h"
#include "core/ZipEntry.h"

#include <memory>

std::string ReadSelectedUiSkin()
{
    auto name = LoadSettingsIniString("Graphics", "SkinName", "");
    if (name == "<Basic Skin>" || name == "." || name == ".." || name.find_first_of("/\\:") != std::string::npos) {
        return {};
    }
    return name;
}

shopui::BitmapPixels LoadUiSkinOverride(const std::string& skin, const char* name, bool transparent)
{
    if (skin.empty()) return {};

    const std::string relative = "skin\\" + skin + "\\" + name;
    for (const auto& path : {relative, "data\\" + relative}) {
        auto bitmap = shopui::LoadBitmapPixelsFromGameData(path, transparent);
        if (bitmap.IsValid()) return bitmap;
    }

    const std::string archive = "skin/" + skin + ".zip";
    auto bytes = ro::ReadZipEntry(archive, name);
    if (bytes.empty()) bytes = ro::ReadZipEntry(archive, skin + "/" + name);
    if (bytes.empty()) bytes = ro::ReadZipEntry(archive, "skin/" + skin + "/" + name);
    if (bytes.empty()) return {};

    shopui::BitmapPixels bitmap;
    u32* pixels = nullptr;
    if (!LoadBgraPixelsFromMemory(bytes.data(), static_cast<int>(bytes.size()), &pixels, &bitmap.width, &bitmap.height)) {
        return {};
    }
    const std::unique_ptr<u32[]> decoded(pixels);
    bitmap.pixels.assign(pixels, pixels + static_cast<std::size_t>(bitmap.width) * bitmap.height);
    if (transparent) {
        for (auto& pixel : bitmap.pixels) {
            if ((pixel & 0xffffffu) == 0xff00ffu) pixel = 0;
        }
    }
    return bitmap;
}

shopui::BitmapPixels LoadUiSkinBitmap(const std::string& skin, const char* name, bool transparent)
{
    auto bitmap = LoadUiSkinOverride(skin, name, transparent);
    return bitmap.IsValid() ? std::move(bitmap) : LoadChatRoomSkinBitmap(name, transparent);
}
