#include "DS3Widget.h"

#include <QPainter>
#include <QScrollBar>
#include <QVBoxLayout>
#include <qevent.h>

#include "Painting.h"
#include "../ManageBackupsWidget.h"
#include "../../parse/DS3/Areas.h"

namespace fssm::ui::ds3 {
CharsListModel::CharsListModel(Controller* controller, const QString& saveId, QObject* parent)
    : QStandardItemModel(parent),
    m_saveId(saveId),
    m_controller(controller)
{
    setColumnCount(1);
    QStandardItem* root = invisibleRootItem();
    for (int i = 0; i < 10; ++i) {
        QStandardItem* item = new QStandardItem("");
        item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        item->setData(QVariant(), CharNameRole);
        item->setData(QVariant(i), CharIdRole);
        root->appendRow(item);
    }
}

void CharsListModel::refresh() {
    QStandardItem* root = invisibleRootItem();

    DS3CharInfoResult charsInfo = m_controller->getDs3Characters(m_saveId);
    if (!charsInfo.error.isEmpty()) {
        m_chars.clear();
        for (int i = 0; i < root->rowCount(); ++i) {
            root->child(i)->setText(i == 0 ? charsInfo.error : "");
            root->child(i)->setData(QVariant(), CharNameRole);
        }
        emit refreshed();
        return;
    }
    m_chars = charsInfo.characters;
    for (int i = 0; i < root->rowCount(); ++i) {
        QStandardItem* item = root->child(i);
        const fssm::parse::ds3::DS3CharacterInfo* character = getCharByIdx(i);
        if (character == nullptr) {
            item->setText("");
            item->setData(QVariant(), CharNameRole);
            continue;
        }
        const QString name = QString::fromStdU16String(character->name);
        const auto area = fssm::parse::ds3::findAreaName(character->mapId, character->areaId);
        item->setText(name);
        item->setData(name, CharNameRole);
        item->setData(character->level, CharLevelRole);
        item->setData(QString::fromUtf8(area.data(), int(area.size())), CharAreaRole);
        item->setData(character->playTime, CharPlayTimeRole);
    }
    emit refreshed();
}

const fssm::parse::ds3::DS3CharacterInfo* CharsListModel::getCharByIdx(const int& index) const {
    for (auto& character: m_chars) {
        if (character.index == index) return &character;
    }
    return nullptr;
}
}

namespace {
    QPixmap bonfireIcon() {
        QPixmap pix(26, 26);
        pix.fill(Qt::transparent);
        QPainter painter(&pix);
        fssm::ui::ds3::drawBonfire(painter, QRectF(1, 0, 24, 26), true);
        return pix;
    }

    // Gold diamond, the boss mark of the World Progress lists.
    QPixmap worldProgressIcon() {
        QPixmap pix(26, 26);
        pix.fill(Qt::transparent);
        QPainter painter(&pix);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPolygonF diamond({{13, 4}, {22, 13}, {13, 22}, {4, 13}});
        painter.setPen(QPen(fssm::ui::ds3::GOLD_COLOR, 1.5));
        painter.setBrush(QColor(200, 166, 92));
        painter.drawPolygon(diamond);
        return pix;
    }

    // Ticked square, the pickup mark of the Pickups list.
    QPixmap pickupsIcon() {
        QPixmap pix(26, 26);
        pix.fill(Qt::transparent);
        QPainter painter(&pix);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(fssm::ui::ds3::GOLD_COLOR, 1.5));
        painter.setBrush(QColor(0, 0, 0, 90));
        painter.drawRect(QRectF(5, 5, 16, 16));
        QPen tick(QColor(232, 200, 120), 2.5);
        tick.setCapStyle(Qt::RoundCap);
        tick.setJoinStyle(Qt::RoundJoin);
        painter.setPen(tick);
        painter.drawPolyline(QPolygonF({{8.5, 13.5}, {11.8, 17}, {17.5, 9.2}}));
        return pix;
    }
}

DS3Widget::DS3Widget(Controller* controller, const QString& saveId, QWidget* parent)
    : BaseGameWidget(controller, saveId, parent)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    m_bgPix = QPixmap(":/ds3_images/bg");

    QWidget* viewWrap = new QWidget(this);
    viewWrap->setAttribute(Qt::WA_TranslucentBackground, true);

    m_view = new QListView();
    m_view->setObjectName("ds3_list_view");
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setMouseTracking(true);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Styled in app.qss; the bar is already polished by now, so polish it again with its name.
    QScrollBar* scrollBar = m_view->verticalScrollBar();
    scrollBar->setObjectName("ds3_list_scrollbar");
    scrollBar->style()->unpolish(scrollBar);
    scrollBar->style()->polish(scrollBar);
    m_view->setItemDelegate(new fssm::ui::ds3::CharacterDelegate(m_view));
    auto* loadGameFrame = new fssm::ui::ds3::LoadGameFrame(m_view, viewWrap);

    ManageBackupsButtonsWidget* manageBackupsBtnsWidget = new ManageBackupsButtonsWidget(controller, saveId, viewWrap);
    manageBackupsBtnsWidget->setAttribute(Qt::WA_TranslucentBackground, true);

    m_model = new fssm::ui::ds3::CharsListModel(controller, saveId, m_view);
    m_view->setModel(m_model);

    QVBoxLayout* viewWrapLayout = new QVBoxLayout(viewWrap);
    viewWrapLayout->setContentsMargins(0, 0, 0, 0);
    // Lines the Load Game frame up with the panels below the header tabs.
    viewWrapLayout->addSpacing(4);
    viewWrapLayout->addWidget(loadGameFrame, 1);
    viewWrapLayout->addWidget(manageBackupsBtnsWidget, 0);

    m_charTabs = new fssm::ui::ds3::HeaderTabs(this);
    m_charInfoWidget = new fssm::ui::ds3::CharacterInfoWidget(m_charTabs);
    m_inventoryWidget = new fssm::ui::ds3::InventoryWidget(m_charTabs);
    m_worldWidget = new fssm::ui::ds3::WorldProgressWidget(fssm::ui::ds3::WorldPage::Progress, m_charTabs);
    m_bonfiresWidget = new fssm::ui::ds3::WorldProgressWidget(fssm::ui::ds3::WorldPage::Bonfires, m_charTabs);
    m_pickupsWidget = new fssm::ui::ds3::WorldProgressWidget(fssm::ui::ds3::WorldPage::Pickups, m_charTabs);
    m_charTabs->addTab("Character", "menu_status", m_charInfoWidget);
    m_charTabs->addTab("Inventory", "menu_invetory", m_inventoryWidget);
    m_charTabs->addTab("Progress", worldProgressIcon(), m_worldWidget);
    m_charTabs->addTab("Bonfires", bonfireIcon(), m_bonfiresWidget);
    m_charTabs->addTab("Pickups", pickupsIcon(), m_pickupsWidget);

    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->addWidget(viewWrap, 0);
    layout->addWidget(m_charTabs, 1);

    connect(m_view->selectionModel(), SIGNAL(selectionChanged(const QItemSelection&, const QItemSelection&)),
            this, SLOT(onSelectionChange(const QItemSelection&, const QItemSelection&)));
    connect(m_model, SIGNAL(refreshed()), this, SLOT(onRefresh()));
    connect(manageBackupsBtnsWidget, SIGNAL(showBackupsRequested()), this, SIGNAL(showBackupsRequested()));
}

void DS3Widget::refresh() {
    m_model->refresh();
}

void DS3Widget::showCharacter(const QModelIndex& index) {
    const QVariant charId = index.data(fssm::ui::ds3::CharIdRole);
    const fssm::parse::ds3::DS3CharacterInfo* charInfo = nullptr;
    if (charId.isValid() && !charId.isNull()) charInfo = m_model->getCharByIdx(charId.toInt());
    m_inventoryWidget->setCharacter(charInfo);
    m_charInfoWidget->setCharacter(charInfo);
    m_worldWidget->setCharacter(charInfo);
    m_bonfiresWidget->setCharacter(charInfo);
    m_pickupsWidget->setCharacter(charInfo);
}

void DS3Widget::onRefresh() {
    // Like the game's list, only slots with a character are shown (or the error in row 0).
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QModelIndex index = m_model->index(row, 0);
        const bool hasCharacter = index.data(fssm::ui::ds3::CharNameRole).isValid();
        const bool isError = row == 0 && !hasCharacter && !index.data(Qt::DisplayRole).toString().isEmpty();
        m_view->setRowHidden(row, !hasCharacter && !isError);
    }

    QItemSelectionModel* selModel = m_view->selectionModel();
    const auto selected = selModel->selectedIndexes();
    if (!selected.isEmpty()) {
        showCharacter(selected.first());
        return;
    }
    for (int row = 0; row < m_model->rowCount(); ++row) {
        QModelIndex index = m_model->index(row, 0);
        if (index.data(fssm::ui::ds3::CharNameRole).isValid()) {
            selModel->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
            return;
        }
    }
    m_inventoryWidget->setCharacter(nullptr);
    m_charInfoWidget->setCharacter(nullptr);
    m_worldWidget->setCharacter(nullptr);
    m_bonfiresWidget->setCharacter(nullptr);
    m_pickupsWidget->setCharacter(nullptr);
}

void DS3Widget::onSelectionChange(const QItemSelection& selected, const QItemSelection&) {
    const auto indexes = selected.indexes();
    if (indexes.isEmpty()) {
        m_inventoryWidget->setCharacter(nullptr);
        m_charInfoWidget->setCharacter(nullptr);
        m_worldWidget->setCharacter(nullptr);
        m_bonfiresWidget->setCharacter(nullptr);
        m_pickupsWidget->setCharacter(nullptr);
        return;
    }
    showCharacter(indexes.first());
}

void DS3Widget::paintEvent(QPaintEvent* event) {
    QPainter painter = QPainter(this);
    painter.setClipRect(event->rect());
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(6, 5, 7));
    painter.drawRect(rect());
    QPixmap scaled = m_bgPix.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const int x = (width() - scaled.width()) / 2;
    const int y = (height() - scaled.height()) / 2;
    painter.drawPixmap(x, y, scaled);
}
