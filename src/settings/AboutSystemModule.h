// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <KCModule>

class QQmlEngine;

class AboutSystemModule final : public KCModule
{
    Q_OBJECT

public:
    AboutSystemModule(QWidget *parent, const KPluginMetaData &data, QQmlEngine *engine);

    Q_INVOKABLE void copyDetails(const QString &details) const;
};
