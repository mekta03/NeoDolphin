// SPDX-License-Identifier: GPL-2.0-or-later
#include "../neoworkspacestate.h"
#include <KConfig>
#include <QIODevice>
#include <QTemporaryDir>
#include <QTest>

namespace {
QByteArray state(quint32 version = 3, bool split = false, bool primary = true, quint32 viewVersion = 1, bool label = true)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream << version << split;
    for (int i = 0; i < (split ? 2 : 1); ++i) {
        stream << QUrl::fromLocalFile(i ? QStringLiteral("/tmp") : QStringLiteral("/home")) << false << viewVersion;
        stream << QUrl() << QList<QUrl>{} << QPoint(0, 0) << QSet<QUrl>{};
    }
    stream << primary << QByteArray("splitter");
    if (version >= 3) stream << int(20);
    if (label) stream << QStringLiteral("Тест");
    return bytes;
}
}

class NeoWorkspaceStateTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void validStates()
    {
        for (quint32 version : {2u, 3u}) {
            for (bool split : {false, true}) {
                for (bool label : {false, true}) {
                    QVERIFY(NeoWorkspace::validWorkspaceTabState(state(version, split, true, 1, label)));
                }
            }
        }
        QVERIFY(NeoWorkspace::validWorkspaceTabState(state(3, true, false)));
    }
    void invalidStates()
    {
        QVERIFY(!NeoWorkspace::validWorkspaceTabState({}));
        QVERIFY(!NeoWorkspace::validWorkspaceTabState(state(1)));
        QVERIFY(!NeoWorkspace::validWorkspaceTabState(state(4)));
        QVERIFY(!NeoWorkspace::validWorkspaceTabState(state(3, false, false)));
        QVERIFY(!NeoWorkspace::validWorkspaceTabState(state(3, false, true, 2)));
        const auto complete = state(3, true, true, 1, false);
        for (qsizetype n = 0; n < complete.size(); ++n) {
            QVERIFY2(!NeoWorkspace::validWorkspaceTabState(complete.left(n)), qPrintable(QString::number(n)));
        }
        QVERIFY(!NeoWorkspace::validWorkspaceTabState(complete + QByteArray(1, 'x')));
        QVERIFY(!NeoWorkspace::validWorkspaceTabState(QByteArray(32 * 1024 * 1024 + 1, 'x')));
    }
    void workspaceGroups()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        KConfig config(dir.filePath(QStringLiteral("test.workspaces")), KConfig::SimpleConfig);
        KConfigGroup group(&config, QStringLiteral("test"));
        QVERIFY(NeoWorkspace::validWorkspaceGroup(group));
        for (const auto &invalid : {QStringLiteral("broken"), QStringLiteral(""), QStringLiteral("1.5"), QStringLiteral("2147483648")}) {
            group.writeEntry("Tab Count", invalid);
            QVERIFY(!NeoWorkspace::validWorkspaceGroup(group));
        }
        group.writeEntry("Tab Count", QStringLiteral("0"));
        QVERIFY(NeoWorkspace::validWorkspaceGroup(group));
        group.writeEntry("Tab Count", -1);
        QVERIFY(!NeoWorkspace::validWorkspaceGroup(group));
        group.writeEntry("Tab Count", 1001);
        QVERIFY(!NeoWorkspace::validWorkspaceGroup(group));
        group.writeEntry("Tab Count", 2);
        group.writeEntry("Tab Data 0", state());
        QVERIFY(!NeoWorkspace::validWorkspaceGroup(group));
        group.writeEntry("Tab Data 1", state(3, true));
        QVERIFY(NeoWorkspace::validWorkspaceGroup(group));
        QVERIFY(config.sync());
        KConfig reopened(dir.filePath(QStringLiteral("test.workspaces")), KConfig::SimpleConfig);
        QVERIFY(NeoWorkspace::validWorkspaceGroup(reopened.group(QStringLiteral("test"))));
        group.writeEntry("Tab Data 1", QByteArray("broken"));
        QVERIFY(!NeoWorkspace::validWorkspaceGroup(group));
    }
};
QTEST_GUILESS_MAIN(NeoWorkspaceStateTest)
#include "neoworkspacestatetest.moc"
