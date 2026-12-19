#pragma once

#include <QRect>
#include <QString>
#include <QWidget>
#include <array>
#include <utility>
#include <vector>

#include "../../parse/EldenRing/SaveFile.h"
#include "../ScrollHelper.h"

class QPainter;
class QRectF;

namespace fssm::ui::er {
// Site of Grace: a golden glow with a spark when discovered, a faint ring otherwise.
void drawGraceMark(QPainter& painter, const QRectF& rect, bool discovered);

// What a WorldProgressWidget shows.
enum class WorldPage {
    Progress,   // bosses defeated (base game, grouped by region); NPC states with their questline progress and endings
    Graces,     // Sites of Grace discovered, grouped by region
    Pickups,    // world items picked up, grouped by area, with an index of the areas
};

// A row of a page's lists.
struct WorldRow;

// One page of a character's world progress, from its event flags.
class WorldProgressWidget: public QWidget {
    Q_OBJECT
public:
    explicit WorldProgressWidget(WorldPage page, QWidget* parent = nullptr);
    ~WorldProgressWidget() override;
    void setCharacter(const fssm::parse::er::ERCharacterInfo* charInfo);
protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
private:
    // Target of the area index entry at pos, -1 without one.
    int areaLinkAt(const QPoint& pos) const;

    WorldPage m_page;
    bool m_hasCharacter = false;
    int m_index = -1;
    std::vector<bool> m_gracesDiscovered;
    std::vector<bool> m_bossesDefeated;
    std::vector<fssm::parse::er::NpcState> m_npcStates;
    std::vector<std::string_view> m_npcStages;
    std::vector<bool> m_npcStepsDone;
    std::vector<fssm::parse::er::EndingState> m_endings;
    std::vector<WorldRow> m_pickupRows;
    // Bosses and NPCs (the area index and the pickups) scroll separately, the graces page
    // uses the first; geometry from the last paint. The lists are not clickable, so dragging them scrolls.
    std::array<fssm::ui::PaintedScroll, 2> m_scrolls {fssm::ui::PaintedScroll(this), fssm::ui::PaintedScroll(this)};
    // From the last paint: hover texts, and the index entries with where their area starts
    // in the pickups list.
    std::vector<std::pair<QRect, QString>> m_tooltips;
    std::vector<std::pair<QRect, int>> m_areaLinks;
    int m_clickedTarget = -1;   // index entry clicked last, and the list position it led to
    int m_clickedValue = -1;
    int m_markedTarget = -1;    // index entry marked as the area in view
    int m_hoverTarget = -1;     // index entry under the pointer
};
}
