// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <KConfigGroup>
#include <QByteArray>
#include <QDataStream>
#include <QIODevice>
#include <QList>
#include <QPoint>
#include <QSet>
#include <QUrl>

namespace NeoWorkspace {
// Check the serialized state before replacing any live tabs. This detects ordinary
// truncation/corruption; the Qt stream format is still for trusted backups only.
inline bool validWorkspaceTabState(const QByteArray &data)
{
    if (data.isEmpty() || data.size() > 32 * 1024 * 1024) return false;
    QDataStream stream(data);
    quint32 version = 0;
    bool split = false;
    stream >> version >> split;
    if (stream.status() != QDataStream::Ok || version < 2 || version > 3) return false;
    for (int i = 0; i < (split ? 2 : 1); ++i) {
        QUrl url, focused;
        bool editable = false;
        quint32 viewVersion = 0;
        stream >> url >> editable >> viewVersion;
        if (stream.status() != QDataStream::Ok || !url.isValid() || viewVersion != 1) return false;
        QList<QUrl> selected;
        QPoint position;
        QSet<QUrl> expanded;
        stream >> focused >> selected >> position >> expanded;
        if (stream.status() != QDataStream::Ok) return false;
    }
    bool primary = false;
    QByteArray splitter;
    stream >> primary >> splitter;
    if (!primary && !split) return false;
    if (version >= 3) {
        int lastPosition = 0;
        stream >> lastPosition;
    }
    if (!stream.atEnd()) {
        QString label;
        stream >> label;
    }
    return stream.status() == QDataStream::Ok && stream.atEnd();
}

inline bool validWorkspaceGroup(const KConfigGroup &group)
{
    // A missing count is valid for a newly created, empty workspace. An
    // explicitly malformed count must not silently become an empty session.
    bool ok = false;
    const int n = group.readEntry("Tab Count", QStringLiteral("0")).toInt(&ok);
    if (!ok || n < 0 || n > 1000) return false;
    for (int i = 0; i < n; ++i) {
        if (!validWorkspaceTabState(group.readEntry(QStringLiteral("Tab Data %1").arg(i), QByteArray()))) return false;
    }
    return true;
}
}
