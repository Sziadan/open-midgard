#include "UIRefine.h"
#if RO_ENABLE_QT6_UI
#include "item/Item.h"
#include <QRect>
#include <sstream>
#include <algorithm>

namespace {
constexpr int pageSize = 5;
constexpr const char* places[] = {"", "Upper headgear", "Armor", "Right hand", "Left hand",
    "Garment", "Shoes", "Left accessory", "Right accessory", "Middle headgear", "Lower headgear"};

QString itemName(int id)
{
    return QString::fromStdString(g_ttemmgr.GetDisplayName(id, true));
}
}

bool UIRefine::Offer::affordable(int steps, int zeny) const
{
    return level < 10 && steps > 0 && owned >= steps && qint64(price)*steps <= zeny;
}

QVariantMap UIRefine::Offer::data() const
{
    return {{"slot", slot}, {"place", places[slot]}, {"item", item}, {"name", itemName(item)},
        {"level", level}, {"safe", safe}, {"chance", chance}, {"price", price},
        {"ore", ore}, {"material", itemName(ore)}, {"owned", owned}};
}

bool UIRefine::load(const std::vector<std::string>& options, int preferredSlot)
{
    if (options.size() != 2 || options[1].rfind("OM-Forge-v1 ",0) != 0) return false;
    std::istringstream input(options[1]);
    std::string tag;
    int result, last, level;
    if (!(input >> tag >> zeny >> result >> last >> level) || zeny < 0 || result < 0 || result > 5
        || last < 0 || level < 0 || level > 10) return false;
    while (!(input >> std::ws).eof()) {
        Offer o{};
        if (!(input >> o.slot >> o.item >> o.level >> o.safe >> o.chance >> o.price >> o.ore >> o.owned)
            || o.slot < 1 || o.slot > 10 || (!offers.empty() && o.slot <= offers.back().slot)
            || o.item <= 0 || o.level < 0 || o.level > 10 || o.safe < 1 || o.safe > 10
            || o.chance < 0 || o.chance > 100 || o.price < 0 || o.ore < 0 || o.owned < 0
            || (o.level < 10 && (!o.ore || !o.chance))) return false;
        if (o.slot == preferredSlot) selected = int(offers.size());
        offers.push_back(o);
    }
    if (!preferredSlot && !offers.empty()) {
        auto it = std::find_if(offers.begin(), offers.end(), [](const Offer& o){return o.level < 10;});
        selected = it == offers.end() ? 0 : int(it-offers.begin());
    }
    QString message;
    switch (result) {
    case 1: message = QString("Success!  +%1 %2").arg(level).arg(itemName(last)); break;
    case 2: message = itemName(last) + " broke during refining."; break;
    case 3: message = "Equipment or terms changed. Review the new costs."; break;
    case 4: message = "Not enough materials or Zeny."; break;
    case 5: message = QString("Stopped at +%1. Review the updated terms.").arg(level); break;
    default: message = "Choose equipped gear to refine."; break;
    }
    model = {{"message", message}, {"result", result}, {"zeny", zeny}};
    refresh();
    return true;
}

int UIRefine::selectedSlot() const
{
    return selected < 0 ? 0 : offers[selected].slot;
}

void UIRefine::refresh()
{
    const int page = selected < 0 ? 0 : selected/pageSize;
    const int pages = std::max(1, (int(offers.size())+pageSize-1)/pageSize);
    QVariantList controls;
    auto add = [&](int action, QRect rect, QString label, bool enabled = true, bool primary = false,
                   QVariantMap gear = {}) {
        controls.push_back(QVariantMap{{"action", action}, {"rect", rect}, {"label", label},
            {"enabled", enabled}, {"primary", primary}, {"gear", gear}});
    };
    add(Close, {538,5,23,22}, "X");
    for (int i = page*pageSize; i < std::min(int(offers.size()), (page+1)*pageSize); ++i)
        add(Row+i, {12,74+(i%pageSize)*55,244,50}, "", true, i == selected, offers[i].data());
    if (pages > 1) {
        add(Prev,{150,41,24,24},"<",page > 0);
        add(Next,{232,41,24,24},">",page+1 < pages);
    }
    if (selected >= 0) {
        const auto& o = offers[selected];
        model["gear"] = o.data();
        if (o.level < 10) {
            const int steps = o.safe-o.level;
            if (confirming) {
                add(Confirm,{280,297,148,34},"Risk this item",o.affordable(1,zeny),true);
                add(Back,{436,297,106,34},"Go back");
            } else if (steps > 1 && o.chance == 100) {
                add(Single,{280,297,100,34},"Upgrade +1",o.affordable(1,zeny));
                add(Batch,{388,297,154,34},QString("Upgrade to +%1").arg(o.safe),o.affordable(steps,zeny),true);
            } else {
                // Keep confirmation outside the first click's hit area.
                if (o.chance < 100)
                    add(Single,{436,297,106,34},"Review risk",o.affordable(1,zeny),true);
                else
                    add(Single,{280,297,262,34},"Upgrade +1",o.affordable(1,zeny),true);
            }
        }
    }
    add(Close,{470,359,86,29},"Close");
    model["page"] = pages > 1 ? QString("%1 / %2").arg(page+1).arg(pages) : "";
    model["empty"] = offers.empty();
    model["confirming"] = confirming;
    model["controls"] = controls;
}

void UIRefine::wait(Phase next)
{
    phase = next;
    model["busy"] = next != Ready;
    pressed = None;
}

int UIRefine::hit(int x, int y) const
{
    for (const auto& entry : model.value("controls").toList()) {
        const auto c = entry.toMap();
        if (c.value("enabled").toBool() && c.value("rect").toRect().contains(x,y))
            return c.value("action").toInt();
    }
    return None;
}

int UIRefine::activate(int action)
{
    if (phase != Ready || offers.empty()) return 0;
    if (action >= Row && action-Row < int(offers.size())) {
        selected = action-Row;
    } else if (action == Prev || action == Next) {
        const int start = (std::max(0,selected)/pageSize + (action == Next ? 1 : -1))*pageSize;
        if (start < 0 || start >= int(offers.size())) return 0;
        selected = start;
    } else if (selected >= 0) {
        const auto& o = offers[selected];
        if (action == Single && o.affordable(1,zeny)) {
            if (o.chance == 100) return o.slot*10+1;
            confirming = true;
            refresh();
            return 0;
        }
        if (action == Batch && o.chance == 100 && o.safe-o.level > 1 && o.affordable(o.safe-o.level,zeny))
            return o.slot*10+2;
        if (action == Confirm && confirming && o.chance < 100 && o.affordable(1,zeny))
            return o.slot*10+3;
    }
    confirming = false;
    refresh();
    return 0;
}
#endif
