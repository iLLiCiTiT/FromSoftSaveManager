#include "WorldProgress.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QRadialGradient>
#include <QToolTip>
#include <QWheelEvent>
#include <climits>
#include <cstdlib>

#include "../../parse/Sekiro/WorldProgress.h"

namespace fssm::ui::sekiro {
namespace {
    // Frame, fonts and rows keep one size (the look at the default window size);
    // resizing only changes how much fits.
    constexpr double FIXED_SCALE = 0.89;

    // Ink of the pickups' area index on the light board: the area in view, the other
    // entries and the one under the pointer.
    const QColor INDEX_CURRENT_COLOR(26, 24, 20);
    const QColor INDEX_COLOR(26, 24, 20, 150);
    const QColor INDEX_HOVER_COLOR(168, 92, 0);

    enum class RowKind {
        Area,       // travel menu area or panel section with its count
        Idol,
        Boss,
        Tool,       // prosthetic tool
        Npc,        // name, state on the right
        Stage,      // the NPC's questline stage
        Step,       // a progress step of the NPC
        Pickup,     // a pickup's first item, its seal set when picked up
        PickupItem, // another item of the pickup above
        Dropper,    // who drops the pickup above
        AreaLink,   // entry of the pickups' area index; done marks the area in view
    };

    struct Row {
        RowKind kind;
        QString text;
        QString value;
        bool done = false;
        QString tooltip = {};
        int target = 0;     // AreaLink: where its area starts in the pickups list
    };

    QString label(std::string_view text) {
        return QString::fromUtf8(text.data(), int(text.size()));
    }

    QString count(int done, int total) {
        return QString("%1/%2").arg(done).arg(total);
    }

    bool isSet(const std::vector<bool>& values, size_t i) {
        return i < values.size() && values[i];
    }

    // Rows of one list grouped by area, and how many of its entries are done.
    template <typename Entries>
    std::vector<Row> groupedRows(const Entries& entries, const std::vector<bool>& done, RowKind kind, int& doneCount) {
        using fssm::parse::sekiro::AREAS;
        std::vector<Row> rows;
        doneCount = 0;
        for (size_t area = 0; area < AREAS.size(); ++area) {
            std::vector<Row> group;
            int areaDone = 0;
            for (size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].area != area) continue;
                group.push_back({kind, label(entries[i].name), "", isSet(done, i)});
                areaDone += isSet(done, i);
            }
            if (group.empty()) continue;
            rows.push_back({RowKind::Area, label(AREAS[area]), count(areaDone, int(group.size()))});
            rows.insert(rows.end(), group.begin(), group.end());
            doneCount += areaDone;
        }
        return rows;
    }

    // Prosthetic tools found, under their own heading.
    std::vector<Row> toolRows(const std::vector<bool>& toolsFound) {
        using fssm::parse::sekiro::PROSTHETIC_TOOLS;
        std::vector<Row> rows;
        int found = 0;
        for (size_t i = 0; i < PROSTHETIC_TOOLS.size(); ++i) found += isSet(toolsFound, i);
        rows.push_back({RowKind::Area, "Prosthetic Tools", count(found, int(PROSTHETIC_TOOLS.size()))});
        for (size_t i = 0; i < PROSTHETIC_TOOLS.size(); ++i) {
            rows.push_back({RowKind::Tool, label(PROSTHETIC_TOOLS[i].name), "", isSet(toolsFound, i)});
        }
        return rows;
    }

    // Every NPC with its state, current stage and steps; met counts the NPCs whose state is known.
    std::vector<Row> npcRows(const std::vector<fssm::parse::sekiro::NpcState>& states,
                             const std::vector<std::string_view>& stages, const std::vector<bool>& dragonrot,
                             const std::vector<bool>& stepsDone, int& met) {
        using fssm::parse::sekiro::NPC_STEPS;
        using fssm::parse::sekiro::NPCS;
        using fssm::parse::sekiro::NpcState;
        std::vector<Row> rows;
        met = 0;
        for (size_t i = 0; i < NPCS.size(); ++i) met += i < states.size() && states[i] != NpcState::Unknown;
        for (size_t i = 0; i < NPCS.size(); ++i) {
            const NpcState state = i < states.size() ? states[i] : NpcState::Unknown;
            const QString value = state == NpcState::Dead      ? "Dead or gone"
                                : state == NpcState::Hostile   ? "Hostile"
                                : isSet(dragonrot, i)          ? "Dragonrot"
                                : state == NpcState::Unknown   ? "Not met"
                                                               : "";
            rows.push_back({RowKind::Npc, label(NPCS[i].name), value, state != NpcState::Unknown});
            if (i < stages.size() && !stages[i].empty()) rows.push_back({RowKind::Stage, label(stages[i])});
            for (size_t s = 0; s < NPC_STEPS.size(); ++s) {
                if (NPC_STEPS[s].npcFlag != NPCS[i].firstFlag) continue;
                rows.push_back({RowKind::Step, label(NPC_STEPS[s].text), "", isSet(stepsDone, s)});
            }
        }
        return rows;
    }

    bool isDrop(const fssm::parse::sekiro::Pickup& pickup) {
        return pickup.dropperId != 0;
    }

    // Hover text of a pickup: where and how it is obtained.
    QString pickupTooltip(const fssm::parse::sekiro::Pickup& pickup) {
        using fssm::parse::sekiro::PICKUP_AREAS;
        using fssm::parse::sekiro::PickupSource;
        const QString dropper = label(pickup.dropper);
        const bool npc = pickup.source == PickupSource::NpcDrop || pickup.source == PickupSource::NpcGiftOrDrop;
        QStringList lines;
        // The NPCs' "area" is only a heading of the list.
        if (pickup.area < PICKUP_AREAS.size() && !npc) lines.append(label(PICKUP_AREAS[pickup.area]));
        switch (pickup.source) {
            case PickupSource::Ground: lines.append("On the ground"); break;
            case PickupSource::Chest: lines.append("In a chest"); break;
            case PickupSource::BirdNest: lines.append("In a bird's nest"); break;
            case PickupSource::Underwater: lines.append("Underwater"); break;
            case PickupSource::BossDrop: lines.append(QString("Dropped by %1 when defeated").arg(dropper)); break;
            case PickupSource::EnemyDrop:
            case PickupSource::NpcDrop: lines.append(QString("Dropped by %1 when killed").arg(dropper)); break;
            case PickupSource::NpcGiftOrDrop:
                lines.append(QString("Given by %1, or dropped when killed").arg(dropper));
                break;
        }
        if (!pickup.note.empty()) lines.append(label(pickup.note));
        return lines.join("\n");
    }

    // World pickups grouped by area; the pickups one kill drops count as one. Each item is on
    // its own row, only the first with the seal, which is set once every item was picked up;
    // a drop has the dropper's name under its last item.
    std::vector<Row> pickupRows(const std::vector<bool>& collected, int& doneCount, int& pickupCount) {
        using fssm::parse::sekiro::PICKUP_AREAS;
        using fssm::parse::sekiro::PICKUP_ITEMS;
        using fssm::parse::sekiro::PICKUPS;
        std::vector<Row> rows;
        doneCount = 0;
        pickupCount = 0;
        for (size_t area = 0; area < PICKUP_AREAS.size(); ++area) {
            std::vector<Row> group;
            int areaDone = 0;
            int areaCount = 0;
            size_t end = 0;
            for (size_t i = 0; i < PICKUPS.size(); i = end) {
                end = i + 1;
                if (PICKUPS[i].area != area) continue;
                // For a drop, with the ones the same kill drops after it.
                while (isDrop(PICKUPS[i]) && end < PICKUPS.size() && PICKUPS[end].area == area
                       && PICKUPS[end].dropperId == PICKUPS[i].dropperId) {
                    ++end;
                }
                bool done = true;
                for (size_t p = i; p < end; ++p) done = done && isSet(collected, p);
                const QString tooltip = pickupTooltip(PICKUPS[i]);
                RowKind kind = RowKind::Pickup;
                for (size_t p = i; p < end; ++p) {
                    for (size_t item = 0; item < PICKUPS[p].itemCount; ++item) {
                        const size_t index = PICKUPS[p].firstItem + item;
                        if (index >= PICKUP_ITEMS.size()) break;
                        const auto& entry = PICKUP_ITEMS[index];
                        group.push_back({kind, label(entry.name),
                                         entry.amount > 1 ? QString("x%1").arg(entry.amount) : QString(), done, tooltip});
                        kind = RowKind::PickupItem;
                    }
                }
                if (isDrop(PICKUPS[i])) {
                    QString dropper = label(PICKUPS[i].dropper);
                    if (!dropper.isEmpty()) dropper[0] = dropper[0].toUpper();
                    group.push_back({RowKind::Dropper, dropper, "", done, tooltip});
                }
                areaDone += done;
                ++areaCount;
            }
            if (group.empty()) continue;
            rows.push_back({RowKind::Area, label(PICKUP_AREAS[area]), count(areaDone, areaCount)});
            rows.insert(rows.end(), group.begin(), group.end());
            doneCount += areaDone;
            pickupCount += areaCount;
        }
        return rows;
    }

    // Sculptor's Idol: a seated figure, its ember lit once the idol is found.
    void drawIdolMark(QPainter& painter, const QRectF& rect, bool found) {
        painter.save();
        const QPointF c = rect.center();
        const double r = rect.width() / 2;
        if (found) {
            QRadialGradient glow(c, r);
            glow.setColorAt(0.0, QColor(255, 210, 120, 230));
            glow.setColorAt(0.55, QColor(ORANGE_COLOR.red(), ORANGE_COLOR.green(), ORANGE_COLOR.blue(), 150));
            glow.setColorAt(1.0, QColor(ORANGE_COLOR.red(), ORANGE_COLOR.green(), ORANGE_COLOR.blue(), 0));
            painter.setPen(Qt::NoPen);
            painter.setBrush(glow);
            painter.drawEllipse(c, r, r);
        }
        const QColor ink = found ? QColor(40, 30, 22) : QColor(70, 66, 60, 200);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawEllipse(QPointF(c.x(), c.y() - r * 0.42), r * 0.2, r * 0.2);                     // head
        painter.drawRoundedRect(QRectF(c.x() - r * 0.36, c.y() - r * 0.2, r * 0.72, r * 0.6), r * 0.2, r * 0.2);
        painter.drawRoundedRect(QRectF(c.x() - r * 0.56, c.y() + r * 0.32, r * 1.12, r * 0.24), r * 0.1, r * 0.1);
        painter.restore();
    }

    constexpr char16_t DEFEATED_SEAL = 0x8A0E;      // 討, "struck down"
    constexpr char16_t OBTAINED_SEAL = 0x5F97;      // 得, "obtained"

    // Red seal stamped on defeated bosses and things done, an empty ink frame otherwise.
    void drawSeal(QPainter& painter, const QRectF& rect, bool done, char16_t character = DEFEATED_SEAL) {
        painter.save();
        const QRectF seal = rect.adjusted(rect.width() * 0.12, rect.height() * 0.12,
                                          -rect.width() * 0.12, -rect.height() * 0.12);
        const double radius = seal.width() * 0.14;
        if (done) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(196, 36, 24, 235));
            painter.drawRoundedRect(seal, radius, radius);
            QFont font;
            font.setFamilies({"SimSun", "MingLiU", "Yu Gothic"});
            font.setPixelSize(std::max(6, int(seal.height() * 0.8)));
            painter.setFont(font);
            painter.setPen(QColor(255, 236, 220));
            painter.drawText(seal, Qt::AlignCenter, QString(QChar(character)));
        } else {
            painter.setPen(QPen(QColor(70, 66, 60, 200), std::max(1.0, seal.width() / 10)));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(seal, radius, radius);
        }
        painter.restore();
    }
}

WorldProgressWidget::WorldProgressWidget(WorldPage page, QWidget* parent): QWidget(parent), m_page(page) {
    setAttribute(Qt::WA_TranslucentBackground, true);
    for (auto& scroll : m_scrolls) scroll.setContentDrag(true);
    if (page == WorldPage::Pickups) setMouseTracking(true);
}

void WorldProgressWidget::setProgress(const fssm::parse::sekiro::SekiroCharacterInfo& character) {
    if (character.idolsFound != m_idolsFound || character.bossesDefeated != m_bossesDefeated
        || character.npcStepsDone != m_npcStepsDone || character.npcStages != m_npcStages
        || character.npcDragonrot != m_npcDragonrot || character.pickupsCollected != m_pickupsCollected) {
        for (auto& scroll : m_scrolls) scroll.reset();
        m_clickedTarget = -1;
        m_clickedValue = -1;
        m_markedTarget = -1;
    }
    m_idolsFound = character.idolsFound;
    m_bossesDefeated = character.bossesDefeated;
    m_toolsFound = character.prostheticToolsFound;
    m_npcStates = character.npcStates;
    m_npcStages = character.npcStages;
    m_npcDragonrot = character.npcDragonrot;
    m_npcStepsDone = character.npcStepsDone;
    m_pickupsCollected = character.pickupsCollected;
    update();
}

void WorldProgressWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    m_cache.clear();
}

void WorldProgressWidget::paintEvent(QPaintEvent* event) {
    using fssm::parse::sekiro::BOSSES;
    using fssm::parse::sekiro::IDOLS;
    using fssm::parse::sekiro::NPCS;

    QPainter painter(this);
    painter.setClipRect(event->rect());
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    m_tooltips.clear();
    m_areaLinks.clear();
    const QRect r = rect();
    const double s = FIXED_SCALE;
    const auto px = [s](double v) { return int(std::round(v * s)); };

    const int leftW = int(r.width() * 0.52);
    const int headerH = px(22);
    const int areaH = px(30);
    const int lineH = px(26);
    const int iconSize = px(20);
    const int stageH = px(19);
    const int stepH = px(21);

    // Label over the board, like the inventory's category label.
    const auto drawBoardHeader = [&](const QRect& header, const QString& text) {
        painter.setOpacity(0.55);
        const QRect headerBar = header.adjusted(0, 0, -header.width() / 3, 0);
        painter.drawPixmap(headerBar.topLeft(), m_cache.get(":/sekiro_images/header_bar", headerBar.size()));
        painter.setOpacity(1.0);
        painter.setFont(serifFont(px(16)));
        drawShadowText(painter, header.adjusted(px(14), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text);
    };

    const auto rowHeight = [&](const Row& row, bool first) {
        switch (row.kind) {
            case RowKind::Area: return (first ? 0 : px(6)) + areaH;
            case RowKind::Dropper:
            case RowKind::Stage: return stageH;
            case RowKind::AreaLink:
            case RowKind::Step: return stepH;
            default: return lineH;
        }
    };
    const auto columnHeight = [&](const std::vector<Row>& rows) {
        int h = 0;
        for (size_t i = 0; i < rows.size(); ++i) h += rowHeight(rows[i], i == 0);
        return h;
    };
    // Rows on the board (dark ink) or in the detail panel (light text); a long list on the
    // board may be split into columns side by side, scrolling together. showRow is a row
    // of the first column to scroll into view.
    const auto drawRows = [&](const std::vector<std::vector<Row>>& columns, int scrollIndex, const QRect& list,
                              bool board, int showRow = -1) {
        PaintedScroll& scroll = m_scrolls[scrollIndex];
        int contentH = 0;
        for (const auto& rows : columns) contentH = std::max(contentH, columnHeight(rows));
        const int barW = std::max(2, px(3));
        scroll.setGeometry(list, QRect(list.right() - barW, list.top() + px(4), barW, std::max(0, list.height() - px(8))),
                           contentH);
        scroll.setStep(3 * lineH);
        scroll.setMinimumThumbHeight(px(18));
        if (showRow >= 0) {
            const std::vector<Row>& rows = columns.front();
            int top = 0;
            for (int i = 0; i < showRow; ++i) top += rowHeight(rows[i], i == 0);
            const int bottom = top + rowHeight(rows[showRow], showRow == 0);
            if (top < scroll.value()) {
                scroll.setValue(top);
            } else if (bottom > scroll.value() + list.height()) {
                scroll.setValue(bottom - list.height());
            }
        }

        painter.save();
        painter.setClipRect(list, Qt::IntersectClip);
        const int gap = px(16);
        const int n = int(columns.size());
        const int columnW = n == 1 ? list.width() : (list.width() - px(10) - gap * (n - 1)) / n;
        for (int c = 0; c < n; ++c) {
            const std::vector<Row>& rows = columns[c];
            int y = list.top() - scroll.value();
            for (size_t i = 0; i < rows.size(); ++i) {
                const Row& row = rows[i];
                const int h = rowHeight(row, i == 0);
                const QRect full(list.left() + c * (columnW + gap), y, columnW, h);
                y += h;
                if (full.bottom() < list.top() || full.top() > list.bottom()) continue;
                if (!row.tooltip.isEmpty()) m_tooltips.push_back({full.intersected(list), row.tooltip});
                if (row.kind == RowKind::AreaLink) {
                    // The area in view stands out, the entry under the pointer is gold.
                    m_areaLinks.push_back({full.intersected(list), row.target});
                    painter.setFont(serifFont(px(13)));
                    const QColor color = row.target == m_hoverTarget ? INDEX_HOVER_COLOR
                                       : row.done                    ? INDEX_CURRENT_COLOR
                                                                     : INDEX_COLOR;
                    const QRect line = full.adjusted(px(14), 0, -px(10), 0);
                    painter.setPen(color);
                    painter.drawText(line, Qt::AlignLeft | Qt::AlignVCenter, row.text);
                    painter.drawText(line, Qt::AlignRight | Qt::AlignVCenter, row.value);
                    continue;
                }
                if (row.kind == RowKind::Area) {
                    // Ink stroke like the inventory's item rows, area name and count on it.
                    const QRect stroke(full.left() + px(10), full.bottom() - areaH + 1 + px(2), full.width() - px(10),
                                       areaH - px(4));
                    painter.drawPixmap(stroke.topLeft(), m_cache.get(":/sekiro_images/item_row", stroke.size()));
                    painter.setFont(serifFont(px(16)));
                    const QFontMetrics fm(painter.font());
                    const int valueW = fm.horizontalAdvance(row.value) + px(10);
                    drawShadowText(painter, stroke.adjusted(px(16), 0, -valueW - px(22), 0), Qt::AlignLeft | Qt::AlignVCenter,
                                   row.text);
                    drawShadowText(painter, stroke.adjusted(0, 0, -px(26), 0), Qt::AlignRight | Qt::AlignVCenter, row.value);
                    continue;
                }
                if (row.kind == RowKind::Npc) {
                    // Name with the state on the right, like a boss row without its seal.
                    painter.setFont(serifFont(px(13)));
                    const QFontMetrics fm(painter.font());
                    const int valueW = row.value.isEmpty() ? 0 : fm.horizontalAdvance(row.value) + px(10);
                    const QRect value(full.left(), full.top(), full.width() - px(12), full.height());
                    // Hostile in red, Dragonrot in ochre.
                    const QColor valueColor = row.value == "Hostile"     ? QColor(222, 120, 96)
                                            : row.value == "Dragonrot"   ? QColor(214, 176, 92)
                                                                         : QColor(150, 144, 130);
                    drawShadowText(painter, value, Qt::AlignRight | Qt::AlignVCenter, row.value, valueColor);
                    painter.setFont(serifFont(px(15)));
                    const QRect text(full.left() + px(22), full.top(), full.width() - px(34) - valueW, full.height());
                    drawShadowText(painter, text, Qt::AlignLeft | Qt::AlignVCenter,
                                   QFontMetrics(painter.font()).elidedText(row.text, Qt::ElideRight, text.width()),
                                   row.done ? TEXT_COLOR : QColor(150, 144, 130));
                    continue;
                }
                if (row.kind == RowKind::Pickup || row.kind == RowKind::PickupItem || row.kind == RowKind::Dropper) {
                    // Names in one column, only a pickup's first item with a seal.
                    const double markSize = iconSize * 0.8;
                    const QRectF mark(full.left() + px(22), full.center().y() - markSize / 2, markSize, markSize);
                    if (row.kind == RowKind::Pickup) drawSeal(painter, mark, row.done, OBTAINED_SEAL);
                    const int textLeft = int(mark.right()) + px(10);
                    const QRect text(textLeft, full.top(), full.right() - px(12) - textLeft, full.height());
                    const bool dropper = row.kind == RowKind::Dropper;
                    const QColor color = dropper    ? DIM_TEXT_COLOR
                                       : row.done ? TEXT_COLOR
                                                  : QColor(150, 144, 130);
                    painter.setFont(serifFont(px(dropper ? 13 : 15)));
                    const QFontMetrics fm(painter.font());
                    const int valueW = row.value.isEmpty() ? 0 : fm.horizontalAdvance(row.value) + px(10);
                    drawShadowText(painter, text, Qt::AlignRight | Qt::AlignVCenter, row.value, color);
                    drawShadowText(painter, text.adjusted(0, 0, -valueW, 0),
                                   Qt::AlignLeft | (dropper ? Qt::AlignTop : Qt::AlignVCenter),
                                   fm.elidedText(row.text, Qt::ElideRight, text.width() - valueW), color);
                    continue;
                }
                if (row.kind == RowKind::Stage || row.kind == RowKind::Step) {
                    // Under the NPC's name: its current stage, then a small seal per step.
                    painter.setFont(serifFont(px(13)));
                    int textLeft = full.left() + px(34);
                    QColor color = DIM_TEXT_COLOR;
                    if (row.kind == RowKind::Step) {
                        const double markSize = iconSize * 0.7;
                        drawSeal(painter, QRectF(textLeft, full.center().y() - markSize / 2.0, markSize, markSize), row.done);
                        textLeft += int(markSize) + px(7);
                        color = row.done ? TEXT_COLOR : QColor(150, 144, 130);
                    }
                    const QRect text(textLeft, full.top(), full.right() - px(10) - textLeft, full.height());
                    drawShadowText(painter, text, Qt::AlignLeft | Qt::AlignVCenter,
                                   QFontMetrics(painter.font()).elidedText(row.text, Qt::ElideRight, text.width()), color);
                    continue;
                }
                const QRectF icon(full.left() + px(22), full.center().y() - iconSize / 2.0, iconSize, iconSize);
                if (row.kind == RowKind::Idol || row.kind == RowKind::Tool) {
                    drawIdolMark(painter, icon, row.done);
                } else {
                    drawSeal(painter, icon, row.done);
                }
                painter.setFont(serifFont(px(15)));
                const int textLeft = int(icon.right()) + px(10);
                // Dark ink on the board, light text in the panel, like the game.
                const QColor color = board ? (row.done ? QColor(26, 24, 20) : QColor(26, 24, 20, 120))
                                                 : (row.done ? TEXT_COLOR : QColor(150, 144, 130));
                painter.setPen(color);
                const QRect text(textLeft, full.top(), full.right() - textLeft, full.height());
                if (board) {
                    painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
                                     QFontMetrics(painter.font()).elidedText(row.text, Qt::ElideRight, text.width()));
                } else {
                    drawShadowText(painter, text, Qt::AlignLeft | Qt::AlignVCenter, row.text, color);
                }
            }
        }
        painter.restore();

        scroll.paint(painter, QColor(30, 28, 24, 120), QColor(236, 230, 214), 1);
    };

    if (m_page == WorldPage::Idols) {
        // The whole board, the areas in two balanced columns when it is wide enough.
        m_scrolls[1].clear();
        int idolCount = 0;
        const std::vector<Row> idols = groupedRows(IDOLS, m_idolsFound, RowKind::Idol, idolCount);
        const QRect header(r.left() + px(14), r.top(), leftW - px(28), headerH);
        drawBoardHeader(header, QString("Sculptor's Idols  (%1)").arg(count(idolCount, int(IDOLS.size()))));
        const QRect list(r.left(), header.bottom() + 1 + px(8), r.width() - px(16),
                         std::max(0, r.bottom() - header.bottom() - px(10)));
        std::vector<std::vector<Row>> columns = {idols};
        if (r.width() >= px(560)) {
            // Split at the area start closest to the middle.
            const int half = columnHeight(idols) / 2;
            size_t split = 0;
            int best = INT_MAX;
            int y = 0;
            for (size_t i = 0; i < idols.size(); ++i) {
                if (idols[i].kind == RowKind::Area && i > 0 && std::abs(y - half) < best) {
                    best = std::abs(y - half);
                    split = i;
                }
                y += rowHeight(idols[i], i == 0);
            }
            if (split > 0) {
                columns = {std::vector<Row>(idols.begin(), idols.begin() + split),
                           std::vector<Row>(idols.begin() + split, idols.end())};
            }
        }
        drawRows(columns, 0, list, true);
        return;
    }

    // Bosses (with the prosthetic tools) and NPCs, each in a detail panel like the
    // inventory's item details.
    int bossCount = 0;
    std::vector<Row> bosses = groupedRows(BOSSES, m_bossesDefeated, RowKind::Boss, bossCount);
    const std::vector<Row> tools = toolRows(m_toolsFound);
    bosses.insert(bosses.end(), tools.begin(), tools.end());
    int npcsMet = 0;
    const std::vector<Row> npcs = npcRows(m_npcStates, m_npcStages, m_npcDragonrot, m_npcStepsDone, npcsMet);

    // Draws the panel with its title bar and returns the area for its list.
    const auto drawPanel = [&](const QRect& panel, const QString& title) {
        painter.drawPixmap(panel.topLeft(), m_cache.get(":/sekiro_images/detail_panel", panel.size()));
        const QRect inner = panel.adjusted(px(14), px(12), -px(14), -px(14));
        const QRect titleRect(inner.left(), inner.top(), inner.width(), px(32));
        painter.drawPixmap(titleRect.topLeft(), m_cache.get(":/sekiro_images/title_bar", titleRect.size()));
        painter.setFont(serifFont(px(18)));
        drawShadowText(painter, titleRect.adjusted(px(24), 0, -px(24), 0), Qt::AlignCenter, title);
        return QRect(inner.left(), titleRect.bottom() + 1 + px(6), inner.width(),
                     std::max(0, inner.bottom() - titleRect.bottom() - px(6)));
    };
    if (m_page == WorldPage::Pickups) {
        int collected = 0;
        int total = 0;
        const std::vector<Row> rows = pickupRows(m_pickupsCollected, collected, total);
        // The index of the areas, without a panel, only as wide as its entries.
        std::vector<Row> index;
        const QFontMetrics fm(serifFont(px(13)));
        int indexW = 0;
        int y = 0;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].kind == RowKind::Area) {
                index.push_back({RowKind::AreaLink, rows[i].text, rows[i].value, false, "", y});
                indexW = std::max(indexW, px(14) + fm.horizontalAdvance(rows[i].text) + px(24)
                                              + fm.horizontalAdvance(rows[i].value) + px(10));
            }
            y += rowHeight(rows[i], i == 0);
        }
        // The list first, so the index can mark the area at its top: the last one that
        // starts at or above it, or the one just clicked while the list stays put.
        const int panelLeft = r.left() + indexW + px(8);
        const QRect panel(panelLeft, r.top() - px(4), std::max(0, r.right() + 1 - panelLeft), r.height() + px(4));
        drawRows({rows}, 1, drawPanel(panel, QString("Pickups  (%1)").arg(count(collected, total))), false);
        const int value = m_scrolls[1].value();
        size_t current = 0;
        for (size_t i = 0; i < index.size(); ++i) {
            if (index[i].target <= value + px(8)) current = i;
        }
        if (value == m_clickedValue) {
            for (size_t i = 0; i < index.size(); ++i) {
                if (index[i].target == m_clickedTarget) current = i;
            }
        }
        // A newly marked entry is scrolled into view; otherwise the index scrolls freely.
        int showRow = -1;
        if (!index.empty()) {
            index[current].done = true;
            if (index[current].target != m_markedTarget) {
                m_markedTarget = index[current].target;
                showRow = int(current);
            }
        }
        const QRect header(r.left() + px(4), r.top(), indexW - px(4), headerH);
        drawBoardHeader(header, "Areas");
        const QRect list(r.left(), header.bottom() + 1 + px(8), indexW, std::max(0, r.bottom() - header.bottom() - px(10)));
        drawRows({index}, 0, list, true, showRow);
        return;
    }
    const int panelGap = px(8);
    const int panelW = (r.width() - px(4) - panelGap) / 2;
    const QRect bossPanel(r.left() + px(4), r.top() - px(4), panelW, r.height() + px(4));
    const QRect npcPanel(r.right() - panelW + 1, r.top() - px(4), panelW, r.height() + px(4));
    const QRect bossList = drawPanel(bossPanel, QString("Bosses  (%1)").arg(count(bossCount, int(BOSSES.size()))));
    const QRect npcList = drawPanel(npcPanel, QString("NPCs  (%1)").arg(count(npcsMet, int(NPCS.size()))));
    drawRows({bosses}, 0, bossList, false);
    drawRows({npcs}, 1, npcList, false);
}

void WorldProgressWidget::wheelEvent(QWheelEvent* event) {
    const int column = m_page == WorldPage::Idols || event->position().toPoint().x() < m_scrolls[1].viewport().left() ? 0 : 1;
    m_scrolls[column].wheel(event, true);
}

int WorldProgressWidget::areaLinkAt(const QPoint& pos) const {
    for (const auto& [area, target] : m_areaLinks) {
        if (area.contains(pos)) return target;
    }
    return -1;
}

void WorldProgressWidget::setHoverTarget(int target) {
    if (target == m_hoverTarget) return;
    m_hoverTarget = target;
    if (target >= 0) {
        setCursor(Qt::PointingHandCursor);
    } else {
        unsetCursor();
    }
    update();
}

void WorldProgressWidget::mousePressEvent(QMouseEvent* event) {
    // An entry of the pickups' area index scrolls the list to its area.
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
    if (event->buttons() == Qt::NoButton) setHoverTarget(areaLinkAt(event->position().toPoint()));
    if (!used) QWidget::mouseMoveEvent(event);
}

void WorldProgressWidget::mouseReleaseEvent(QMouseEvent* event) {
    bool used = false;
    for (auto& scroll : m_scrolls) used = scroll.mouseRelease(event) || used;
    if (!used) QWidget::mouseReleaseEvent(event);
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
    setHoverTarget(-1);
    for (auto& scroll : m_scrolls) scroll.leave();
    QWidget::leaveEvent(event);
}
}
