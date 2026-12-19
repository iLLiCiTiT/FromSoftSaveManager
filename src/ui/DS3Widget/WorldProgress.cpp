#include "WorldProgress.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QStringList>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "Painting.h"
#include "../../parse/DS3/WorldProgress.h"

namespace fssm::ui::ds3 {
namespace {
    // Frame, fonts and rows keep one size (the look at the default window size);
    // resizing only changes how much fits.
    constexpr double FIXED_SCALE = 0.72;
    const QColor AREA_COLOR(214, 190, 136);
    const QColor HOSTILE_COLOR(206, 92, 72);

    enum class RowKind {
        Heading,    // "Bonfires 65/ 78"
        Area,       // travel menu area with its lit count
        Bonfire,
        Boss,
        Npc,
        Step,       // an NPC's progress step, checked when done
        Pickup,     // a pickup's first item, checked when picked up
        PickupItem, // another item of the pickup above
        AreaLink,   // entry of the pickups' area index; done marks the area in view
    };

    using fssm::parse::ds3::NpcState;

    struct Row {
        RowKind kind;
        QString text;
        QString value;
        bool done = false;
        NpcState npc = NpcState::Unknown;
        QString detail;     // second, smaller line: an NPC's questline stage
        QString detailValue;    // right aligned on the detail line: done steps of the NPC
        bool lastStep = false;  // last step of its NPC, followed by a small gap
        QString tooltip;    // shown on hover
        int target = 0;     // AreaLink: where its area starts in the pickups list
    };

    QString count(int done, int total) {
        return QString("%1/ %2").arg(done).arg(total);
    }

    std::vector<Row> bonfireRows(const fssm::parse::ds3::DS3CharacterInfo& c) {
        using fssm::parse::ds3::AREAS;
        using fssm::parse::ds3::BONFIRES;
        const auto isLit = [&c](size_t i) { return i < c.bonfiresLit.size() && c.bonfiresLit[i]; };
        int total = 0;
        for (size_t i = 0; i < BONFIRES.size(); ++i) total += isLit(i);
        std::vector<Row> rows = {{RowKind::Heading, "Bonfires", count(total, int(BONFIRES.size()))}};
        for (size_t area = 0; area < AREAS.size(); ++area) {
            std::vector<Row> entries;
            int lit = 0;
            for (size_t i = 0; i < BONFIRES.size(); ++i) {
                if (BONFIRES[i].area != area) continue;
                const auto& name = BONFIRES[i].name;
                entries.push_back({RowKind::Bonfire, QString::fromUtf8(name.data(), int(name.size())), "", isLit(i)});
                lit += isLit(i);
            }
            if (entries.empty()) continue;
            rows.push_back({RowKind::Area, QString::fromUtf8(AREAS[area].data(), int(AREAS[area].size())),
                            count(lit, int(entries.size()))});
            rows.insert(rows.end(), entries.begin(), entries.end());
        }
        return rows;
    }

    std::vector<Row> bossRows(const fssm::parse::ds3::DS3CharacterInfo& c) {
        using fssm::parse::ds3::BOSSES;
        std::vector<Row> rows;
        int defeated = 0;
        for (size_t i = 0; i < BOSSES.size(); ++i) {
            const bool done = i < c.bossesDefeated.size() && c.bossesDefeated[i];
            const auto& name = BOSSES[i].name;
            rows.push_back({RowKind::Boss, QString::fromUtf8(name.data(), int(name.size())), "", done});
            defeated += done;
        }
        rows.insert(rows.begin(), Row{RowKind::Heading, "Bosses", count(defeated, int(BOSSES.size()))});
        return rows;
    }

    // NPCs by their status flags; the state is shown right aligned (nothing while the
    // NPC's map hasn't loaded yet), the questline stage below the name and the NPC's
    // progress steps under that as a checklist.
    std::vector<Row> npcRows(const fssm::parse::ds3::DS3CharacterInfo& c) {
        using fssm::parse::ds3::NPCS;
        using fssm::parse::ds3::NPC_STEPS;
        std::vector<Row> rows = {{RowKind::Heading, "NPCs", ""}};
        for (size_t i = 0; i < NPCS.size(); ++i) {
            const NpcState state = i < c.npcStates.size() ? c.npcStates[i] : NpcState::Unknown;
            QString value;
            switch (state) {
                case NpcState::Friendly: value = "Alive"; break;
                case NpcState::Hostile: value = "Hostile"; break;
                case NpcState::Dead: value = "Dead"; break;
                case NpcState::Unknown: break;
            }
            const auto& name = NPCS[i].name;
            const std::string_view stage = i < c.npcStages.size() ? c.npcStages[i] : std::string_view();
            rows.push_back({RowKind::Npc, QString::fromUtf8(name.data(), int(name.size())), value,
                            state == NpcState::Friendly || state == NpcState::Hostile, state,
                            QString::fromUtf8(stage.data(), int(stage.size()))});
            const size_t npcRow = rows.size() - 1;
            int done = 0;
            int total = 0;
            for (size_t s = 0; s < NPC_STEPS.size(); ++s) {
                if (NPC_STEPS[s].statusFlag != NPCS[i].statusFlag) continue;
                const bool isDone = s < c.npcStepsDone.size() && c.npcStepsDone[s];
                const auto& text = NPC_STEPS[s].text;
                rows.push_back({RowKind::Step, QString::fromUtf8(text.data(), int(text.size())), "", isDone});
                done += isDone;
                ++total;
            }
            if (total > 0) {
                rows.back().lastStep = true;
                rows[npcRow].detailValue = count(done, total);
                if (rows[npcRow].detail.isEmpty()) rows[npcRow].detail = " ";
            }
        }
        return rows;
    }

    QString fromView(std::string_view text) {
        return QString::fromUtf8(text.data(), int(text.size()));
    }

    bool isDrop(const fssm::parse::ds3::Pickup& pickup) {
        using fssm::parse::ds3::PickupSource;
        return pickup.source == PickupSource::BossDrop || pickup.source == PickupSource::EnemyDrop
            || pickup.source == PickupSource::NpcDrop;
    }

    // Hover text of a pickup: where and how it is obtained.
    QString pickupTooltip(const fssm::parse::ds3::Pickup& pickup) {
        using fssm::parse::ds3::PICKUP_AREAS;
        using fssm::parse::ds3::PickupSource;
        const QString dropper = pickup.dropper.empty() ? QString("an unknown enemy") : fromView(pickup.dropper);
        QStringList lines;
        // The NPCs' pickups have no area of their own.
        if (pickup.area < PICKUP_AREAS.size() && pickup.source != PickupSource::NpcDrop
            && pickup.source != PickupSource::NpcGiftOrDrop) {
            lines.append(fromView(PICKUP_AREAS[pickup.area]));
        }
        switch (pickup.source) {
            case PickupSource::Corpse: lines.append("On a corpse"); break;
            case PickupSource::Chest: lines.append("In a chest"); break;
            case PickupSource::HangingCorpse: lines.append("On a hanging corpse, hit it to make it fall"); break;
            case PickupSource::Ground: lines.append("Lying in the open"); break;
            case PickupSource::Event:
                lines.append(pickup.note.empty() ? QString("Appears later (unknown when)") : fromView(pickup.note));
                break;
            case PickupSource::BossDrop:
            case PickupSource::EnemyDrop:
            case PickupSource::NpcDrop:
                lines.append(QString("Dropped by %1 when killed").arg(dropper));
                break;
            case PickupSource::NpcGiftOrDrop:
                lines.append(QString("Given by %1, or dropped when killed").arg(dropper));
                break;
        }
        return lines.join("\n");
    }

    // World pickups grouped by area. The pickups one kill drops (one after another) count
    // as one. Each item is on its own row, only the first with the mark, which is set once
    // every item was picked up; a drop has the dropper's name under its last item.
    std::vector<Row> pickupRows(const fssm::parse::ds3::DS3CharacterInfo& c) {
        using fssm::parse::ds3::PICKUPS;
        using fssm::parse::ds3::PICKUP_AREAS;
        using fssm::parse::ds3::PICKUP_ITEMS;
        const auto isDone = [&c](size_t i) { return i < c.pickupsCollected.size() && c.pickupsCollected[i]; };
        std::vector<Row> rows = {{RowKind::Heading, "Pickups", ""}};
        int totalDone = 0;
        int total = 0;
        // PICKUPS is in area order.
        size_t i = 0;
        for (size_t area = 0; area < PICKUP_AREAS.size(); ++area) {
            std::vector<Row> entries;
            int done = 0;
            int pickupCount = 0;
            while (i < PICKUPS.size() && PICKUPS[i].area == area) {
                const auto& first = PICKUPS[i];
                // The pickup and, for a drop, the ones the same kill drops after it.
                size_t end = i + 1;
                if (isDrop(first)) {
                    while (end < PICKUPS.size() && PICKUPS[end].area == area && PICKUPS[end].source == first.source
                           && PICKUPS[end].dropperId == first.dropperId) {
                        ++end;
                    }
                }
                bool groupDone = true;
                for (size_t g = i; g < end; ++g) groupDone = groupDone && isDone(g);
                const QString tooltip = pickupTooltip(first);
                const size_t firstRow = entries.size();
                for (size_t g = i; g < end; ++g) {
                    for (size_t item = 0; item < PICKUPS[g].itemCount; ++item) {
                        const auto& entry = PICKUP_ITEMS[PICKUPS[g].firstItem + item];
                        const QString value = entry.amount > 1 ? QString("x%1").arg(entry.amount) : QString();
                        const bool isFirst = entries.size() == firstRow;
                        Row row{isFirst ? RowKind::Pickup : RowKind::PickupItem, fromView(entry.name), value, groupDone};
                        row.tooltip = tooltip;
                        entries.push_back(row);
                    }
                }
                if (!first.dropper.empty()) entries.back().detail = fromView(first.dropper);
                done += groupDone;
                ++pickupCount;
                i = end;
            }
            if (entries.empty()) continue;
            totalDone += done;
            total += pickupCount;
            rows.push_back({RowKind::Area, fromView(PICKUP_AREAS[area]), count(done, pickupCount)});
            rows.insert(rows.end(), entries.begin(), entries.end());
        }
        rows.front().value = count(totalDone, total);
        return rows;
    }

    // Small circle marking an NPC: filled while alive (red when hostile), crossed out when dead.
    void drawNpcMark(QPainter& painter, const QRectF& rect, NpcState state) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        const double w = std::max(1.0, rect.width() / 8);
        const QColor edge = state == NpcState::Hostile ? HOSTILE_COLOR
            : state == NpcState::Friendly ? GOLD_COLOR : QColor(110, 104, 96);
        painter.setPen(QPen(edge, w));
        painter.setBrush(state == NpcState::Friendly ? QBrush(QColor(200, 166, 92))
                         : state == NpcState::Hostile ? QBrush(HOSTILE_COLOR.darker(130)) : QBrush(Qt::NoBrush));
        painter.drawEllipse(rect);
        if (state == NpcState::Dead) {
            const QRectF x = rect.adjusted(rect.width() * 0.25, rect.height() * 0.25, -rect.width() * 0.25, -rect.height() * 0.25);
            painter.drawLine(x.topLeft(), x.bottomRight());
            painter.drawLine(x.topRight(), x.bottomLeft());
        }
        painter.restore();
    }

    // Small square box of a progress step, with a gold tick when done.
    void drawStepMark(QPainter& painter, const QRectF& rect, bool done) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        const double w = std::max(1.0, rect.width() / 9);
        painter.setPen(QPen(done ? GOLD_COLOR : QColor(110, 104, 96), w));
        painter.setBrush(QColor(0, 0, 0, 90));
        painter.drawRect(rect);
        if (done) {
            QPen tick(QColor(232, 200, 120), w * 1.8);
            tick.setCapStyle(Qt::RoundCap);
            tick.setJoinStyle(Qt::RoundJoin);
            painter.setPen(tick);
            const QPolygonF mark({{rect.left() + rect.width() * 0.2, rect.top() + rect.height() * 0.52},
                                  {rect.left() + rect.width() * 0.42, rect.top() + rect.height() * 0.75},
                                  {rect.left() + rect.width() * 0.82, rect.top() + rect.height() * 0.24}});
            painter.drawPolyline(mark);
        }
        painter.restore();
    }

    // Small diamond marking a boss: filled gold when defeated.
    void drawBossMark(QPainter& painter, const QRectF& rect, bool defeated) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c = rect.center();
        const double r = rect.width() / 2;
        const QPolygonF diamond({{c.x(), c.y() - r}, {c.x() + r, c.y()}, {c.x(), c.y() + r}, {c.x() - r, c.y()}});
        painter.setPen(QPen(defeated ? GOLD_COLOR : QColor(110, 104, 96), std::max(1.0, r / 4)));
        painter.setBrush(defeated ? QBrush(QColor(200, 166, 92)) : QBrush(Qt::NoBrush));
        painter.drawPolygon(diamond);
        painter.restore();
    }
}

WorldProgressWidget::WorldProgressWidget(WorldPage page, QWidget* parent): QWidget(parent), m_page(page) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    m_scroll.setContentDrag(true);
    m_npcScroll.setContentDrag(true);
}

void WorldProgressWidget::setCharacter(const fssm::parse::ds3::DS3CharacterInfo* charInfo) {
    const bool sameCharacter = charInfo != nullptr && m_character.has_value() && m_character->index == charInfo->index;
    if (!sameCharacter) {
        m_scroll.reset();
        m_npcScroll.reset();
        m_clickedTarget = -1;
        m_clickedValue = -1;
        m_markedTarget = -1;
    }
    if (charInfo != nullptr) {
        m_character = *charInfo;
    } else {
        m_character.reset();
    }
    update();
}

void WorldProgressWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setClipRect(event->rect());
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const double s = FIXED_SCALE;
    const auto px = [s](double v) { return int(std::round(v * s)); };

    m_tooltips.clear();
    m_areaLinks.clear();

    const QRect panel = rect();
    // Same translucent panel as the Character Info tab.
    drawMenuPanel(painter, panel, ":/ds3_images/panel_status");
    const QRect inner = panel.adjusted(px(18), px(8), -px(18), -px(12));
    if (!m_character.has_value()) {
        m_scroll.clear();
        m_npcScroll.clear();
        painter.setFont(serifFont(px(20)));
        drawShadowText(painter, panel, Qt::AlignCenter, "No character selected", DIM_TEXT_COLOR);
        return;
    }
    const auto& c = *m_character;
    const QRect body = inner.adjusted(0, px(6), 0, 0);
    const int headingH = px(32);
    const int areaH = px(28);
    const int areaGap = px(8);
    const int lineH = px(25);
    const int detailH = px(17);
    const int stepH = px(21);
    const int stepGap = px(8);
    const int itemH = px(23);
    const int linkH = px(20);
    const int iconSize = px(20);
    const int scrollBarW = px(10);

    const auto rowHeight = [&](const Row& row, bool first) {
        switch (row.kind) {
            case RowKind::Heading: return (first ? 0 : px(16)) + headingH;
            case RowKind::Area: return areaGap + areaH;
            case RowKind::Step: return row.lastStep ? stepH + stepGap : stepH;
            case RowKind::PickupItem: return row.detail.isEmpty() ? itemH : itemH + detailH;
            case RowKind::AreaLink: return linkH;
            default: return row.detail.isEmpty() ? lineH : lineH + detailH;
        }
    };
    const auto columnHeight = [&](const std::vector<Row>& rows) {
        int h = 0;
        for (size_t i = 0; i < rows.size(); ++i) h += rowHeight(rows[i], i == 0);
        return h;
    };

    // Draws rows into area, the first row at top (already scrolled), clipped to clip.
    const auto drawColumn = [&](const std::vector<Row>& rows, const QRect& area, int top, const QRect& clip) {
        painter.save();
        painter.setClipRect(clip.adjusted(0, 0, 0, 1), Qt::IntersectClip);
        const int x = area.left();
        const int columnWidth = area.width();
        int y = top;
        for (size_t i = 0; i < rows.size(); ++i) {
            const Row& row = rows[i];
            const int h = rowHeight(row, i == 0);
            const QRect full(x, y, columnWidth, h);
            y += h;
            if (full.bottom() < clip.top() || full.top() > clip.bottom()) continue;
            if (!row.tooltip.isEmpty()) m_tooltips.push_back({full.intersected(clip), row.tooltip});
            switch (row.kind) {
                case RowKind::Heading: {
                    const QRect line(x, full.bottom() - headingH + 1, columnWidth, headingH);
                    painter.setFont(serifFont(px(20)));
                    drawShadowText(painter, line.adjusted(px(4), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, row.text);
                    drawShadowText(painter, line.adjusted(0, 0, -px(4), 0), Qt::AlignRight | Qt::AlignVCenter, row.value);
                    drawGoldRule(painter, line.left(), line.right(), line.bottom(), 220);
                    break;
                }
                case RowKind::Area: {
                    const QRect line(x, full.bottom() - areaH + 1, columnWidth, areaH);
                    painter.setFont(serifFont(px(17)));
                    const QFontMetrics fm(painter.font());
                    const int valueW = fm.horizontalAdvance(row.value) + px(10);
                    drawShadowText(painter, line.adjusted(px(4), 0, -valueW, 0), Qt::AlignLeft | Qt::AlignVCenter,
                                   row.text, AREA_COLOR);
                    drawShadowText(painter, line.adjusted(0, 0, -px(4), 0), Qt::AlignRight | Qt::AlignVCenter,
                                   row.value, AREA_COLOR);
                    drawGoldRule(painter, line.left(), line.right(), line.bottom() - 1, 140);
                    break;
                }
                case RowKind::AreaLink: {
                    // The area in view is brighter, the entry under the pointer gold.
                    m_areaLinks.push_back({full.intersected(clip), row.target});
                    painter.setFont(serifFont(px(14)));
                    const QFontMetrics fm(painter.font());
                    const int valueW = fm.horizontalAdvance(row.value) + px(10);
                    const QColor color = row.target == m_hoverTarget ? QColor(232, 200, 120)
                        : row.done ? TEXT_COLOR : DIM_TEXT_COLOR;
                    drawShadowText(painter, full.adjusted(px(4), 0, -valueW, 0), Qt::AlignLeft | Qt::AlignVCenter,
                                   row.text, color);
                    drawShadowText(painter, full.adjusted(0, 0, -px(4), 0), Qt::AlignRight | Qt::AlignVCenter,
                                   row.value, color);
                    break;
                }
                case RowKind::Bonfire:
                case RowKind::Boss:
                case RowKind::Npc:
                case RowKind::Pickup:
                case RowKind::PickupItem: {
                    const QRect line(full.left(), full.top(), full.width(),
                                     row.kind == RowKind::PickupItem ? itemH : lineH);
                    const QRectF icon(x + px(10), line.center().y() - iconSize / 2.0, iconSize, iconSize);
                    const QRectF smallIcon = icon.adjusted(iconSize * 0.2, iconSize * 0.2, -iconSize * 0.2, -iconSize * 0.2);
                    if (row.kind == RowKind::Bonfire) {
                        drawBonfire(painter, icon, row.done);
                    } else if (row.kind == RowKind::Boss) {
                        drawBossMark(painter, smallIcon, row.done);
                    } else if (row.kind == RowKind::Pickup) {
                        drawStepMark(painter, smallIcon, row.done);
                    } else if (row.kind == RowKind::Npc) {
                        drawNpcMark(painter, smallIcon, row.npc);
                    }
                    painter.setFont(serifFont(px(17)));
                    const int textLeft = int(icon.right()) + px(10);
                    int textRight = line.right();
                    if (!row.value.isEmpty()) {
                        const QFontMetrics fm(painter.font());
                        const QColor valueColor = row.npc == NpcState::Hostile ? HOSTILE_COLOR : DIM_TEXT_COLOR;
                        drawShadowText(painter, QRect(textLeft, line.top(), line.right() - textLeft - px(4), line.height()),
                                       Qt::AlignRight | Qt::AlignVCenter, row.value, valueColor);
                        textRight -= fm.horizontalAdvance(row.value) + px(14);
                    }
                    drawShadowText(painter, QRect(textLeft, line.top(), textRight - textLeft, line.height()),
                                   Qt::AlignLeft | Qt::AlignVCenter, row.text, row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
                    if (!row.detail.isEmpty()) {
                        painter.setFont(serifFont(px(14)));
                        const QFontMetrics dfm(painter.font());
                        QRect detailRect(textLeft, line.bottom() - px(3), full.right() - textLeft - px(4), detailH);
                        if (!row.detailValue.isEmpty()) {
                            drawShadowText(painter, detailRect, Qt::AlignRight | Qt::AlignTop, row.detailValue, AREA_COLOR);
                            detailRect.setRight(detailRect.right() - dfm.horizontalAdvance(row.detailValue) - px(12));
                        }
                        drawShadowText(painter, detailRect, Qt::AlignLeft | Qt::AlignTop,
                                       dfm.elidedText(row.detail, Qt::ElideRight, detailRect.width()),
                                       row.done ? AREA_COLOR : DIM_TEXT_COLOR);
                    }
                    break;
                }
                case RowKind::Step: {
                    // Indented under the NPC's name.
                    const int left = x + px(10) + iconSize + px(10);
                    const int box = px(12);
                    const QRect line(full.left(), full.top(), full.width(), stepH);
                    const QRectF mark(left, line.center().y() - box / 2.0, box, box);
                    drawStepMark(painter, mark, row.done);
                    painter.setFont(serifFont(px(15)));
                    const QFontMetrics fm(painter.font());
                    const QRect textRect(int(mark.right()) + px(8), line.top(), line.right() - int(mark.right()) - px(12), line.height());
                    drawShadowText(painter, textRect, Qt::AlignLeft | Qt::AlignVCenter,
                                   fm.elidedText(row.text, Qt::ElideRight, textRect.width()),
                                   row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
                    break;
                }
            }
        }
        painter.restore();
    };
    // Thin scroll bar along a column's right edge, like the inventory grid's.
    const int barW = std::max(2, px(3));
    const auto barTrack = [barW](const QRect& column) {
        return QRect(column.right() - barW + 1, column.top(), barW, column.height());
    };
    const QColor trackColor(0, 0, 0, 120);
    const QColor thumbColor(186, 150, 80);
    const int gap = px(26);
    const bool twoColumns = body.width() >= px(520);

    if (m_page == WorldPage::Bonfires) {
        // The heading across the page stays put; the areas scroll below it, in two balanced
        // columns when it fits.
        m_npcScroll.clear();
        std::vector<Row> rows = bonfireRows(c);
        const std::vector<Row> heading(rows.begin(), rows.begin() + 1);
        rows.erase(rows.begin());
        const int contentW = body.width() - scrollBarW;
        const int columnWidth = twoColumns ? (contentW - gap) / 2 : contentW;
        size_t split = rows.size();
        if (twoColumns) {
            // The area start closest to the middle of the list.
            const int half = columnHeight(rows) / 2;
            int y = 0;
            int best = INT_MAX;
            for (size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].kind == RowKind::Area && i > 0 && std::abs(y - half) < best) {
                    best = std::abs(y - half);
                    split = i;
                }
                y += rowHeight(rows[i], false);
            }
        }
        const std::vector<Row> left(rows.begin(), rows.begin() + split);
        const std::vector<Row> right(rows.begin() + split, rows.end());
        const QRect list = body.adjusted(0, rowHeight(heading.front(), true), 0, 0);
        m_scroll.setGeometry(list, barTrack(list), std::max(columnHeight(left), columnHeight(right)));
        m_scroll.setStep(3 * lineH);
        const int top = list.top() - m_scroll.value();
        drawColumn(heading, QRect(body.left(), 0, contentW, 0), body.top(), body);
        drawColumn(left, QRect(body.left(), 0, columnWidth, 0), top, list);
        if (!right.empty()) drawColumn(right, QRect(body.left() + columnWidth + gap, 0, columnWidth, 0), top, list);
        m_scroll.paint(painter, trackColor, thumbColor);
        return;
    }

    // A heading that stays put and its rows scrolling below it, with its own scroll bar.
    // showTop/showH: a part of the rows (from the first entry) to scroll into view.
    const auto drawProgressColumn = [&](const std::vector<Row>& rows, const QRect& area, PaintedScroll& scroll,
                                        int showTop = -1, int showH = 0) {
        const std::vector<Row> heading(rows.begin(), rows.begin() + 1);
        const std::vector<Row> entries(rows.begin() + 1, rows.end());
        const QRect list = area.adjusted(0, rowHeight(heading.front(), true) + px(4), 0, 0);
        scroll.setGeometry(list, barTrack(list), columnHeight(entries));
        scroll.setStep(3 * lineH);
        if (showTop >= 0) {
            if (showTop < scroll.value()) {
                scroll.setValue(showTop);
            } else if (showTop + showH > scroll.value() + list.height()) {
                scroll.setValue(showTop + showH - list.height());
            }
        }
        drawColumn(heading, area.adjusted(0, 0, -scrollBarW, 0), area.top(), area);
        drawColumn(entries, list.adjusted(0, 0, -scrollBarW, 0), list.top() - scroll.value(), list);
        scroll.paint(painter, trackColor, thumbColor);
    };

    if (m_page == WorldPage::Pickups) {
        const std::vector<Row> rows = pickupRows(c);
        std::vector<Row> index = {{RowKind::Heading, "Areas", ""}};
        int y = 0;
        for (size_t i = 1; i < rows.size(); ++i) {
            if (rows[i].kind == RowKind::Area) {
                Row link{RowKind::AreaLink, rows[i].text, rows[i].value};
                link.target = y;
                index.push_back(link);
            }
            y += rowHeight(rows[i], i == 1);
        }
        // The index is only as wide as its entries; the list takes the rest.
        const QFontMetrics fm(serifFont(px(14)));
        int indexW = 0;
        for (const Row& link : index) {
            indexW = std::max(indexW, fm.horizontalAdvance(link.text) + fm.horizontalAdvance(link.value) + px(34));
        }
        indexW += scrollBarW;
        const QRect indexArea(body.left(), body.top(), indexW, body.height());
        const QRect listArea = body.adjusted(indexW + gap, 0, 0, 0);
        // The list first, so the index can mark the area at its top: the last one that
        // starts at or above it, or the one just clicked while the list stays put.
        drawProgressColumn(rows, listArea, m_npcScroll);
        const int value = m_npcScroll.value();
        size_t current = 1;
        for (size_t i = 1; i < index.size(); ++i) {
            if (index[i].target <= value + px(4)) current = i;
        }
        if (value == m_clickedValue) {
            for (size_t i = 1; i < index.size(); ++i) {
                if (index[i].target == m_clickedTarget) current = i;
            }
        }
        // A newly marked entry is scrolled into view; otherwise the index scrolls freely.
        int showTop = -1;
        index[current].done = true;
        if (index[current].target != m_markedTarget) {
            m_markedTarget = index[current].target;
            showTop = int(current - 1) * linkH;
        }
        drawProgressColumn(index, indexArea, m_scroll, showTop, linkH);
        return;
    }

    // Bosses and NPCs side by side, or stacked when narrow; each column has its own scroll bar.
    QRect bossArea;
    QRect npcArea;
    if (twoColumns) {
        const int w = (body.width() - gap) / 2;
        bossArea = QRect(body.left(), body.top(), w, body.height());
        npcArea = QRect(body.right() - w + 1, body.top(), w, body.height());
    } else {
        const int h = (body.height() - gap) / 2;
        bossArea = QRect(body.left(), body.top(), body.width(), h);
        npcArea = QRect(body.left(), body.bottom() - h + 1, body.width(), h);
    }
    drawProgressColumn(bossRows(c), bossArea, m_scroll);
    drawProgressColumn(npcRows(c), npcArea, m_npcScroll);
}

void WorldProgressWidget::wheelEvent(QWheelEvent* event) {
    if (!m_character.has_value()) return;
    // The bonfires page scrolls from anywhere, the progress columns under the pointer.
    if (m_page == WorldPage::Bonfires) {
        m_scroll.wheel(event, true);
    } else if (!m_scroll.wheel(event)) {
        m_npcScroll.wheel(event);
    }
}

int WorldProgressWidget::areaLinkAt(const QPoint& pos) const {
    for (const auto& [area, target] : m_areaLinks) {
        if (area.contains(pos)) return target;
    }
    return -1;
}

void WorldProgressWidget::mousePressEvent(QMouseEvent* event) {
    // An entry of the pickups' area index scrolls the list to its area.
    if (event->button() == Qt::LeftButton) {
        const int target = areaLinkAt(event->position().toPoint());
        if (target >= 0) {
            m_npcScroll.setValue(target);
            m_clickedTarget = target;
            m_clickedValue = m_npcScroll.value();
            update();
            return;
        }
    }
    if (!m_scroll.mousePress(event) && !m_npcScroll.mousePress(event)) QWidget::mousePressEvent(event);
}

void WorldProgressWidget::mouseMoveEvent(QMouseEvent* event) {
    if (m_scroll.mouseMove(event) || m_npcScroll.mouseMove(event)) return;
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
    if (!m_scroll.mouseRelease(event) && !m_npcScroll.mouseRelease(event)) QWidget::mouseReleaseEvent(event);
}

bool WorldProgressWidget::event(QEvent* event) {
    if (event->type() == QEvent::ToolTip) {
        const auto* help = static_cast<QHelpEvent*>(event);
        for (const auto& [area, text] : m_tooltips) {
            if (area.contains(help->pos())) {
                QToolTip::showText(help->globalPos(), text, this, area);
                return true;
            }
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    return QWidget::event(event);
}

void WorldProgressWidget::leaveEvent(QEvent* event) {
    if (m_hoverTarget >= 0) {
        m_hoverTarget = -1;
        update();
    }
    m_scroll.leave();
    m_npcScroll.leave();
    QWidget::leaveEvent(event);
}
}
