#include "WorldProgress.h"

#include <QHelpEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QStringList>
#include <QToolTip>
#include <QWheelEvent>
#include <climits>
#include <cmath>
#include <cstdlib>

#include "../../parse/EldenRing/Items.h"
#include "../../parse/EldenRing/NpcProgress.h"
#include "../../parse/EldenRing/Pickups.h"
#include "../../parse/EldenRing/WorldProgress.h"

namespace fssm::ui::er {
namespace {
    // Frame, fonts and rows keep one size (the look at the default window size);
    // resizing only changes how much fits.
    constexpr double FIXED_SCALE = 0.8;

    const QColor TEXT_COLOR(228, 224, 210);
    const QColor DIM_TEXT_COLOR(150, 144, 128);
    const QColor GOLD_COLOR(190, 168, 112);
    const QColor HOSTILE_COLOR(206, 92, 72);

    enum class RowKind {
        Area,       // region with its count
        Grace,
        Boss,
        Npc,
        Step,       // progress step under an NPC
        Ending,
        Pickup,     // a pickup's first item, checked when picked up
        PickupItem, // another item of the pickup above
        AreaLink,   // entry of the pickups' area index; done marks the area in view
    };

    using fssm::parse::er::EndingState;
    using fssm::parse::er::NpcState;

}

struct WorldRow {
    RowKind kind;
    QString text;
    QString value;
    bool done = false;
    NpcState npc = NpcState::Unknown;
    QString detail;     // second, smaller line: an NPC's questline stage, a drop's dropper
    QString tooltip;    // shown on hover
    int target = 0;     // AreaLink: where its area starts in the pickups list
};

namespace {
    using Row = WorldRow;

    QFont serifFont(int pixelSize) {
        QFont font("Georgia");
        font.setStyleHint(QFont::Serif);
        font.setPixelSize(std::max(8, pixelSize));
        return font;
    }

    void drawText(QPainter& painter, const QRect& rect, int flags, const QString& text,
                  const QColor& color = TEXT_COLOR) {
        const QFontMetrics fm(painter.font());
        const QString elided = fm.elidedText(text, Qt::ElideRight, rect.width());
        const int offset = std::max(1, painter.font().pixelSize() / 14);
        painter.save();
        painter.setPen(QColor(0, 0, 0, 210));
        painter.drawText(rect.translated(offset, offset), flags, elided);
        painter.setPen(color);
        painter.drawText(rect, flags, elided);
        painter.restore();
    }

    // Thin rule that fades out to the right, like the lines under the game's headings.
    void drawRule(QPainter& painter, int x1, int x2, int y, int alpha = 150) {
        if (x2 <= x1) return;
        QLinearGradient gradient(x1, 0, x2, 0);
        QColor color = GOLD_COLOR;
        color.setAlpha(alpha);
        QColor clear = color;
        clear.setAlpha(0);
        gradient.setColorAt(0.0, color);
        gradient.setColorAt(0.7, color);
        gradient.setColorAt(1.0, clear);
        painter.save();
        painter.setPen(QPen(QBrush(gradient), 1));
        painter.drawLine(x1, y, x2, y);
        painter.restore();
    }

    // Translucent dark backdrop the game puts behind its menu panes.
    void drawPane(QPainter& painter, const QRect& rect) {
        painter.save();
        QLinearGradient gradient(rect.topLeft(), rect.topRight());
        gradient.setColorAt(0.0, QColor(10, 10, 8, 150));
        gradient.setColorAt(0.85, QColor(10, 10, 8, 110));
        gradient.setColorAt(1.0, QColor(10, 10, 8, 40));
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawRect(rect);
        painter.restore();
    }

    QString fromView(std::string_view text) {
        return QString::fromUtf8(text.data(), int(text.size()));
    }

    QString count(int done, int total) {
        return QString("%1/ %2").arg(done).arg(total);
    }

    bool isSet(const std::vector<bool>& values, size_t i) {
        return i < values.size() && values[i];
    }

    // Rows of one list grouped by area, and how many of its entries are done.
    template <typename Entries, typename Areas>
    std::vector<Row> groupedRows(const Entries& entries, const Areas& areas, const std::vector<bool>& done,
                                 RowKind kind, int& doneCount) {
        std::vector<Row> rows;
        doneCount = 0;
        for (size_t area = 0; area < areas.size(); ++area) {
            std::vector<Row> group;
            int areaDone = 0;
            for (size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].area != area) continue;
                group.push_back({kind, fromView(entries[i].name), "", isSet(done, i)});
                areaDone += isSet(done, i);
            }
            if (group.empty()) continue;
            rows.push_back({RowKind::Area, fromView(areas[area]), count(areaDone, int(group.size()))});
            rows.insert(rows.end(), group.begin(), group.end());
            doneCount += areaDone;
        }
        return rows;
    }

    // NPCs by their status flags under an "NPCs" heading; the state is shown right aligned
    // (nothing while the NPC's map hasn't loaded yet), the questline stage below the name
    // and the NPC's progress steps (NPC_STEPS) as a checklist under it.
    std::vector<Row> npcRows(const std::vector<NpcState>& states, const std::vector<std::string_view>& stages,
                             const std::vector<bool>& stepsDone) {
        using fssm::parse::er::NPC_STEPS;
        using fssm::parse::er::NPCS;
        std::vector<Row> rows = {{RowKind::Area, "NPCs", ""}};
        for (size_t i = 0; i < NPCS.size(); ++i) {
            const NpcState state = i < states.size() ? states[i] : NpcState::Unknown;
            QString value;
            switch (state) {
                case NpcState::Friendly: value = "Alive"; break;
                case NpcState::Hostile: value = "Hostile"; break;
                case NpcState::Dead: value = "Dead"; break;
                case NpcState::Unknown: break;
            }
            rows.push_back({RowKind::Npc, fromView(NPCS[i].name), value,
                            state == NpcState::Friendly || state == NpcState::Hostile, state,
                            i < stages.size() ? fromView(stages[i]) : QString()});
            for (size_t k = 0; k < NPC_STEPS.size(); ++k) {
                if (NPC_STEPS[k].statusFlag != NPCS[i].statusFlag) continue;
                rows.push_back({RowKind::Step, fromView(NPC_STEPS[k].text), "", isSet(stepsDone, k)});
            }
        }
        return rows;
    }

    // Endings under their own heading: reached, or available to choose.
    std::vector<Row> endingRows(const std::vector<EndingState>& endings) {
        using fssm::parse::er::ENDINGS;
        std::vector<Row> rows = {{RowKind::Area, "Endings", ""}};
        int reached = 0;
        for (size_t i = 0; i < ENDINGS.size(); ++i) {
            const EndingState state = i < endings.size() ? endings[i] : EndingState::Locked;
            rows.push_back({RowKind::Ending, fromView(ENDINGS[i].name),
                            state == EndingState::Reached ? "Reached"
                            : state == EndingState::Available ? "Available" : "",
                            state == EndingState::Reached});
            reached += state == EndingState::Reached;
        }
        rows[0].value = count(reached, int(ENDINGS.size()));
        return rows;
    }

    // Hover text of a pickup: where and how it is obtained.
    QString pickupTooltip(const fssm::parse::er::Pickup& pickup) {
        using fssm::parse::er::PickupSource;
        const QString text = fromView(pickup.text);
        const QString area = fromView(fssm::parse::er::PICKUP_AREAS[pickup.area]);
        QString how;
        switch (pickup.source) {
            case PickupSource::Corpse: how = "On a corpse"; break;
            case PickupSource::Ground: how = "Lying in the open"; break;
            case PickupSource::Chest: how = "In a chest"; break;
            case PickupSource::Coffin: how = "In a coffin"; break;
            case PickupSource::MapStele: how = "At a map stele"; break;
            case PickupSource::Basin: how = "In a stone basin"; break;
            case PickupSource::Breakable: how = "Inside an object to break"; break;
            case PickupSource::Painting: how = "The painting on an easel"; break;
            case PickupSource::Later: how = text.isEmpty() ? "Appears later (unknown when)" : text; break;
            case PickupSource::Drop:
                how = QString("Dropped by %1 when killed").arg(text.isEmpty() ? "an unknown enemy" : text);
                break;
            case PickupSource::Gift: how = QString("Given by %1").arg(text); break;
            case PickupSource::Event: how = text.isEmpty() ? "Received during an event (unknown which)" : text; break;
        }
        return area + "\n" + how;
    }

    // World pickups grouped by area. A pickup and the ones that continue it (same treasure
    // or kill) count as one. Each item is on its own row, only the first with the mark,
    // which is set once every item was picked up; a drop has the dropper's name under its
    // last item.
    std::vector<Row> pickupRows(const std::vector<bool>& collected) {
        using fssm::parse::er::PICKUPS;
        using fssm::parse::er::PICKUP_AREAS;
        using fssm::parse::er::PICKUP_ITEMS;
        using fssm::parse::er::PickupSource;
        std::vector<Row> rows;
        size_t areaRow = 0;
        int done = 0;
        int total = 0;
        for (size_t i = 0; i < PICKUPS.size();) {
            const auto& first = PICKUPS[i];
            if (i == 0 || first.area != PICKUPS[i - 1].area) {
                areaRow = rows.size();
                done = total = 0;
                rows.push_back({RowKind::Area, fromView(PICKUP_AREAS[first.area]), ""});
            }
            size_t end = i + 1;
            while (end < PICKUPS.size() && PICKUPS[end].continues) ++end;
            bool groupDone = true;
            for (size_t g = i; g < end; ++g) groupDone = groupDone && isSet(collected, g);
            const QString tooltip = pickupTooltip(first);
            RowKind kind = RowKind::Pickup;
            for (size_t g = i; g < end; ++g) {
                for (size_t item = 0; item < PICKUPS[g].itemCount; ++item) {
                    const auto& entry = PICKUP_ITEMS[PICKUPS[g].firstItem + item];
                    const auto base = fssm::parse::er::findBaseItem(entry.itemId);
                    QString name = base ? fromView(base->label) : QString("Unknown item");
                    // Weapons (type nibble 0) carry their level in the last two digits.
                    const uint32_t level = entry.itemId >> 28 == 0 ? entry.itemId % 100 : 0;
                    if (level > 0) name += QString(" +%1").arg(level);
                    Row row{kind, name, entry.amount > 1 ? QString("x%1").arg(entry.amount) : QString(), groupDone};
                    row.tooltip = tooltip;
                    rows.push_back(row);
                    kind = RowKind::PickupItem;
                }
            }
            if (first.source == PickupSource::Drop) {
                rows.back().detail = first.text.empty() ? QString("Unknown enemy") : fromView(first.text);
            }
            done += groupDone;
            ++total;
            rows[areaRow].value = count(done, total);
            i = end;
        }
        return rows;
    }

    // Small box of a checklist step, ticked when done.
    void drawStepMark(QPainter& painter, const QRectF& rect, bool done) {
        painter.save();
        const QRectF box = rect.adjusted(rect.width() * 0.2, rect.height() * 0.2,
                                         -rect.width() * 0.2, -rect.height() * 0.2);
        const double w = std::max(1.0, box.width() / 7);
        painter.setPen(QPen(done ? GOLD_COLOR : QColor(110, 104, 92), w));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(box);
        if (done) {
            QPainterPath tick;
            tick.moveTo(box.left() + box.width() * 0.15, box.top() + box.height() * 0.5);
            tick.lineTo(box.left() + box.width() * 0.42, box.top() + box.height() * 0.8);
            tick.lineTo(box.left() + box.width() * 0.95, box.top() - box.height() * 0.1);
            painter.setPen(QPen(QColor(232, 204, 130), w * 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(tick);
        }
        painter.restore();
    }

    // Small circle marking an NPC: filled while alive (red when hostile), crossed out when dead.
    void drawNpcMark(QPainter& painter, const QRectF& rect, NpcState state) {
        painter.save();
        const QRectF circle = rect.adjusted(rect.width() * 0.22, rect.height() * 0.22,
                                            -rect.width() * 0.22, -rect.height() * 0.22);
        const double w = std::max(1.0, circle.width() / 8);
        const QColor edge = state == NpcState::Hostile ? HOSTILE_COLOR
            : state == NpcState::Friendly ? GOLD_COLOR : QColor(110, 104, 92);
        painter.setPen(QPen(edge, w));
        painter.setBrush(state == NpcState::Friendly ? QBrush(QColor(214, 184, 112))
                         : state == NpcState::Hostile ? QBrush(HOSTILE_COLOR.darker(130)) : QBrush(Qt::NoBrush));
        painter.drawEllipse(circle);
        if (state == NpcState::Dead) {
            const QRectF x = circle.adjusted(circle.width() * 0.25, circle.height() * 0.25,
                                             -circle.width() * 0.25, -circle.height() * 0.25);
            painter.drawLine(x.topLeft(), x.bottomRight());
            painter.drawLine(x.topRight(), x.bottomLeft());
        }
        painter.restore();
    }
}

void drawGraceMark(QPainter& painter, const QRectF& rect, bool discovered) {
    painter.save();
    const QPointF c = rect.center();
    const double r = rect.width() / 2;
    if (discovered) {
        QRadialGradient glow(c, r);
        glow.setColorAt(0.0, QColor(255, 244, 200, 255));
        glow.setColorAt(0.3, QColor(232, 196, 110, 220));
        glow.setColorAt(1.0, QColor(200, 160, 70, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(glow);
        painter.drawEllipse(c, r, r);
        QPainterPath spark;
        spark.moveTo(c.x(), c.y() - r * 0.85);
        spark.quadTo(c.x() + r * 0.12, c.y() - r * 0.12, c.x() + r * 0.85, c.y());
        spark.quadTo(c.x() + r * 0.12, c.y() + r * 0.12, c.x(), c.y() + r * 0.85);
        spark.quadTo(c.x() - r * 0.12, c.y() + r * 0.12, c.x() - r * 0.85, c.y());
        spark.quadTo(c.x() - r * 0.12, c.y() - r * 0.12, c.x(), c.y() - r * 0.85);
        painter.setBrush(QColor(255, 248, 220, 230));
        painter.drawPath(spark);
    } else {
        painter.setPen(QPen(QColor(110, 104, 92), std::max(1.0, r / 6)));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(c, r * 0.45, r * 0.45);
    }
    painter.restore();
}

namespace {
    // Small diamond marking a boss: filled gold when defeated.
    void drawBossMark(QPainter& painter, const QRectF& rect, bool defeated) {
        painter.save();
        const QPointF c = rect.center();
        const double r = rect.width() / 2 * 0.62;
        const QPolygonF diamond({{c.x(), c.y() - r}, {c.x() + r, c.y()}, {c.x(), c.y() + r}, {c.x() - r, c.y()}});
        painter.setPen(QPen(defeated ? GOLD_COLOR : QColor(110, 104, 92), std::max(1.0, r / 4)));
        painter.setBrush(defeated ? QBrush(QColor(214, 184, 112)) : QBrush(Qt::NoBrush));
        painter.drawPolygon(diamond);
        painter.restore();
    }
}

WorldProgressWidget::WorldProgressWidget(WorldPage page, QWidget* parent): QWidget(parent), m_page(page) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    for (auto& scroll : m_scrolls) scroll.setContentDrag(true);
}

WorldProgressWidget::~WorldProgressWidget() = default;

void WorldProgressWidget::setCharacter(const fssm::parse::er::ERCharacterInfo* charInfo) {
    const int index = charInfo != nullptr ? charInfo->index : -1;
    if (index != m_index) {
        for (auto& scroll : m_scrolls) scroll.reset();
        m_clickedTarget = m_clickedValue = m_markedTarget = -1;
    }
    m_index = index;
    m_hasCharacter = charInfo != nullptr;
    m_gracesDiscovered = charInfo != nullptr ? charInfo->gracesDiscovered : std::vector<bool>{};
    m_bossesDefeated = charInfo != nullptr ? charInfo->bossesDefeated : std::vector<bool>{};
    m_npcStates = charInfo != nullptr ? charInfo->npcStates : std::vector<NpcState>{};
    m_npcStages = charInfo != nullptr ? charInfo->npcStages : std::vector<std::string_view>{};
    m_npcStepsDone = charInfo != nullptr ? charInfo->npcStepsDone : std::vector<bool>{};
    m_endings = charInfo != nullptr ? charInfo->endings : std::vector<EndingState>{};
    if (m_page == WorldPage::Pickups) {
        m_pickupRows = m_gracesDiscovered.empty() ? std::vector<Row>{} : pickupRows(charInfo->pickupsCollected);
    }
    update();
}

void WorldProgressWidget::paintEvent(QPaintEvent* event) {
    using fssm::parse::er::BOSS_AREAS;
    using fssm::parse::er::BOSSES;
    using fssm::parse::er::GRACE_AREAS;
    using fssm::parse::er::GRACES;

    QPainter painter(this);
    painter.setClipRect(event->rect());
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QRect r = rect();
    const double s = FIXED_SCALE;
    const auto px = [s](double v) { return int(std::round(v * s)); };

    m_tooltips.clear();
    m_areaLinks.clear();
    if (!m_hasCharacter || m_gracesDiscovered.empty()) {
        for (auto& scroll : m_scrolls) scroll.clear();
        painter.setFont(serifFont(px(18)));
        drawText(painter, r, Qt::AlignCenter,
                 m_hasCharacter ? "World progress is not available for this character" : "No character selected",
                 DIM_TEXT_COLOR);
        return;
    }

    const int gap = px(16);
    const int columnW = (r.width() - gap) / 2;
    const int titleH = px(34);
    const int areaH = px(28);
    const int lineH = px(24);
    const int detailH = px(16);
    const int stepH = px(19);
    const int itemH = px(21);
    const int linkH = px(19);
    const int iconSize = px(18);

    const auto rowHeight = [&](const Row& row, bool first) {
        return row.kind == RowKind::Area ? (first ? 0 : px(8)) + areaH
             : row.kind == RowKind::Step ? stepH
             : row.kind == RowKind::AreaLink ? linkH
             : (row.kind == RowKind::PickupItem ? itemH : lineH) + (row.detail.isEmpty() ? 0 : detailH);
    };
    const auto columnHeight = [&](const std::vector<Row>& rows) {
        int h = 0;
        for (size_t i = 0; i < rows.size(); ++i) h += rowHeight(rows[i], i == 0);
        return h;
    };
    // A titled pane whose lists (one, or a long one split in two side by side) scroll together.
    // Without a frame only its title and rows are drawn. showTop: a row's position to
    // scroll into view.
    const auto drawPaneLists = [&](const QRect& pane, const std::vector<std::vector<Row>>& lists, int column,
                                   const QString& title, const QString& value, bool framed = true, int showTop = -1) {
        if (framed) drawPane(painter, pane);
        const QRect titleRect(pane.left() + px(12), pane.top() + px(6), pane.width() - px(24), titleH);
        painter.setFont(serifFont(px(19)));
        drawText(painter, titleRect, Qt::AlignLeft | Qt::AlignVCenter, title);
        drawText(painter, titleRect, Qt::AlignRight | Qt::AlignVCenter, value);
        drawRule(painter, titleRect.left(), titleRect.right(), titleRect.bottom(), 200);

        const QRect list(pane.left() + px(8), titleRect.bottom() + px(8), pane.width() - px(16),
                         std::max(0, pane.bottom() - titleRect.bottom() - px(14)));
        PaintedScroll& scroll = m_scrolls[column];
        int contentH = 0;
        for (const auto& rows : lists) contentH = std::max(contentH, columnHeight(rows));
        const int barW = std::max(2, px(3));
        scroll.setGeometry(list, QRect(list.right() - barW, list.top(), barW, list.height()), contentH);
        scroll.setStep(3 * lineH);
        if (showTop >= 0) {
            if (showTop < scroll.value()) {
                scroll.setValue(showTop);
            } else if (showTop + linkH > scroll.value() + list.height()) {
                scroll.setValue(showTop + linkH - list.height());
            }
        }

        painter.save();
        painter.setClipRect(list.adjusted(0, 0, 0, 1), Qt::IntersectClip);
        const int scrollBarW = scroll.scrollable() ? px(10) : 0;
        const int listW = (list.width() - scrollBarW - gap * int(lists.size() - 1)) / int(lists.size());
        for (size_t l = 0; l < lists.size(); ++l) {
            const std::vector<Row>& rows = lists[l];
            const int listLeft = list.left() + int(l) * (listW + gap);
            int y = list.top() - scroll.value();
            for (size_t i = 0; i < rows.size(); ++i) {
                const Row& row = rows[i];
                const int h = rowHeight(row, i == 0);
                const QRect full(listLeft, y, listW, h);
                y += h;
                if (full.bottom() < list.top() || full.top() > list.bottom()) continue;
                if (!row.tooltip.isEmpty()) m_tooltips.push_back({full.intersected(list), row.tooltip});
                if (row.kind == RowKind::AreaLink) {
                    // The area in view is brighter, the entry under the pointer gold.
                    m_areaLinks.push_back({full.intersected(list), row.target});
                    painter.setFont(serifFont(px(12)));
                    const int valueW = QFontMetrics(painter.font()).horizontalAdvance(row.value) + px(10);
                    const QColor color = row.target == m_hoverTarget ? GOLD_COLOR
                        : row.done ? TEXT_COLOR : DIM_TEXT_COLOR;
                    drawText(painter, full.adjusted(px(4), 0, -valueW, 0), Qt::AlignLeft | Qt::AlignVCenter, row.text,
                             color);
                    drawText(painter, full.adjusted(0, 0, -px(4), 0), Qt::AlignRight | Qt::AlignVCenter, row.value,
                             color);
                    continue;
                }
                if (row.kind == RowKind::Area) {
                    const QRect line(full.left(), full.bottom() - areaH + 1, full.width(), areaH);
                    painter.setFont(serifFont(px(16)));
                    const int valueW = QFontMetrics(painter.font()).horizontalAdvance(row.value) + px(10);
                    drawText(painter, line.adjusted(px(4), 0, -valueW, 0), Qt::AlignLeft | Qt::AlignVCenter, row.text,
                             GOLD_COLOR);
                    drawText(painter, line.adjusted(0, 0, -px(4), 0), Qt::AlignRight | Qt::AlignVCenter, row.value,
                             GOLD_COLOR);
                    drawRule(painter, line.left(), line.right(), line.bottom() - 1, 110);
                    continue;
                }
                if (row.kind == RowKind::Step) {
                    // A smaller line per step, indented to the NPC's name.
                    const int left = full.left() + px(10) + iconSize + px(10);
                    const QRectF box(left, full.center().y() - px(14) / 2.0, px(14), px(14));
                    drawStepMark(painter, box, row.done);
                    painter.setFont(serifFont(px(13)));
                    const int textLeft = int(box.right()) + px(6);
                    drawText(painter, QRect(textLeft, full.top(), full.right() - textLeft - px(4), full.height()),
                             Qt::AlignLeft | Qt::AlignVCenter, row.text, row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
                    continue;
                }
                const QRect line(full.left(), full.top(), full.width(), row.kind == RowKind::PickupItem ? itemH : lineH);
                const QRectF icon(line.left() + px(10), line.center().y() - iconSize / 2.0, iconSize, iconSize);
                if (row.kind == RowKind::Grace) {
                    drawGraceMark(painter, icon, row.done);
                } else if (row.kind == RowKind::Boss || row.kind == RowKind::Ending) {
                    drawBossMark(painter, icon, row.done);
                } else if (row.kind == RowKind::Pickup) {
                    drawStepMark(painter, icon, row.done);
                } else if (row.kind == RowKind::Npc) {
                    drawNpcMark(painter, icon, row.npc);
                }
                painter.setFont(serifFont(px(15)));
                const int textLeft = int(icon.right()) + px(10);
                int textRight = line.right();
                if (!row.value.isEmpty()) {
                    drawText(painter, QRect(textLeft, line.top(), line.right() - textLeft - px(4), line.height()),
                             Qt::AlignRight | Qt::AlignVCenter, row.value,
                             row.npc == NpcState::Hostile ? HOSTILE_COLOR
                             : row.kind == RowKind::Ending && !row.done ? GOLD_COLOR : DIM_TEXT_COLOR);
                    textRight -= QFontMetrics(painter.font()).horizontalAdvance(row.value) + px(14);
                }
                drawText(painter, QRect(textLeft, line.top(), textRight - textLeft, line.height()),
                         Qt::AlignLeft | Qt::AlignVCenter, row.text, row.done ? TEXT_COLOR : DIM_TEXT_COLOR);
                if (!row.detail.isEmpty()) {
                    painter.setFont(serifFont(px(12)));
                    drawText(painter, QRect(textLeft, line.bottom() - px(3), full.right() - textLeft - px(4), detailH),
                             Qt::AlignLeft | Qt::AlignTop, row.detail, row.done ? GOLD_COLOR : DIM_TEXT_COLOR);
                }
            }
        }
        painter.restore();

        // Thin scroll bar along the right edge, like the inventory grid's.
        scroll.paint(painter, QColor(0, 0, 0, 120), GOLD_COLOR);
    };

    if (m_page == WorldPage::Graces) {
        // One pane across the page, the regions in two balanced lists when it is wide enough.
        m_scrolls[1].clear();
        int graceCount = 0;
        const std::vector<Row> graces = groupedRows(GRACES, GRACE_AREAS, m_gracesDiscovered, RowKind::Grace, graceCount);
        std::vector<std::vector<Row>> lists = {graces};
        if (r.width() >= px(560)) {
            // Split at the region start closest to the middle.
            const int half = columnHeight(graces) / 2;
            size_t split = 0;
            int best = INT_MAX;
            int y = 0;
            for (size_t i = 0; i < graces.size(); ++i) {
                if (graces[i].kind == RowKind::Area && i > 0 && std::abs(y - half) < best) {
                    best = std::abs(y - half);
                    split = i;
                }
                y += rowHeight(graces[i], i == 0);
            }
            if (split > 0) {
                lists = {std::vector<Row>(graces.begin(), graces.begin() + split),
                         std::vector<Row>(graces.begin() + split, graces.end())};
            }
        }
        drawPaneLists(r, lists, 0, "Sites of Grace", count(graceCount, int(GRACES.size())));
        return;
    }

    if (m_page == WorldPage::Pickups) {
        std::vector<Row> index;
        int y = 0;
        int done = 0;
        int total = 0;
        int indexW = 0;
        const QFontMetrics fm(serifFont(px(12)));
        for (size_t i = 0; i < m_pickupRows.size(); ++i) {
            const Row& row = m_pickupRows[i];
            if (row.kind == RowKind::Area) {
                Row link{RowKind::AreaLink, row.text, row.value};
                link.target = y;
                index.push_back(link);
                indexW = std::max(indexW, fm.horizontalAdvance(row.text) + fm.horizontalAdvance(row.value));
            } else if (row.kind == RowKind::Pickup) {
                done += row.done;
                ++total;
            }
            y += rowHeight(row, i == 0);
        }
        // The index, without a frame, only as wide as its entries; the list takes the rest.
        // The list first, so the index can mark the area at its top: the last one that
        // starts at or above it, or the one just clicked while the list stays put.
        indexW += px(4 + 24 + 4 + 10 + 16);
        drawPaneLists(QRect(r.left() + indexW + gap, r.top(), r.width() - indexW - gap, r.height()), {m_pickupRows}, 1,
                      "Pickups", count(done, total));
        const int value = m_scrolls[1].value();
        size_t current = 0;
        for (size_t i = 0; i < index.size(); ++i) {
            if (index[i].target <= value + px(8)) current = i;
        }
        for (size_t i = 0; i < index.size() && value == m_clickedValue; ++i) {
            if (index[i].target == m_clickedTarget) current = i;
        }
        // A newly marked entry is scrolled into view; otherwise the index scrolls freely.
        int showTop = -1;
        if (!index.empty()) {
            index[current].done = true;
            if (index[current].target != m_markedTarget) {
                m_markedTarget = index[current].target;
                showTop = int(current) * linkH;
            }
        }
        drawPaneLists(QRect(r.left(), r.top(), indexW, r.height()), {index}, 0, "Areas", "", false, showTop);
        return;
    }

    int bossCount = 0;
    const std::vector<Row> bosses = groupedRows(BOSSES, BOSS_AREAS, m_bossesDefeated, RowKind::Boss, bossCount);
    // The pane's title names the NPCs, so their list starts without its heading.
    std::vector<Row> npcs = npcRows(m_npcStates, m_npcStages, m_npcStepsDone);
    npcs.erase(npcs.begin());
    const std::vector<Row> endings = endingRows(m_endings);
    npcs.insert(npcs.end(), endings.begin(), endings.end());
    drawPaneLists(QRect(r.left(), r.top(), columnW, r.height()), {bosses}, 0,
                  "Bosses", count(bossCount, int(BOSSES.size())));
    drawPaneLists(QRect(r.left() + columnW + gap, r.top(), columnW, r.height()), {npcs}, 1, "NPCs", "");
}

void WorldProgressWidget::wheelEvent(QWheelEvent* event) {
    const int column = m_page == WorldPage::Graces || event->position().toPoint().x() < m_scrolls[1].viewport().left() ? 0 : 1;
    m_scrolls[column].wheel(event, true);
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

void WorldProgressWidget::mousePressEvent(QMouseEvent* event) {
    // An entry of the pickups' area index scrolls the list to its area.
    const int target = event->button() == Qt::LeftButton ? areaLinkAt(event->position().toPoint()) : -1;
    if (target >= 0) {
        m_scrolls[1].setValue(target);
        m_clickedTarget = target;
        m_clickedValue = m_scrolls[1].value();
        update();
        return;
    }
    for (auto& scroll : m_scrolls) {
        if (scroll.mousePress(event)) return;
    }
    QWidget::mousePressEvent(event);
}

void WorldProgressWidget::mouseMoveEvent(QMouseEvent* event) {
    bool used = false;
    for (auto& scroll : m_scrolls) used = scroll.mouseMove(event) || used;
    if (!used && m_page == WorldPage::Pickups && event->buttons() == Qt::NoButton) {
        const int hover = areaLinkAt(event->position().toPoint());
        if (hover != m_hoverTarget) {
            if (hover >= 0) {
                setCursor(Qt::PointingHandCursor);
            } else {
                unsetCursor();
            }
            m_hoverTarget = hover;
            update();
        }
    }
    if (!used) QWidget::mouseMoveEvent(event);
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
        unsetCursor();
        update();
    }
    QWidget::leaveEvent(event);
}
}
