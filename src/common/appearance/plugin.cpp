// SPDX-License-Identifier: GPL-2.0-or-later

#include "style.h"

#include <QStylePlugin>

class ChengyuStylePlugin : public QStylePlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "style.json")

public:
    QStyle *create(const QString &key) override
    {
        using Chengyu::Application;
        if (key.compare(QStringLiteral("ChengyuTerminal"), Qt::CaseInsensitive) == 0) {
            return Chengyu::createAppearanceStyle(Application::Terminal);
        }
        if (key.compare(QStringLiteral("ChengyuDolphin"), Qt::CaseInsensitive) == 0) {
            return Chengyu::createAppearanceStyle(Application::Dolphin);
        }
        if (key.compare(QStringLiteral("ChengyuShell"), Qt::CaseInsensitive) == 0) {
            return Chengyu::createAppearanceStyle(Application::Shell);
        }
        if (key.compare(QStringLiteral("ChengyuSuite"), Qt::CaseInsensitive) == 0) {
            return Chengyu::createAppearanceStyle(Application::Suite);
        }
        return nullptr;
    }
};

#include "plugin.moc"
