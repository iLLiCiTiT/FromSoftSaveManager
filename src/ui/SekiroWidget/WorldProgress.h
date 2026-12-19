#pragma once

#include <QPoint>
#include <QRect>
#include <QString>
#include <QWidget>
#include <array>
#include <utility>
#include <vector>

#include "Painting.h"
#include "../ScrollHelper.h"
#include "../../parse/Sekiro/SaveFile.h"

namespace fssm::ui::sekiro {
// What a WorldProgressWidget shows.
enum class WorldPage {
    // Bosses defeated (grouped by the travel menu's areas) with the prosthetic tools found,
    // and NPC progress (state, questline stage and steps), in two detail panels.
    Progress,
    Idols,      // Sculptor's Idols found, grouped by the travel menu's areas
    Pickups,    // world pickups by area in a detail panel, with an index of the areas beside it
};

// One page of a character's world progress, from its event flags and inventory.
// Shown as a page of the inventory screen.
class WorldProgressWidget: public QWidget {
    Q_OBJECT
public:
    explicit WorldProgressWidget(WorldPage page, QWidget* parent = nullptr);
    void setProgress(const fssm::parse::sekiro::SekiroCharacterInfo& character);
protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
private:
    WorldPage m_page;
    std::vector<bool> m_idolsFound;
    std::vector<bool> m_bossesDefeated;
    std::vector<bool> m_toolsFound;
    std::vector<fssm::parse::sekiro::NpcState> m_npcStates;
    std::vector<std::string_view> m_npcStages;
    std::vector<bool> m_npcDragonrot;
    std::vector<bool> m_npcStepsDone;
    std::vector<bool> m_pickupsCollected;
    // The two panels scroll separately (the idols page uses the first; on the pickups page
    // the first is the area index, the second the list); geometry from the last paint.
    // The lists are not clickable, so dragging them scrolls.
    std::array<fssm::ui::PaintedScroll, 2> m_scrolls {fssm::ui::PaintedScroll(this), fssm::ui::PaintedScroll(this)};
    PixmapCache m_cache;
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
    void setHoverTarget(int target);
};
}
