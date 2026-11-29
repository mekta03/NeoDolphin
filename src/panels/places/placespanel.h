/*
 * SPDX-FileCopyrightText: 2008-2012 Peter Penz <peter.penz19@gmail.com>
 * SPDX-FileCopyrightText: 2010 Christian Muehlhaeuser <muesli@gmail.com>
 * SPDX-FileCopyrightText: 2021 Kai Uwe Broulik <kde@broulik.de>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef PLACESPANEL_H
#define PLACESPANEL_H

#include "panels/panel.h"

#include <KFilePlacesView>
#include <QUrl>
#include <QPointer>
#include <QElapsedTimer>

#include <Solid/SolidNamespace> // Solid::ErrorType

class QTimer;
class QVariantAnimation;
class DolphinDockWidget;
class QVBoxLayout;
namespace Solid
{
class StorageAccess;
}

/**
 * @brief Combines bookmarks and mounted devices as list.
 */
class PlacesPanel : public KFilePlacesView
{
    Q_OBJECT

public:
    explicit PlacesPanel(QWidget *parent);
    ~PlacesPanel() override;

    void setUrl(const QUrl &url); // override

    // for compatibility with Panel, actions that are shown
    // on the view's context menu
    QList<QAction *> customContextMenuActions() const;
    void setCustomContextMenuActions(const QList<QAction *> &actions);

    void requestTearDown();
    void setCompactHoverEnabled(bool enabled);
    DolphinDockWidget *dockWidget() const;
    QWidget *dockContents() const;
    void focusPlaces(Qt::FocusReason reason = Qt::OtherFocusReason);
    void proceedWithTearDown();

public Q_SLOTS:
    void readSettings();

Q_SIGNALS:
    void errorMessage(const QString &error);
    void storageTearDownRequested(const QString &mountPath);
    void storageTearDownExternallyRequested(const QString &mountPath);
    void storageTearDownSuccessful();
    void openInSplitViewRequested(const QUrl &url);

protected:
    void dragMoveEvent(QDragMoveEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private Q_SLOTS:
    void slotConfigureTrash();
    void slotUrlsDropped(const QUrl &dest, QDropEvent *event, QWidget *parent);
    void slotContextMenuAboutToShow(const QModelIndex &index, QMenu *menu);
    void slotTearDownRequested(const QModelIndex &index);
    void slotTearDownRequestedExternally(const QString &udi);
    void slotTearDownDone(const QModelIndex &index, Solid::ErrorType error, const QVariant &errorData);
    void slotRowsInserted(const QModelIndex &parent, int first, int last);
    void slotRowsAboutToBeRemoved(const QModelIndex &parent, int first, int last);

private:
    void connectDeviceSignals(const QModelIndex &idx);
    void updateCompactHover();
    void setCompactCollapsed(bool collapsed);
    void setOverlayVisible(bool visible);
    void updateOverlayGeometry();
    bool filterOverlayEvent(QObject *watched, QEvent *event);
    QPointer<DolphinDockWidget> m_dock;
    QPointer<QWidget> m_previousFocus;
    QPointer<QWidget> m_overlaySurface;
    QObject *m_overlayEventFilter = nullptr;
    QWidget *m_dockContents = nullptr;
    QVBoxLayout *m_dockLayout = nullptr;
    QWidget *m_compactRail = nullptr;
    QAction *m_pinOverlay = nullptr;
    bool m_overlayVisible = false;
    bool m_suppressHover = false;
    QTimer *m_compactTimer = nullptr;
    bool m_compactEnabled = false;
    bool m_compactCollapsed = false;
    int m_expandedWidth = 260;
    int m_openDelay = 150;
    bool m_animateOverlay = true;
    QElapsedTimer m_hoverElapsed;
    QVariantAnimation *m_revealAnimation = nullptr;
    int m_savedDockWidth = 200;
    int m_savedDockMaximum = QWIDGETSIZE_MAX;
    int m_savedDockMinimum = 0;
    int m_outsideTicks = 0;
    bool m_keyboardNavigation = false;

    QList<QAction *> m_customContextMenuActions;

    QPersistentModelIndex m_indexToTearDown;

    std::unique_ptr<QAction> m_configureTrashAction;
    std::unique_ptr<QAction> m_openInSplitView;
    QAction *m_lockPanelsAction;
};

#endif // PLACESPANEL_H
