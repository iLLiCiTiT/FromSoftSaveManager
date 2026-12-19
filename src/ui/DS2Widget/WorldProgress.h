#pragma once

#include <QPixmap>
#include <QWidget>
#include <QString>
#include <array>
#include <utility>
#include <vector>

#include "../../parse/DS2/SaveFile.h"
#include "../ScrollHelper.h"

namespace fssm::ui::ds2 {
// What a WorldProgressWidget shows.
enum class WorldPage {
    // Defeated bosses, and an NPCs panel: the save has no NPC data we can read (see
    // the Dark Souls II section of docs/event-flags.md).
    Progress,
    Bonfires,   // lit bonfires
    Pickups,    // world pickups by area, with an index of the areas beside them
};

// One page of a character's world progress, grouped by area, in the game's window
// frame like the Player Status screen.
class WorldProgressWidget: public QWidget {
    Q_OBJECT
public:
    explicit WorldProgressWidget(WorldPage page, QWidget* parent = nullptr);
    void setCharacter(const fssm::parse::ds2::DS2CharacterInfo* charInfo);
    QSize sizeHint() const override;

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
    bool m_hasCharacter = false;
    fssm::parse::ds2::DS2CharacterInfo m_char;
    QPixmap m_window;
    // Bosses and NPCs, or the pickups' area index and the pickups, scroll separately (the
    // bonfires page uses the first); geometry from the last paint. Dragging a list scrolls it.
    std::array<fssm::ui::PaintedScroll, 2> m_scrolls {fssm::ui::PaintedScroll(this), fssm::ui::PaintedScroll(this)};

    void paintPickups(QPainter& painter, const QRect& content);
    // The index entry at pos, as the start of its area in the pickups list, or -1.
    int areaLinkAt(const QPoint& pos) const;
    // Hover texts of the pickups painted last, by their visible rect.
    std::vector<std::pair<QRect, QString>> m_tooltips;
    // Index entries painted last: their visible rect and where their area starts.
    std::vector<std::pair<QRect, int>> m_areaLinks;
    // The area last clicked in the index and the list position it left; while the list
    // stays there, that area is the one marked (the last areas cannot reach the top).
    int m_clickedTarget = -1;
    int m_clickedValue = -1;
    int m_hoverTarget = -1;     // index entry under the pointer
    int m_markedTarget = -1;    // entry marked last; when it changes, the index scrolls to it
};
}
