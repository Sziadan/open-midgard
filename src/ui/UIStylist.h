#pragma once
#if RO_ENABLE_QT6_UI
#include "EquipmentLayout.h"
#include "qtui/QtUiArtwork.h"
#include <QImage>
#include <QVariantMap>
#include <array>
#include <vector>
#include <string>

// A local editor owned by the NPC menu. No session or actor writes.
class UIStylist {
public:
    static constexpr int width = 540, height = 380;
    enum Action { None, Cancel, Apply, Reset, Random, Left, Right, Hats, Prev, Next,
                  Hair, HairColor, Clothes, Choice = 100 };
    bool open(const std::vector<std::string>& options);
    void activate(int action);
    int hit(int x, int y) const;
    int packed() const;
    bool changed() const;
    QVariantMap model;
    QImage preview;
    int pressed = None;
    bool waiting = false;
private:
    using Look = equipmentLayout::Appearance;
    Look original{}, look{};
    int tab = Hair, page = 0, direction = 0, maxHairColor = 0;
    bool hideHats = false;
    std::array<std::vector<int>, 3> choices;
    QVariantList controls;
    QMap<int, ro::qtui::Artwork::Handle> thumbnails;
    QMap<int, QString> swatches;
    void updateHairColors();
    void refresh();
    int selected() const;
    QString sample(int id);
};
#endif
