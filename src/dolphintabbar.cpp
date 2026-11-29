/*
 * SPDX-FileCopyrightText: 2014 Emmanuel Pescosta <emmanuelpescosta099@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "dolphintabbar.h"
#include <QVariantMap>
#include "dolphin_generalsettings.h"
#include <KLocalizedString>

#include <QDragEnterEvent>
#include <QDrag>
#include <QApplication>
#include <QMouseEvent>
#include <QInputDialog>
#include <QMenu>
#include <QMimeData>
#include <QTimer>
#include <QPainter>
#include <QStyleOptionTab>
#include <QStyleOptionViewItem>
#include <QCursor>
#include <QPixmap>
#include <QLocale>

class PreventFocusWhileHidden : public QObject
{
public:
    PreventFocusWhileHidden(QObject *parent)
        : QObject(parent){};

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        switch (ev->type()) {
        case QEvent::Hide:
            static_cast<QWidget *>(obj)->setFocusPolicy(Qt::NoFocus);
            return false;
        case QEvent::Show:
            static_cast<QWidget *>(obj)->setFocusPolicy(Qt::TabFocus);
            return false;
        default:
            return false;
        }
    };
};

DolphinTabBar::DolphinTabBar(QWidget *parent)
    : QTabBar(parent)
    , m_autoActivationIndex(-1)
{
    setAcceptDrops(true);
    setMouseTracking(true);
    setSelectionBehaviorOnRemove(QTabBar::SelectPreviousTab);
    setMovable(true);
    setTabsClosable(true);

    setFocusPolicy(Qt::NoFocus);
    installEventFilter(new PreventFocusWhileHidden(this));

    m_autoActivationTimer = new QTimer(this);
    m_autoActivationTimer->setSingleShot(true);
    m_autoActivationTimer->setInterval(800);
    connect(m_autoActivationTimer, &QTimer::timeout, this, &DolphinTabBar::slotAutoActivationTimeout);
    connect(GeneralSettings::self(), &GeneralSettings::tabBarChanged, this, &DolphinTabBar::slotTabBarChanged);

    QTimer::singleShot(0, this, &DolphinTabBar::slotTabBarChanged);
}

bool DolphinTabBar::verticalTabs() const
{
    return shape() == RoundedWest || shape() == RoundedEast || shape() == TriangularWest || shape() == TriangularEast;
}

QRect DolphinTabBar::closeRect(int index) const
{
    const QRect r = contentRect(index).intersected(rect());
    return QRect(r.right() - 25, r.center().y() - 9, 18, 18);
}

void DolphinTabBar::refreshGroupLayout()
{
    const auto mode = elideMode();
    setElideMode(mode == Qt::ElideNone ? Qt::ElideRight : Qt::ElideNone);
    setElideMode(mode);
    updateGeometry();
    update();
}

QRect DolphinTabBar::groupHeaderRect(int index) const
{
    if (!verticalTabs() || index < 0 || tabData(index).toMap().value(QStringLiteral("_header")).toString().isEmpty()) return {};
    const QRect r = tabRect(index);
    return QRect(r.x(), r.y(), r.width(), qMax(30, fontMetrics().height() + 12));
}

QRect DolphinTabBar::contentRect(int index) const
{
    QRect r = tabRect(index);
    const QRect header = groupHeaderRect(index);
    if (!header.isEmpty()) r.setTop(header.bottom() + 1);
    return r;
}

void DolphinTabBar::paintEvent(QPaintEvent *event)
{
    if (!verticalTabs()) {
        QTabBar::paintEvent(event);
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < count(); ++i) {
        if (!isTabVisible(i)) continue;
        const auto meta = tabData(i).toMap();
        const QRect header = groupHeaderRect(i);
        if (!header.isEmpty()) {
            const bool pinnedHeader = meta.value(QStringLiteral("_pinnedHeader")).toBool();
            const bool collapsed = meta.value(QStringLiteral("_collapsed")).toBool();
            painter.save();
            const QColor groupColor(meta.value(QStringLiteral("_groupColor")).toString());
            QColor bg = groupColor.isValid() ? groupColor : palette().color(QPalette::WindowText);
            bg.setAlpha(groupColor.isValid() ? 55 : 14);
            painter.setBrush(bg);
            painter.setPen(Qt::NoPen);
            painter.drawRoundedRect(header.adjusted(6, 3, -6, -3), 5, 5);
            if (groupColor.isValid()) {
                painter.setBrush(groupColor);
                painter.drawRoundedRect(QRect(header.left() + 7, header.top() + 6, 3, header.height() - 12), 1.5, 1.5);
            }
            painter.setPen(palette().color(QPalette::WindowText));
            const auto center = header.center();
            if (!pinnedHeader) {
                const int x = header.left() + 15;
                if (collapsed) {
                    painter.drawLine(x-2, center.y()-4, x+2, center.y());
                    painter.drawLine(x+2, center.y(), x-2, center.y()+4);
                } else {
                    painter.drawLine(x-4, center.y()-2, x, center.y()+2);
                    painter.drawLine(x, center.y()+2, x+4, center.y()-2);
                }
            }
            QFont bold = font();
            bold.setBold(true);
            painter.setFont(bold);
            const QIcon groupIcon = QIcon::fromTheme(meta.value(QStringLiteral("_groupIcon")).toString());
            const bool hasIcon = !pinnedHeader && !groupIcon.isNull();
            if (hasIcon) groupIcon.paint(&painter, QRect(header.left() + 26, center.y() - 8, 16, 16));
            const QRect title = header.adjusted(hasIcon ? 47 : 26, 0, -35, 0);
            painter.drawText(title, Qt::AlignVCenter | Qt::AlignLeft,
                painter.fontMetrics().elidedText(meta.value(QStringLiteral("_header")).toString(), Qt::ElideRight, qMax(0, title.width())));
            painter.drawText(header.adjusted(0, 0, -13, 0), Qt::AlignVCenter | Qt::AlignRight,
                QString::number(meta.value(QStringLiteral("_count")).toInt()));
            painter.restore();
        }
        if (meta.value(QStringLiteral("_headerOnly")).toBool()) continue;
        const QRect content = contentRect(i);
        const QRect r = content.adjusted(0, 0, qMin(0, rect().right() - content.right()), 0);
        if (!r.intersects(rect())) {
            continue;
        }
        QStyleOptionViewItem item;
        item.initFrom(this);
        item.rect = r.adjusted(7, 3, -7, -3);
        item.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver);
        if (i == currentIndex()) {
            item.state |= QStyle::State_Selected;
        } else if (r.contains(mapFromGlobal(QCursor::pos())) && underMouse()) {
            item.state |= QStyle::State_MouseOver;
        }
        if (i == currentIndex() || (item.state & QStyle::State_MouseOver)) {
            QColor background = palette().color(QPalette::Highlight);
            background.setAlpha(i == currentIndex() ? 85 : 30);
            painter.save();
            painter.setPen(Qt::NoPen);
            painter.setBrush(background);
            painter.drawRoundedRect(item.rect, 8, 8);
            if (i == currentIndex()) {
                painter.setBrush(palette().color(QPalette::Highlight));
                painter.drawRoundedRect(QRect(item.rect.left(), item.rect.top() + 5, 3, qMax(2, item.rect.height() - 10)), 1.5, 1.5);
            }
            painter.restore();
        }
        const int iconSize = 16;
        const QRect iconRect(r.left() + 12, r.center().y() - iconSize / 2, iconSize, iconSize);
        const QIcon icon = tabIcon(i).isNull()
            ? QIcon::fromTheme(QStringLiteral("folder"), style()->standardIcon(QStyle::SP_DirIcon))
            : tabIcon(i);
        // Recolor the alpha silhouette using the actual tab foreground color.
        QPixmap glyph = icon.pixmap(QSize(iconSize, iconSize), devicePixelRatioF());
        if (!glyph.isNull()) {
            QPainter tint(&glyph);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(glyph.rect(), palette().color(QPalette::WindowText));
            tint.end();
            painter.drawPixmap(iconRect, glyph);
        }
        const bool pinned = meta.value(QStringLiteral("pin")).toBool();
        QColor accent(meta.value(QStringLiteral("color")).toString());
        if (!accent.isValid()) accent = QColor(meta.value(QStringLiteral("_groupColor")).toString());
        if (accent.isValid()) {
            painter.fillRect(QRect(r.left() + 3, r.top() + 5, 3, qMax(1, r.height() - 10)), accent);
        }
        const bool close = GeneralSettings::showCloseButtonOnTabs() && !pinned;
        const QRect textRect = r.adjusted(36, 0, close ? -32 : -8, 0);
        painter.setPen(palette().color(QPalette::WindowText));
        const QString display = (pinned ? (meta.value(QStringLiteral("lock")).toBool() ? QStringLiteral("🔒 ") : QStringLiteral("◆ ")) : QString()) + tabText(i);
        const QString label = fontMetrics().elidedText(display, elideMode(), qMax(0, textRect.width()));
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextShowMnemonic, label);
        if (close && (i == currentIndex() || (underMouse() && r.contains(mapFromGlobal(QCursor::pos()))))) {
            const QRect button = closeRect(i);
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            const QColor foreground = palette().color(QPalette::WindowText);
            if (button.contains(mapFromGlobal(QCursor::pos())) && underMouse()) {
                QColor hover = foreground;
                hover.setAlpha(35);
                painter.setPen(Qt::NoPen);
                painter.setBrush(hover);
                painter.drawRoundedRect(button, 4, 4);
            }
            QPen pen(foreground, 1.5, Qt::SolidLine, Qt::RoundCap);
            painter.setPen(pen);
            const QPoint c = button.center();
            painter.drawLine(c + QPoint(-3, -3), c + QPoint(3, 3));
            painter.drawLine(c + QPoint(-3, 3), c + QPoint(3, -3));
            painter.restore();
        }
    }
}

QSize DolphinTabBar::tabSizeHint(int index) const
{
    if (verticalTabs()) {
        const auto meta = tabData(index).toMap();
        const int row = qMax(32, fontMetrics().height() + 12);
        const int header = meta.value(QStringLiteral("_header")).toString().isEmpty() ? 0 : qMax(30, fontMetrics().height() + 12);
        return QSize(GeneralSettings::verticalTabWidth(), header + (meta.value(QStringLiteral("_headerOnly")).toBool() ? 0 : row));
    }
    if (GeneralSettings::tabStyle() == GeneralSettings::EnumTabStyle::FixedSize) {
        QSize defaultSize = QTabBar::tabSizeHint(index);
        defaultSize.setWidth(225);
        return defaultSize;
    } else if (GeneralSettings::tabStyle() == GeneralSettings::EnumTabStyle::FullWidth && count() > 0) {
        QSize defaultSize = QTabBar::tabSizeHint(index);
        defaultSize.setWidth(qMax(25, width() / count()));
        return defaultSize;
    }
    return QTabBar::tabSizeHint(index);
}

QSize DolphinTabBar::minimumSizeHint() const
{
    QSize s = QTabBar::minimumSizeHint();

    if (verticalTabs()) {
        return QSize(GeneralSettings::verticalTabWidth(), 54);
    }
    if (GeneralSettings::tabStyle() == GeneralSettings::EnumTabStyle::FullWidth) {
        s.setWidth(0); // allow shrinking
    }

    return s;
}

void DolphinTabBar::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->source() == this && event->mimeData()->hasFormat(tabDragMime)) {
        if (tabAt(event->position().toPoint()) >= 0) {
            event->setDropAction(Qt::MoveAction);
            event->accept();
        } else event->ignore();
        return;
    }

    const QMimeData *mimeData = event->mimeData();
    const int hit = tabAt(event->position().toPoint());
    const int index = groupHeaderRect(hit).contains(event->position().toPoint()) ? -1 : hit;

    if (mimeData->hasUrls()) {
        event->acceptProposedAction();
        updateAutoActivationTimer(index);
    }

    QTabBar::dragEnterEvent(event);
}

void DolphinTabBar::dragLeaveEvent(QDragLeaveEvent *event)
{
    updateAutoActivationTimer(-1);

    QTabBar::dragLeaveEvent(event);
}

void DolphinTabBar::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->source() == this && event->mimeData()->hasFormat(tabDragMime)) {
        if (tabAt(event->position().toPoint()) >= 0) {
            event->setDropAction(Qt::MoveAction);
            event->accept();
        } else event->ignore();
        return;
    }

    const QMimeData *mimeData = event->mimeData();
    const int hit = tabAt(event->position().toPoint());
    const int index = groupHeaderRect(hit).contains(event->position().toPoint()) ? -1 : hit;

    if (mimeData->hasUrls()) {
        Q_EMIT tabDragMoveEvent(index, event);
        updateAutoActivationTimer(index);
    }

    QTabBar::dragMoveEvent(event);
}

void DolphinTabBar::dropEvent(QDropEvent *event)
{
    if (event->source() == this && event->mimeData()->hasFormat(tabDragMime)) {
        const int hit = tabAt(event->position().toPoint());
        if (hit < 0) { event->ignore(); return; }
        const auto meta = tabData(hit).toMap();
        event->setDropAction(Qt::MoveAction);
        event->accept();
        Q_EMIT organizationGroupDropped(meta.value(QStringLiteral("group")).toString(), meta.value(QStringLiteral("pin")).toBool());
        return;
    }

    // Disable the auto activation timer
    updateAutoActivationTimer(-1);

    const QMimeData *mimeData = event->mimeData();
    const int hit = tabAt(event->position().toPoint());
    const int index = groupHeaderRect(hit).contains(event->position().toPoint()) ? -1 : hit;

    if (hit >= 0 && index < 0) { event->ignore(); return; }
    if (mimeData->hasUrls()) {
        Q_EMIT tabDropEvent(index, event);
    }

    QTabBar::dropEvent(event);
}

void DolphinTabBar::mouseMoveEvent(QMouseEvent *event)
{
    if (m_organizationPress >= 0) {
        if ((event->buttons() & Qt::LeftButton) && (event->pos() - m_organizationStart).manhattanLength() >= QApplication::startDragDistance()) {
            const int index = m_organizationPress;
            m_organizationPress = -1;
            Q_EMIT organizationDragStarted(index);
            auto *drag = new QDrag(this);
            auto *mime = new QMimeData;
            mime->setData(tabDragMime, QByteArrayLiteral("1"));
            drag->setMimeData(mime);
            drag->setPixmap(tabIcon(index).pixmap(32, 32));
            drag->exec(Qt::MoveAction);
            drag->deleteLater();
            Q_EMIT organizationDragFinished();
        }
        event->accept();
        return;
    }
    if (m_groupHeaderPress) { event->accept(); return; }
    QTabBar::mouseMoveEvent(event);
    if (verticalTabs()) {
        update();
    }
}

void DolphinTabBar::leaveEvent(QEvent *event)
{
    QTabBar::leaveEvent(event);
    if (verticalTabs()) {
        update();
    }
}

void DolphinTabBar::mousePressEvent(QMouseEvent *event)
{
    const int index = tabAt(event->pos());

    m_pressedCloseIndex = -1;
    m_organizationPress = -1;
    m_groupHeaderPress = false;
    if (verticalTabs() && index >= 0 && event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier)
        && !groupHeaderRect(index).contains(event->pos())) {
        m_organizationPress = index;
        m_organizationStart = event->pos();
        event->accept();
        return;
    }
    if (verticalTabs() && index >= 0 && groupHeaderRect(index).contains(event->pos()) && event->button() == Qt::LeftButton) {
        m_groupHeaderPress = true;
        const auto meta = tabData(index).toMap();
        if (!meta.value(QStringLiteral("_pinnedHeader")).toBool()) Q_EMIT groupHeaderClicked(meta.value(QStringLiteral("group")).toString());
        event->accept();
        return;
    }
    if (verticalTabs() && GeneralSettings::showCloseButtonOnTabs() && index >= 0
        && !tabData(index).toMap().value(QStringLiteral("pin")).toBool()
        && event->button() == Qt::LeftButton && closeRect(index).contains(event->pos())) {
        m_pressedCloseIndex = index;
        event->accept();
        return;
    }
    if (groupHeaderRect(index).contains(event->pos())) { event->accept(); return; }
    if (index >= 0 && event->button() == Qt::MiddleButton) {
        m_tabToBeClosedOnMiddleMouseButtonRelease = index;
        return;
    }

    QTabBar::mousePressEvent(event);
}

void DolphinTabBar::mouseReleaseEvent(QMouseEvent *event)
{
    const int index = tabAt(event->pos());

    if (m_organizationPress >= 0 && event->button() == Qt::LeftButton) {
        m_organizationPress = -1;
        event->accept();
        return;
    }
    if (m_groupHeaderPress && event->button() == Qt::LeftButton) { m_groupHeaderPress = false; event->accept(); return; }
    if (groupHeaderRect(index).contains(event->pos()) && event->button() != Qt::LeftButton) { m_tabToBeClosedOnMiddleMouseButtonRelease = -1; event->accept(); return; }
    if (m_pressedCloseIndex >= 0 && event->button() == Qt::LeftButton) {
        const int pressed = m_pressedCloseIndex;
        m_pressedCloseIndex = -1;
        if (index == pressed && closeRect(index).contains(event->pos())) {
            Q_EMIT tabCloseRequested(index);
        }
        event->accept();
        return;
    }
    if (index >= 0 && index == m_tabToBeClosedOnMiddleMouseButtonRelease && event->button() == Qt::MiddleButton) {
        // Mouse middle click on a tab closes this tab.
        Q_EMIT tabCloseRequested(index);
        return;
    }

    QTabBar::mouseReleaseEvent(event);
}

void DolphinTabBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (groupHeaderRect(tabAt(event->pos())).contains(event->pos())) { event->accept(); return; }
    if (event->buttons() & Qt::LeftButton) {
        int index = tabAt(event->pos());

        if (index < 0) {
            // empty tabbar area case
            index = currentIndex();
        }
        // Double left click on the tabbar opens a new activated tab
        // with the url from the doubleclicked tab or currentTab otherwise.
        Q_EMIT openNewActivatedTab(index);
    }

    QTabBar::mouseDoubleClickEvent(event);
}

void DolphinTabBar::contextMenuEvent(QContextMenuEvent *event)
{
    const int index = tabAt(event->pos());

    if (index >= 0 && groupHeaderRect(index).contains(event->pos())) {
        const auto meta = tabData(index).toMap();
        if (!meta.value(QStringLiteral("_pinnedHeader")).toBool()) Q_EMIT groupHeaderMenuRequested(meta.value(QStringLiteral("group")).toString(), event->globalPos());
        return;
    }
    if (index >= 0) {
        // Tab context menu
        QMenu menu(this);

        QAction *newTabAction = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-new")), i18nc("@action:inmenu", "New Tab"));
        QAction *detachTabAction = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-detach")), i18nc("@action:inmenu", "Detach Tab"));
        menu.addSeparator();
        QAction *renameTabAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18nc("@action:inmenu", "Rename Tab"));
        menu.addSeparator();
        QAction *closeOtherTabsAction = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-close-other")), i18nc("@action:inmenu", "Close Other Tabs"));
        QAction *closeTabsToLeftAction = menu.addAction(QIcon::fromTheme(QStringLiteral("go-previous")), i18nc("@action:inmenu", "Close Tabs to the Left"));
        closeTabsToLeftAction->setEnabled(index > 0);
        QAction *closeTabsToRightAction = menu.addAction(QIcon::fromTheme(QStringLiteral("go-next")), i18nc("@action:inmenu", "Close Tabs to the Right"));
        closeTabsToRightAction->setEnabled(index < count() - 1);
        QAction *advancedAction = menu.addAction(QStringLiteral("⚙ ") + i18n("Tab organization…"));
        QAction *closeDuplicatesAction = menu.addAction(i18n("Close Duplicate Tabs"));
        QAction *closeTabAction = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-close")), i18nc("@action:inmenu", "Close Tab"));

        QAction *selectedAction = menu.exec(event->globalPos());
        if (selectedAction == advancedAction) {
            Q_EMIT advancedTabMenuRequested(index, event->globalPos());
        } else if (selectedAction == newTabAction) {
            Q_EMIT openNewActivatedTab(index);
        } else if (selectedAction == detachTabAction) {
            Q_EMIT tabDetachRequested(index);
        } else if (selectedAction == closeOtherTabsAction) {
            const int tabCount = count();
            for (int i = tabCount - 1; i >= 0; --i) {
                if (i != index) Q_EMIT tabCloseRequested(i);
            }
        } else if (selectedAction == closeTabsToLeftAction) {
            for (int i = index - 1; i >= 0; --i) {
                Q_EMIT tabCloseRequested(i);
            }
        } else if (selectedAction == closeTabsToRightAction) {
            const int tabCount = count();
            for (int i = tabCount - 1; i > index; --i) {
                Q_EMIT tabCloseRequested(i);
            }
        } else if (selectedAction == closeDuplicatesAction) {
            Q_EMIT closeDuplicateTabsRequested();
        } else if (selectedAction == closeTabAction) {
            Q_EMIT tabCloseRequested(index);
        } else if (selectedAction == renameTabAction) {
            bool renamed = false;
            const QString tabNewName = QInputDialog::getText(this, i18nc("@title:window for text input", "Rename Tab"), i18n("New tab name:"), QLineEdit::Normal, tabText(index), &renamed);

            if (renamed) {
                Q_EMIT tabRenamed(index, tabNewName);
            }
        }

        return;
    }

    QTabBar::contextMenuEvent(event);
}

void DolphinTabBar::slotTabBarChanged()
{
    if (verticalTabs()) {
        // QTabBar caches tab rectangles; changing the elide mode invalidates them.
        const auto mode = elideMode();
        setElideMode(mode == Qt::ElideNone ? Qt::ElideRight : Qt::ElideNone);
        setElideMode(mode);
        setExpanding(false);
        setUsesScrollButtons(true);
    } else if (GeneralSettings::tabStyle() == GeneralSettings::EnumTabStyle::FixedSize) {
        setExpanding(false);
        setUsesScrollButtons(true);
    } else if (GeneralSettings::tabStyle() == GeneralSettings::EnumTabStyle::FullWidth) {
        setExpanding(true);
        setUsesScrollButtons(false);
    } else {
        setExpanding(false);
        setUsesScrollButtons(true);
    }

    updateGeometry();
}

void DolphinTabBar::slotAutoActivationTimeout()
{
    if (m_autoActivationIndex >= 0) {
        setCurrentIndex(m_autoActivationIndex);
        updateAutoActivationTimer(-1);
    }
}

void DolphinTabBar::updateAutoActivationTimer(const int index)
{
    if (m_autoActivationIndex != index) {
        m_autoActivationIndex = index;

        if (m_autoActivationIndex < 0) {
            m_autoActivationTimer->stop();
        } else {
            m_autoActivationTimer->start();
        }
    }
}

#include "moc_dolphintabbar.cpp"
