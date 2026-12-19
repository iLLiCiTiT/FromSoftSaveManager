#include "WorldProgress.h"

#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QHelpEvent>
#include <QStringList>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "Painting.h"
#include "../../parse/DSR/WorldProgress.h"

namespace fssm::ui::dsr {
namespace {
    // Same scale as the Status screen: rows and fonts keep one size; resizing only
    // changes how much fits.
    constexpr double FIXED_SCALE = 0.5;
    const QColor UNDONE_MARK_COLOR(120, 116, 110);

    enum class RowKind {
        Heading,    // "Bonfires 30/ 44"
        Area,       // area with its lit count
        Bonfire,
        Boss,
        Npc,
        NpcStep,    // a questline step or event of the NPC above, checked when done
        Pickup,     // a pickup's first item (or an ember), checked when picked up
        PickupItem, // another item of the pickup above
        AreaLink,   // entry of the pickups' area index; done marks the area in view
    };

    using fssm::parse::dsr::NpcState;

    struct Row {
        RowKind kind;
        QString text;
        QString value;
        bool done = false;
        NpcState npc = NpcState::Unknown;
        QString detail;     // second, smaller line: an NPC's questline stage
        QString tooltip;    // shown on hover
        int target = 0;     // AreaLink: where its area starts in the pickups list
    };

    QString count(int done, int total) {
        return QString("%1/%2").arg(done).arg(total);
    }

    QString fromView(std::string_view s) {
        return QString::fromUtf8(s.data(), int(s.size()));
    }

    std::vector<Row> bonfireRows(const fssm::parse::dsr::DSRCharacterInfo& c) {
        using fssm::parse::dsr::AREAS;
        using fssm::parse::dsr::BONFIRES;
        const auto isLit = [&c](size_t i) { return i < c.bonfiresLit.size() && c.bonfiresLit[i]; };
        int total = 0;
        for (size_t i = 0; i < BONFIRES.size(); ++i) total += isLit(i);
        std::vector<Row> rows = {{RowKind::Heading, "Bonfires", count(total, int(BONFIRES.size()))}};
        for (size_t area = 0; area < AREAS.size(); ++area) {
            std::vector<Row> entries;
            int lit = 0;
            for (size_t i = 0; i < BONFIRES.size(); ++i) {
                if (BONFIRES[i].area != area) continue;
                entries.push_back({RowKind::Bonfire, fromView(BONFIRES[i].name), "", isLit(i)});
                lit += isLit(i);
            }
            if (entries.empty()) continue;
            rows.push_back({RowKind::Area, fromView(AREAS[area]), count(lit, int(entries.size()))});
            rows.insert(rows.end(), entries.begin(), entries.end());
        }
        return rows;
    }

    std::vector<Row> bossRows(const fssm::parse::dsr::DSRCharacterInfo& c) {
        using fssm::parse::dsr::BOSSES;
        std::vector<Row> rows;
        int defeated = 0;
        for (size_t i = 0; i < BOSSES.size(); ++i) {
            const bool done = i < c.bossesDefeated.size() && c.bossesDefeated[i];
            rows.push_back({RowKind::Boss, fromView(BOSSES[i].name), "", done});
            defeated += done;
        }
        rows.insert(rows.begin(), Row{RowKind::Heading, "Bosses", count(defeated, int(BOSSES.size()))});
        return rows;
    }

    // NPCs by their event flags; the state is shown right aligned (nothing while the NPC's
    // map hasn't loaded yet), the questline stage below the name and the NPC's progress
    // steps as a checklist under it.
    std::vector<Row> npcRows(const fssm::parse::dsr::DSRCharacterInfo& c) {
        using fssm::parse::dsr::NPCS;
        using fssm::parse::dsr::NPC_STEPS;
        std::vector<Row> rows = {{RowKind::Heading, "NPCs", ""}};
        for (size_t i = 0; i < NPCS.size(); ++i) {
            const NpcState state = i < c.npcStates.size() ? c.npcStates[i] : NpcState::Unknown;
            QString value;
            switch (state) {
                case NpcState::Alive: value = "Alive"; break;
                case NpcState::Hostile: value = "Hostile"; break;
                case NpcState::Dead: value = "Dead"; break;
                case NpcState::Unknown: break;
            }
            const std::string_view stage = i < c.npcStages.size() ? c.npcStages[i] : std::string_view();
            rows.push_back({RowKind::Npc, fromView(NPCS[i].name), value,
                            state == NpcState::Alive || state == NpcState::Hostile, state, fromView(stage)});
            for (size_t s = 0; s < NPC_STEPS.size(); ++s) {
                if (NPC_STEPS[s].npcFlag != NPCS[i].firstFlag) continue;
                const bool done = s < c.npcStepsDone.size() && c.npcStepsDone[s];
                rows.push_back({RowKind::NpcStep, fromView(NPC_STEPS[s].text), "", done});
            }
        }
        return rows;
    }

    bool isDrop(const fssm::parse::dsr::Pickup& pickup) {
        using fssm::parse::dsr::PickupSource;
        return pickup.source == PickupSource::NpcDrop || pickup.source == PickupSource::EnemyDrop;
    }

    // Hover text of a pickup: where and how it is obtained.
    QString pickupTooltip(const fssm::parse::dsr::Pickup& pickup) {
        using fssm::parse::dsr::PICKUP_AREAS;
        using fssm::parse::dsr::PickupSource;
        const QString dropper = fromView(pickup.dropper);
        QStringList lines;
        if (pickup.area < PICKUP_AREAS.size() && pickup.source != PickupSource::NpcDrop) {
            lines.append(fromView(PICKUP_AREAS[pickup.area]));
        }
        switch (pickup.source) {
            case PickupSource::Corpse: lines.append("On a corpse"); break;
            case PickupSource::Chest: lines.append("In a chest"); break;
            case PickupSource::EventCorpse:
                lines.append(pickup.note.empty() ? QString("On a corpse that appears later (unknown when)")
                                                 : fromView(pickup.note));
                break;
            case PickupSource::NpcDrop:
                lines.append(dropper.isEmpty() ? "Dropped by an unknown NPC when killed"
                                               : QString("Dropped by %1 when killed").arg(dropper));
                break;
            case PickupSource::EnemyDrop:
                lines.append(dropper.isEmpty() ? "Dropped once by an unknown enemy"
                                               : QString("Dropped once by %1").arg(dropper));
                break;
        }
        return lines.join("\n");
    }

    // The smithing embers among the pickups as one more area of the list, with the area
    // each lies in.
    std::vector<Row> emberRows(const fssm::parse::dsr::DSRCharacterInfo& c) {
        using fssm::parse::dsr::PICKUPS;
        using fssm::parse::dsr::PICKUP_AREAS;
        using fssm::parse::dsr::PICKUP_ITEMS;
        std::vector<Row> rows;
        int found = 0;
        for (size_t i = 0; i < PICKUPS.size(); ++i) {
            const auto& pickup = PICKUPS[i];
            const QString name = fromView(PICKUP_ITEMS[pickup.firstItem].name);
            if (!name.endsWith(" Ember")) continue;
            const bool done = i < c.pickupsCollected.size() && c.pickupsCollected[i];
            Row row{RowKind::Pickup, name, "", done};
            row.detail = fromView(PICKUP_AREAS[pickup.area]);
            row.tooltip = pickupTooltip(pickup);
            rows.push_back(row);
            found += done;
        }
        rows.insert(rows.begin(), Row{RowKind::Area, "Embers", count(found, int(rows.size()))});
        return rows;
    }

    // World pickups grouped by area, the embers last. The pickups one kill drops (same NPC or enemy, one
    // after another) count as one. Each item is on its own row, only the first with the
    // mark, which is set once every item was picked up; a drop has the dropper's name
    // under its last item.
    std::vector<Row> pickupRows(const fssm::parse::dsr::DSRCharacterInfo& c) {
        using fssm::parse::dsr::PICKUPS;
        using fssm::parse::dsr::PICKUP_AREAS;
        using fssm::parse::dsr::PICKUP_ITEMS;
        const auto isDone = [&c](size_t i) { return i < c.pickupsCollected.size() && c.pickupsCollected[i]; };
        std::vector<Row> rows = {{RowKind::Heading, "Pickups", ""}};
        int totalDone = 0;
        int total = 0;
        for (size_t area = 0; area < PICKUP_AREAS.size(); ++area) {
            std::vector<Row> entries;
            int done = 0;
            int pickupCount = 0;
            size_t i = 0;
            while (i < PICKUPS.size()) {
                if (PICKUPS[i].area != area) {
                    ++i;
                    continue;
                }
                // The pickup and, for a drop, the ones the same kill drops after it.
                size_t end = i + 1;
                if (isDrop(PICKUPS[i])) {
                    while (end < PICKUPS.size() && PICKUPS[end].area == area && isDrop(PICKUPS[end])
                           && PICKUPS[end].dropperId == PICKUPS[i].dropperId) {
                        ++end;
                    }
                }
                bool groupDone = true;
                for (size_t g = i; g < end; ++g) groupDone = groupDone && isDone(g);
                const QString tooltip = pickupTooltip(PICKUPS[i]);
                const size_t firstRow = entries.size();
                for (size_t g = i; g < end; ++g) {
                    const auto& pickup = PICKUPS[g];
                    for (size_t item = 0; item < pickup.itemCount; ++item) {
                        const size_t index = size_t(pickup.firstItem) + item;
                        if (index >= PICKUP_ITEMS.size()) break;
                        const auto& entry = PICKUP_ITEMS[index];
                        const QString value = entry.amount > 1 ? QString("x%1").arg(entry.amount) : QString();
                        const bool first = entries.size() == firstRow;
                        Row row{first ? RowKind::Pickup : RowKind::PickupItem, fromView(entry.name), value, groupDone};
                        row.tooltip = tooltip;
                        entries.push_back(row);
                    }
                }
                done += groupDone;
                ++pickupCount;
                if (isDrop(PICKUPS[i]) && !entries.empty()) {
                    entries.back().detail = PICKUPS[i].dropper.empty() ? QString("Unknown dropper")
                                                                       : fromView(PICKUPS[i].dropper);
                }
                i = end;
            }
            if (entries.empty()) continue;
            totalDone += done;
            total += pickupCount;
            rows.push_back({RowKind::Area, fromView(PICKUP_AREAS[area]), count(done, pickupCount)});
            rows.insert(rows.end(), entries.begin(), entries.end());
        }
        rows.front().value = count(totalDone, total);
        const std::vector<Row> embers = emberRows(c);
        rows.insert(rows.end(), embers.begin(), embers.end());
        return rows;
    }

    // Small diamond marking a boss: filled when defeated.
    void drawBossMark(QPainter& painter, const QRectF& rect, bool defeated) {
        painter.save();
        const QPointF c = rect.center();
        const double r = rect.width() / 2;
        const QPolygonF diamond({{c.x(), c.y() - r}, {c.x() + r, c.y()}, {c.x(), c.y() + r}, {c.x() - r, c.y()}});
        painter.setPen(QPen(defeated ? AREA_COLOR : UNDONE_MARK_COLOR, std::max(1.0, r / 4)));
        painter.setBrush(defeated ? QBrush(AREA_COLOR) : QBrush(Qt::NoBrush));
        painter.drawPolygon(diamond);
        painter.restore();
    }

    // Small square marking an NPC's progress step: filled and ticked when done.
    void drawStepMark(QPainter& painter, const QRectF& rect, bool done) {
        painter.save();
        const double w = std::max(1.0, rect.width() / 8);
        painter.setPen(QPen(done ? AREA_COLOR : UNDONE_MARK_COLOR, w));
        painter.setBrush(done ? QBrush(AREA_COLOR.darker(160)) : QBrush(Qt::NoBrush));
        painter.drawRect(rect);
        if (done) {
            QPen tick(TEXT_COLOR, w * 1.4);
            tick.setCapStyle(Qt::RoundCap);
            tick.setJoinStyle(Qt::RoundJoin);
            painter.setPen(tick);
            painter.setBrush(Qt::NoBrush);
            const double x = rect.left();
            const double y = rect.top();
            const double s = rect.width();
            painter.drawPolyline(QPolygonF({{x + s * 0.22, y + s * 0.52}, {x + s * 0.42, y + s * 0.72}, {x + s * 0.78, y + s * 0.3}}));
        }
        painter.restore();
    }

    // Small circle marking an NPC: filled while alive (red when hostile), crossed out when dead.
    void drawNpcMark(QPainter& painter, const QRectF& rect, NpcState state) {
        painter.save();
        const double w = std::max(1.0, rect.width() / 8);
        const QColor edge = state == NpcState::Hostile ? HOSTILE_COLOR
            : state == NpcState::Alive ? AREA_COLOR : UNDONE_MARK_COLOR;
        painter.setPen(QPen(edge, w));
        painter.setBrush(state == NpcState::Alive ? QBrush(AREA_COLOR)
                         : state == NpcState::Hostile ? QBrush(HOSTILE_COLOR.darker(130)) : QBrush(Qt::NoBrush));
        painter.drawEllipse(rect);
        if (state == NpcState::Dead) {
            const QRectF x = rect.adjusted(rect.width() * 0.25, rect.height() * 0.25, -rect.width() * 0.25, -rect.height() * 0.25);
            painter.drawLine(x.topLeft(), x.bottomRight());
            painter.drawLine(x.topRight(), x.bottomLeft());
        }
        painter.restore();
    }
}

WorldProgressWidget::WorldProgressWidget(WorldPage page, QWidget* parent): QWidget(parent), m_page(page) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    m_scroll.setContentDrag(true);
    m_npcScroll.setContentDrag(true);
}

void WorldProgressWidget::setCharacter(const fssm::parse::dsr::DSRCharacterInfo* charInfo) {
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

    const double s = FIXED_SCALE;
    const auto px = [s](double v) { return int(std::round(v * s)); };
    m_tooltips.clear();
    m_areaLinks.clear();
    if (!m_character.has_value()) {
        m_scroll.clear();
        m_npcScroll.clear();
        painter.setFont(serifFont(px(36)));
        drawShadowText(painter, rect(), Qt::AlignCenter, "No character selected", DIM_TEXT_COLOR);
        return;
    }
    const auto& c = *m_character;

    const QFont headingFont = serifFont(px(34));
    const QFont textFont = serifFont(px(28));
    const QFont detailFont = serifFont(px(23));
    const int lineH = px(46);
    const int detailH = px(32);
    const int stepH = px(36);
    const int itemH = px(40);
    const int linkH = px(36);
    const int areaH = px(50);
    const int areaGap = px(16);
    const int headingH = px(58);
    const int iconSize = px(34);
    const int scrollBarW = px(20);
    const int pad = px(30);

    const auto rowHeight = [&](const Row& row, bool first) {
        switch (row.kind) {
            case RowKind::Heading: return (first ? 0 : px(32)) + headingH;
            case RowKind::Area: return areaGap + areaH;
            case RowKind::NpcStep: return stepH;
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
                    painter.setFont(headingFont);
                    drawShadowText(painter, line.adjusted(px(4), 0, 0, -px(4)), Qt::AlignLeft | Qt::AlignVCenter, row.text);
                    drawShadowText(painter, line.adjusted(0, 0, -px(4), -px(4)), Qt::AlignRight | Qt::AlignVCenter, row.value);
                    drawRule(painter, line.left(), line.right(), line.bottom() - 1);
                    break;
                }
                case RowKind::Area: {
                    const QRect line(x, full.bottom() - areaH + 1, columnWidth, areaH);
                    painter.setFont(textFont);
                    const QFontMetrics fm(painter.font());
                    const int valueW = fm.horizontalAdvance(row.value) + px(20);
                    drawShadowText(painter, line.adjusted(px(4), 0, -valueW, -px(2)), Qt::AlignLeft | Qt::AlignVCenter,
                                   row.text, AREA_COLOR);
                    drawShadowText(painter, line.adjusted(0, 0, -px(4), -px(2)), Qt::AlignRight | Qt::AlignVCenter,
                                   row.value, AREA_COLOR);
                    drawRule(painter, line.left(), line.right(), line.bottom() - 1, 140);
                    break;
                }
                case RowKind::AreaLink: {
                    // The area in view is brighter, the entry under the pointer gold.
                    m_areaLinks.push_back({full.intersected(clip), row.target});
                    painter.setFont(detailFont);
                    const QFontMetrics fm(painter.font());
                    const int valueW = fm.horizontalAdvance(row.value) + px(20);
                    const QColor color = row.target == m_hoverTarget ? GOLD_LIGHT_COLOR
                        : row.done ? TEXT_COLOR : DIM_TEXT_COLOR;
                    drawShadowText(painter, full.adjusted(px(20), 0, -valueW, 0), Qt::AlignLeft | Qt::AlignVCenter,
                                   row.text, color);
                    drawShadowText(painter, full.adjusted(0, 0, -px(10), 0), Qt::AlignRight | Qt::AlignVCenter,
                                   row.value, color);
                    break;
                }
                case RowKind::PickupItem: {
                    // Lined up with the item names of the pickup rows, without a mark.
                    const QRect line(full.left(), full.top(), full.width(), itemH);
                    const int textLeft = x + px(20) + iconSize + px(16);
                    painter.setFont(textFont);
                    const QFontMetrics fm(painter.font());
                    int valueW = 0;
                    if (!row.value.isEmpty()) {
                        valueW = fm.horizontalAdvance(row.value) + px(20);
                        drawShadowText(painter, line.adjusted(0, 0, -px(4), 0), Qt::AlignRight | Qt::AlignVCenter,
                                       row.value, row.done ? AREA_COLOR : DIM_TEXT_COLOR);
                    }
                    drawShadowText(painter, QRect(textLeft, line.top(), line.right() - textLeft - valueW, line.height()),
                                   Qt::AlignLeft | Qt::AlignVCenter, row.text, row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
                    if (!row.detail.isEmpty()) {
                        // The dropper, under the last item of a drop.
                        const QRect detailRect(textLeft, line.bottom() - px(3), full.right() - textLeft - px(4), detailH);
                        painter.setFont(detailFont);
                        drawShadowText(painter, detailRect, Qt::AlignLeft | Qt::AlignTop, row.detail,
                                       row.done ? AREA_COLOR : DIM_TEXT_COLOR);
                    }
                    break;
                }
                case RowKind::NpcStep: {
                    // Under the NPC's name, a little below the stage line.
                    const int markSize = px(20);
                    const int left = x + px(20) + iconSize + px(16);
                    const QRectF mark(left, full.center().y() - markSize / 2.0, markSize, markSize);
                    drawStepMark(painter, mark, row.done);
                    const QRect textRect(int(mark.right()) + px(12), full.top(), full.right() - int(mark.right()) - px(20), full.height());
                    painter.setFont(detailFont);
                    drawShadowText(painter, textRect, Qt::AlignLeft | Qt::AlignVCenter, row.text,
                                   row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
                    break;
                }
                case RowKind::Bonfire:
                case RowKind::Boss:
                case RowKind::Npc:
                case RowKind::Pickup: {
                    const QRect line(full.left(), full.top(), full.width(), lineH);
                    const QRectF icon(x + px(20), line.center().y() - iconSize / 2.0, iconSize, iconSize);
                    const QRectF smallIcon = icon.adjusted(iconSize * 0.2, iconSize * 0.2, -iconSize * 0.2, -iconSize * 0.2);
                    if (row.kind == RowKind::Bonfire) {
                        drawBonfire(painter, icon, row.done);
                    } else if (row.kind == RowKind::Boss) {
                        drawBossMark(painter, smallIcon, row.done);
                    } else if (row.kind == RowKind::Pickup) {
                        drawStepMark(painter, smallIcon, row.done);
                    } else {
                        drawNpcMark(painter, smallIcon, row.npc);
                    }
                    painter.setFont(textFont);
                    const QFontMetrics fm(painter.font());
                    const int textLeft = int(icon.right()) + px(16);
                    int valueW = 0;
                    if (!row.value.isEmpty()) {
                        valueW = fm.horizontalAdvance(row.value) + px(20);
                        const QColor valueColor = row.npc == NpcState::Hostile ? HOSTILE_COLOR
                            : row.done ? AREA_COLOR : DIM_TEXT_COLOR;
                        drawShadowText(painter, line.adjusted(0, 0, -px(4), 0), Qt::AlignRight | Qt::AlignVCenter,
                                       row.value, valueColor);
                    }
                    drawShadowText(painter, QRect(textLeft, line.top(), line.right() - textLeft - valueW, line.height()),
                                   Qt::AlignLeft | Qt::AlignVCenter, row.text, row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
                    if (!row.detail.isEmpty()) {
                        const QRect detailRect(textLeft, line.bottom() - px(6), full.right() - textLeft - px(4), detailH);
                        painter.setFont(detailFont);
                        drawShadowText(painter, detailRect, Qt::AlignLeft | Qt::AlignTop, row.detail,
                                       row.done ? AREA_COLOR : DIM_TEXT_COLOR);
                    }
                    break;
                }
            }
        }
        painter.restore();
    };
    // Thin scroll bar along a panel's inner right edge.
    const int barW = std::max(2, px(6));
    const auto barTrack = [&](const QRect& column) {
        return QRect(column.right() - barW + 1, column.top(), barW, column.height());
    };
    const QColor trackColor(0, 0, 0, 120);
    const int gap = px(16);
    const QRect page = rect();
    const bool twoColumns = page.width() >= px(960);

    if (m_page == WorldPage::Bonfires) {
        // One framed panel; the heading across it stays put and the areas scroll below
        // it, in two balanced columns when it fits.
        m_npcScroll.clear();
        drawPanelFrame(painter, page, s * 1.4);
        const QRect body = page.adjusted(pad, pad, -pad + px(10), -pad);
        std::vector<Row> rows = bonfireRows(c);
        const std::vector<Row> heading(rows.begin(), rows.begin() + 1);
        rows.erase(rows.begin());
        const int contentW = body.width() - scrollBarW;
        const int columnGap = px(48);
        const int columnWidth = twoColumns ? (contentW - columnGap) / 2 : contentW;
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
        if (!right.empty()) drawColumn(right, QRect(body.left() + columnWidth + columnGap, 0, columnWidth, 0), top, list);
        m_scroll.paint(painter, trackColor, GOLD_COLOR);
        return;
    }

    // Bosses and NPCs (embers and pickups) in framed panels side by side, or stacked when
    // narrow; each panel scrolls on its own.
    QRect bossPanel;
    QRect npcPanel;
    if (twoColumns) {
        const int w = (page.width() - gap) / 2;
        bossPanel = QRect(page.left(), page.top(), w, page.height());
        npcPanel = QRect(page.right() - w + 1, page.top(), w, page.height());
    } else {
        const int h = (page.height() - gap) / 2;
        bossPanel = QRect(page.left(), page.top(), page.width(), h);
        npcPanel = QRect(page.left(), page.bottom() - h + 1, page.width(), h);
    }
    // Each panel's heading stays put; its rows scroll below it.
    // Without a frame the panel's rows use its full width.
    // showTop/showH: a part of the rows (from the first entry) to scroll into view.
    const auto drawProgressPanel = [&](const std::vector<Row>& rows, const QRect& panel, PaintedScroll& scroll,
                                       bool framed = true, int showTop = -1, int showH = 0) {
        if (framed) drawPanelFrame(painter, panel, s * 1.4);
        const QRect area = framed ? panel.adjusted(pad, pad, -pad + px(10), -pad) : panel.adjusted(0, pad, 0, -pad);
        const std::vector<Row> heading(rows.begin(), rows.begin() + 1);
        const std::vector<Row> entries(rows.begin() + 1, rows.end());
        const QRect list = area.adjusted(0, rowHeight(heading.front(), true) + px(8), 0, 0);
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
        scroll.paint(painter, trackColor, GOLD_COLOR);
    };
    if (m_page == WorldPage::Pickups) {
        // The list first, so the index can mark the area at its top: the last one that
        // starts at or above it, or the one just clicked while the list stays put.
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
        // The index, without a frame, only as wide as its entries; the list takes the rest.
        const QFontMetrics fm(detailFont);
        int indexW = 0;
        for (const Row& link : index) {
            indexW = std::max(indexW, px(20) + fm.horizontalAdvance(link.text) + px(30)
                                          + fm.horizontalAdvance(link.value) + px(10));
        }
        indexW += scrollBarW;
        const QRect indexPanel(page.left(), page.top(), indexW, page.height());
        const QRect listPanel(indexPanel.right() + 1 + gap, page.top(), page.width() - indexW - gap, page.height());
        drawProgressPanel(rows, listPanel, m_npcScroll);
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
        if (index.size() > 1) {
            index[current].done = true;
            if (index[current].target != m_markedTarget) {
                m_markedTarget = index[current].target;
                showTop = int(current - 1) * linkH;
            }
        }
        drawProgressPanel(index, indexPanel, m_scroll, false, showTop, linkH);
        return;
    }
    drawProgressPanel(bossRows(c), bossPanel, m_scroll);
    drawProgressPanel(npcRows(c), npcPanel, m_npcScroll);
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
