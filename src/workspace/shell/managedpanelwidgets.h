// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "../../common/managedpanel.h"

#include <KPluginMetaData>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariant>

class QQmlEngine;
class QQuickWindow;
class ShellCorona;

class ManagedPanelWidgets : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int target READ target WRITE setTarget NOTIFY changed)
    Q_PROPERTY(QVariantList widgets READ widgets NOTIFY changed)
    Q_PROPERTY(QVariantList catalog READ catalog NOTIFY catalogChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool chinese READ chinese CONSTANT)

public:
    explicit ManagedPanelWidgets(ShellCorona *corona);
    ~ManagedPanelWidgets() override;

    void open(Chengyu::PanelRole role);
    void close();
    bool visible() const;
    QVariantMap preview(const Plasma::Containment *panel) const;

    int target() const;
    void setTarget(int target);
    QVariantList widgets() const;
    QVariantList catalog() const;
    bool dirty() const;
    QString error() const;
    bool chinese() const;

    Q_INVOKABLE void add(const QString &plugin);
    Q_INVOKABLE void remove(uint id);
    Q_INVOKABLE void undoRemove(uint id);
    Q_INVOKABLE void undoAdd(int index);
    Q_INVOKABLE bool apply();

Q_SIGNALS:
    void changed();
    void catalogChanged();

private:
    struct Draft {
        QSet<uint> removed;
        QStringList added;
    };

    Draft &draft();
    const Plasma::Containment *panelForTarget() const;

    ShellCorona *const m_corona;
    QQmlEngine *m_engine = nullptr;
    QPointer<QQuickWindow> m_window;
    QList<KPluginMetaData> m_plugins;
    std::array<Draft, 2> m_drafts;
    int m_target = 0;
    QString m_error;
};
