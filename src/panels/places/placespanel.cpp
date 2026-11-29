/*
 * SPDX-FileCopyrightText: 2008-2012 Peter Penz <peter.penz19@gmail.com>
 * SPDX-FileCopyrightText: 2021 Kai Uwe Broulik <kde@broulik.de>
 *
 * Based on KFilePlacesView from kdelibs:
 * SPDX-FileCopyrightText: 2007 Kevin Ottens <ervin@kde.org>
 * SPDX-FileCopyrightText: 2007 David Faure <faure@kde.org>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "placespanel.h"
#include "dolphindockwidget.h"

#include "dolphin_generalsettings.h"
#include "dolphin_placespanelsettings.h"
#include "dolphinplacesmodelsingleton.h"
#include "settings/dolphinsettingsdialog.h"
#include "views/draganddrophelper.h"

#include <KFilePlacesModel>
#include <KConfigGroup>
#include <KSharedConfig>
#include <KIO/DropJob>
#include <KIO/Job>
#include <KLocalizedString>
#include <KProtocolManager>

#include <QIcon>
#include <QInputDialog>
#include <QVariantAnimation>
#include <QRegion>
#include <QApplication>
#include <QCursor>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMainWindow>
#include <QPainter>
#include <QTimer>
#include <QMenu>
#include <QMimeData>
#include <QShowEvent>
#include <QVBoxLayout>
#include <QEvent>
#include <QLocale>
#include <functional>
#include <utility>

#include <Solid/StorageAccess>

namespace {
constexpr int railWidth = 44;
class PlacesOverlayEventFilter : public QObject
{
public:
    PlacesOverlayEventFilter(QObject *parent, std::function<bool(QObject *, QEvent *)> filter)
        : QObject(parent), m_filter(std::move(filter))
    {
    }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        return m_filter(watched, event);
    }
private:
    std::function<bool(QObject *, QEvent *)> m_filter;
};
// Explicitly paint an opaque surface: KFilePlacesView is normally rendered
// inside a dock and may rely on the dock to supply its background.
class PlacesOverlaySurface : public QWidget
{
public:
    explicit PlacesOverlaySurface(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        setAttribute(Qt::WA_TranslucentBackground, false);
        setFocusPolicy(Qt::NoFocus);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        QColor background = palette().color(QPalette::Window);
        background.setAlpha(255);
        painter.fillRect(rect(), background);
        QColor border = palette().color(QPalette::Mid);
        border.setAlpha(255);
        painter.setPen(border);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};
class PlacesIconRail : public QWidget
{
public:
    explicit PlacesIconRail(PlacesPanel *view, QWidget *parent) : QWidget(parent), m_view(view)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::NoFocus);
        setFixedWidth(railWidth);
        auto policy = sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        setSizePolicy(policy);
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().color(QPalette::Base));
        if (!m_view->model()) {
            return;
        }
        int y = 6;
        for (int row = 0; row < m_view->model()->rowCount(); ++row) {
            if (m_view->isRowHidden(row)) {
                continue;
            }
            const auto index = m_view->model()->index(row, 0);
            const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            if (index == m_view->currentIndex()) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(palette().color(QPalette::Highlight));
                painter.drawRoundedRect(QRect(4, y, width() - 8, 30), 5, 5);
            }
            icon.paint(&painter, QRect((width() - 20) / 2, y + 5, 20, 20));
            y += 34;
            if (y + 30 > height()) {
                break;
            }
        }
    }
private:
    PlacesPanel *m_view;
};
}

PlacesPanel::PlacesPanel(QWidget *parent)
    : KFilePlacesView(parent)
{
    m_dock = qobject_cast<DolphinDockWidget *>(parent);
    if (m_dock) {
        m_dockContents = new QWidget(m_dock.data());
        m_dockLayout = new QVBoxLayout(m_dockContents);
        m_dockLayout->setContentsMargins(0, 0, 0, 0);
        m_dockLayout->setSpacing(0);
        m_dockLayout->addWidget(this);
        m_compactRail = new PlacesIconRail(this, m_dockContents);
        m_dockLayout->addWidget(m_compactRail);
        m_compactRail->hide();
        m_pinOverlay = new QAction(QLocale().language() == QLocale::Russian
                                       ? QStringLiteral("Закрепить раскрытую панель")
                                       : QStringLiteral("Keep Places overlay open"), this);
        const auto settings = KSharedConfig::openConfig()->group(QStringLiteral("CustomPlaces"));
        m_expandedWidth = qBound(180, settings.readEntry("OverlayWidth", 260), 600);
        m_openDelay = qBound(0, settings.readEntry("OpenDelay", 150), 1000);
        m_animateOverlay = settings.readEntry("AnimateOverlay", true);
        m_revealAnimation = new QVariantAnimation(this);
        m_revealAnimation->setDuration(180);
        m_revealAnimation->setStartValue(0.0);
        m_revealAnimation->setEndValue(1.0);
        m_revealAnimation->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_revealAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &) {
            updateOverlayGeometry();
        });
        connect(m_revealAnimation, &QVariantAnimation::finished, this, [this]() {
            if (m_overlaySurface) {
                m_overlaySurface->clearMask();
            }
        });
        m_pinOverlay->setCheckable(true);
        m_pinOverlay->setVisible(false);
        m_overlayEventFilter = new PlacesOverlayEventFilter(this, [this](QObject *watched, QEvent *event) {
            return filterOverlayEvent(watched, event);
        });
        qApp->installEventFilter(m_overlayEventFilter);
        connect(m_dock.data(), &DolphinDockWidget::visibilityChanged, this, [this](bool visible) {
            if (!visible && m_compactCollapsed) {
                setOverlayVisible(false);
            }
        });
    }
    setDropOnPlaceEnabled(true);
    connect(this, &PlacesPanel::urlsDropped, this, &PlacesPanel::slotUrlsDropped);

    setAutoResizeItemsEnabled(false);

    setTeardownFunction([this](const QModelIndex &index) {
        slotTearDownRequested(index);
    });

    m_openInSplitView = std::make_unique<QAction>(QIcon::fromTheme(QStringLiteral("view-split-left-right")), i18nc("@action:inmenu", "Open in Split View"));
    m_openInSplitView->setPriority(QAction::HighPriority);
    connect(m_openInSplitView.get(), &QAction::triggered, this, [this]() {
        const QUrl url = currentIndex().data(KFilePlacesModel::UrlRole).toUrl();
        Q_EMIT openInSplitViewRequested(url);
    });
    addAction(m_openInSplitView.get());

    m_configureTrashAction = std::make_unique<QAction>(QIcon::fromTheme(QStringLiteral("configure")), i18nc("@action:inmenu", "Configure Trash…"));
    m_configureTrashAction->setPriority(QAction::HighPriority);
    connect(m_configureTrashAction.get(), &QAction::triggered, this, &PlacesPanel::slotConfigureTrash);
    addAction(m_configureTrashAction.get());

    connect(this, &PlacesPanel::contextMenuAboutToShow, this, &PlacesPanel::slotContextMenuAboutToShow);

    connect(this, &PlacesPanel::iconSizeChanged, this, [](const QSize &newSize) {
        int iconSize = qMin(newSize.width(), newSize.height());
        if (iconSize == 0) {
            // Don't store 0 size, let's keep -1 for default/small/automatic
            iconSize = -1;
        }
        PlacesPanelSettings *settings = PlacesPanelSettings::self();
        settings->setIconSize(iconSize);
        settings->save();
    });

    readSettings();

    // Set the model here so that it's loaded in time for the sizeHint to properly apply (setting it upon showEvent is too late)
    auto *placesModel = DolphinPlacesModelSingleton::instance().placesModel();
    setModel(placesModel);

    connect(placesModel, &KFilePlacesModel::errorMessage, this, &PlacesPanel::errorMessage);
    connect(placesModel, &KFilePlacesModel::teardownDone, this, &PlacesPanel::slotTearDownDone);

    connect(placesModel, &QAbstractItemModel::rowsInserted, this, &PlacesPanel::slotRowsInserted);
    connect(placesModel, &QAbstractItemModel::rowsAboutToBeRemoved, this, &PlacesPanel::slotRowsAboutToBeRemoved);

    for (int i = 0; i < model()->rowCount(); ++i) {
        connectDeviceSignals(model()->index(i, 0, QModelIndex()));
    }
}

PlacesPanel::~PlacesPanel()
{
    if (m_overlayEventFilter && qApp) {
        qApp->removeEventFilter(m_overlayEventFilter);
    }
}

DolphinDockWidget *PlacesPanel::dockWidget() const
{
    return m_dock.data();
}

QWidget *PlacesPanel::dockContents() const
{
    return m_dockContents;
}

void PlacesPanel::focusPlaces(Qt::FocusReason reason)
{
    if (m_compactCollapsed) {
        m_suppressHover = false;
        setOverlayVisible(true);
    }
    setFocus(reason);
}

void PlacesPanel::setCompactHoverEnabled(bool enabled)
{
    if (!m_dock) {
        return;
    }
    m_compactEnabled = enabled;
    if (!m_compactTimer) {
        m_compactTimer = new QTimer(this);
        m_compactTimer->setInterval(50);
        connect(m_compactTimer, &QTimer::timeout, this, &PlacesPanel::updateCompactHover);
    }
    if (enabled) {
        m_compactTimer->start();
    } else {
        m_compactTimer->stop();
        setCompactCollapsed(false);
    }
}

void PlacesPanel::updateCompactHover()
{
    if (!m_dock || !m_compactEnabled || !m_dock->isVisible()) {
        return;
    }
    if (!m_dock->isLocked()) {
        setCompactCollapsed(false);
        return;
    }
    setCompactCollapsed(true);
    const QPoint cursor = QCursor::pos();
    const bool onRail = m_dock->rect().contains(m_dock->mapFromGlobal(cursor));
    if (!onRail) {
        m_suppressHover = false;
    }
    if (m_overlayVisible) {
        updateOverlayGeometry();
    }
    const bool onOverlay = m_overlayVisible && m_overlaySurface
        && m_overlaySurface->rect().contains(m_overlaySurface->mapFromGlobal(cursor));
    const bool keyboardFocus = m_overlayVisible && hasFocus() && m_keyboardNavigation;
    if (!m_overlayVisible) {
        m_outsideTicks = 0;
        if (!onRail || m_suppressHover || !m_dock->window()->isActiveWindow()
            || QApplication::activePopupWidget() || QApplication::activeModalWidget()) {
            m_hoverElapsed.invalidate();
        } else {
            if (!m_hoverElapsed.isValid()) {
                m_hoverElapsed.start();
            }
            if (m_hoverElapsed.elapsed() >= m_openDelay) {
                setOverlayVisible(true);
            }
        }
    } else if ((!m_suppressHover && onRail) || onOverlay || keyboardFocus || m_pinOverlay->isChecked()) {
        m_outsideTicks = 0;
    } else if (!QApplication::activePopupWidget() && !QApplication::activeModalWidget()
               && QApplication::mouseButtons() == Qt::NoButton) {
        if (++m_outsideTicks >= 6) {
            m_outsideTicks = 6;
            setOverlayVisible(false);
        }
    }
    m_compactRail->update();
}

void PlacesPanel::focusInEvent(QFocusEvent *event)
{
    m_keyboardNavigation = event->reason() != Qt::MouseFocusReason;
    KFilePlacesView::focusInEvent(event);
}

void PlacesPanel::keyPressEvent(QKeyEvent *event)
{
    m_keyboardNavigation = true;
    KFilePlacesView::keyPressEvent(event);
}

void PlacesPanel::mousePressEvent(QMouseEvent *event)
{
    m_keyboardNavigation = false;
    KFilePlacesView::mousePressEvent(event);
}

bool PlacesPanel::filterOverlayEvent(QObject *watched, QEvent *event)
{
    if (m_dock && m_overlayVisible && !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget && widget->window() == window()) {
            if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
                m_suppressHover = true;
                m_pinOverlay->setChecked(false);
                setOverlayVisible(false);
                return true;
            }
            if (event->type() == QEvent::MouseButtonPress && widget != this && !isAncestorOf(widget)
                && widget != m_overlaySurface.data()
                && (!m_overlaySurface || !m_overlaySurface->isAncestorOf(widget))
                && widget != m_dock.data() && !m_dock->isAncestorOf(widget) && !m_pinOverlay->isChecked()) {
                m_suppressHover = true;
                setOverlayVisible(false);
            }
        }
    }
    return false;
}

void PlacesPanel::setCompactCollapsed(bool collapsed)
{
    if (!m_dock || collapsed == m_compactCollapsed) {
        return;
    }
    auto *mainWindow = qobject_cast<QMainWindow *>(m_dock->window());
    if (!mainWindow) {
        return;
    }
    m_compactCollapsed = collapsed;
    if (collapsed) {
        m_savedDockWidth = qMax(180, m_dock->width());
        m_savedDockMaximum = m_dock->maximumWidth();
        m_savedDockMinimum = m_dock->minimumWidth();
        hide();
        m_dockLayout->removeWidget(this);
        if (!m_overlaySurface) {
            m_overlaySurface = new PlacesOverlaySurface(mainWindow);
            auto *layout = new QVBoxLayout(m_overlaySurface.data());
            layout->setContentsMargins(1, 1, 1, 1);
            layout->setSpacing(0);
        }
        setParent(m_overlaySurface.data());
        m_overlaySurface->layout()->addWidget(this);
        m_compactRail->show();
        m_dockContents->updateGeometry();
        m_dock->setMinimumWidth(0);
        m_dock->setMaximumWidth(railWidth + 2);
        mainWindow->resizeDocks({m_dock.data()}, {railWidth + 2}, Qt::Horizontal);
    } else {
        setOverlayVisible(false);
        m_pinOverlay->setChecked(false);
        m_compactRail->hide();
        if (m_overlaySurface) {
            m_overlaySurface->layout()->removeWidget(this);
        }
        setParent(m_dockContents);
        m_dockLayout->insertWidget(0, this);
        show();
        m_dock->setMaximumWidth(m_savedDockMaximum);
        m_dock->setMinimumWidth(m_savedDockMinimum);
        m_dockContents->updateGeometry();
        mainWindow->resizeDocks({m_dock.data()}, {m_savedDockWidth}, Qt::Horizontal);
    }
}

void PlacesPanel::updateOverlayGeometry()
{
    if (!m_dock) {
        return;
    }
    auto *mainWindow = qobject_cast<QMainWindow *>(m_dock->window());
    if (!mainWindow) {
        return;
    }
    const QPoint origin = m_dockContents->mapTo(mainWindow, QPoint(0, 0));
    const int width = qMin(m_expandedWidth, mainWindow->width());
    const bool right = mainWindow->dockWidgetArea(m_dock.data()) == Qt::RightDockWidgetArea;
    const int x = qBound(0, right ? origin.x() + m_dockContents->width() - width : origin.x(), mainWindow->width() - width);
    if (m_overlaySurface) {
        m_overlaySurface->setGeometry(x, origin.y(), width, m_dockContents->height());
        if (m_revealAnimation && m_revealAnimation->state() == QAbstractAnimation::Running) {
            const int visibleWidth = qMin(width, qMax(1, railWidth + qRound((width - railWidth) * m_revealAnimation->currentValue().toReal())));
            m_overlaySurface->setMask(QRegion(right ? width - visibleWidth : 0, 0, visibleWidth, m_overlaySurface->height()));
        }
    }
}

void PlacesPanel::setOverlayVisible(bool visible)
{
    if (visible == m_overlayVisible || (visible && (!m_dock || !m_overlaySurface || !m_compactCollapsed || !m_dock->isVisible()))) {
        return;
    }
    m_overlayVisible = visible;
    m_hoverElapsed.invalidate();
    if (m_revealAnimation) {
        m_revealAnimation->stop();
    }
    if (m_overlaySurface) {
        m_overlaySurface->clearMask();
    }
    m_pinOverlay->setVisible(visible);
    if (visible) {
        auto *focused = QApplication::focusWidget();
        if (focused && focused != this && !isAncestorOf(focused)) {
            m_previousFocus = focused;
        }
        updateOverlayGeometry();
        if (m_animateOverlay && m_revealAnimation) {
            m_revealAnimation->start();
            updateOverlayGeometry();
        }
        m_compactRail->hide();
        m_overlaySurface->show();
        m_overlaySurface->raise();
        show();
    } else {
        auto *focused = QApplication::focusWidget();
        const bool restoreFocus = hasFocus() || (focused && isAncestorOf(focused));
        hide();
        if (m_overlaySurface) {
            m_overlaySurface->hide();
        }
        if (m_compactCollapsed && m_compactRail) {
            m_compactRail->show();
        }
        if (restoreFocus && m_previousFocus && m_previousFocus->isVisible()) {
            m_previousFocus->setFocus(Qt::OtherFocusReason);
        }
        m_previousFocus.clear();
        m_keyboardNavigation = false;
        m_pinOverlay->setChecked(false);
    }
}


void PlacesPanel::setUrl(const QUrl &url)
{
    KFilePlacesView::setUrl(url);
}

QList<QAction *> PlacesPanel::customContextMenuActions() const
{
    return m_customContextMenuActions;
}

void PlacesPanel::setCustomContextMenuActions(const QList<QAction *> &actions)
{
    m_customContextMenuActions = actions;

}

void PlacesPanel::proceedWithTearDown()
{
    if (m_indexToTearDown.isValid()) {
        auto *placesModel = static_cast<KFilePlacesModel *>(model());
        placesModel->requestTeardown(m_indexToTearDown);
    } else {
        qWarning() << "Places entry to tear down is no longer valid";
    }
}

void PlacesPanel::readSettings()
{
    if (GeneralSettings::autoExpandFolders()) {
        setDragAutoActivationDelay(750);
    } else {
        setDragAutoActivationDelay(0);
    }

    const int iconSize = qMax(0, PlacesPanelSettings::iconSize());
    setIconSize(QSize(iconSize, iconSize));
}

static bool isInternalDrag(const QMimeData *mimeData)
{
    const auto formats = mimeData->formats();
    for (const auto &format : formats) {
        // from KFilePlacesModel::_k_internalMimetype
        if (format.startsWith(QLatin1String("application/x-kfileplacesmodel-"))) {
            return true;
        }
    }
    return false;
}

void PlacesPanel::dragMoveEvent(QDragMoveEvent *event)
{
    const QModelIndex index = indexAt(event->position().toPoint());
    if (index.isValid()) {
        auto *placesModel = static_cast<KFilePlacesModel *>(model());

        // Reject drag ontop of a non-writable protocol
        // We don't know whether we're dropping inbetween or ontop of a place
        // so still allow internal drag events so that re-arranging still works.
        if (!isInternalDrag(event->mimeData())) {
            const QUrl url = placesModel->url(index);
            if (!url.isValid() || !KProtocolManager::supportsWriting(url)) {
                event->setDropAction(Qt::IgnoreAction);
            } else {
                DragAndDropHelper::updateDropAction(event, url);
            }
        }
    }

    KFilePlacesView::dragMoveEvent(event);
}

void PlacesPanel::slotConfigureTrash()
{
    const QUrl url = currentIndex().data(KFilePlacesModel::UrlRole).toUrl();

    DolphinSettingsDialog *settingsDialog = new DolphinSettingsDialog(url, this);
    settingsDialog->setCurrentPage(settingsDialog->trashSettings);
    settingsDialog->setAttribute(Qt::WA_DeleteOnClose);
    settingsDialog->show();
}

void PlacesPanel::slotUrlsDropped(const QUrl &dest, QDropEvent *event, QWidget *parent)
{
    KIO::DropJob *job = DragAndDropHelper::dropUrls(dest, event, parent);
    if (job) {
        connect(job, &KIO::DropJob::result, this, [this](KJob *job) {
            if (job->error() && job->error() != KIO::ERR_USER_CANCELED) {
                Q_EMIT errorMessage(job->errorString());
            }
        });
    }
}

void PlacesPanel::slotContextMenuAboutToShow(const QModelIndex &index, QMenu *menu)
{
    if (m_pinOverlay && m_overlayVisible) {
        menu->addAction(m_pinOverlay);
        const bool ru = QLocale().language() == QLocale::Russian;
        auto *options = menu->addMenu(ru ? QStringLiteral("Настройки раскрытия") : QStringLiteral("Overlay settings"));
        auto *width = options->addAction(ru ? QStringLiteral("Ширина панели…") : QStringLiteral("Panel width…"));
        connect(width, &QAction::triggered, this, [this, ru]() {
            const bool pinned = m_pinOverlay->isChecked();
            m_pinOverlay->setChecked(true);
            bool ok = false;
            const int value = QInputDialog::getInt(this, ru ? QStringLiteral("Ширина панели") : QStringLiteral("Panel width"),
                ru ? QStringLiteral("Ширина (px):") : QStringLiteral("Width (px):"), m_expandedWidth, 180, 600, 10, &ok);
            if (ok) {
                m_expandedWidth = value;
                auto group = KSharedConfig::openConfig()->group(QStringLiteral("CustomPlaces"));
                group.writeEntry("OverlayWidth", value);
                group.sync();
                updateOverlayGeometry();
            }
            m_pinOverlay->setChecked(pinned);
        });
        auto *delay = options->addAction(ru ? QStringLiteral("Задержка открытия…") : QStringLiteral("Opening delay…"));
        connect(delay, &QAction::triggered, this, [this, ru]() {
            const bool pinned = m_pinOverlay->isChecked();
            m_pinOverlay->setChecked(true);
            bool ok = false;
            const int value = QInputDialog::getInt(this, ru ? QStringLiteral("Задержка открытия") : QStringLiteral("Opening delay"),
                ru ? QStringLiteral("Задержка (мс):") : QStringLiteral("Delay (ms):"), m_openDelay, 0, 1000, 50, &ok);
            if (ok) {
                m_openDelay = value;
                auto group = KSharedConfig::openConfig()->group(QStringLiteral("CustomPlaces"));
                group.writeEntry("OpenDelay", value);
                group.sync();
            }
            m_pinOverlay->setChecked(pinned);
        });
        auto *animation = options->addAction(ru ? QStringLiteral("Анимация раскрытия") : QStringLiteral("Animate opening"));
        animation->setCheckable(true);
        animation->setChecked(m_animateOverlay);
        connect(animation, &QAction::toggled, this, [this](bool enabled) {
            m_animateOverlay = enabled;
            auto group = KSharedConfig::openConfig()->group(QStringLiteral("CustomPlaces"));
            group.writeEntry("AnimateOverlay", enabled);
            group.sync();
        });
    }

    auto *placesModel = static_cast<KFilePlacesModel *>(model());
    const QUrl url = placesModel->url(index);
    const Solid::Device device = placesModel->deviceForIndex(index);

    m_configureTrashAction->setVisible(url.scheme() == QLatin1String("trash"));
    m_openInSplitView->setVisible(url.isValid());

    // show customContextMenuActions only on the view's context menu
    if (!url.isValid() && !device.isValid()) {
        addActions(m_customContextMenuActions);
    } else {
        const auto actions = this->actions();
        for (QAction *action : actions) {
            if (m_customContextMenuActions.contains(action)) {
                removeAction(action);
            }
        }
    }
}

void PlacesPanel::slotTearDownRequested(const QModelIndex &index)
{
    auto *placesModel = static_cast<KFilePlacesModel *>(model());

    Solid::StorageAccess *storageAccess = placesModel->deviceForIndex(index).as<Solid::StorageAccess>();
    if (!storageAccess) {
        return;
    }

    m_indexToTearDown = QPersistentModelIndex(index);

    // disconnect the Solid::StorageAccess::teardownRequested
    // to prevent emitting PlacesPanel::storageTearDownExternallyRequested
    // after we have emitted PlacesPanel::storageTearDownRequested
    disconnect(storageAccess, &Solid::StorageAccess::teardownRequested, this, &PlacesPanel::slotTearDownRequestedExternally);
    Q_EMIT storageTearDownRequested(storageAccess->filePath());
}

void PlacesPanel::slotTearDownRequestedExternally(const QString &udi)
{
    Q_UNUSED(udi);
    auto *storageAccess = static_cast<Solid::StorageAccess *>(sender());

    Q_EMIT storageTearDownExternallyRequested(storageAccess->filePath());
}

void PlacesPanel::slotTearDownDone(const QModelIndex &index, Solid::ErrorType error, const QVariant &errorData)
{
    Q_UNUSED(errorData); // All error handling is currently done in frameworks.

    if (index == m_indexToTearDown) {
        if (error == Solid::ErrorType::NoError) {
            // No error; it must have been unmounted successfully
            Q_EMIT storageTearDownSuccessful();
        }
        m_indexToTearDown = QPersistentModelIndex();
    }
}

void PlacesPanel::slotRowsInserted(const QModelIndex &parent, int first, int last)
{
    for (int i = first; i <= last; ++i) {
        connectDeviceSignals(model()->index(i, 0, parent));
    }
}

void PlacesPanel::slotRowsAboutToBeRemoved(const QModelIndex &parent, int first, int last)
{
    auto *placesModel = static_cast<KFilePlacesModel *>(model());

    for (int i = first; i <= last; ++i) {
        const QModelIndex index = placesModel->index(i, 0, parent);

        Solid::StorageAccess *storageAccess = placesModel->deviceForIndex(index).as<Solid::StorageAccess>();
        if (!storageAccess) {
            continue;
        }

        disconnect(storageAccess, &Solid::StorageAccess::teardownRequested, this, nullptr);
    }
}

void PlacesPanel::connectDeviceSignals(const QModelIndex &index)
{
    auto *placesModel = static_cast<KFilePlacesModel *>(model());

    Solid::StorageAccess *storageAccess = placesModel->deviceForIndex(index).as<Solid::StorageAccess>();
    if (!storageAccess) {
        return;
    }

    connect(storageAccess, &Solid::StorageAccess::teardownRequested, this, &PlacesPanel::slotTearDownRequestedExternally);
}

#include "moc_placespanel.cpp"
