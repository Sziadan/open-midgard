#include "UIStylist.h"
#if RO_ENABLE_QT6_UI
#include "UIEquipWnd.h"
#include "core/ClientInfoLocale.h"
#include "core/File.h"
#include "session/Session.h"
#include <QRandomGenerator>
#include <sstream>

namespace {
constexpr int perPage = 15;
const char* const dyes[] = {
    "Crimson", "Burgundy", "Coral", "Copper", "Amber", "Lime", "Forest",
    "Emerald", "Mint", "Teal", "Sky", "Sapphire", "Midnight", "Violet",
    "Lavender", "Orchid", "Sakura", "Ivory", "Silver", "Obsidian"
};

int pick(const std::vector<int>& ids)
{
    return ids[QRandomGenerator::global()->bounded(int(ids.size()))];
}

// Average only pixels changed by this dye so skin, equipment and the
// transparent canvas never dominate the swatch.
QString changedColor(const QImage& image, const QImage& reference)
{
    int r = 0, g = 0, b = 0, count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb c = image.pixel(x, y);
            if (qAlpha(c) < 128 || (image.size() == reference.size() && c == reference.pixel(x, y)))
                continue;
            r += qRed(c);
            g += qGreen(c);
            b += qBlue(c);
            ++count;
        }
    }
    return count ? QColor(r/count, g/count, b/count).name() : QStringLiteral("#e2e8f3");
}
}

bool UIStylist::open(const std::vector<std::string>& options)
{
    if (options.size() != 4 || options.back().rfind("OM-Stylist-v1 ", 0) != 0) return false;
    std::istringstream input(options.back());
    std::string tag, extra;
    int hair, color, cloth, maxHair, maxCloth;
    if (!(input >> tag >> hair >> color >> cloth >> maxHair >> maxHairColor >> maxCloth)
        || tag != "OM-Stylist-v1" || input >> extra
        || hair < 0 || color < 0 || cloth < 0 || hair > maxHair || color > maxHairColor
        || cloth > maxCloth || maxHair > 99 || maxHairColor > 99 || maxCloth > 999)
        return false;
    // Match the in-world outfit for this editor, including its palette samples.
    // Equipment continues to preview the underlying job.
    const int displayJob = IsGravityAid(g_session.m_aid) ? JT_G_MASTER : g_session.m_playerJob;
    original = look = {displayJob, hair, g_session.m_playerAccessory,
        g_session.m_playerAccessory3, g_session.m_playerAccessory2, color, cloth, g_session.GetSex()};
    char path[260];
    for (int i = 1; i <= maxHair; ++i) {
        int head = i;
        if (g_fileMgr.IsExist(g_session.GetHeadActName(look.job, &head, look.sex, path))
            && head == i && g_fileMgr.IsExist(g_session.GetHeadSprName(look.job, &head, look.sex, path)))
            choices[0].push_back(i);
    }
    if (choices[0].empty()) return false;
    updateHairColors();
    look.hairColor = original.hairColor;
    choices[2].push_back(0);
    for (int i = 1; i <= maxCloth; ++i) {
        if (g_fileMgr.IsExist(g_session.GetBodyPaletteName(look.job, look.sex, i, path)))
            choices[2].push_back(i);
    }
    activate(Hair);
    return true;
}

void UIStylist::updateHairColors()
{
    choices[1] = {0};
    char path[260];
    for (int i = 1; i <= maxHairColor; ++i) {
        if (g_fileMgr.IsExist(g_session.GetHeadPaletteName(look.hair, look.job, look.sex, i, path)))
            choices[1].push_back(i);
    }
    if (std::find(choices[1].begin(), choices[1].end(), look.hairColor) == choices[1].end())
        look.hairColor = 0;
}

int UIStylist::packed() const
{
    return look.hair * 100000 + look.hairColor * 1000 + look.clothesColor;
}

bool UIStylist::changed() const
{
    return look.hair != original.hair || look.hairColor != original.hairColor
        || look.clothesColor != original.clothesColor;
}

int UIStylist::selected() const
{
    return tab == Hair ? look.hair : tab == HairColor ? look.hairColor : look.clothesColor;
}

void UIStylist::activate(int action)
{
    const int oldHair = look.hair;
    if (action >= Choice) {
        const int id = action - Choice;
        const auto& ids = choices[tab-Hair];
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) return;
        if (tab == Hair) look.hair = id;
        else if (tab == HairColor) look.hairColor = id;
        else look.clothesColor = id;
    } else if (action >= Hair && action <= Clothes) {
        tab = action;
    } else if (action == Left || action == Right) {
        direction = (direction + (action == Left ? 1 : 7)) % 8;
    } else if (action == Hats) {
        hideHats = !hideHats;
    } else if (action == Reset) {
        look = original;
    } else if (action == Random) {
        look.hair = pick(choices[0]);
        look.clothesColor = pick(choices[2]);
    } else if (action == Prev || action == Next) {
        const int last = (int(choices[tab-Hair].size()) - 1) / perPage;
        const int target = std::clamp(page + (action == Prev ? -1 : 1), 0, last);
        if (target == page) return;
        page = target;
    } else return;
    if (oldHair != look.hair) updateHairColors();
    if (action == Reset) look.hairColor = original.hairColor;
    if (action == Random) look.hairColor = pick(choices[1]);
    if (action == Reset || action == Random || (action >= Hair && action <= Clothes)) {
        const auto& ids = choices[tab-Hair];
        auto it = std::find(ids.begin(), ids.end(), selected());
        page = it == ids.end() ? 0 : int(it - ids.begin()) / perPage;
    }
    refresh();
}

QString UIStylist::sample(int id)
{
    Look item = look;
    item.lower = item.middle = item.upper = 0;
    QImage image;
    if (tab == Hair) {
        int key = item.hairColor * 100 + id;
        if (auto cached = thumbnails.value(key)) return cached->url;
        item.hair = id;
        if (!UIEquipWnd::BuildQtPreviewImage(&image, item, 0, true)) return {};
        auto art = ro::qtui::Artwork::publish(std::move(image));
        if (!art) return {};
        thumbnails.insert(key, art);
        return art->url;
    }
    const bool hair = tab == HairColor;
    const int key = hair ? 1000 + item.hair * 100 + id : id;
    if (swatches.contains(key)) return swatches.value(key);
    int& color = hair ? item.hairColor : item.clothesColor;
    color = id;
    UIEquipWnd::BuildQtPreviewImage(&image, item, 0, hair);
    QImage reference;
    // Some original hairstyles embed color 1 as their default. Use a
    // different palette as the reference for both so they match on screen.
    color = hair && id <= 1 && choices[1].size() > 2 ? choices[1][2] : (id == 0 ? 1 : 0);
    UIEquipWnd::BuildQtPreviewImage(&reference, item, 0, hair);
    if (image == reference) reference = {};
    return swatches[key] = changedColor(image, reference);
}

int UIStylist::hit(int x, int y) const
{
    for (const auto& entry : controls) {
        auto button = entry.toMap();
        if (button["rect"].toRect().contains(x,y)) return button["action"].toInt();
    }
    return None;
}

void UIStylist::refresh()
{
    Look shown = look;
    if (hideHats) shown.lower = shown.middle = shown.upper = 0;
    UIEquipWnd::BuildQtPreviewImage(&preview, shown, direction);
    controls.clear();
    auto add = [&](int action, QRect rect, QString label, bool active = false, QString sample = {}) {
        controls.push_back(QVariantMap{{"action", action}, {"rect", rect}, {"label", label},
                            {"active", active}, {"sample", sample}, {"thumbnail", tab == Hair}});
    };
    add(Cancel, {510,5,23,22}, "X");
    add(Left, {19,150,26,27}, "<");
    add(Right, {149,150,26,27}, ">");
    add(Hats, {12,299,170,27}, hideHats ? "Show headgear" : "Hide headgear", hideHats);
    add(Hair, {194,44,106,28}, "Hairstyle", tab == Hair);
    add(HairColor, {306,44,106,28}, "Hair color", tab == HairColor);
    add(Clothes, {418,44,110,28}, "Clothing", tab == Clothes);
    const auto& ids = choices[tab-Hair];
    const int last = (int(ids.size()) - 1) / perPage;
    for (int i = 0; i < perPage && page * perPage + i < int(ids.size()); ++i) {
        const int id = ids[page * perPage + i];
        add(Choice + id, {194 + i%5 * 68, 81 + i/5 * 70, 62, 64},
            id ? QString::number(id) : "Default", id == selected(), sample(id));
    }
    if (page) add(Prev, {430,299,26,26}, "<");
    if (page < last) add(Next, {502,299,26,26}, ">");
    add(Random, {12,339,100,29}, "Randomize");
    add(Reset, {119,339,72,29}, "Reset");
    add(Cancel, {341,339,86,29}, "Cancel");
    add(Apply, {434,339,94,29}, "Apply", true);
    QString description = tab == Hair ? "Hairstyle" : tab == HairColor ? "Hair color" : "Clothing";
    if (tab == Clothes && selected() >= 8 && selected() <= 27)
        description = QString::fromLatin1(dyes[selected()-8]);
    static unsigned revision = 0;
    model = {{"controls", controls}, {"revision", ++revision}, {"changed", changed()},
             {"selection", description + (selected() ? "  #" + QString::number(selected()) : "  Default")},
             {"page", QString("%1 / %2").arg(page+1).arg(last+1)}};
}
#endif
