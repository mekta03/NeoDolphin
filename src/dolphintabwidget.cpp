/*
 * SPDX-FileCopyrightText: 2014 Emmanuel Pescosta <emmanuelpescosta099@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "dolphintabwidget.h"
#include "neoworkspacestate.h"

#include "dolphin_generalsettings.h"
#include "dolphintabbar.h"
#include "dolphinviewcontainer.h"
#include "views/draganddrophelper.h"

#include <KAcceleratorManager>
#include <KConfigGroup>
#include <KIconDialog>
#include <KIconLoader>
#include <KConfig>
#include <KIO/CommandLauncherJob>
#include <KLocalizedString>
#include <KShell>
#include <KStringHandler>
#include <kio/global.h>

#include <QApplication>
#include <QColorDialog>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QDate>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QDataStream>
#include <QIODevice>
#include <QVariantMap>
#include <QSet>
#include <QMap>
#include <QShortcut>
#include <QKeySequence>
#include <QListWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QScrollArea>
#include <QScopeGuard>
#include <QScrollBar>
#include <QFontMetrics>
#include <QCursor>
#include <QDir>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QLocale>
#include <QMessageBox>

#include <QStandardPaths>
#include <QUuid>
#include <QVBoxLayout>
#include <QLayout>
#include <QDropEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QMimeData>
#include <QStackedWidget>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QPushButton>
#include <QBrush>
#include <QPalette>
#include <QFrame>
#include <QLabel>
#include <QToolButton>
#include <QStyle>
#include <QIcon>
#include <QTimer>
#include <QMouseEvent>
#include <algorithm>

DolphinTabWidget::DolphinTabWidget(DolphinNavigatorsWidgetAction *navigatorsWidget, QWidget *parent)
    : QTabWidget(parent)
    , m_lastViewedTab(nullptr)
    , m_navigatorsWidget{navigatorsWidget}
{
    KAcceleratorManager::setNoAccel(this);

    connect(this, &DolphinTabWidget::tabCloseRequested, this, QOverload<int>::of(&DolphinTabWidget::closeTab));
    connect(this, &DolphinTabWidget::currentChanged, this, &DolphinTabWidget::currentTabChanged);
    connect(this, &DolphinTabWidget::currentChanged, this, [this](int) {
        scheduleGroupLayout();
    });

    DolphinTabBar *tabBar = new DolphinTabBar(this);
    connect(tabBar, &DolphinTabBar::openNewActivatedTab, this, QOverload<int>::of(&DolphinTabWidget::openNewActivatedTab));
    connect(tabBar, &DolphinTabBar::tabDragMoveEvent, this, &DolphinTabWidget::tabDragMoveEvent);
    connect(tabBar, &DolphinTabBar::tabDropEvent, this, &DolphinTabWidget::tabDropEvent);
    connect(tabBar, &DolphinTabBar::tabDetachRequested, this, &DolphinTabWidget::detachTab);
    connect(tabBar, &DolphinTabBar::tabRenamed, this, &DolphinTabWidget::renameTab);
    connect(tabBar, &DolphinTabBar::closeDuplicateTabsRequested, this, [this]() {
        // Preserve the active tab, split views, and the first occurrence of each URL.
        QList<QUrl> seen;
        const auto *active = currentTabPage();
        if (active && !active->splitViewEnabled()) {
            seen.append(active->primaryViewContainer()->url().adjusted(QUrl::StripTrailingSlash));
        }
        QList<int> duplicates;
        for (int i = 0; i < count(); ++i) {
            const auto *page = tabPageAt(i);
            if (page == active || page->splitViewEnabled() || this->tabBar()->tabData(i).toMap().value(QStringLiteral("pin")).toBool()) {
                continue;
            }
            const QUrl url = page->primaryViewContainer()->url().adjusted(QUrl::StripTrailingSlash);
            if (seen.contains(url)) {
                duplicates.append(i);
            } else {
                seen.append(url);
            }
        }
        for (auto it = duplicates.crbegin(); it != duplicates.crend(); ++it) {
            closeTab(*it);
        }
    });

    setTabBar(tabBar);
    connect(tabBar, &QTabBar::tabMoved, this, [this](int, int) { if (!(QApplication::mouseButtons() & Qt::LeftButton)) scheduleGroupLayout(); });
    connect(tabBar, &DolphinTabBar::groupHeaderClicked, this, [this](const QString &name) {
        if (m_collapsedGroups.contains(name)) m_collapsedGroups.remove(name); else m_collapsedGroups.insert(name);
        applyGroupVisibility();
        saveWorkspace();
    });
    connect(tabBar, &DolphinTabBar::organizationDragStarted, this, [this](int index) {
        m_organizationDragPage = index >= 0 && index < count() ? tabPageAt(index) : nullptr;
    });
    connect(tabBar, &DolphinTabBar::organizationDragFinished, this, [this]() { m_organizationDragPage = nullptr; });
    connect(tabBar, &DolphinTabBar::organizationGroupDropped, this, [this](const QString &group, bool pinned) {
        const auto page = m_organizationDragPage;
        if (!page) return;
        QTimer::singleShot(0, this, [this, page, group, pinned]() {
            if (!page || indexOf(page) < 0) return;
            const int index = indexOf(page);
            auto meta = this->tabBar()->tabData(index).toMap();
            if (!pinned) meta.insert(QStringLiteral("group"), group);
            meta.insert(QStringLiteral("pin"), pinned);
            this->tabBar()->setTabData(index, meta);
            m_collapsedGroups.remove(group);
            applyGroupVisibility();
            saveWorkspace();
        });
    });
    connect(tabBar, &DolphinTabBar::groupHeaderMenuRequested, this, &DolphinTabWidget::groupHeaderMenu);
    connect(tabBar, &DolphinTabBar::advancedTabMenuRequested, this, &DolphinTabWidget::advancedTabMenu);
    auto *searchShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+K")), this);
    connect(searchShortcut, &QShortcut::activated, this, &DolphinTabWidget::searchTabs);
    auto *overviewShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")), this);
    connect(overviewShortcut, &QShortcut::activated, this, &DolphinTabWidget::showWorkspaceOverview);
    setDocumentMode(true);
    setElideMode(Qt::ElideRight);
    setUsesScrollButtons(true);
    setTabBarAutoHide(!GeneralSettings::alwaysShowTabBar());
    m_verticalHeader = new QWidget(this);
    // Keep the workspace controls opaque if Qt briefly resets the tab bar geometry.
    m_verticalHeader->setAutoFillBackground(true);
    m_verticalHeader->hide();
    auto *outerLayout = new QVBoxLayout(m_verticalHeader);
    outerLayout->setContentsMargins(6, 7, 6, 3);
    outerLayout->setSpacing(6);
    m_workspaceControls = new QWidget(m_verticalHeader);
    auto *workspaceLayout = new QHBoxLayout(m_workspaceControls);
    workspaceLayout->setContentsMargins(0, 0, 0, 0);
    workspaceLayout->setSpacing(4);
    auto *workspaceScroll = new QScrollArea(m_workspaceControls);
    workspaceScroll->setFrameShape(QFrame::NoFrame);
    workspaceScroll->setWidgetResizable(true);
    workspaceScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    workspaceScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    workspaceScroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    workspaceScroll->setFixedHeight(36 + workspaceScroll->horizontalScrollBar()->sizeHint().height());
    auto *workspaceButtons = new QWidget(workspaceScroll);
    m_workspaceButtonsLayout = new QHBoxLayout(workspaceButtons);
    m_workspaceButtonsLayout->setContentsMargins(0, 2, 0, 2);
    m_workspaceButtonsLayout->setSpacing(5);
    workspaceScroll->setWidget(workspaceButtons);
    workspaceLayout->addWidget(workspaceScroll, 1);
    auto *overviewButton = new QToolButton(m_workspaceControls);
    overviewButton->setIcon(QIcon::fromTheme(QStringLiteral("view-grid"), style()->standardIcon(QStyle::SP_FileDialogListView)));
    overviewButton->setAutoRaise(true);
    overviewButton->setFixedSize(28, 32);
    overviewButton->setToolTip(QLocale().language() == QLocale::Russian ? QStringLiteral("Обзор рабочих пространств") : QStringLiteral("Workspace overview"));
    overviewButton->setAccessibleName(overviewButton->toolTip());
    workspaceLayout->addWidget(overviewButton, 0, Qt::AlignTop);
    connect(overviewButton, &QToolButton::clicked, this, &DolphinTabWidget::showWorkspaceOverview);
    auto *manageButton = new QToolButton(m_workspaceControls);
    manageButton->setText(QStringLiteral("⋯"));
    manageButton->setAutoRaise(true);
    manageButton->setFixedSize(28, 32);
    manageButton->setToolTip(i18n("Manage workspaces"));
    workspaceLayout->addWidget(manageButton, 0, Qt::AlignTop);
    outerLayout->addWidget(m_workspaceControls);
    m_workspaceControls->hide();
    connect(manageButton, &QToolButton::clicked, this, &DolphinTabWidget::manageWorkspaces);
    auto *headerLayout = new QHBoxLayout;
    outerLayout->addLayout(headerLayout);
    headerLayout->setContentsMargins(3, 0, 3, 0);
    headerLayout->setSpacing(4);
    auto *headerLabel = new QLabel(i18nc("@title:group", "Tabs"), m_verticalHeader);
    if (QLocale().language() == QLocale::Russian) {
        headerLabel->setText(QStringLiteral("Вкладки"));
    }
    auto headingFont = headerLabel->font();
    headingFont.setBold(true);
    headerLabel->setFont(headingFont);
    headerLayout->addWidget(headerLabel, 1);
    auto *newTabButton = new QToolButton(m_verticalHeader);
    newTabButton->setText(QStringLiteral("+"));
    newTabButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    newTabButton->setAutoRaise(true);
    newTabButton->setMinimumSize(28, 28);
    newTabButton->setToolTip(i18nc("@action:button", "New Tab"));
    newTabButton->setAccessibleName(newTabButton->toolTip());
    auto *searchButton = new QToolButton(m_verticalHeader);
    searchButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-find")));
    searchButton->setAutoRaise(true);
    searchButton->setToolTip(i18n("Search open tabs"));
    auto *groupButton = new QToolButton(m_verticalHeader);
    groupButton->setIcon(QIcon::fromTheme(QStringLiteral("folder-new"), style()->standardIcon(QStyle::SP_FileDialogNewFolder)));
    groupButton->setAutoRaise(true);
    groupButton->setToolTip(QLocale().language() == QLocale::Russian ? QStringLiteral("Управление группами") : QStringLiteral("Manage groups"));
    groupButton->setAccessibleName(groupButton->toolTip());
    headerLayout->addWidget(groupButton);
    connect(groupButton, &QToolButton::clicked, this, &DolphinTabWidget::manageTabGroups);
    headerLayout->addWidget(searchButton);
    connect(searchButton, &QToolButton::clicked, this, &DolphinTabWidget::searchTabs);
    headerLayout->addWidget(newTabButton);
    connect(newTabButton, &QToolButton::clicked, this, [this]() {
        if (currentTabPage()) {
            openNewActivatedTab();
        }
    });
    auto *grip = new QFrame(this);
    grip->setFrameShape(QFrame::VLine);
    grip->setFrameShadow(QFrame::Plain);
    m_verticalGrip = grip;
    m_verticalGrip->hide();
    m_verticalGrip->setCursor(Qt::SplitHCursor);
    m_verticalGrip->setToolTip(i18n("Drag to resize the tab bar"));
    m_verticalGrip->installEventFilter(this);
    tabBar->installEventFilter(this);
    m_workspaceTimer = new QTimer(this);
    m_workspaceTimer->setInterval(5000);
    connect(m_workspaceTimer, &QTimer::timeout, this, &DolphinTabWidget::saveWorkspace);
    updateTabLayout();

    auto stackWidget{findChild<QStackedWidget *>()};
    // i18n: This accessible name will be announced any time the user moves keyboard focus e.g. from the toolbar or the places panel towards the main working
    // area of Dolphin. It gives structure. This container does not only contain the main view but also the status bar, the search panel, filter, and selection
    // mode bars, so calling it just a "View" is a bit wrong, but hopefully still gets the point across.
    stackWidget->setAccessibleName(i18nc("accessible name of Dolphin's view container", "Location View")); // Without this call, the non-descript Qt provided
                                                                                                           // "Layered Pane" role is announced.
}

namespace {
QString workspaceText(const char *english, const char *russian)
{
    return QString::fromUtf8(QLocale().language() == QLocale::Russian ? russian : english);
}


}

bool DolphinTabWidget::initializeWorkspaces()
{
    if (m_workspaceLock || !count()) {
        return false;
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir)) {
        return false;
    }
    auto lock = std::make_unique<QLockFile>(dir + QStringLiteral("/dolphin-workspaces.lock"));
    lock->setStaleLockTime(0);
    if (!lock->tryLock(0)) {
        return false; // A second window/process must not overwrite this session.
    }
    m_workspaceLock = std::move(lock);
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    KConfigGroup root(&config, QStringLiteral("Workspaces"));
    auto ids = root.readEntry("Ids", QStringList());
    if (ids.isEmpty()) {
        ids = {QStringLiteral("work"), QStringLiteral("personal")};
        root.writeEntry("Ids", ids);
        config.group(ids.at(0)).writeEntry("Name", workspaceText("Work", "Работа"));
        config.group(ids.at(1)).writeEntry("Name", workspaceText("Personal", "Личное"));
        root.writeEntry("Active", ids.first());
        config.sync();
    }
    m_workspaceId = root.readEntry("Active", ids.first());
    if (!ids.contains(m_workspaceId)) {
        m_workspaceId = ids.first();
    }
    if (!NeoWorkspace::validWorkspaceGroup(config.group(m_workspaceId))) {
        // Preserve the damaged session on disk, rather than autosaving over it.
        m_workspaceLock.reset();
        QMessageBox::warning(this, windowTitle(), workspaceText("Saved workspace is damaged. Automatic workspace saving is disabled for this window.", "Сохранённое пространство повреждено. Автосохранение пространств в этом окне отключено."));
        return false;
    }
    const bool restored = config.group(m_workspaceId).readEntry("Tab Count", 0) > 0;
    if (restored) {
        restoreWorkspace(m_workspaceId);
    }
    refreshWorkspaceSelector();
    m_workspaceControls->show();
    scheduleVerticalLayout();
    saveWorkspace();
    m_workspaceTimer->start();
    return restored;
}

void DolphinTabWidget::writeWorkspaceGroup(KConfigGroup &group, int excludedIndex) const
{
    const int oldCount = group.readEntry("Tab Count", 0);
    const int remaining = count() - (excludedIndex >= 0 ? 1 : 0);
    int active = currentIndex();
    if (excludedIndex >= 0 && active >= excludedIndex) {
        if (active > excludedIndex) --active;
        else active = qMin(active, remaining - 1);
    }
    group.writeEntry("Tab Count", remaining);
    group.writeEntry("Active Tab Index", qMax(0, active));
    int outputIndex = 0;
    for (int i = 0; i < count(); ++i) {
        if (i == excludedIndex) continue;
        const auto meta = tabBar()->tabData(i).toMap();
        group.writeEntry(QStringLiteral("Tab Data %1").arg(outputIndex), tabPageAt(i)->saveState());
        group.writeEntry(QStringLiteral("Custom Pin %1").arg(outputIndex), meta.value(QStringLiteral("pin")).toBool());
        group.writeEntry(QStringLiteral("Custom Lock %1").arg(outputIndex), meta.value(QStringLiteral("pin")).toBool() && meta.value(QStringLiteral("lock")).toBool());
        group.writeEntry(QStringLiteral("Custom Color %1").arg(outputIndex), meta.value(QStringLiteral("color")).toString());
        group.writeEntry(QStringLiteral("Custom Group %1").arg(outputIndex), meta.value(QStringLiteral("group")).toString());
        ++outputIndex;
    }
    group.writeEntry("Group Order", m_groupOrder);
    group.writeEntry("Group Icon Names", m_groupIcons.keys());
    group.writeEntry("Group Icons", m_groupIcons.values());
    auto collapsed = m_collapsedGroups.values();
    std::sort(collapsed.begin(), collapsed.end()); // Stable serialization avoids writes caused only by set iteration order.
    group.writeEntry("Collapsed Groups", collapsed);
    group.writeEntry("Group Color Names", m_groupColors.keys());
    group.writeEntry("Group Colors", m_groupColors.values());
    for (int i = remaining; i < oldCount; ++i) {
        group.deleteEntry(QStringLiteral("Tab Data ") + QString::number(i));
        for (const auto &key : {QStringLiteral("Custom Pin %1"), QStringLiteral("Custom Lock %1"), QStringLiteral("Custom Color %1"), QStringLiteral("Custom Group %1")}) {
            group.deleteEntry(key.arg(i));
        }
    }
}

bool DolphinTabWidget::saveWorkspace()
{
    if (!m_workspaceLock || m_workspaceRestoring || m_workspaceId.isEmpty() || !count() || count() > 1000) {
        return false;
    }
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    KConfigGroup group(&config, m_workspaceId);
    writeWorkspaceGroup(group);
    config.group(QStringLiteral("Workspaces")).writeEntry("Active", m_workspaceId);
    if (!config.sync()) {
        config.markAsClean(); // Do not retry a failed transaction in the destructor.
        return false;
    }
    {
        // One consistent snapshot per day; keep the most recent 30 days with activity.
        const QString base = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
        QDir history(base + QStringLiteral("/neodolphin-history"));
        if (!history.mkpath(QStringLiteral("."))) return true;
        const QString name = QDate::currentDate().toString(Qt::ISODate) + QStringLiteral(".workspaces");
        if (!history.exists(name)) {
            QFile source(base + QStringLiteral("/dolphin-workspacesrc"));
            if (!source.open(QIODevice::ReadOnly) || source.size() > 32 * 1024 * 1024) return true;
            const QByteArray bytes = source.readAll();
            if (source.error() != QFile::NoError || bytes.isEmpty()) return true;
            QSaveFile snapshot(history.filePath(name));
            if (!snapshot.open(QIODevice::WriteOnly)) return true;
            snapshot.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            if (snapshot.write(bytes) != bytes.size() || !snapshot.commit()) return true;
            const auto files = history.entryList({QStringLiteral("[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9].workspaces")}, QDir::Files | QDir::NoSymLinks, QDir::Name);
            for (int i = 0; i < files.size() - 30; ++i) history.remove(files.at(i));
        }
    }
    return true;
}

void DolphinTabWidget::restoreWorkspace(const QString &id)
{
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    KConfigGroup group(&config, id);
    const int savedCount = group.readEntry("Tab Count", 0);
    const int oldCount = count();
    // Keep the old frame visible while rebuilding the workspace. Do not block
    // currentChanged: Dolphin needs it to reconnect the active navigators.
    QWidget *const topLevel = window();
    const bool updatesWereEnabled = topLevel->updatesEnabled();
    if (updatesWereEnabled) topLevel->setUpdatesEnabled(false);
    const auto resumePainting = qScopeGuard([topLevel, updatesWereEnabled]() {
        if (updatesWereEnabled) topLevel->setUpdatesEnabled(true);
    });
    m_workspaceRestoring = true;
    m_collapsedGroups.clear();
    m_groupColors.clear();
    m_groupOrder = group.readEntry("Group Order", QStringList());
    m_groupOrder.removeAll(QString());
    m_groupOrder.removeDuplicates();
    m_groupIcons.clear();
    const auto iconNames = group.readEntry("Group Icon Names", QStringList());
    const auto icons = group.readEntry("Group Icons", QStringList());
    for (int i = 0; i < qMin(iconNames.size(), icons.size()); ++i) {
        if (!iconNames.at(i).isEmpty() && !icons.at(i).isEmpty()) m_groupIcons.insert(iconNames.at(i), icons.at(i));
    }
    const auto colorNames = group.readEntry("Group Color Names", QStringList());
    const auto colors = group.readEntry("Group Colors", QStringList());
    for (int i = 0; i < qMin(colorNames.size(), colors.size()); ++i) {
        if (!colorNames.at(i).isEmpty() && QColor(colors.at(i)).isValid())
            m_groupColors.insert(colorNames.at(i), colors.at(i));
    }
    for (const auto &name : group.readEntry("Collapsed Groups", QStringList())) {
        m_collapsedGroups.insert(name);
    }
    // Never leave QTabWidget empty: Dolphin's currentChanged handler requires a page.
    auto *first = createTab(QUrl::fromLocalFile(QDir::homePath()), QUrl(), NewTabPosition::AtEnd);
    setCurrentWidget(first);
    for (int i = oldCount - 1; i >= 0; --i) {
        auto *old = tabPageAt(i);
        removeTab(i);
        old->deleteLater();
    }
    for (int i = 0; i < savedCount; ++i) {
        auto *page = i == 0 ? first : createTab(QUrl::fromLocalFile(QDir::homePath()), QUrl(), NewTabPosition::AtEnd);
        setCurrentWidget(page);
        page->restoreState(group.readEntry(QStringLiteral("Tab Data ") + QString::number(i), QByteArray()));
        const int index = indexOf(page);
        QVariantMap meta;
        meta.insert(QStringLiteral("pin"), group.readEntry(QStringLiteral("Custom Pin %1").arg(i), false));
        meta.insert(QStringLiteral("lock"), group.readEntry(QStringLiteral("Custom Lock %1").arg(i), false));
        meta.insert(QStringLiteral("color"), group.readEntry(QStringLiteral("Custom Color %1").arg(i), QString()));
        meta.insert(QStringLiteral("group"), group.readEntry(QStringLiteral("Custom Group %1").arg(i), QString()));
        tabBar()->setTabData(index, meta);
        updateTabName(index);
    }
    setCurrentIndex(qBound(0, group.readEntry("Active Tab Index", 0), count() - 1));
    m_workspaceRestoring = false;
    applyGroupVisibility();
    // QTabWidget may reset the custom tab bar geometry during tab insertion.
    // Finish the layout before allowing the new frame to be painted.
    if (topLevel->layout()) topLevel->layout()->activate();
    if (layout()) layout()->activate();
    layoutVerticalControls();
}

void DolphinTabWidget::refreshWorkspaceSelector()
{
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    const auto ids = config.group(QStringLiteral("Workspaces")).readEntry("Ids", QStringList());
    while (auto *item = m_workspaceButtonsLayout->takeAt(0)) {
        if (auto *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    for (const auto &id : ids) {
        const QString name = config.group(id).readEntry("Name", id);
        auto *button = new QToolButton;
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(18, 18));
        const QString defaultIcon = id == ids.value(0) ? QStringLiteral("folder-documents")
            : id == ids.value(1) ? QStringLiteral("user-home") : QStringLiteral("folder");
        const QString iconName = config.group(id).readEntry("Icon", defaultIcon);
        const QIcon fallback = QIcon::fromTheme(defaultIcon, style()->standardIcon(QStyle::SP_DirIcon));
        const QIcon customIcon = QDir::isAbsolutePath(iconName) ? QIcon(iconName) : QIcon::fromTheme(iconName);
        button->setIcon(customIcon.isNull() ? fallback : customIcon);
        button->setText(name);
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, this, [this, id, button](const QPoint &pos) {
            QMenu menu(this);
            auto *choose = menu.addAction(workspaceText("Choose icon…", "Выбрать значок…"));
            auto *reset = menu.addAction(workspaceText("Reset icon", "Сбросить значок"));
            auto *color = menu.addAction(workspaceText("Workspace color…", "Цвет пространства…"));
            auto *clearColor = menu.addAction(workspaceText("Reset color", "Сбросить цвет"));
            const auto *selected = menu.exec(button->mapToGlobal(pos));
            if (selected == choose) {
                chooseWorkspaceIcon(id);
            } else if ((selected == color || selected == clearColor) && m_workspaceLock) {
                KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
                auto group = config.group(id);
                if (selected == color) {
                    const QColor chosen = QColorDialog::getColor(QColor(group.readEntry("Color", QStringLiteral("#4488bb"))), this);
                    if (!chosen.isValid()) return;
                    group.writeEntry("Color", chosen.name());
                } else {
                    group.deleteEntry("Color");
                }
                config.sync();
                refreshWorkspaceSelector();
            } else if (selected == reset && m_workspaceLock) {
                KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
                config.group(id).deleteEntry("Icon");
                config.sync();
                refreshWorkspaceSelector();
            }
        });
        button->setProperty("neoWorkspaceDropId", id);
        button->setAcceptDrops(true);
        button->installEventFilter(this);
        button->setToolTip(name + QStringLiteral("\n") + workspaceText("Ctrl+drag a tab here to move it", "Ctrl+перетаскивание вкладки — перенос сюда"));
        button->setAccessibleName(name);
        button->setCheckable(true);
        button->setChecked(id == m_workspaceId);
        button->setFixedSize(32, 32);
        const QColor accent(config.group(id).readEntry("Color", QString()));
        button->setStyleSheet(QStringLiteral(
            "QToolButton { border: 1px solid transparent; border-radius: 8px; padding: 4px; }"
            "QToolButton:hover { background: palette(alternate-base); border-color: palette(mid); }"
            "QToolButton:checked { background: palette(highlight); color: palette(highlighted-text); border: 2px solid %1; }"
            "QToolButton { border-bottom: 2px solid %1; }").arg(accent.isValid() ? accent.name() : QStringLiteral("transparent")));
        m_workspaceButtonsLayout->addWidget(button);
        connect(button, &QToolButton::clicked, this, [this, id, button]() {
            if (id == m_workspaceId) {
                button->setChecked(true);
            } else {
                switchWorkspace(id);
                button->setChecked(id == m_workspaceId);
            }
        });
    }
    m_workspaceButtonsLayout->addStretch(1);
}

void DolphinTabWidget::switchWorkspace(const QString &id)
{
    if (!m_workspaceLock || id.isEmpty() || id == m_workspaceId) {
        return;
    }
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    if (!config.group(QStringLiteral("Workspaces")).readEntry("Ids", QStringList()).contains(id)
        || !NeoWorkspace::validWorkspaceGroup(config.group(id))) {
        QMessageBox::warning(this, windowTitle(), workspaceText("Cannot restore destination workspace.", "Не удалось восстановить пространство назначения."));
        return;
    }
    if (!saveWorkspace()) {
        QMessageBox::warning(this, windowTitle(), workspaceText("Cannot save current workspace. Switching cancelled.", "Не удалось сохранить текущее пространство. Переключение отменено."));
        return;
    }
    // Persist the selected workspace before discarding the current live tabs.
    KConfig selection(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    selection.group(QStringLiteral("Workspaces")).writeEntry("Active", id);
    if (!selection.sync()) {
        selection.markAsClean();
        QMessageBox::warning(this, windowTitle(), workspaceText("Cannot save workspace selection. Switching cancelled.", "Не удалось сохранить выбор пространства. Переключение отменено."));
        return;
    }
    m_workspaceId = id;
    restoreWorkspace(id);
    // The workspace list and icons have not changed. Keep the existing widgets
    // instead of hiding and recreating the entire header on every switch.
    for (int i = 0; i < m_workspaceButtonsLayout->count(); ++i) {
        auto *button = qobject_cast<QToolButton *>(m_workspaceButtonsLayout->itemAt(i)->widget());
        if (button) button->setChecked(button->property("neoWorkspaceDropId").toString() == m_workspaceId);
    }
}

void DolphinTabWidget::chooseWorkspaceIcon(const QString &id)
{
    if (!m_workspaceLock) {
        return;
    }
    const QString icon = KIconDialog::getIcon(KIconLoader::Desktop, KIconLoader::Any, false, 0, false, this,
        workspaceText("Choose workspace icon", "Выбор значка пространства"));
    if (icon.isEmpty()) {
        return;
    }
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    config.group(id).writeEntry("Icon", icon);
    config.sync();
    refreshWorkspaceSelector();
}

void DolphinTabWidget::manageWorkspaces()
{
    if (!m_workspaceLock) {
        return;
    }
    QMenu menu(this);
    auto *add = menu.addAction(workspaceText("New workspace", "Создать пространство"));
    auto *rename = menu.addAction(workspaceText("Rename workspace", "Переименовать пространство"));
    auto *chooseIcon = menu.addAction(workspaceText("Choose icon…", "Выбрать значок…"));
    auto *remove = menu.addAction(workspaceText("Delete workspace", "Удалить пространство"));
    menu.addSeparator();
    auto *groups = menu.addAction(workspaceText("Tab groups…", "Группы вкладок…"));
    auto *exportAction = menu.addAction(workspaceText("Export workspaces…", "Экспорт пространств…"));
    auto *importAction = menu.addAction(workspaceText("Import workspaces…", "Импорт пространств…"));
    auto *historyAction = menu.addAction(workspaceText("Restore daily snapshot…", "Восстановить дневную копию…"));
    auto *overviewAction = menu.addAction(workspaceText("Workspace overview…", "Обзор рабочих пространств…"));
    KConfig menuConfig(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    remove->setEnabled(menuConfig.group(QStringLiteral("Workspaces")).readEntry("Ids", QStringList()).size() > 1);
    const auto *selected = menu.exec(QCursor::pos());
    if (!selected) {
        return;
    }
    if (selected == groups) { manageTabGroups(); return; }
    if (selected == overviewAction) { showWorkspaceOverview(); return; }
    if (selected == add) { createWorkspace(); return; }
    if (selected == historyAction) {
        saveWorkspace();
        QDir history(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/neodolphin-history"));
        const auto files = history.entryList({QStringLiteral("[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9].workspaces")}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::Reversed);
        if (files.isEmpty()) { QMessageBox::information(this, windowTitle(), workspaceText("No snapshots yet.", "Пока нет дневных копий.")); return; }
        bool ok = false;
        const QString name = QInputDialog::getItem(this, workspaceText("Workspace history", "История пространств"), workspaceText("Snapshot:", "Резервная копия:"), files, 0, false, &ok);
        if (ok && files.contains(name)) workspaceBackup(true, history.filePath(name));
        return;
    }
    if (selected == exportAction || selected == importAction) { workspaceBackup(selected == importAction); return; }
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    KConfigGroup root(&config, QStringLiteral("Workspaces"));
    auto ids = root.readEntry("Ids", QStringList());
    if (selected == chooseIcon) {
        chooseWorkspaceIcon(m_workspaceId);
        return;
    }
    if (selected == rename) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, workspaceText("Workspace", "Рабочее пространство"),
            workspaceText("Name:", "Название:"), QLineEdit::Normal,
            config.group(m_workspaceId).readEntry("Name", m_workspaceId), &ok).trimmed();
        if (!ok || name.isEmpty()) {
            return;
        }
        config.group(m_workspaceId).writeEntry("Name", name);
        config.sync();
        refreshWorkspaceSelector();
    } else if (selected == remove && ids.size() > 1) {
        if (QMessageBox::question(this, workspaceText("Delete workspace", "Удалить пространство"),
                workspaceText("Delete this workspace and its saved tabs? Files will not be deleted.", "Удалить пространство и сохранённые вкладки? Файлы не будут удалены.")) != QMessageBox::Yes) {
            return;
        }
        const QString oldId = m_workspaceId;
        ids.removeAll(oldId);
        switchWorkspace(ids.first());
        if (m_workspaceId == oldId) return;
        // Reopen after switching, which writes the active workspace.
        KConfig updated(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
        updated.group(QStringLiteral("Workspaces")).writeEntry("Ids", ids);
        updated.deleteGroup(oldId);
        updated.sync();
        refreshWorkspaceSelector();
    }
}

void DolphinTabWidget::scheduleGroupLayout()
{
    if (m_workspaceRestoring || m_groupLayoutPending || m_groupLayoutRunning) return;
    m_groupLayoutPending = true;
    QTimer::singleShot(0, this, [this]() {
        m_groupLayoutPending = false;
        if (!m_workspaceRestoring) applyGroupVisibility();
    });
}

void DolphinTabWidget::applyGroupVisibility()
{
    if (m_groupLayoutRunning || m_workspaceRestoring) return;
    m_groupLayoutRunning = true;
    const bool vertical = tabPosition() == West || tabPosition() == East;
    QList<DolphinTabPage *> pinned, ungrouped;
    QMap<QString, QList<DolphinTabPage *>> groups;
    for (int i = 0; i < count(); ++i) {
        const auto meta = tabBar()->tabData(i).toMap();
        const auto group = meta.value(QStringLiteral("group")).toString();
        if (!group.isEmpty() && !m_groupOrder.contains(group)) m_groupOrder.append(group);
        if (meta.value(QStringLiteral("pin")).toBool()) pinned.append(tabPageAt(i));
        else if (group.isEmpty()) ungrouped.append(tabPageAt(i));
        else {
            groups[group].append(tabPageAt(i));
        }
    }
    if (vertical) {
        auto sorted = pinned;
        for (const auto &name : m_groupOrder) sorted.append(groups.value(name));
        sorted.append(ungrouped);
        for (int i = 0; i < sorted.size(); ++i) {
            const int from = indexOf(sorted.at(i));
            if (from != i) tabBar()->moveTab(from, i);
        }
    }
    QSet<QString> represented;
    bool pinnedHeader = false;
    bool changed = false;
    for (int i = 0; i < count(); ++i) {
        const auto old = tabBar()->tabData(i).toMap();
        auto meta = old;
        for (const auto &key : {"_header", "_headerOnly", "_pinnedHeader", "_collapsed", "_count", "_groupColor", "_groupIcon"}) meta.remove(QString::fromLatin1(key));
        const bool pin = meta.value(QStringLiteral("pin")).toBool();
        if (!pin) meta.remove(QStringLiteral("lock"));
        tabPageAt(i)->setProperty("neoAddressLocked", pin && meta.value(QStringLiteral("lock")).toBool());
        const auto group = meta.value(QStringLiteral("group")).toString();
        const bool collapsed = m_collapsedGroups.contains(group);
        if (!pin && m_groupColors.contains(group)) meta.insert(QStringLiteral("_groupColor"), m_groupColors.value(group));
        bool visible = i == currentIndex() || pin || !collapsed;
        if (vertical && pin && !pinnedHeader) {
            pinnedHeader = true;
            meta.insert(QStringLiteral("_header"), workspaceText("Pinned", "Закреплённые"));
            meta.insert(QStringLiteral("_pinnedHeader"), true);
            meta.insert(QStringLiteral("_count"), int(pinned.size()));
        } else if (vertical && !pin && !group.isEmpty() && !represented.contains(group)) {
            represented.insert(group);
            meta.insert(QStringLiteral("_header"), group);
            meta.insert(QStringLiteral("_groupIcon"), m_groupIcons.value(group));
            meta.insert(QStringLiteral("_collapsed"), collapsed);
            meta.insert(QStringLiteral("_count"), int(groups.value(group).size()));
            meta.insert(QStringLiteral("_headerOnly"), collapsed && i != currentIndex());
            visible = true; // keep a clickable header even with all member rows collapsed
        }
        if (meta != old) { tabBar()->setTabData(i, meta); changed = true; }
        if (tabBar()->isTabVisible(i) != visible) { setTabVisible(i, visible); changed = true; }
    }
    if (changed) static_cast<DolphinTabBar *>(tabBar())->refreshGroupLayout();
    m_groupLayoutRunning = false;
    scheduleVerticalLayout();
}

void DolphinTabWidget::groupHeaderMenu(const QString &name, const QPoint &position)
{
    if (name.isEmpty()) return;
    QMenu menu(this);
    auto *toggle = menu.addAction(m_collapsedGroups.contains(name) ? workspaceText("Expand", "Развернуть") : workspaceText("Collapse", "Свернуть"));
    auto *add = menu.addAction(workspaceText("New tab in group", "Новая вкладка в группе"));
    auto *rename = menu.addAction(workspaceText("Rename group…", "Переименовать группу…"));
    auto *remove = menu.addAction(workspaceText("Ungroup tabs", "Расформировать группу"));
    menu.addSeparator();
    auto *color = menu.addAction(workspaceText("Group color…", "Цвет группы…"));
    auto *resetColor = menu.addAction(workspaceText("Reset group color", "Сбросить цвет группы"));
    auto *icon = menu.addAction(workspaceText("Group icon…", "Значок группы…"));
    auto *resetIcon = menu.addAction(workspaceText("Reset group icon", "Сбросить значок группы"));
    resetIcon->setEnabled(m_groupIcons.contains(name));
    auto *up = menu.addAction(workspaceText("Move group up", "Переместить группу выше"));
    auto *down = menu.addAction(workspaceText("Move group down", "Переместить группу ниже"));
    const int pos = m_groupOrder.indexOf(name);
    up->setEnabled(pos > 0);
    down->setEnabled(pos >= 0 && pos + 1 < m_groupOrder.size());
    resetColor->setEnabled(m_groupColors.contains(name));
    const auto *selected = menu.exec(position);
    if (!selected) return;
    if (selected == toggle) {
        if (m_collapsedGroups.contains(name)) m_collapsedGroups.remove(name); else m_collapsedGroups.insert(name);
    } else if (selected == icon) {
        const QString chosen = KIconDialog::getIcon(KIconLoader::Desktop, KIconLoader::Any, false, 0, false, this,
            workspaceText("Choose group icon", "Выбор значка группы"));
        if (chosen.isEmpty()) return;
        m_groupIcons.insert(name, chosen);
    } else if (selected == resetIcon) {
        m_groupIcons.remove(name);
    } else if (selected == up || selected == down) {
        const int from = m_groupOrder.indexOf(name);
        const int to = from + (selected == up ? -1 : 1);
        if (from < 0 || to < 0 || to >= m_groupOrder.size()) return;
        m_groupOrder.move(from, to);
    } else if (selected == color) {
        const QColor chosen = QColorDialog::getColor(QColor(m_groupColors.value(name, QStringLiteral("#4488bb"))), this, workspaceText("Group color", "Цвет группы"));
        if (!chosen.isValid()) return;
        m_groupColors.insert(name, chosen.name());
    } else if (selected == resetColor) {
        m_groupColors.remove(name);
    } else if (selected == add && currentTabPage()) {
        openNewActivatedTab();
        auto meta = tabBar()->tabData(currentIndex()).toMap();
        meta.insert(QStringLiteral("group"), name);
        tabBar()->setTabData(currentIndex(), meta);
        m_collapsedGroups.remove(name);
    } else if (selected == rename || selected == remove) {
        QString target;
        if (selected == rename) {
            bool ok = false;
            target = QInputDialog::getText(this, workspaceText("Rename group", "Переименовать группу"), workspaceText("Name:", "Название:"), QLineEdit::Normal, name, &ok).trimmed();
            if (!ok || target.isEmpty() || target == name || m_groupOrder.contains(target)) return;
        }
        for (int i = 0; i < count(); ++i) {
            auto meta = tabBar()->tabData(i).toMap();
            if (meta.value(QStringLiteral("group")).toString() != name) continue;
            meta.insert(QStringLiteral("group"), target);
            tabBar()->setTabData(i, meta);
        }
        if (m_collapsedGroups.remove(name) && !target.isEmpty()) m_collapsedGroups.insert(target);
        const int oldPos = m_groupOrder.indexOf(name);
        if (oldPos >= 0) {
            if (target.isEmpty()) m_groupOrder.removeAt(oldPos);
            else m_groupOrder[oldPos] = target;
        }
        const QString oldIcon = m_groupIcons.take(name);
        if (!target.isEmpty() && !oldIcon.isEmpty()) m_groupIcons.insert(target, oldIcon);
        const QString oldColor = m_groupColors.take(name);
        if (!target.isEmpty() && !oldColor.isEmpty() && !m_groupColors.contains(target)) m_groupColors.insert(target, oldColor);
    }
    applyGroupVisibility();
    saveWorkspace();
}

void DolphinTabWidget::createTabGroup()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, workspaceText("New group", "Новая группа"),
        workspaceText("Name:", "Название:"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty() || m_groupOrder.contains(name)) return;
    m_groupOrder.append(name);
    applyGroupVisibility();
    saveWorkspace();
}

void DolphinTabWidget::manageTabGroups()
{
    applyGroupVisibility();
    QMenu menu(this);
    auto *create = menu.addAction(workspaceText("New empty group…", "Создать пустую группу…"));
    menu.addSeparator();
    for (const auto &name : m_groupOrder) {
        int members = 0;
        for (int i = 0; i < count(); ++i) {
            if (tabBar()->tabData(i).toMap().value(QStringLiteral("group")).toString() == name) ++members;
        }
        auto *action = menu.addAction(QIcon::fromTheme(m_groupIcons.value(name, QStringLiteral("folder"))),
            QStringLiteral("%1 (%2)").arg(name).arg(members));
        action->setData(name);
    }
    const auto *selected = menu.exec(QCursor::pos());
    if (selected == create) createTabGroup();
    else if (selected) groupHeaderMenu(selected->data().toString(), QCursor::pos());
}

void DolphinTabWidget::populateWorkspaceTabs(QListWidget *list)
{
    saveWorkspace();
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    const QString currentName = config.group(m_workspaceId).readEntry("Name", m_workspaceId);
    for (int i = 0; i < count(); ++i) {
        auto *page = tabPageAt(i);
        QString path = page->primaryViewContainer()->url().toDisplayString(QUrl::RemovePassword);
        if (page->splitViewEnabled()) path += QStringLiteral(" | ") + page->secondaryViewContainer()->url().toDisplayString(QUrl::RemovePassword);
        auto *item = new QListWidgetItem(tabIcon(i), currentName + QStringLiteral(" / ") + tabText(i) + QStringLiteral(" — ") + path, list);
        item->setData(Qt::UserRole, i);
        item->setData(Qt::UserRole + 1, m_workspaceId);
        item->setData(Qt::UserRole + 2, page->primaryViewContainer()->url());
        item->setData(Qt::UserRole + 3, path);
        item->setData(Qt::UserRole + 4, tabText(i));
    }
    if (m_workspaceLock) {
        for (const auto &id : config.group(QStringLiteral("Workspaces")).readEntry("Ids", QStringList())) {
            if (id == m_workspaceId) continue;
            const auto group = config.group(id);
            const QString name = group.readEntry("Name", id);
            const int n = qBound(0, group.readEntry("Tab Count", 0), 1000);
            for (int i = 0; i < n; ++i) {
                const QByteArray data = group.readEntry(QStringLiteral("Tab Data ") + QString::number(i), QByteArray());
                if (data.size() > 1024 * 1024) continue;
                QDataStream stream(data);
                quint32 version = 0;
                bool split = false;
                QUrl primary;
                stream >> version >> split >> primary;
                if (stream.status() != QDataStream::Ok || version < 2 || version > 3 || !primary.isValid()) continue;
                // The on-disk tab format is shared with DolphinTabPage::saveState.
                // Decode view-state fields only to reach the secondary URL and custom label.
                auto skipViewState = [&stream]() {
                    bool editable = false;
                    quint32 viewVersion = 0;
                    stream >> editable >> viewVersion;
                    if (stream.status() != QDataStream::Ok || viewVersion != 1) return false;
                    QUrl focused;
                    QList<QUrl> selected;
                    QPoint position;
                    QSet<QUrl> expanded;
                    stream >> focused >> selected >> position >> expanded;
                    return stream.status() == QDataStream::Ok;
                };
                QString path = primary.toDisplayString(QUrl::RemovePassword);
                QString label;
                if (data.size() <= 1024 * 1024 && skipViewState()) {
                    bool valid = true;
                    if (split) {
                        QUrl secondary;
                        stream >> secondary;
                        if (stream.status() == QDataStream::Ok && secondary.isValid()) path += QStringLiteral(" | ") + secondary.toDisplayString(QUrl::RemovePassword);
                        valid = skipViewState();
                    }
                    if (valid) {
                        bool primaryActive = false;
                        QByteArray splitterState;
                        stream >> primaryActive >> splitterState;
                        if (version >= 3) {
                            int lastPosition = 0;
                            stream >> lastPosition;
                        }
                        if (!stream.atEnd() && stream.status() == QDataStream::Ok) stream >> label;
                        if (stream.status() != QDataStream::Ok) label.clear();
                    }
                }
                const QString display = name + QStringLiteral(" / ") + (label.isEmpty() ? QString() : label + QStringLiteral(" — ")) + path;
                auto *item = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("folder")), display, list);
                item->setData(Qt::UserRole, i);
                item->setData(Qt::UserRole + 1, id);
                item->setData(Qt::UserRole + 2, primary);
                item->setData(Qt::UserRole + 3, path);
                const QString filename = primary.fileName();
                item->setData(Qt::UserRole + 4, label.isEmpty() ? (filename.isEmpty() ? path : filename) : label);
            }
        }
    }
}

bool DolphinTabWidget::activateWorkspaceTab(const QString &id, int index, const QUrl &url)
{
    if (!id.isEmpty() && id != m_workspaceId) {
        switchWorkspace(id);
        if (m_workspaceId != id) return false;
        if (index < 0 || index >= count() || tabPageAt(index)->primaryViewContainer()->url() != url) {
            index = -1;
            for (int i = 0; i < count(); ++i) {
                if (tabPageAt(i)->primaryViewContainer()->url() == url) { index = i; break; }
            }
        }
    }
    if (index < 0 || index >= count()) return false;
    m_collapsedGroups.remove(tabBar()->tabData(index).toMap().value(QStringLiteral("group")).toString());
    setTabVisible(index, true);
    setCurrentIndex(index);
    applyGroupVisibility();
    saveWorkspace();
    return true;
}

void DolphinTabWidget::searchTabs()
{
    QDialog dialog(this);
    dialog.setWindowTitle(workspaceText("Find tabs in all workspaces", "Поиск по всем пространствам"));
    dialog.resize(540, 340);
    auto *layout = new QVBoxLayout(&dialog);
    auto *edit = new QLineEdit(&dialog);
    edit->setPlaceholderText(workspaceText("Name or path…", "Название или путь…"));
    auto *list = new QListWidget(&dialog);
    layout->addWidget(edit);
    layout->addWidget(list);
    populateWorkspaceTabs(list);
    connect(edit, &QLineEdit::textChanged, &dialog, [list](const QString &query) {
        QListWidgetItem *first = nullptr;
        for (int i = 0; i < list->count(); ++i) {
            auto *item = list->item(i);
            const bool match = item->text().contains(query, Qt::CaseInsensitive);
            item->setHidden(!match);
            if (match && !first) first = item;
        }
        list->setCurrentItem(first);
    });
    auto activate = [this, list, &dialog]() {
        auto *item = list->currentItem();
        if (!item || item->isHidden()) return;
        if (activateWorkspaceTab(item->data(Qt::UserRole + 1).toString(), item->data(Qt::UserRole).toInt(), item->data(Qt::UserRole + 2).toUrl())) dialog.accept();
    };
    connect(edit, &QLineEdit::returnPressed, &dialog, activate);
    connect(list, &QListWidget::itemActivated, &dialog, [activate](QListWidgetItem *) { activate(); });
    list->setCurrentRow(0);
    edit->setFocus();
    dialog.exec();
}

bool DolphinTabWidget::createWorkspace()
{
    if (!m_workspaceLock) return false;
    bool ok = false;
    const QString name = QInputDialog::getText(this, workspaceText("Workspace", "Рабочее пространство"),
        workspaceText("Name:", "Название:"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return false;
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    auto root = config.group(QStringLiteral("Workspaces"));
    auto ids = root.readEntry("Ids", QStringList());
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ids.append(id);
    config.group(id).writeEntry("Name", name);
    root.writeEntry("Ids", ids);
    if (!config.sync()) {
        QMessageBox::warning(this, windowTitle(), workspaceText("Could not save workspace.", "Не удалось сохранить пространство."));
        return false;
    }
    switchWorkspace(id);
    return m_workspaceId == id;
}

void DolphinTabWidget::showWorkspaceOverview()
{
    if (!m_workspaceLock) {
        QMessageBox::information(this, windowTitle(), workspaceText("Open the overview in the main NeoDolphin window.", "Откройте обзор в основном окне NeoDolphin."));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(workspaceText("Workspace overview — NeoDolphin", "Обзор пространств — NeoDolphin"));
    dialog.resize(820, 560);
    auto *layout = new QVBoxLayout(&dialog);
    auto *heading = new QHBoxLayout;
    auto *title = new QLabel(workspaceText("Workspaces", "Рабочие пространства"), &dialog);
    auto font = title->font();
    font.setBold(true);
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 3);
    title->setFont(font);
    heading->addWidget(title, 1);
    auto *create = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), workspaceText("New workspace", "Создать пространство"), &dialog);
    heading->addWidget(create);
    layout->addLayout(heading);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scroll);
    auto *grid = new QGridLayout(content);
    grid->setContentsMargins(2, 2, 2, 2);
    grid->setSpacing(12);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    QListWidget snapshot;
    populateWorkspaceTabs(&snapshot);
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    const auto ids = config.group(QStringLiteral("Workspaces")).readEntry("Ids", QStringList());
    QString chosenId;
    int chosenIndex = -1;
    QUrl chosenUrl;
    bool createRequested = false;
    connect(create, &QPushButton::clicked, &dialog, [&]() { createRequested = true; dialog.accept(); });
    for (int columnIndex = 0; columnIndex < ids.size(); ++columnIndex) {
        const QString id = ids.at(columnIndex);
        const auto group = config.group(id);
        const bool active = id == m_workspaceId;
        QColor accent(group.readEntry("Color", QString()));
        if (!accent.isValid()) accent = palette().color(active ? QPalette::Highlight : QPalette::Mid);
        auto *card = new QFrame(content);
        card->setObjectName(QStringLiteral("workspaceOverviewCard"));
        card->setStyleSheet(QStringLiteral("QFrame#workspaceOverviewCard { background: palette(base); border: 1px solid %1; border-radius: 9px; }").arg(accent.name()));
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(10, 10, 10, 10);
        auto *bar = new QFrame(card);
        bar->setFixedHeight(3);
        bar->setStyleSheet(QStringLiteral("background: %1; border-radius: 1px;").arg(accent.name()));
        cardLayout->addWidget(bar);
        const QString defaultIcon = columnIndex == 0 ? QStringLiteral("folder-documents") : columnIndex == 1 ? QStringLiteral("user-home") : QStringLiteral("folder");
        const QString iconName = group.readEntry("Icon", defaultIcon);
        QIcon icon = QDir::isAbsolutePath(iconName) ? QIcon(iconName) : QIcon::fromTheme(iconName);
        if (icon.isNull()) icon = style()->standardIcon(QStyle::SP_DirIcon);
        auto *open = new QPushButton(icon, group.readEntry("Name", id), card);
        open->setIconSize(QSize(24, 24));
        open->setToolTip(workspaceText("Switch to workspace", "Переключиться в пространство"));
        connect(open, &QPushButton::clicked, &dialog, [&, id]() { chosenId = id; chosenIndex = -1; dialog.accept(); });
        auto *cardHeader = new QHBoxLayout;
        cardHeader->addWidget(open, 1);
        auto *editIcon = new QToolButton(card);
        editIcon->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-icons"), style()->standardIcon(QStyle::SP_FileDialogDetailedView)));
        editIcon->setToolTip(workspaceText("Change workspace icon", "Изменить значок пространства"));
        editIcon->setAccessibleName(editIcon->toolTip());
        editIcon->setAutoRaise(true);
        cardHeader->addWidget(editIcon);
        auto *editColor = new QToolButton(card);
        editColor->setToolTip(workspaceText("Change workspace color", "Изменить цвет пространства"));
        editColor->setAccessibleName(editColor->toolTip());
        editColor->setAutoRaise(true);
        cardHeader->addWidget(editColor);
        auto *options = new QToolButton(card);
        options->setIcon(QIcon::fromTheme(QStringLiteral("application-menu"), style()->standardIcon(QStyle::SP_TitleBarMenuButton)));
        options->setToolTip(workspaceText("Appearance options", "Настройки оформления"));
        options->setAccessibleName(options->toolTip());
        options->setAutoRaise(true);
        options->setPopupMode(QToolButton::InstantPopup);
        auto *appearanceMenu = new QMenu(options);
        auto *resetIcon = appearanceMenu->addAction(workspaceText("Reset icon", "Сбросить значок"));
        auto *resetColor = appearanceMenu->addAction(workspaceText("Reset color", "Сбросить цвет"));
        options->setMenu(appearanceMenu);
        cardHeader->addWidget(options);
        cardLayout->addLayout(cardHeader);

        const auto refreshAppearance = [this, id, active, defaultIcon, card, bar, open, editColor]() {
            KConfig current(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
            const auto settings = current.group(id);
            QColor color(settings.readEntry("Color", QString()));
            if (!color.isValid()) color = palette().color(active ? QPalette::Highlight : QPalette::Mid);
            card->setStyleSheet(QStringLiteral("QFrame#workspaceOverviewCard { background: palette(base); border: 1px solid %1; border-radius: 9px; }").arg(color.name()));
            bar->setStyleSheet(QStringLiteral("background: %1; border-radius: 1px;").arg(color.name()));
            QPixmap swatch(18, 18);
            swatch.fill(color);
            editColor->setIcon(QIcon(swatch));
            editColor->setIconSize(QSize(16, 16));
            const QString name = settings.readEntry("Icon", defaultIcon);
            QIcon selected = QDir::isAbsolutePath(name) ? QIcon(name) : QIcon::fromTheme(name);
            if (selected.isNull()) selected = QIcon::fromTheme(defaultIcon, style()->standardIcon(QStyle::SP_DirIcon));
            open->setIcon(selected);
        };
        const auto updateAppearance = [this, id, refreshAppearance](const char *key, const QString &value) {
            if (!m_workspaceLock) return;
            KConfig current(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
            auto settings = current.group(id);
            if (value.isEmpty()) settings.deleteEntry(key);
            else settings.writeEntry(key, value);
            current.sync();
            refreshAppearance();
            refreshWorkspaceSelector();
        };
        connect(editIcon, &QToolButton::clicked, &dialog, [&dialog, updateAppearance]() {
            const QString selected = KIconDialog::getIcon(KIconLoader::Desktop, KIconLoader::Any, false, 0, false, &dialog,
                workspaceText("Choose workspace icon", "Выбор значка пространства"));
            if (!selected.isEmpty()) updateAppearance("Icon", selected);
        });
        connect(editColor, &QToolButton::clicked, &dialog, [this, id, active, &dialog, updateAppearance]() {
            KConfig current(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
            QColor initial(current.group(id).readEntry("Color", QString()));
            if (!initial.isValid()) initial = palette().color(active ? QPalette::Highlight : QPalette::Mid);
            const QColor chosen = QColorDialog::getColor(initial, &dialog, workspaceText("Workspace color", "Цвет пространства"));
            if (chosen.isValid()) updateAppearance("Color", chosen.name());
        });
        connect(resetIcon, &QAction::triggered, &dialog, [updateAppearance]() { updateAppearance("Icon", QString()); });
        connect(resetColor, &QAction::triggered, &dialog, [updateAppearance]() { updateAppearance("Color", QString()); });
        refreshAppearance();
        auto *summary = new QLabel(card);
        summary->setTextFormat(Qt::PlainText);
        cardLayout->addWidget(summary);
        auto *list = new QListWidget(card);
        list->setFrameShape(QFrame::NoFrame);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setIconSize(QSize(18, 18));
        list->setSpacing(2);
        list->setAlternatingRowColors(true);
        list->setMinimumHeight(112);
        list->setMaximumHeight(230);
        const auto groupNames = group.readEntry("Group Color Names", QStringList());
        const auto groupColors = group.readEntry("Group Colors", QStringList());
        for (int j = 0; j < snapshot.count(); ++j) {
            const auto *source = snapshot.item(j);
            if (source->data(Qt::UserRole + 1).toString() != id) continue;
            const int tabIndex = source->data(Qt::UserRole).toInt();
            const bool pinned = group.readEntry(QStringLiteral("Custom Pin %1").arg(tabIndex), false);
            const QString tabGroup = group.readEntry(QStringLiteral("Custom Group %1").arg(tabIndex), QString());
            const QString label = source->data(Qt::UserRole + 4).toString();
            QString row = (pinned ? QStringLiteral("📌 ") : QString()) + (tabGroup.isEmpty() ? QString() : tabGroup + QStringLiteral(" / ")) + label;
            auto *item = new QListWidgetItem(source->icon(), row, list);
            item->setToolTip(QStringLiteral("<qt>%1</qt>").arg(source->data(Qt::UserRole + 3).toString().toHtmlEscaped()));
            item->setData(Qt::UserRole, tabIndex);
            item->setData(Qt::UserRole + 2, source->data(Qt::UserRole + 2));
            QColor color(group.readEntry(QStringLiteral("Custom Color %1").arg(tabIndex), QString()));
            if (!color.isValid()) color = QColor(groupColors.value(groupNames.indexOf(tabGroup)));
            if (color.isValid()) {
                color.setAlpha(42);
                item->setBackground(QBrush(color));
            }
            if (tabIndex == group.readEntry("Active Tab Index", 0)) {
                auto bold = item->font();
                bold.setBold(true);
                item->setFont(bold);
            }
        }
        summary->setText(QString::number(list->count()) + workspaceText(" tabs", " — вкладок") + (active ? workspaceText(" · Active", " · Активное") : QString()));
        if (list->count() == 0) {
            auto *empty = new QListWidgetItem(workspaceText("No saved tabs", "Нет сохранённых вкладок"), list);
            empty->setFlags(Qt::NoItemFlags);
        }
        cardLayout->addWidget(list);
        auto chooseTab = [&, id](QListWidgetItem *item) {
            if (!item || !item->data(Qt::UserRole).isValid()) return;
            chosenId = id;
            chosenIndex = item->data(Qt::UserRole).toInt();
            chosenUrl = item->data(Qt::UserRole + 2).toUrl();
            dialog.accept();
        };
        connect(list, &QListWidget::itemClicked, &dialog, chooseTab);
        connect(list, &QListWidget::itemActivated, &dialog, chooseTab);
        grid->addWidget(card, columnIndex / 2, columnIndex % 2);
    }
    grid->setRowStretch((ids.size() + 1) / 2, 1);
    if (dialog.exec() != QDialog::Accepted) return;
    if (createRequested) { createWorkspace(); return; }
    if (chosenId.isEmpty()) return;
    if (chosenIndex < 0) switchWorkspace(chosenId);
    else activateWorkspaceTab(chosenId, chosenIndex, chosenUrl);
}

void DolphinTabWidget::advancedTabMenu(int index, const QPoint &position)
{
    if (index < 0 || index >= count()) return;
    QPointer<DolphinTabPage> page = tabPageAt(index);
    auto meta = tabBar()->tabData(index).toMap();
    QMenu menu(this);
    auto *pin = menu.addAction(workspaceText("Pin tab", "Закрепить вкладку"));
    pin->setCheckable(true);
    pin->setChecked(meta.value(QStringLiteral("pin")).toBool());
    auto *lock = menu.addAction(workspaceText("Lock tab address", "Заблокировать адрес вкладки"));
    lock->setCheckable(true);
    lock->setEnabled(pin->isChecked());
    lock->setChecked(pin->isChecked() && meta.value(QStringLiteral("lock")).toBool());
    auto *color = menu.addAction(workspaceText("Tab color…", "Цвет вкладки…"));
    auto *clear = menu.addAction(workspaceText("Reset color", "Сбросить цвет"));
    auto *groupAction = menu.addAction(workspaceText("New group…", "Новая группа…"));
    auto *assign = menu.addMenu(workspaceText("Move to group", "Переместить в группу"));
    const auto names = m_groupOrder;
    for (const auto &name : names) {
        auto *action = assign->addAction(name);
        action->setData(name);
    }
    assign->addSeparator();
    auto *ungroup = assign->addAction(workspaceText("No group", "Без группы"));
    auto *groups = menu.addAction(workspaceText("Show / hide groups…", "Показать / скрыть группы…"));
    auto *moveMenu = menu.addMenu(workspaceText("Move to workspace", "Переместить в пространство"));
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    for (const auto &id : config.group(QStringLiteral("Workspaces")).readEntry("Ids", QStringList())) {
        if (id == m_workspaceId || !m_workspaceLock) continue;
        auto *action = moveMenu->addAction(config.group(id).readEntry("Name", id));
        action->setData(id);
    }
    moveMenu->setEnabled(!moveMenu->isEmpty());
    auto *selected = menu.exec(position);
    if (!selected || !page) return;
    index = indexOf(page);
    if (index < 0) return;
    if (selected == pin) {
        meta.insert(QStringLiteral("pin"), pin->isChecked());
        if (!pin->isChecked()) meta.remove(QStringLiteral("lock"));
        tabBar()->setTabData(index, meta);
        if (pin->isChecked()) {
            int target = 0;
            while (target < index && tabBar()->tabData(target).toMap().value(QStringLiteral("pin")).toBool()) ++target;
            tabBar()->moveTab(index, target);
        }
    } else if (selected == lock) {
        meta.insert(QStringLiteral("lock"), lock->isChecked());
        tabBar()->setTabData(index, meta);
    } else if (selected == color) {
        const QColor chosen = QColorDialog::getColor(QColor(meta.value(QStringLiteral("color"), QStringLiteral("#4488bb")).toString()), this);
        if (!chosen.isValid() || !page || indexOf(page) < 0) return;
        meta.insert(QStringLiteral("color"), chosen.name());
        tabBar()->setTabData(indexOf(page), meta);
    } else if (selected == clear) {
        meta.remove(QStringLiteral("color"));
        tabBar()->setTabData(index, meta);
    } else if (selected == groupAction) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, workspaceText("Tab group", "Группа вкладок"), workspaceText("Group name (empty to remove):", "Название группы (пусто — убрать):"), QLineEdit::Normal, meta.value(QStringLiteral("group")).toString(), &ok).trimmed();
        if (!ok || !page || indexOf(page) < 0) return;
        meta.insert(QStringLiteral("group"), name);
        tabBar()->setTabData(indexOf(page), meta);
    } else if (assign->actions().contains(selected)) {
        const auto name = selected == ungroup ? QString() : selected->data().toString();
        meta.insert(QStringLiteral("group"), name);
        tabBar()->setTabData(index, meta);
        m_collapsedGroups.remove(name);
    } else if (selected == groups) {
        manageTabGroups();
        return;
    } else if (moveMenu->actions().contains(selected)) {
        transferTabToWorkspace(page, selected->data().toString());
        return;
    }
    applyGroupVisibility();
    saveWorkspace();
}

void DolphinTabWidget::transferTabToWorkspace(DolphinTabPage *page, const QString &id)
{
    if (!m_workspaceLock || m_workspaceRestoring || !page || indexOf(page) < 0 || id.isEmpty() || id == m_workspaceId || count() > 1000) return;
    KConfig config(QStringLiteral("dolphin-workspacesrc"), KConfig::SimpleConfig);
    if (!config.group(QStringLiteral("Workspaces")).readEntry("Ids", QStringList()).contains(id)) return;
    const auto meta = tabBar()->tabData(indexOf(page)).toMap();
    auto dest = config.group(id);
    if (!NeoWorkspace::validWorkspaceGroup(dest)) return;
    const int n = dest.readEntry("Tab Count", 0);
    if (n < 0 || n >= 1000) return;
    dest.writeEntry(QStringLiteral("Tab Data %1").arg(n), page->saveState());
    dest.writeEntry(QStringLiteral("Custom Pin %1").arg(n), meta.value(QStringLiteral("pin")).toBool());
    dest.writeEntry(QStringLiteral("Custom Lock %1").arg(n), meta.value(QStringLiteral("pin")).toBool() && meta.value(QStringLiteral("lock")).toBool());
    dest.writeEntry(QStringLiteral("Custom Color %1").arg(n), meta.value(QStringLiteral("color")).toString());
    dest.writeEntry(QStringLiteral("Custom Group %1").arg(n), meta.value(QStringLiteral("group")).toString());
    dest.writeEntry("Tab Count", n + 1);
    // Source and destination belong to the same KConfig file. Commit both
    // before removing the live page; a failed write leaves the UI untouched.
    auto source = config.group(m_workspaceId);
    writeWorkspaceGroup(source, indexOf(page));
    config.group(QStringLiteral("Workspaces")).writeEntry("Active", m_workspaceId);
    if (!config.sync()) {
        config.markAsClean();
        QMessageBox::warning(this, windowTitle(), workspaceText("Could not save destination.", "Не удалось сохранить пространство назначения."));
        return;
    }
    if (count() == 1) createTab(QUrl::fromLocalFile(QDir::homePath()), QUrl(), NewTabPosition::AtEnd);
    const int index = indexOf(page);
    // A move is not a close: do not add the page to recently closed tabs.
    removeTab(index);
    page->deleteLater();
    applyGroupVisibility();
}

void DolphinTabWidget::workspaceBackup(bool importing, const QString &snapshotPath)
{
    if (!m_workspaceLock) return;
    if (!saveWorkspace()) {
        QMessageBox::warning(this, windowTitle(), workspaceText("Cannot save current workspace. Backup operation cancelled.", "Не удалось сохранить текущее пространство. Операция с копией отменена."));
        return;
    }
    const QString live = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/dolphin-workspacesrc");
    const QString filter = workspaceText("Workspace backup (*.workspaces)", "Резервная копия (*.workspaces)");
    const QString path = !snapshotPath.isEmpty() ? snapshotPath : importing ? QFileDialog::getOpenFileName(this, workspaceText("Import workspaces", "Импорт пространств"), QString(), filter)
        : QFileDialog::getSaveFileName(this, workspaceText("Export workspaces", "Экспорт пространств"), QString(), filter);
    if (path.isEmpty() || QFileInfo(path).absoluteFilePath() == QFileInfo(live).absoluteFilePath()
        || (!QFileInfo(path).canonicalFilePath().isEmpty() && QFileInfo(path).canonicalFilePath() == QFileInfo(live).canonicalFilePath())) return;
    auto fail = [this]() { QMessageBox::warning(this, windowTitle(), workspaceText("Backup operation failed.", "Ошибка операции с резервной копией.")); };
    constexpr qint64 maxBackupBytes = 32 * 1024 * 1024;
    QFile source(importing ? path : live);
    if (!source.open(QIODevice::ReadOnly) || source.size() > maxBackupBytes) { fail(); return; }
    const QByteArray bytes = source.read(maxBackupBytes + 1);
    if (source.error() != QFile::NoError || bytes.isEmpty() || bytes.size() > maxBackupBytes || !source.atEnd()) { fail(); return; }
    source.close();
    if (importing) {
        // Validate exactly the bytes that will be installed, not a second read
        // of an external file that may have changed in the meantime.
        QTemporaryFile staged;
        if (!staged.open() || staged.write(bytes) != bytes.size() || !staged.flush()) { fail(); return; }
        KConfig candidate(staged.fileName(), KConfig::SimpleConfig);
        const auto root = candidate.group(QStringLiteral("Workspaces"));
        const auto ids = root.readEntry("Ids", QStringList());
        QSet<QString> unique;
        if (ids.isEmpty() || ids.size() > 100 || !ids.contains(root.readEntry("Active", QString()))) { fail(); return; }
        for (const auto &id : ids) {
            if (id.isEmpty() || id == QStringLiteral("Workspaces") || unique.contains(id) || !candidate.hasGroup(id)) { fail(); return; }
            unique.insert(id);
            if (!NeoWorkspace::validWorkspaceGroup(candidate.group(id))) { fail(); return; }
        }
        if (QMessageBox::question(this, windowTitle(), workspaceText("Replace current workspaces with this trusted backup?", "Заменить текущие пространства этой доверенной копией?")) != QMessageBox::Yes) return;
        // The confirmation dialog runs an event loop. Save again before
        // capturing the rollback copy so it reflects the current session.
        if (!saveWorkspace()) { fail(); return; }
        QFile original(live);
        if (!original.open(QIODevice::ReadOnly) || original.size() > maxBackupBytes) { fail(); return; }
        const QByteArray old = original.read(maxBackupBytes + 1);
        if (original.error() != QFile::NoError || old.isEmpty() || old.size() > maxBackupBytes || !original.atEnd()) { fail(); return; }
        original.close();
        QSaveFile backup(live + QStringLiteral(".before-import"));
        if (!backup.open(QIODevice::WriteOnly) || !backup.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
            || backup.write(old) != old.size() || !backup.commit()) { fail(); return; }
    }
    QSaveFile output(importing ? live : path);
    if (!output.open(QIODevice::WriteOnly) || !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || output.write(bytes) != bytes.size() || !output.commit()) { fail(); return; }
    if (importing) {
        KConfig restored(live, KConfig::SimpleConfig);
        m_workspaceId = restored.group(QStringLiteral("Workspaces")).readEntry("Active", QString());
        restoreWorkspace(m_workspaceId);
        refreshWorkspaceSelector();
        saveWorkspace();
    }
}

void DolphinTabWidget::updateTabLayout()
{
    const QTabWidget::TabPosition positions[] = {North, South, West, East};
    setTabPosition(positions[qBound(0, GeneralSettings::customTabPosition(), 3)]);
    const bool vertical = tabPosition() == West || tabPosition() == East;
    // Keep the vertical header and New Tab button available with a single tab.
    setTabBarAutoHide(!vertical && !GeneralSettings::alwaysShowTabBar());
    scheduleGroupLayout();
    tabBar()->setTabsClosable(!vertical && GeneralSettings::showCloseButtonOnTabs());
    tabBar()->setExpanding(!vertical && GeneralSettings::tabStyle() == GeneralSettings::EnumTabStyle::FullWidth);
    tabBar()->setUsesScrollButtons(vertical || GeneralSettings::tabStyle() != GeneralSettings::EnumTabStyle::FullWidth);
    tabBar()->updateGeometry();
    tabBar()->update();
    updateGeometry();
    scheduleVerticalLayout();
}

bool DolphinTabWidget::event(QEvent *event)
{
    const bool result = QTabWidget::event(event);
    switch (event->type()) {
    case QEvent::Paint:
        // QTabWidget can perform its own deferred layout during painting.
        // Correct an overlapping bar before Qt paints its child widgets.
        if (m_verticalHeader && m_verticalHeader->isVisible()
            && (tabPosition() == West || tabPosition() == East)
            && tabBar()->geometry().intersects(m_verticalHeader->geometry())) {
            layoutVerticalControls();
        }
        break;
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::LayoutRequest:
    case QEvent::StyleChange:
    case QEvent::FontChange:
        scheduleVerticalLayout();
        break;
    default:
        break;
    }
    return result;
}

void DolphinTabWidget::scheduleVerticalLayout()
{
    if (!m_verticalHeader || !m_verticalGrip || m_verticalLayoutPending) {
        return;
    }
    m_verticalLayoutPending = true;
    QTimer::singleShot(0, this, [this]() {
        m_verticalLayoutPending = false;
        layoutVerticalControls();
    });
}

void DolphinTabWidget::layoutVerticalControls()
{
    if (tabPosition() != West && tabPosition() != East) {
        m_verticalHeader->hide();
        m_verticalGrip->hide();
        return;
    }
    auto *stack = findChild<QStackedWidget *>(QString(), Qt::FindDirectChildrenOnly);
    if (!stack || count() == 0 || !tabBar()->isVisible()) {
        m_verticalHeader->hide();
        m_verticalGrip->hide();
        return;
    }
    const QRect area = stack->geometry();
    const bool left = tabPosition() == West;
    // Use the actual side strip allocated by QTabWidget, not the requested width.
    const int x = left ? contentsRect().left() : area.right() + 1;
    const int stripWidth = left ? area.left() - x : contentsRect().right() - x + 1;
    const int headerHeight = qMax(28, m_verticalHeader->sizeHint().height());
    constexpr int gripWidth = 5;
    if (stripWidth <= gripWidth || area.height() <= headerHeight) {
        m_verticalHeader->hide();
        m_verticalGrip->hide();
        return;
    }
    const int panelX = x + (left ? 0 : gripWidth);
    const int panelWidth = stripWidth - gripWidth;
    m_verticalHeader->setGeometry(panelX, area.top(), panelWidth, headerHeight);
    tabBar()->setGeometry(panelX, area.top() + headerHeight, panelWidth, area.height() - headerHeight);
    m_verticalGrip->setGeometry(left ? x + panelWidth : x, area.top(), gripWidth, area.height());
    m_verticalHeader->show();
    m_verticalGrip->show();
    m_verticalHeader->raise();
    m_verticalGrip->raise();
}

bool DolphinTabWidget::eventFilter(QObject *watched, QEvent *event)
{
    const QString workspaceDropId = watched->property("neoWorkspaceDropId").toString();
    if (!workspaceDropId.isEmpty() && (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop)) {
        auto *drop = static_cast<QDropEvent *>(event);
        if (drop->source() == tabBar() && drop->mimeData()->hasFormat(DolphinTabBar::tabDragMime)) {
            if (!m_workspaceLock || !m_organizationDragPage || workspaceDropId == m_workspaceId) {
                drop->ignore();
                return true;
            }
            drop->setDropAction(Qt::MoveAction);
            drop->accept();
            if (event->type() == QEvent::Drop) {
                const auto page = m_organizationDragPage;
                QTimer::singleShot(0, this, [this, page, workspaceDropId]() {
                    if (page) transferTabToWorkspace(page, workspaceDropId);
                });
            }
            return true;
        }
    }
    if (watched == tabBar() && (event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        scheduleVerticalLayout();
    }
    // If a later Qt layout has moved the bar into the header again, never
    // paint that invalid frame. The queued layout will restore it and repaint.
    if (watched == tabBar() && event->type() == QEvent::Paint
        && m_verticalHeader && m_verticalHeader->isVisible()
        && (tabPosition() == West || tabPosition() == East)
        && tabBar()->geometry().intersects(m_verticalHeader->geometry())) {
        scheduleVerticalLayout();
        return true;
    }
    if (watched == tabBar() && event->type() == QEvent::MouseButtonRelease) scheduleGroupLayout();
    if (watched == m_verticalGrip) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton) {
                m_resizingVerticalTabs = true;
                m_resizeStartX = qRound(mouse->globalPosition().x());
                m_resizeStartWidth = GeneralSettings::verticalTabWidth();
                m_verticalGrip->grabMouse();
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease && m_resizingVerticalTabs) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton) {
                m_resizingVerticalTabs = false;
                m_verticalGrip->releaseMouse();
                const int delta = qRound(mouse->globalPosition().x()) - m_resizeStartX;
                const int requested = qBound(120, m_resizeStartWidth + (tabPosition() == West ? delta : -delta), 360);
                GeneralSettings::setVerticalTabWidth(requested);
                GeneralSettings::self()->save();
                updateTabLayout();
                return true;
            }
        } else if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide) {
            m_resizingVerticalTabs = false;
        }
    }
    return QTabWidget::eventFilter(watched, event);
}

DolphinTabPage *DolphinTabWidget::currentTabPage() const
{
    return tabPageAt(currentIndex());
}

DolphinTabPage *DolphinTabWidget::nextTabPage() const
{
    const int index = currentIndex() + 1;
    return tabPageAt(index < count() ? index : 0);
}

DolphinTabPage *DolphinTabWidget::prevTabPage() const
{
    const int index = currentIndex() - 1;
    return tabPageAt(index >= 0 ? index : (count() - 1));
}

DolphinTabPage *DolphinTabWidget::tabPageAt(const int index) const
{
    return static_cast<DolphinTabPage *>(widget(index));
}

void DolphinTabWidget::saveProperties(KConfigGroup &group) const
{
    const int tabCount = count();
    group.writeEntry("Tab Count", tabCount);
    group.writeEntry("Active Tab Index", currentIndex());

    for (int i = 0; i < tabCount; ++i) {
        const DolphinTabPage *tabPage = tabPageAt(i);
        group.writeEntry("Tab Data " % QString::number(i), tabPage->saveState());
    }
}

void DolphinTabWidget::readProperties(const KConfigGroup &group)
{
    const int tabCount = group.readEntry("Tab Count", 0);
    for (int i = 0; i < tabCount; ++i) {
        if (i >= count()) {
            openNewActivatedTab();
        }
        const QByteArray state = group.readEntry("Tab Data " % QString::number(i), QByteArray());
        setCurrentIndex(i);
        tabPageAt(i)->restoreState(state);
    }

    const int index = group.readEntry("Active Tab Index", 0);
    setCurrentIndex(index);
}

void DolphinTabWidget::refreshViews()
{
    // Left-elision is better when showing full paths, since you care most
    // about the current directory which is on the right
    if (GeneralSettings::showFullPathInTitlebar()) {
        setElideMode(Qt::ElideLeft);
    } else {
        setElideMode(Qt::ElideRight);
    }

    const int tabCount = count();
    for (int i = 0; i < tabCount; ++i) {
        updateTabName(i);
        tabPageAt(i)->refreshViews();
    }
}

void DolphinTabWidget::updateTabName(int index)
{
    Q_ASSERT(index >= 0);

    if (!tabPageAt(index)->customLabel().isEmpty()) {
        QString name = tabPageAt(index)->customLabel();
        tabBar()->setTabText(index, name);
        return;
    }

    tabBar()->setTabText(index, tabName(tabPageAt(index)));
}

bool DolphinTabWidget::isUrlOpen(const QUrl &url) const
{
    return viewOpenAtDirectory(url).has_value();
}

bool DolphinTabWidget::isItemVisibleInAnyView(const QUrl &urlOfItem) const
{
    return viewShowingItem(urlOfItem).has_value();
}

void DolphinTabWidget::openNewActivatedTab()
{
    std::unique_ptr<DolphinUrlNavigator::VisualState> oldNavigatorState;
    if (currentTabPage()->primaryViewActive() || !m_navigatorsWidget->secondaryUrlNavigator()) {
        oldNavigatorState = m_navigatorsWidget->primaryUrlNavigator()->visualState();
    } else {
        oldNavigatorState = m_navigatorsWidget->secondaryUrlNavigator()->visualState();
    }

    const DolphinViewContainer *oldActiveViewContainer = currentTabPage()->activeViewContainer();
    Q_ASSERT(oldActiveViewContainer);

    // Explicit New Tab must still create a page (also used by session restoration).
    auto *page = createTab(oldActiveViewContainer->url(), QUrl(), NewTabPosition::FollowSetting);
    setCurrentWidget(page);

    DolphinViewContainer *newActiveViewContainer = currentTabPage()->activeViewContainer();
    Q_ASSERT(newActiveViewContainer);

    // The URL navigator of the new tab should have the same editable state
    // as the current tab
    newActiveViewContainer->urlNavigator()->setVisualState(*oldNavigatorState.get());

    // Always focus the new tab's view
    newActiveViewContainer->view()->setFocus();
}

void DolphinTabWidget::openNewActivatedTab(const QUrl &primaryUrl, const QUrl &secondaryUrl)
{
    DolphinTabPage *tabPage = openNewTab(primaryUrl, secondaryUrl);
    setCurrentWidget(tabPage);
}

DolphinTabPage *DolphinTabWidget::openNewTab(const QUrl &primaryUrl, const QUrl &secondaryUrl, DolphinTabWidget::NewTabPosition position)
{
    if (GeneralSettings::reuseOpenTabs() && secondaryUrl.isEmpty() && !primaryUrl.isEmpty()) {
        const auto existing = viewOpenAtDirectory(primaryUrl);
        if (existing.has_value()) {
            activateViewContainerAt(existing.value());
            return tabPageAt(existing->tabIndex);
        }
    }
    return createTab(primaryUrl, secondaryUrl, position);
}

DolphinTabPage *DolphinTabWidget::createTab(const QUrl &primaryUrl, const QUrl &secondaryUrl, NewTabPosition position)
{
    QWidget *focusWidget = QApplication::focusWidget();

    DolphinTabPage *tabPage = new DolphinTabPage(primaryUrl, secondaryUrl, this);
    tabPage->setActive(false);
    connect(tabPage, &DolphinTabPage::activeViewChanged, this, &DolphinTabWidget::activeViewChanged);
    connect(tabPage, &DolphinTabPage::activeViewUrlChanged, this, &DolphinTabWidget::tabUrlChanged);
    connect(tabPage->activeViewContainer(), &DolphinViewContainer::captionChanged, this, [this, tabPage]() {
        const int index = indexOf(tabPage);
        if (index >= 0) {
            updateTabName(index);
        }
    });

    if (position == NewTabPosition::FollowSetting) {
        if (GeneralSettings::openNewTabAfterLastTab()) {
            position = NewTabPosition::AtEnd;
        } else {
            position = NewTabPosition::AfterCurrent;
        }
    }

    int newTabIndex = -1;
    if (position == NewTabPosition::AfterCurrent || (position == NewTabPosition::FollowSetting && !GeneralSettings::openNewTabAfterLastTab())) {
        newTabIndex = currentIndex() + 1;
    }

    insertTab(newTabIndex, tabPage, QIcon() /* loaded in tabInserted */, tabName(tabPage));

    if (focusWidget) {
        // The DolphinViewContainer grabbed the keyboard focus. As the tab is opened
        // in background, assure that the previous focused widget gets the focus back.
        focusWidget->setFocus();
    }
    return tabPage;
}

void DolphinTabWidget::openDirectories(const QList<QUrl> &dirs, bool splitView)
{
    Q_ASSERT(dirs.size() > 0);

    bool somethingWasAlreadyOpen = false;

    QList<QUrl>::const_iterator it = dirs.constBegin();
    while (it != dirs.constEnd()) {
        const QUrl &primaryUrl = *(it++);
        const std::optional<ViewIndex> viewIndexAtDirectory = viewOpenAtDirectory(primaryUrl);

        // When the user asks for a URL that's already open,
        // activate it instead of opening a new tab
        if (viewIndexAtDirectory.has_value()) {
            somethingWasAlreadyOpen = true;
            activateViewContainerAt(viewIndexAtDirectory.value());
        } else if (splitView && (it != dirs.constEnd())) {
            const QUrl &secondaryUrl = *(it++);
            if (somethingWasAlreadyOpen) {
                openNewTab(primaryUrl, secondaryUrl);
            } else {
                openNewActivatedTab(primaryUrl, secondaryUrl);
            }
        } else {
            if (somethingWasAlreadyOpen) {
                openNewTab(primaryUrl);
            } else {
                openNewActivatedTab(primaryUrl);
            }
        }
    }
}

void DolphinTabWidget::openFiles(const QList<QUrl> &files, bool splitView)
{
    Q_ASSERT(files.size() > 0);

    // Get all distinct directories from 'files'.
    QList<QUrl> dirsThatNeedToBeOpened;
    QList<QUrl> dirsThatWereAlreadyOpen;
    for (const QUrl &file : files) {
        const QUrl dir(file.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash));
        if (dirsThatNeedToBeOpened.contains(dir) || dirsThatWereAlreadyOpen.contains(dir)) {
            continue;
        }

        // The selecting of files that we do later will not work in views that already have items selected.
        // So we check if dir is already open and clear the selection if it is. BUG: 417230
        // We also make sure the view will be activated.
        auto viewIndex = viewShowingItem(file);
        if (viewIndex.has_value()) {
            viewContainerAt(viewIndex.value())->view()->clearSelection();
            activateViewContainerAt(viewIndex.value());
            dirsThatWereAlreadyOpen.append(dir);
        } else {
            dirsThatNeedToBeOpened.append(dir);
        }
    }

    const int oldTabCount = count();
    // Open a tab for each directory. If the "split view" option is enabled,
    // two directories are shown inside one tab (see openDirectories()).
    if (dirsThatNeedToBeOpened.size() > 0) {
        openDirectories(dirsThatNeedToBeOpened, splitView);
    }
    const int tabCount = count();

    // Select the files. Although the files can be split between several
    // tabs, there is no need to split 'files' accordingly, as
    // the DolphinView will just ignore invalid selections.
    for (int i = 0; i < tabCount; ++i) {
        DolphinTabPage *tabPage = tabPageAt(i);
        tabPage->markUrlsAsSelected(files);
        tabPage->markUrlAsCurrent(files.first());
        if (i < oldTabCount) {
            // Force selection of file if directory was already open, BUG: 417230
            tabPage->activeViewContainer()->view()->updateViewState();
        }
    }
}

void DolphinTabWidget::closeTab()
{
    closeTab(currentIndex());
}

void DolphinTabWidget::closeTab(const int index)
{
    Q_ASSERT(index >= 0);
    Q_ASSERT(index < count());
    if (tabBar()->tabData(index).toMap().value(QStringLiteral("pin")).toBool()) {
        return;
    }

    if (count() < 2) {
        // Close Dolphin when closing the last tab.
        parentWidget()->close();
        return;
    }

    DolphinTabPage *tabPage = tabPageAt(index);
    Q_EMIT rememberClosedTab(tabPage->activeViewContainer()->url(), tabPage->saveState());

    removeTab(index);
    tabPage->deleteLater();
}

void DolphinTabWidget::activateTab(const int index)
{
    if (index < count()) {
        setCurrentIndex(index);
    }
}

void DolphinTabWidget::activateLastTab()
{
    setCurrentIndex(count() - 1);
}

void DolphinTabWidget::activateNextTab()
{
    const int index = currentIndex() + 1;
    setCurrentIndex(index < count() ? index : 0);
}

void DolphinTabWidget::activatePrevTab()
{
    const int index = currentIndex() - 1;
    setCurrentIndex(index >= 0 ? index : (count() - 1));
}

void DolphinTabWidget::restoreClosedTab(const QByteArray &state)
{
    openNewActivatedTab();
    currentTabPage()->restoreState(state);
}

void DolphinTabWidget::copyToInactiveSplitView()
{
    const DolphinTabPage *tabPage = currentTabPage();
    if (!tabPage->splitViewEnabled()) {
        return;
    }

    const KFileItemList selectedItems = tabPage->activeViewContainer()->view()->selectedItems();
    if (selectedItems.isEmpty()) {
        return;
    }

    DolphinView *const inactiveView = tabPage->inactiveViewContainer()->view();
    inactiveView->copySelectedItems(selectedItems, inactiveView->url());
}

void DolphinTabWidget::moveToInactiveSplitView()
{
    const DolphinTabPage *tabPage = currentTabPage();
    if (!tabPage->splitViewEnabled()) {
        return;
    }

    const KFileItemList selectedItems = tabPage->activeViewContainer()->view()->selectedItems();
    if (selectedItems.isEmpty()) {
        return;
    }

    DolphinView *const inactiveView = tabPage->inactiveViewContainer()->view();
    inactiveView->moveSelectedItems(selectedItems, inactiveView->url());
}

void DolphinTabWidget::focusInactiveSplitView()
{
    DolphinTabPage *const tabPage = currentTabPage();
    if (!tabPage->splitViewEnabled()) {
        tabPage->setSplitViewEnabled(true, WithAnimation, tabPage->activeViewContainer()->url());
    } else {
        activateViewContainerAt(ViewIndex{currentIndex(), !tabPage->primaryViewActive()});
    }
}

void DolphinTabWidget::detachTab(int index)
{
    Q_ASSERT(index >= 0);
    if (tabBar()->tabData(index).toMap().value(QStringLiteral("pin")).toBool()) return;

    QStringList args;

    const DolphinTabPage *tabPage = tabPageAt(index);
    args << tabPage->primaryViewContainer()->url().url();
    if (tabPage->splitViewEnabled()) {
        args << tabPage->secondaryViewContainer()->url().url();
        args << QStringLiteral("--split");
    }
    args << QStringLiteral("--new-window");

    KIO::CommandLauncherJob *job = new KIO::CommandLauncherJob("dolphin", args, this);
    job->setDesktopName(QGuiApplication::desktopFileName());
    job->start();

    closeTab(index);
}

void DolphinTabWidget::openNewActivatedTab(int index)
{
    Q_ASSERT(index >= 0);
    const DolphinTabPage *tabPage = tabPageAt(index);
    setCurrentWidget(createTab(tabPage->activeViewContainer()->url(), QUrl(), NewTabPosition::FollowSetting));
}

void DolphinTabWidget::tabDragMoveEvent(int index, QDragMoveEvent *event)
{
    if (index >= 0) {
        DolphinView *view = tabPageAt(index)->activeViewContainer()->view();
        DragAndDropHelper::updateDropAction(event, view->url());
    }
}

void DolphinTabWidget::tabDropEvent(int index, QDropEvent *event)
{
    if (index >= 0) {
        DolphinView *view = tabPageAt(index)->activeViewContainer()->view();
        view->dropUrls(view->url(), event, view);
    } else {
        const auto urls = event->mimeData()->urls();

        for (const QUrl &url : urls) {
            auto *job = KIO::stat(url, KIO::StatJob::SourceSide, KIO::StatDetail::StatBasic, KIO::JobFlag::HideProgressInfo);
            connect(job, &KJob::result, this, [this, job]() {
                if (!job->error() && job->statResult().isDir()) {
                    openNewTab(job->url(), QUrl(), NewTabPosition::AtEnd);
                }
            });
        }
    }
}

void DolphinTabWidget::tabUrlChanged(const QUrl &url)
{
    const int index = indexOf(qobject_cast<QWidget *>(sender()));
    if (index >= 0) {
        updateTabName(index);
        tabBar()->setTabToolTip(index, url.toDisplayString(QUrl::PreferLocalFile));
        if (tabBar()->isVisible()) {
            // ensure the path url ends with a slash to have proper folder icon for remote folders
            const QUrl pathUrl = QUrl(url.adjusted(QUrl::StripTrailingSlash).toString(QUrl::FullyEncoded).append("/"));
            tabBar()->setTabIcon(index, QIcon::fromTheme(KIO::iconNameForUrl(pathUrl)));
        } else {
            // Mark as dirty, actually load once the tab bar actually gets shown
            tabBar()->setTabIcon(index, QIcon());
        }

        // Emit the currentUrlChanged signal if the url of the current tab has been changed.
        if (index == currentIndex()) {
            Q_EMIT currentUrlChanged(url);
        }

        Q_EMIT urlChanged(url);
    }
}

void DolphinTabWidget::currentTabChanged(int index)
{
    DolphinTabPage *tabPage = tabPageAt(index);
    if (tabPage == m_lastViewedTab) {
        return;
    }
    if (m_lastViewedTab) {
        m_lastViewedTab->disconnectNavigators();
        m_lastViewedTab->setActive(false);
    }
    if (tabPage->splitViewEnabled() && !m_navigatorsWidget->secondaryUrlNavigator()) {
        m_navigatorsWidget->createSecondaryUrlNavigator();
    }
    DolphinViewContainer *viewContainer = tabPage->activeViewContainer();
    Q_EMIT activeViewChanged(viewContainer);
    Q_EMIT currentUrlChanged(viewContainer->url());
    tabPage->setActive(true);
    tabPage->connectNavigators(m_navigatorsWidget);
    m_navigatorsWidget->setSecondaryNavigatorVisible(tabPage->splitViewEnabled());
    m_lastViewedTab = tabPage;
}

void DolphinTabWidget::renameTab(int index, const QString &name)
{
    tabPageAt(index)->setCustomLabel(name);
    updateTabName(index);
}

void DolphinTabWidget::tabInserted(int index)
{
    QTabWidget::tabInserted(index);
    scheduleVerticalLayout();
    scheduleGroupLayout();

    if (tabBar()->isVisible()) {
        // Resolve all pending tab icons
        for (int i = 0; i < count(); ++i) {
            const QUrl url = tabPageAt(i)->activeViewContainer()->url();
            if (tabBar()->tabIcon(i).isNull()) {
                // ensure the path url ends with a slash to have proper folder icon for remote folders
                const QUrl pathUrl = QUrl(url.adjusted(QUrl::StripTrailingSlash).toString(QUrl::FullyEncoded).append("/"));
                tabBar()->setTabIcon(i, QIcon::fromTheme(KIO::iconNameForUrl(pathUrl)));
            }
            if (tabBar()->tabToolTip(i).isEmpty()) {
                tabBar()->setTabToolTip(i, url.toDisplayString(QUrl::PreferLocalFile));
            }
        }
    }

    Q_EMIT tabCountChanged(count());
}

void DolphinTabWidget::tabRemoved(int index)
{
    QTabWidget::tabRemoved(index);
    scheduleVerticalLayout();
    scheduleGroupLayout();

    Q_EMIT tabCountChanged(count());
    m_lastViewedTab->setActive(true);
}

QString DolphinTabWidget::tabName(DolphinTabPage *tabPage) const
{
    if (!tabPage) {
        return QString();
    }
    // clang-format off
    QString name;
    if (tabPage->splitViewEnabled()) {
        if (tabPage->primaryViewActive()) {
            // i18n: %1 is the primary view and %2 the secondary view. For left to right languages the primary view is on the left so we also want it to be on the
            // left in the tab name. In right to left languages the primary view would be on the right so the tab name should match.
            name = i18nc("@title:tab Active primary view | (Inactive secondary view)", "%1 | (%2)", tabPage->primaryViewContainer()->caption(), tabPage->secondaryViewContainer()->caption());
        } else {
            // i18n: %1 is the primary view and %2 the secondary view. For left to right languages the primary view is on the left so we also want it to be on the
            // left in the tab name. In right to left languages the primary view would be on the right so the tab name should match.
            name = i18nc("@title:tab (Inactive primary view) | Active secondary view", "(%1) | %2", tabPage->primaryViewContainer()->caption(), tabPage->secondaryViewContainer()->caption());
        }
    } else {
        name = tabPage->activeViewContainer()->caption();
    }
    // clang-format on

    // Make sure that a '&' inside the directory name is displayed correctly
    // and not misinterpreted as a keyboard shortcut in QTabBar::setTabText()
    return KStringHandler::rsqueeze(name.replace('&', QLatin1String("&&")), 40 /* default maximum visible folder name visible */);
}

DolphinViewContainer *DolphinTabWidget::viewContainerAt(DolphinTabWidget::ViewIndex viewIndex) const
{
    const auto tabPage = tabPageAt(viewIndex.tabIndex);
    if (!tabPage) {
        return nullptr;
    }
    return viewIndex.isInPrimaryView ? tabPage->primaryViewContainer() : tabPage->secondaryViewContainer();
}

DolphinViewContainer *DolphinTabWidget::activateViewContainerAt(DolphinTabWidget::ViewIndex viewIndex)
{
    activateTab(viewIndex.tabIndex);
    auto viewContainer = viewContainerAt(viewIndex);
    if (!viewContainer) {
        return nullptr;
    }
    viewContainer->setActive(true);
    Q_EMIT activeViewChanged(viewContainer);
    return viewContainer;
}

const std::optional<const DolphinTabWidget::ViewIndex> DolphinTabWidget::viewOpenAtDirectory(const QUrl &directory) const
{
    int i = currentIndex();
    if (i < 0) {
        return std::nullopt;
    }
    // loop over the tabs starting from the current one
    do {
        const auto tabPage = tabPageAt(i);
        if (tabPage->primaryViewContainer()->url().matches(directory, QUrl::StripTrailingSlash)) {
            return std::optional(ViewIndex{i, true});
        }

        if (tabPage->splitViewEnabled() && tabPage->secondaryViewContainer()->url().matches(directory, QUrl::StripTrailingSlash)) {
            return std::optional(ViewIndex{i, false});
        }

        i = (i + 1) % count();
    } while (i != currentIndex());

    return std::nullopt;
}

const std::optional<const DolphinTabWidget::ViewIndex> DolphinTabWidget::viewShowingItem(const QUrl &item) const
{
    // The item might not be loaded yet even though it exists. So instead
    // we check if the folder containing the item is showing its contents.
    const QUrl dirContainingItem(item.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash));

    // The dirContainingItem is either open directly or expanded in a tree-style view mode.
    // Is dirContainingitem the base url of a view?
    auto viewOpenAtContainingDirectory = viewOpenAtDirectory(dirContainingItem);
    if (viewOpenAtContainingDirectory.has_value()) {
        return viewOpenAtContainingDirectory;
    }

    // Is dirContainingItem expanded in some tree-style view?
    // The rest of this method is about figuring this out.

    int i = currentIndex();
    if (i < 0) {
        return std::nullopt;
    }
    // loop over the tabs starting from the current one
    do {
        const auto tabPage = tabPageAt(i);
        if (tabPage->primaryViewContainer()->url().isParentOf(item)) {
            const KFileItem fileItemContainingItem = tabPage->primaryViewContainer()->view()->items().findByUrl(dirContainingItem);
            if (!fileItemContainingItem.isNull() && tabPage->primaryViewContainer()->view()->isExpanded(fileItemContainingItem)) {
                return std::optional(ViewIndex{i, true});
            }
        }

        if (tabPage->splitViewEnabled() && tabPage->secondaryViewContainer()->url().isParentOf(item)) {
            const KFileItem fileItemContainingItem = tabPage->secondaryViewContainer()->view()->items().findByUrl(dirContainingItem);
            if (!fileItemContainingItem.isNull() && tabPage->secondaryViewContainer()->view()->isExpanded(fileItemContainingItem)) {
                return std::optional(ViewIndex{i, false});
            }
        }

        i = (i + 1) % count();
    } while (i != currentIndex());

    return std::nullopt;
}

#include "moc_dolphintabwidget.cpp"
