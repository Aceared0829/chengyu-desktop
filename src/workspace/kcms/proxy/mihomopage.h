// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QJsonObject>
#include <QVariant>
#include <QWidget>

class QBoxLayout;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QResizeEvent;
class QSplitter;
class QSpinBox;
class QTabBar;
class QStackedWidget;
class QTableWidget;
class QTimer;
class MihomoTrafficChart;

class MihomoPage : public QWidget
{
    Q_OBJECT

public:
    explicit MihomoPage(QWidget *parent);
    void setSelected(bool selected, bool applied);
    bool hasPortChanges() const;
    bool canApplyPorts() const;
    void resetPortDraft();
    QString applyPorts();
    QString stopForModeChange(bool &wasRunning);
    QString restartAfterFailedModeChange();
    static QVariantMap previousDesktopProxy();

Q_SIGNALS:
    void portStateChanged();

private Q_SLOTS:
    void refresh();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QWidget *overview();
    QWidget *subscriptions();
    QWidget *nodes();
    QWidget *rules();
    QWidget *connections();
    QWidget *diagnostics();
    void call(const char *method, const QVariantList &arguments = {});
    void updateState(const QJsonObject &state);
    void updateMetrics(const QJsonObject &metrics);
    void updateGroups();
    void updateNodeInventoryDetails();
    void updateNodeTableColumns();
    void updateNetworkControls(const QJsonObject &network);
    void readRules(bool discard = false);
    void probe(bool ipCheck);
    bool writable() const;

    QTabBar *m_tabs;
    QStackedWidget *m_content;
    QLabel *m_message;
    QLabel *m_engine;
    QLabel *m_subscription;
    QLabel *m_subscriptionDetails;
    QLabel *m_profileDetails;
    QLabel *m_summary;
    QLabel *m_uploadRate;
    QLabel *m_downloadRate;
    QLabel *m_uploaded;
    QLabel *m_downloaded;
    QLabel *m_trafficDetails;
    MihomoTrafficChart *m_chart;
    QCheckBox *m_systemProxy;
    QLabel *m_systemProxyHint;
    QCheckBox *m_startOnLogin;
    QCheckBox *m_tun;
    QLabel *m_tunHint;
    QComboBox *m_mode;
    QBoxLayout *m_portFields = nullptr;
    QSpinBox *m_proxyPort;
    QSpinBox *m_httpPort;
    QSpinBox *m_socksPort;
    QPushButton *m_start;
    QPushButton *m_import;
    QPushButton *m_local;
    QPushButton *m_activate;
    QPushButton *m_refreshProfile;
    QPushButton *m_deleteProfile;
    QComboBox *m_profiles;
    QComboBox *m_groups;
    QComboBox *m_nodes;
    QLabel *m_nodeCount;
    QLabel *m_nodeDetails;
    QLabel *m_nodeTestStatus;
    QTableWidget *m_nodeInventory;
    QPushButton *m_select;
    QPushButton *m_startForNodes;
    QPushButton *m_testAllNodes;
    QLabel *m_chain;
    QLabel *m_rulesPath;
    QLabel *m_rulesStatus;
    QSplitter *m_ruleSplitter = nullptr;
    QPlainTextEdit *m_editor;
    QPushButton *m_saveRules;
    QPushButton *m_readRules;
    QPushButton *m_openFolder;
    QTableWidget *m_rulesTable;
    QTableWidget *m_connections;
    QLabel *m_connectionsNote;
    QLineEdit *m_testUrl;
    QLabel *m_testResult;
    QLabel *m_ipResult;
    QPushButton *m_test;
    QPushButton *m_ip;
    QTimer *m_timer;
    QJsonObject m_state;
    QByteArray m_rulesOnDisk;
    QString m_ruleFile;
    QString m_callError;
    QString m_notice;
    qsizetype m_importCount = -1;
    qsizetype m_deleteCount = -1;
    bool m_openNodesAfterImport = false;
    bool m_selected = false;
    bool m_applied = false;
    bool m_pending = false;
    bool m_readingState = false;
    bool m_readingMetrics = false;
    bool m_testing = false;
    bool m_ruleConflict = false;
    bool m_networkDirty = false;
};
