#pragma once

#include <QWidget>
#include <QString>
#include <optional>
#include <utility>
#include <vector>

#include "../ScrollHelper.h"
#include "../../parse/DS3/SaveFile.h"

namespace fssm::ui::ds3 {
// What a WorldProgressWidget shows.
enum class WorldPage {
    Progress,   // defeated bosses and NPC states, side by side, each scrolling on its own
    Bonfires,   // lit bonfires, grouped by the travel menu's areas
    Pickups,    // world pickups by area with an index of the areas beside them
};

// One page of a character's world progress, from its event flags.
class WorldProgressWidget: public QWidget {
    Q_OBJECT
public:
    explicit WorldProgressWidget(WorldPage page, QWidget* parent);
    void setCharacter(const fssm::parse::ds3::DS3CharacterInfo* charInfo);
protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
private:
    WorldPage m_page;
    std::optional<fssm::parse::ds3::DS3CharacterInfo> m_character;
    // Geometry from the last paint; the lists are not clickable, so dragging them scrolls.
    // The bonfires page, the bosses and the pickups' area index use m_scroll, the NPCs
    // and the pickups m_npcScroll.
    fssm::ui::PaintedScroll m_scroll {this};
    fssm::ui::PaintedScroll m_npcScroll {this};
    // Hover texts of the rows painted last, by their visible rect.
    std::vector<std::pair<QRect, QString>> m_tooltips;
    // Entries of the pickups' area index painted last: their visible rect and where
    // their area starts in the pickups list.
    std::vector<std::pair<QRect, int>> m_areaLinks;
    // The area last clicked in the index and the list position it left; while the list
    // stays there, that area is the one marked (the last areas cannot reach the top).
    int m_clickedTarget = -1;
    int m_clickedValue = -1;
    // Where the area of the index entry under the pointer starts, or -1.
    int m_hoverTarget = -1;
    // The index entry marked last; when another gets marked, the index scrolls to it.
    int m_markedTarget = -1;
    int areaLinkAt(const QPoint& pos) const;
};
}
