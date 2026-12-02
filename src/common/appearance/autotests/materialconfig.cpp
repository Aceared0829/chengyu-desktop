// SPDX-License-Identifier: GPL-2.0-or-later

#include "../../glass/material.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) {
        return 1;
    }

    const QString prefix = directory.filePath(QStringLiteral("install"));
    const QString userData = directory.filePath(QStringLiteral("user"));
    const auto writeMaterial = [](const QString &data, const QByteArray &material) {
        const QString path = data + QStringLiteral("/chengyu/appearance");
        QFile file(path + QStringLiteral("/glass.ini"));
        return QDir().mkpath(path) && file.open(QIODevice::WriteOnly) && file.write(material) == material.size();
    };
    if (!writeMaterial(prefix + QStringLiteral("/share"),
                       "[Glass]\nLightTint=241,243,246\nOpacity=1\nDialogOpacity=1\nLightForeground=24282c\nEdgeOnLight=353535\n")
        || !writeMaterial(userData,
                          "[Glass]\nLightTint=43,54,70\nOpacity=1\nDialogOpacity=1\nLightForeground=ffffff\nEdgeOnDark=e0e0e0\n")) {
        return 1;
    }

    const bool session = !app.arguments().contains(QStringLiteral("--outside-session"));
    qputenv("CHENGYU_SESSION", session ? "1" : "0");
    qputenv("CHENGYU_PREFIX", QFile::encodeName(prefix));
    qputenv("XDG_DATA_HOME", QFile::encodeName(userData));
    qputenv("XDG_DATA_DIRS", QFile::encodeName(prefix + QStringLiteral("/share")));

    const QColor tint = Chengyu::glassTint(true);
    const QColor expectedTint = session ? QColor(241, 243, 246) : QColor(43, 54, 70);
    const QColor expectedForeground = session ? QColor(0x24, 0x28, 0x2c) : QColor(255, 255, 255);
    const QColor edge = Chengyu::surfaceEdge(tint);
    const int expectedEdge = session ? 0x35 : 0xe0;
    if (tint != expectedTint || Chengyu::glassDialogTint(true) != expectedTint
        || Chengyu::glassForeground(true) != expectedForeground
        || edge.red() != expectedEdge || edge.green() != expectedEdge || edge.blue() != expectedEdge) {
        qWarning() << "Unexpected material for session:" << session << "tint:" << tint
                   << "dialog:" << Chengyu::glassDialogTint(true) << "foreground:" << Chengyu::glassForeground(true)
                   << "edge:" << edge;
        return 1;
    }
    return 0;
}
