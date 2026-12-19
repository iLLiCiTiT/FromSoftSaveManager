#include "Ailments.h"

#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>
#include <QWidget>
#include <algorithm>
#include <cmath>

namespace fssm::ui {
void drawProgressIcon(QPainter& painter, const QPoint& topLeft, const QPixmap& icon, double progress,
                      IconFill fill) {
    const int filled = std::clamp(int(std::lround(progress * icon.height())), 0, icon.height());
    const int empty = icon.height() - filled;
    const int filledTop = fill == IconFill::FromTop ? 0 : empty;
    const int emptyTop = fill == IconFill::FromTop ? filled : 0;
    if (empty > 0) {
        QPixmap dark = icon;
        QPainter darkPainter(&dark);
        darkPainter.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        darkPainter.fillRect(dark.rect(), QColor(0, 0, 0, 170));
        darkPainter.end();
        painter.drawPixmap(topLeft + QPoint(0, emptyTop), dark, QRect(0, emptyTop, icon.width(), empty));
    }
    if (filled > 0) {
        painter.drawPixmap(topLeft + QPoint(0, filledTop), icon, QRect(0, filledTop, icon.width(), filled));
    }
}

QString ailmentText(const QString& name, double remaining) {
    const int percent = std::max(1, int(std::lround(remaining * 100.0)));
    return percent >= 100 ? name : name + QString(" (%1% left)").arg(percent);
}

QString ailmentText(const fssm::parse::SavedAilment& ailment) {
    const std::string_view name = fssm::parse::status_ailment_name(ailment.ailment);
    return ailmentText(QString::fromUtf8(name.data(), qsizetype(name.size())), ailment.remaining);
}

QString buildupText(const fssm::parse::AilmentBuildup& buildup) {
    const std::string_view name = fssm::parse::status_buildup_name(buildup.ailment);
    const int percent = std::clamp(int(std::lround(buildup.progress * 100.0)), 1, 99);
    return QString("%1 buildup %2%").arg(QString::fromUtf8(name.data(), qsizetype(name.size()))).arg(percent);
}

QString ailmentIconName(fssm::parse::StatusAilment ailment) {
    using fssm::parse::StatusAilment;
    switch (ailment) {
        case StatusAilment::Poison: return "poison";
        case StatusAilment::Bleed: return "bleed";
        case StatusAilment::Toxic: return "toxic";
        case StatusAilment::ScarletRot: return "scarlet_rot";
        case StatusAilment::Curse: return "curse";
        case StatusAilment::Frostbite: return "frost";
        case StatusAilment::DeathBlight: return "death_blight";
        case StatusAilment::Sleep: return "sleep";
        case StatusAilment::Madness: return "madness";
        case StatusAilment::Burn: return "burn";
        case StatusAilment::Terror: return "terror";
        case StatusAilment::Enfeebled: return "enfeebled";
        case StatusAilment::Unknown: break;
    }
    return {};
}

std::vector<AilmentIcon> ailmentIcons(const std::vector<fssm::parse::SavedAilment>& ailments,
                                      const std::vector<fssm::parse::AilmentBuildup>& buildups) {
    std::vector<AilmentIcon> icons;
    for (const auto& a : ailments) {
        icons.push_back({ailmentIconName(a.ailment), ailmentText(a), a.remaining, IconFill::FromBottom});
    }
    for (const auto& b : buildups) {
        icons.push_back({ailmentIconName(b.ailment), buildupText(b), b.progress, IconFill::FromTop});
    }
    return icons;
}

bool IconToolTips::showFor(QWidget* widget, QEvent* event) const {
    if (event->type() != QEvent::ToolTip) return false;
    const auto* help = static_cast<QHelpEvent*>(event);
    for (const Icon& icon : m_icons) {
        if (!icon.rect.contains(help->pos())) continue;
        QToolTip::showText(help->globalPos(), icon.text, widget, icon.rect);
        return true;
    }
    QToolTip::hideText();
    event->ignore();
    return true;
}
}
