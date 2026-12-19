#include "WorldProgress.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <vector>

#include "Painting.h"
#include "../../parse/DS2/Pickups.h"
#include "../../parse/DS2/WorldProgress.h"

namespace fssm::ui::ds2 {
namespace {
    // Same window and borders as the Player Status screen.
    constexpr int WINDOW_W = 880;
    constexpr int WINDOW_H = 543;
    constexpr int FRAME_LEFT = 44;
    constexpr int FRAME_TOP = 66;
    constexpr int FRAME_RIGHT = 44;
    constexpr int FRAME_BOTTOM = 44;
    // Frame, fonts and rows keep one size (the look at the default window size);
    // resizing only changes how much fits.
    constexpr double FIXED_SCALE = 0.66;

    const QColor PANEL_COLOR(10, 10, 10, 120);
    const QColor HEADER_TOP(70, 84, 96, 230);
    const QColor HEADER_BOTTOM(24, 30, 36, 230);
    const QColor LINE_COLOR(96, 86, 68);
    const QColor AREA_COLOR(206, 186, 140);
    const QColor HOVER_COLOR(240, 204, 116);

    enum class RowKind {
        Area,       // area name with its count
        Bonfire,
        Boss,
        Pickup,     // a pickup's first item, checked when picked up
        PickupItem, // another item of the pickup above
        Dropper,    // who drops the items above
    };

    struct Row {
        RowKind kind;
        QString text;
        QString value;
        bool done = false;
        QString tooltip;    // shown on hover
    };

    QString count(int done, int total) {
        return QString("%1 / %2").arg(done).arg(total);
    }

    QString text(std::string_view s) {
        return QString::fromUtf8(s.data(), int(s.size()));
    }

    // Rows grouped by area: `entries` is BONFIRES or BOSSES, `done` the matching flags.
    template <class Entries>
    std::vector<Row> groupedRows(const Entries& entries, const std::vector<bool>& done, RowKind kind) {
        using fssm::parse::ds2::AREAS;
        std::vector<Row> rows;
        for (size_t area = 0; area < AREAS.size(); ++area) {
            std::vector<Row> areaRows;
            int areaDone = 0;
            for (size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].area != area) continue;
                const bool isDone = i < done.size() && done[i];
                areaRows.push_back({kind, text(entries[i].name), "", isDone});
                areaDone += isDone;
            }
            if (areaRows.empty()) continue;
            rows.push_back({RowKind::Area, text(AREAS[area]), count(areaDone, int(areaRows.size()))});
            rows.insert(rows.end(), areaRows.begin(), areaRows.end());
        }
        return rows;
    }

    // Hover text of a pickup: where and how it is obtained.
    QString pickupTooltip(const fssm::parse::ds2::Pickup& pickup) {
        using fssm::parse::ds2::PickupSource;
        QString how = text(pickup.note);
        if (pickup.source == PickupSource::BossDrop) {
            how = QString("Dropped by %1 when killed").arg(text(pickup.dropper));
        } else if (how.isEmpty()) {
            how = pickup.source == PickupSource::Chest ? "In a chest" : "On a corpse or on the ground";
        }
        return text(fssm::parse::ds2::PICKUP_AREAS[pickup.area]) + "\n" + how;
    }

    // World pickups grouped by area. Each item is on its own row, only a pickup's first
    // with the mark; a drop has the dropper's name under its last item.
    std::vector<Row> pickupRows(const fssm::parse::ds2::DS2CharacterInfo& c) {
        using namespace fssm::parse::ds2;
        std::vector<Row> rows;
        size_t areaRow = 0;
        int done = 0;
        int total = 0;
        for (size_t i = 0; i < PICKUPS.size() && i < c.pickupsCollected.size(); ++i) {
            const Pickup& pickup = PICKUPS[i];
            if (i == 0 || pickup.area != PICKUPS[i - 1].area) {
                areaRow = rows.size();
                done = total = 0;
                rows.push_back({RowKind::Area, text(PICKUP_AREAS[pickup.area]), ""});
            }
            const bool collected = c.pickupsCollected[i];
            done += collected;
            rows[areaRow].value = count(done, ++total);
            const QString tooltip = pickupTooltip(pickup);
            const bool alternative = c.pickupsAlternative[i];
            const size_t first = alternative ? pickup.firstAltItem : pickup.firstItem;
            const size_t itemCount = alternative ? pickup.altItemCount : pickup.itemCount;
            for (size_t k = 0; k < itemCount; ++k) {
                const PickupItem& item = PICKUP_ITEMS[first + k];
                rows.push_back({k == 0 ? RowKind::Pickup : RowKind::PickupItem, text(item.name),
                                item.amount > 1 ? QString("x%1").arg(item.amount) : QString(), collected, tooltip});
            }
            if (!pickup.dropper.empty()) rows.push_back({RowKind::Dropper, text(pickup.dropper), "", collected, tooltip});
        }
        return rows;
    }

    // Small box, ticked when the pickup was picked up.
    void drawCheckMark(QPainter& painter, const QRectF& rect, bool checked) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(checked ? QColor(232, 200, 128) : QColor(110, 104, 96), 1.2));
        painter.setBrush(checked ? QBrush(QColor(110, 86, 44)) : QBrush(Qt::NoBrush));
        painter.drawRect(rect);
        if (checked) {
            painter.setPen(QPen(QColor(250, 232, 180), std::max(1.5, rect.width() / 6), Qt::SolidLine, Qt::RoundCap,
                                Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            const auto at = [&rect](double x, double y) {
                return QPointF(rect.left() + rect.width() * x, rect.top() + rect.height() * y);
            };
            painter.drawPolyline(QPolygonF({at(0.22, 0.52), at(0.42, 0.74), at(0.78, 0.28)}));
        }
        painter.restore();
    }

    // Flame over a small ash mound: bright when lit, a cold ember when not.
    void drawBonfireMark(QPainter& painter, const QRectF& rect, bool lit) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        const double w = rect.width();
        const double h = rect.height();
        const double cx = rect.center().x();
        const double base = rect.bottom() - h * 0.12;
        painter.setPen(Qt::NoPen);
        painter.setBrush(lit ? QColor(72, 58, 46) : QColor(60, 57, 54));
        painter.drawEllipse(QRectF(cx - w * 0.4, base - h * 0.08, w * 0.8, h * 0.18));
        QPainterPath flame;
        const double top = rect.top() + (lit ? h * 0.06 : h * 0.4);
        flame.moveTo(cx, top);
        flame.cubicTo(cx + w * 0.2, top + (base - top) * 0.35, cx + w * 0.36, base - h * 0.18, cx + w * 0.24, base);
        flame.lineTo(cx - w * 0.24, base);
        flame.cubicTo(cx - w * 0.36, base - h * 0.18, cx - w * 0.2, top + (base - top) * 0.35, cx, top);
        if (lit) {
            QRadialGradient gradient(QPointF(cx, base - h * 0.15), h * 0.7);
            gradient.setColorAt(0.0, QColor(255, 238, 170, 245));
            gradient.setColorAt(0.5, QColor(240, 136, 44, 230));
            gradient.setColorAt(1.0, QColor(160, 46, 18, 40));
            painter.setBrush(gradient);
        } else {
            painter.setBrush(QColor(92, 84, 76));
        }
        painter.drawPath(flame);
        painter.restore();
    }

    // Small diamond marking a boss: filled gold when defeated.
    void drawBossMark(QPainter& painter, const QRectF& rect, bool defeated) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c = rect.center();
        const double r = rect.width() / 2;
        const QPolygonF diamond({{c.x(), c.y() - r}, {c.x() + r, c.y()}, {c.x(), c.y() + r}, {c.x() - r, c.y()}});
        painter.setPen(QPen(defeated ? QColor(232, 200, 128) : QColor(110, 104, 96), std::max(1.0, r / 4)));
        painter.setBrush(defeated ? QBrush(QColor(196, 160, 88)) : QBrush(Qt::NoBrush));
        painter.drawPolygon(diamond);
        painter.restore();
    }

    void drawSectionHeader(QPainter& painter, const QRect& rect, const QString& title, const QString& value) {
        QLinearGradient bg(rect.topLeft(), rect.bottomLeft());
        bg.setColorAt(0.0, HEADER_TOP);
        bg.setColorAt(1.0, HEADER_BOTTOM);
        painter.setPen(QPen(LINE_COLOR, 1));
        painter.setBrush(bg);
        painter.drawRect(rect.adjusted(0, 0, -1, -1));
        const QRect inner = rect.adjusted(rect.height() / 3, 0, -rect.height() / 3, 0);
        drawOutlinedText(painter, inner, Qt::AlignLeft | Qt::AlignVCenter, title, TEXT_COLOR);
        drawOutlinedText(painter, inner, Qt::AlignRight | Qt::AlignVCenter, value, TEXT_COLOR);
    }
}

WorldProgressWidget::WorldProgressWidget(WorldPage page, QWidget* parent): QWidget(parent), m_page(page) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    for (auto& scroll : m_scrolls) scroll.setContentDrag(true);
    m_window = QPixmap(":/ds2_images/ui_window");
}

QSize WorldProgressWidget::sizeHint() const {
    return {WINDOW_W, WINDOW_H};
}

void WorldProgressWidget::setCharacter(const fssm::parse::ds2::DS2CharacterInfo* charInfo) {
    const bool sameCharacter = charInfo != nullptr && m_hasCharacter && m_char.index == charInfo->index;
    if (!sameCharacter) {
        for (auto& scroll : m_scrolls) scroll.reset();
        m_clickedTarget = m_clickedValue = m_markedTarget = -1;
    }
    m_hasCharacter = charInfo != nullptr;
    if (charInfo != nullptr) m_char = *charInfo;
    update();
}

void WorldProgressWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setClipRect(event->rect());
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRect r = rect();
    const double s = FIXED_SCALE;
    if (!m_window.isNull()) {
        drawNineSlice(painter, m_window, r, FRAME_LEFT, FRAME_TOP, FRAME_RIGHT, FRAME_BOTTOM, s);
    } else {
        painter.fillRect(r, QColor(32, 30, 28));
    }
    const QRect titleBar(r.left() + int(46 * s), r.top() + int(24 * s), r.width() - int(92 * s), int(36 * s));
    painter.setFont(serifFont(std::max(15, int(titleBar.height() * 0.68))));
    drawOutlinedText(painter, titleBar.adjusted(int(14 * s), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                     m_page == WorldPage::Bonfires  ? "Bonfires"
                     : m_page == WorldPage::Pickups ? "Pickups"
                                                    : "World Progress",
                     TEXT_COLOR);

    const QRect content = r.adjusted(int(FRAME_LEFT * s) + 4, int(FRAME_TOP * s) + 6,
                                     -(int(FRAME_RIGHT * s) + 4), -(int(FRAME_BOTTOM * s) + 2));
    for (auto& scroll : m_scrolls) scroll.clear();
    m_tooltips.clear();
    m_areaLinks.clear();
    if (!m_hasCharacter) {
        painter.setFont(serifFont(int(20 * s)));
        painter.setPen(DIM_TEXT_COLOR);
        painter.drawText(content, Qt::AlignCenter, "No character selected");
        return;
    }
    const bool noData = m_page == WorldPage::Pickups
                            ? m_char.pickupsCollected.empty()
                            : m_char.bonfiresLit.empty() && m_char.bossesDefeated.empty();
    if (noData) {
        painter.setFont(serifFont(int(20 * s)));
        painter.setPen(DIM_TEXT_COLOR);
        painter.drawText(content, Qt::AlignCenter, "No world data in this save");
        return;
    }

    if (m_page == WorldPage::Pickups) {
        paintPickups(painter, content);
        return;
    }

    using fssm::parse::ds2::BONFIRES;
    using fssm::parse::ds2::BOSSES;
    const auto countTrue = [](const std::vector<bool>& v) { return int(std::count(v.begin(), v.end(), true)); };

    const int headerH = int(34 * s);
    const int gap = std::max(4, headerH / 4);
    const int lineH = std::max(14, int(headerH * 0.82));
    const int areaH = lineH + gap;
    const auto listHeight = [&](const std::vector<Row>& rows) {
        int h = 0;
        for (const Row& row : rows) h += row.kind == RowKind::Area ? areaH : lineH;
        return h;
    };

    // A framed panel with its header; its lists (one, or a long one split side by side)
    // scroll together. Without lists it shows message instead.
    struct Panel {
        QRect rect;
        QString title;
        QString total;
        std::vector<std::vector<Row>> lists;
        QString message;
    };
    std::vector<Panel> panels;
    if (m_page == WorldPage::Bonfires) {
        const std::vector<Row> rows = groupedRows(BONFIRES, m_char.bonfiresLit, RowKind::Bonfire);
        Panel panel {content, "Bonfires Lit", count(countTrue(m_char.bonfiresLit), int(BONFIRES.size())), {rows}};
        if (content.width() >= int(720 * s)) {
            // Split at the area start closest to the middle.
            const int half = listHeight(rows) / 2;
            size_t split = 0;
            int best = INT_MAX;
            int y = 0;
            for (size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].kind == RowKind::Area && i > 0 && std::abs(y - half) < best) {
                    best = std::abs(y - half);
                    split = i;
                }
                y += rows[i].kind == RowKind::Area ? areaH : lineH;
            }
            if (split > 0) {
                panel.lists = {std::vector<Row>(rows.begin(), rows.begin() + split),
                               std::vector<Row>(rows.begin() + split, rows.end())};
            }
        }
        panels.push_back(panel);
    } else {
        const int colW = (content.width() - gap) / 2;
        panels.push_back({QRect(content.left(), content.top(), colW, content.height()), "Bosses Defeated",
                          count(countTrue(m_char.bossesDefeated), int(BOSSES.size())),
                          {groupedRows(BOSSES, m_char.bossesDefeated, RowKind::Boss)}});
        panels.push_back({QRect(content.right() - colW + 1, content.top(), colW, content.height()), "NPCs", "", {},
                          "No NPC data is available for Dark Souls II"});
    }

    for (int c = 0; c < int(panels.size()); ++c) {
        const Panel& panelInfo = panels[c];
        const QRect col = panelInfo.rect;
        painter.setPen(QPen(LINE_COLOR, 1));
        painter.setBrush(PANEL_COLOR);
        painter.drawRect(col.adjusted(0, 0, -1, -1));
        painter.setFont(serifFont(std::max(11, int(headerH * 0.62))));
        drawSectionHeader(painter, QRect(col.left(), col.top(), col.width(), headerH), panelInfo.title, panelInfo.total);

        const QRect list = col.adjusted(gap, headerH + gap / 2, -gap, -gap / 2);
        if (panelInfo.lists.empty()) {
            painter.setFont(serifFont(std::max(10, int(lineH * 0.62))));
            drawOutlinedText(painter, list, Qt::AlignCenter | Qt::TextWordWrap, panelInfo.message, DIM_TEXT_COLOR);
            continue;
        }
        PaintedScroll& scroll = m_scrolls[c];
        int contentH = 0;
        for (const auto& rows : panelInfo.lists) contentH = std::max(contentH, listHeight(rows));
        const int barW = std::max(3, gap / 2);
        scroll.setGeometry(list, QRect(list.right() - barW + 1, list.top(), barW, list.height()), contentH);
        scroll.setStep(3 * lineH);

        painter.save();
        painter.setClipRect(list, Qt::IntersectClip);
        const int iconSize = int(lineH * 0.72);
        const int scrollBarW = scroll.scrollable() ? barW + gap / 2 : 0;
        const int lists = int(panelInfo.lists.size());
        const int listGap = 3 * gap;
        const int listW = (list.width() - scrollBarW - listGap * (lists - 1)) / lists;
        for (int l = 0; l < lists; ++l) {
            int y = list.top() - scroll.value();
            for (const Row& row : panelInfo.lists[l]) {
                const int h = row.kind == RowKind::Area ? areaH : lineH;
                const QRect full(list.left() + l * (listW + listGap), y, listW, h);
                y += h;
                if (full.bottom() < list.top() || full.top() > list.bottom()) continue;
                if (row.kind == RowKind::Area) {
                    const QRect line(full.left(), full.bottom() - lineH + 1, full.width(), lineH);
                    painter.setFont(serifFont(std::max(10, int(lineH * 0.66))));
                    const QFontMetrics fm(painter.font());
                    const int valueW = fm.horizontalAdvance(row.value) + gap;
                    drawOutlinedText(painter, line.adjusted(2, 0, -valueW, 0), Qt::AlignLeft | Qt::AlignVCenter,
                                     row.text, AREA_COLOR);
                    drawOutlinedText(painter, line.adjusted(0, 0, -2, 0), Qt::AlignRight | Qt::AlignVCenter, row.value,
                                     AREA_COLOR);
                    painter.setPen(QPen(LINE_COLOR, 1));
                    painter.drawLine(line.left(), line.bottom(), line.right(), line.bottom());
                    continue;
                }
                const QRectF icon(full.left() + gap, full.center().y() - iconSize / 2.0, iconSize, iconSize);
                if (row.kind == RowKind::Bonfire) {
                    drawBonfireMark(painter, icon, row.done);
                } else {
                    drawBossMark(painter, icon.adjusted(iconSize * 0.2, iconSize * 0.2, -iconSize * 0.2, -iconSize * 0.2),
                                 row.done);
                }
                painter.setFont(serifFont(std::max(10, int(lineH * 0.62))));
                const int textLeft = int(icon.right()) + gap;
                drawOutlinedText(painter, QRect(textLeft, full.top(), full.right() - textLeft, full.height()),
                                 Qt::AlignLeft | Qt::AlignVCenter, row.text, row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
            }
        }
        painter.restore();

        scroll.paint(painter, QColor(0, 0, 0, 120), QColor(150, 134, 100));
    }
}

void WorldProgressWidget::paintPickups(QPainter& painter, const QRect& content) {
    // Same sizes as the lists of the other pages.
    const int headerH = int(34 * FIXED_SCALE);
    const int gap = std::max(4, headerH / 4);
    const int lineH = std::max(14, int(headerH * 0.82));
    const int areaH = lineH + gap;
    const int barW = std::max(3, gap / 2);
    const QFont textFont = serifFont(std::max(10, int(lineH * 0.62)));
    const QFont detailFont = serifFont(std::max(10, int(lineH * 0.55)));
    const QColor trackColor(0, 0, 0, 120);
    const QColor thumbColor(150, 134, 100);

    const std::vector<Row> rows = pickupRows(m_char);
    const auto rowHeight = [&](const Row& row) { return row.kind == RowKind::Area ? areaH : lineH; };
    struct Link {
        QString name;
        QString value;
        int target;
    };
    std::vector<Link> links;
    int contentH = 0;
    for (const Row& row : rows) {
        if (row.kind == RowKind::Area) links.push_back({row.text, row.value, contentH});
        contentH += rowHeight(row);
    }

    // The index, without a frame, is only as wide as its entries; the list takes the rest.
    const QFontMetrics detailFm(detailFont);
    int indexW = 0;
    for (const Link& link : links) {
        indexW = std::max(indexW, detailFm.horizontalAdvance(link.name) + 3 * gap + detailFm.horizontalAdvance(link.value));
    }
    indexW += 2 * gap + barW;
    const QRect indexRect(content.left(), content.top(), indexW, content.height());
    const QRect panel(indexRect.right() + 1 + 2 * gap, content.top(), content.width() - indexW - 2 * gap, content.height());

    PaintedScroll& indexScroll = m_scrolls[0];
    PaintedScroll& scroll = m_scrolls[1];
    const QRect list = panel.adjusted(gap, headerH + gap / 2, -gap, -gap / 2);
    scroll.setGeometry(list, QRect(list.right() - barW + 1, list.top(), barW, list.height()), contentH);
    scroll.setStep(3 * lineH);

    painter.setPen(QPen(LINE_COLOR, 1));
    painter.setBrush(PANEL_COLOR);
    painter.drawRect(panel.adjusted(0, 0, -1, -1));
    painter.setFont(serifFont(std::max(11, int(headerH * 0.62))));
    const auto& collected = m_char.pickupsCollected;
    drawSectionHeader(painter, QRect(panel.left(), panel.top(), panel.width(), headerH), "Picked up",
                      count(int(std::count(collected.begin(), collected.end(), true)), int(collected.size())));

    painter.save();
    painter.setClipRect(list, Qt::IntersectClip);
    const int iconSize = int(lineH * 0.72);
    const int rowW = list.width() - (scroll.scrollable() ? barW + gap : 0);
    const int textLeft = list.left() + 2 * gap + iconSize;
    int y = list.top() - scroll.value();
    for (const Row& row : rows) {
        const QRect full(list.left(), y, rowW, rowHeight(row));
        y += full.height();
        if (full.bottom() < list.top() || full.top() > list.bottom()) continue;
        if (row.kind == RowKind::Area) {
            const QRect line(full.left(), full.bottom() - lineH + 1, full.width(), lineH);
            painter.setFont(serifFont(std::max(10, int(lineH * 0.66))));
            const int valueW = QFontMetrics(painter.font()).horizontalAdvance(row.value) + gap;
            drawOutlinedText(painter, line.adjusted(2, 0, -valueW, 0), Qt::AlignLeft | Qt::AlignVCenter, row.text,
                             AREA_COLOR);
            drawOutlinedText(painter, line.adjusted(0, 0, -2, 0), Qt::AlignRight | Qt::AlignVCenter, row.value,
                             AREA_COLOR);
            painter.setPen(QPen(LINE_COLOR, 1));
            painter.drawLine(line.left(), line.bottom(), line.right(), line.bottom());
            continue;
        }
        m_tooltips.push_back({full.intersected(list), row.tooltip});
        if (row.kind == RowKind::Pickup) {
            const double box = iconSize * 0.7;
            drawCheckMark(painter, QRectF(full.left() + gap + (iconSize - box) / 2, full.center().y() - box / 2, box, box),
                          row.done);
        }
        painter.setFont(row.kind == RowKind::Dropper ? detailFont : textFont);
        const int valueW = row.value.isEmpty() ? 0 : QFontMetrics(painter.font()).horizontalAdvance(row.value) + gap;
        const QColor color = row.done && row.kind != RowKind::Dropper ? TEXT_COLOR : DIM_TEXT_COLOR;
        drawOutlinedText(painter, QRect(textLeft, full.top(), full.right() - textLeft - valueW, full.height()),
                         Qt::AlignLeft | Qt::AlignVCenter, row.text, color);
        if (valueW > 0) {
            drawOutlinedText(painter, full.adjusted(0, 0, -2, 0), Qt::AlignRight | Qt::AlignVCenter, row.value, color);
        }
    }
    painter.restore();
    scroll.paint(painter, trackColor, thumbColor);

    // The marked area is the last one starting at or above the top of the list, or the
    // one just clicked while the list stays put.
    size_t current = 0;
    for (size_t i = 0; i < links.size(); ++i) {
        if (links[i].target <= scroll.value() + gap) current = i;
    }
    if (scroll.value() == m_clickedValue) {
        for (size_t i = 0; i < links.size(); ++i) {
            if (links[i].target == m_clickedTarget) current = i;
        }
    }
    painter.setFont(serifFont(std::max(11, int(headerH * 0.62))));
    drawOutlinedText(painter, QRect(indexRect.left(), indexRect.top(), indexRect.width(), headerH),
                     Qt::AlignLeft | Qt::AlignVCenter, "Areas", TEXT_COLOR);
    const QRect index = indexRect.adjusted(0, headerH + gap / 2, 0, -gap / 2);
    const int linkH = std::max(detailFm.height() + 2, int(lineH * 0.8));
    indexScroll.setGeometry(index, QRect(index.right() - barW + 1, index.top(), barW, index.height()),
                            int(links.size()) * linkH);
    indexScroll.setStep(3 * linkH);
    if (!links.empty() && links[current].target != m_markedTarget) {
        m_markedTarget = links[current].target;
        const int top = int(current) * linkH;
        if (top < indexScroll.value()) {
            indexScroll.setValue(top);
        } else if (top + linkH > indexScroll.value() + index.height()) {
            indexScroll.setValue(top + linkH - index.height());
        }
    }
    painter.save();
    painter.setClipRect(index, Qt::IntersectClip);
    painter.setFont(detailFont);
    for (size_t i = 0; i < links.size(); ++i) {
        const QRect row(index.left(), index.top() - indexScroll.value() + int(i) * linkH, index.width() - barW - gap, linkH);
        if (row.bottom() < index.top() || row.top() > index.bottom()) continue;
        m_areaLinks.push_back({row.intersected(index), links[i].target});
        const QColor color = links[i].target == m_hoverTarget ? HOVER_COLOR : i == current ? TEXT_COLOR : DIM_TEXT_COLOR;
        drawOutlinedText(painter, row, Qt::AlignLeft | Qt::AlignVCenter, links[i].name, color);
        drawOutlinedText(painter, row, Qt::AlignRight | Qt::AlignVCenter, links[i].value, color);
    }
    painter.restore();
    indexScroll.paint(painter, trackColor, thumbColor);
}

int WorldProgressWidget::areaLinkAt(const QPoint& pos) const {
    for (const auto& [area, target] : m_areaLinks) {
        if (area.contains(pos)) return target;
    }
    return -1;
}

bool WorldProgressWidget::event(QEvent* event) {
    if (event->type() == QEvent::ToolTip) {
        const auto* help = static_cast<QHelpEvent*>(event);
        for (const auto& [area, tooltip] : m_tooltips) {
            if (area.contains(help->pos())) {
                QToolTip::showText(help->globalPos(), tooltip, this, area);
                return true;
            }
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    return QWidget::event(event);
}

void WorldProgressWidget::wheelEvent(QWheelEvent* event) {
    const int column = m_page == WorldPage::Bonfires || event->position().toPoint().x() < m_scrolls[1].viewport().left() ? 0 : 1;
    m_scrolls[column].wheel(event, true);
}

void WorldProgressWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const int target = areaLinkAt(event->position().toPoint());
        if (target >= 0) {
            m_scrolls[1].setValue(target);
            m_clickedTarget = target;
            m_clickedValue = m_scrolls[1].value();
            update();
            return;
        }
    }
    for (auto& scroll : m_scrolls) {
        if (scroll.mousePress(event)) return;
    }
    QWidget::mousePressEvent(event);
}

void WorldProgressWidget::mouseMoveEvent(QMouseEvent* event) {
    bool used = false;
    for (auto& scroll : m_scrolls) used = scroll.mouseMove(event) || used;
    if (used) return;
    if (m_page == WorldPage::Pickups && event->buttons() == Qt::NoButton) {
        const int hover = areaLinkAt(event->position().toPoint());
        if (hover >= 0) {
            setCursor(Qt::PointingHandCursor);
        } else {
            unsetCursor();
        }
        if (hover != m_hoverTarget) {
            m_hoverTarget = hover;
            update();
        }
    }
    QWidget::mouseMoveEvent(event);
}

void WorldProgressWidget::mouseReleaseEvent(QMouseEvent* event) {
    bool used = false;
    for (auto& scroll : m_scrolls) used = scroll.mouseRelease(event) || used;
    if (!used) QWidget::mouseReleaseEvent(event);
}

void WorldProgressWidget::leaveEvent(QEvent* event) {
    for (auto& scroll : m_scrolls) scroll.leave();
    if (m_hoverTarget >= 0) {
        m_hoverTarget = -1;
        update();
    }
    QWidget::leaveEvent(event);
}
}
