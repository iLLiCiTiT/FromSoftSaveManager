#pragma once

#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QString>
#include <vector>

#include "../parse/StatusEffects.h"

class QEvent;
class QPainter;
class QWidget;

// Ailment icons of the character pages.
namespace fssm::ui {
enum class IconFill {
    FromBottom,     // time left of an active ailment
    FromTop,        // buildup of one that isn't active yet
};

// Draws a darkened `icon` with the original over `progress` (0 to 1) of it, from the side `fill` says.
void drawProgressIcon(QPainter& painter, const QPoint& topLeft, const QPixmap& icon, double progress,
                      IconFill fill = IconFill::FromBottom);

// `name`, with the time left when part of it has passed: "Poisoned (60% left)".
QString ailmentText(const QString& name, double remaining);
QString ailmentText(const fssm::parse::SavedAilment& ailment);

// "Poison buildup 63%"
QString buildupText(const fssm::parse::AilmentBuildup& buildup);

// An icon of the row that character pages show: active ailments, then buildup.
struct AilmentIcon {
    QString name;           // see ailmentIconName()
    QString text;           // tooltip
    double progress;        // 0 to 1
    IconFill fill;
};
std::vector<AilmentIcon> ailmentIcons(const std::vector<fssm::parse::SavedAilment>& ailments,
                                      const std::vector<fssm::parse::AilmentBuildup>& buildups);

// The "<name>" of the ":/<game>_images/ailment_<name>" icon; empty for Unknown.
QString ailmentIconName(fssm::parse::StatusAilment ailment);

// Tooltips of icons painted by a widget: fill it while painting, call showFor() from event().
class IconToolTips {
public:
    void clear() { m_icons.clear(); }
    void add(const QRect& rect, const QString& text) { m_icons.push_back({rect, text}); }
    // True when `event` was a tooltip event, which is then handled.
    bool showFor(QWidget* widget, QEvent* event) const;
private:
    struct Icon {
        QRect rect;
        QString text;
    };
    std::vector<Icon> m_icons;
};
}
