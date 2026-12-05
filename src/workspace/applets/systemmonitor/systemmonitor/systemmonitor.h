/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <Plasma/Applet>
#include <QPointer>
#include <QStandardItemModel>

#include <KDesktopFile>

#include <faces/SensorFaceController.h>

class QQuickItem;

namespace KSysGuard
{
class SensorFace;
}

class SystemMonitor : public Plasma::Applet
{
    Q_OBJECT

    Q_PROPERTY(KSysGuard::SensorFaceController *faceController READ faceController NOTIFY faceControllerChanged)
    Q_PROPERTY(KSysGuard::SensorFaceController *displayFaceController READ displayFaceController NOTIFY displayFaceControllerChanged)
    Q_PROPERTY(bool sensorServiceAvailable READ sensorServiceAvailable NOTIFY sensorServiceAvailableChanged)

public:
    SystemMonitor(QObject *parent, const KPluginMetaData &data, const QVariantList &args);
    ~SystemMonitor() override;

    void init() override;
    Q_INVOKABLE void openSystemMonitor();

    KSysGuard::SensorFaceController *faceController() const;
    KSysGuard::SensorFaceController *displayFaceController() const;
    bool sensorServiceAvailable() const;
    Q_INVOKABLE bool hasConfiguredSensors(KSysGuard::SensorFaceController *controller) const;
    Q_INVOKABLE void retrySensorService() const;
    Q_INVOKABLE KSysGuard::SensorFaceController *createDesktopWidgetPreview(QObject *owner);
    Q_INVOKABLE void finishDesktopWidgetPreview(QObject *owner);
    Q_INVOKABLE bool validateDesktopWidgetPreview(QObject *owner) const;
    Q_INVOKABLE bool desktopWidgetPreviewHasChanges(QObject *owner) const;
    Q_INVOKABLE bool commitDesktopWidgetPreview(QObject *owner);
    Q_INVOKABLE void loadDesktopWidgetPreviewPreset(KSysGuard::SensorFaceController *controller, const QString &preset);
    Q_INVOKABLE bool faceSupportsSensors(const QString &face) const;

    // Workaround for Bug 424458, when reusing the controller/item things break in ConfigAppearance
    Q_INVOKABLE KSysGuard::SensorFaceController *workaroundController(QQuickItem *context) const;

Q_SIGNALS:
    void faceControllerChanged();
    void displayFaceControllerChanged();
    void desktopWidgetPreviewChanged();
    void sensorServiceAvailableChanged();
    void desktopWidgetPreviewPresetLoading(KSysGuard::SensorFaceController *controller);
    void desktopWidgetPreviewPresetLoaded(KSysGuard::SensorFaceController *controller);

public Q_SLOTS:
    void configChanged() override;

private:
    class DesktopWidgetPreview;
    KSysGuard::SensorFaceController *m_sensorFaceController = nullptr;
    bool m_sensorServiceAvailable = false;
    QPointer<DesktopWidgetPreview> m_desktopWidgetPreview;
};
