#pragma once
#if RO_ENABLE_QT6_UI
#include <QVariantMap>
#include <vector>
#include <string>

class UIRefine {
public:
    static constexpr int width = 568, height = 400;
    enum Action { None, Close, Prev, Next, Single, Batch, Confirm, Back, Row = 20 };
    enum Phase { Ready, Prompt, Result, Reopening };
    bool load(const std::vector<std::string>& options, int preferredSlot);
    int hit(int x, int y) const;
    int activate(int action);
    void wait(Phase phase);
    int selectedSlot() const;

    QVariantMap model;
    int pressed = None;
    Phase phase = Ready;
    int request = 0;
private:
    struct Offer {
        int slot, item, level, safe, chance, price, ore, owned;
        bool affordable(int steps, int zeny) const;
        QVariantMap data() const;
    };
    void refresh();
    std::vector<Offer> offers;
    int selected = -1;
    int zeny = 0;
    bool confirming = false;
};
#endif
