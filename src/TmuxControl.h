// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QHash>
#include <QImage>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi {
// A real tmux control client. Authoritative capture-pane grids avoid trying
// to infer the current tmux screen from an incomplete raw VT stream.
class TmuxControl : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool writable READ writable NOTIFY changed)
    Q_PROPERTY(bool canSend READ canSend NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString session READ session NOTIFY changed)
    Q_PROPERTY(QVariantList windows READ windows NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList panes READ panes NOTIFY layoutChanged)
    Q_PROPERTY(QString selectedWindow READ selectedWindow NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedPane READ selectedPane NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY changed)
    Q_PROPERTY(int gridWidth READ gridWidth NOTIFY layoutChanged)
    Q_PROPERTY(int gridHeight READ gridHeight NOTIFY layoutChanged)
public:
    explicit TmuxControl(QObject *parent = nullptr);
    ~TmuxControl() override;
    bool active() const { return m_active; }
    bool busy() const { return m_active && m_pending != Command::None; }
    bool writable() const { return m_writable; }
    bool canSend() const;
    QString status() const { return m_status; }
    QString session() const { return m_session; }
    QVariantList windows() const { return m_windows; }
    QVariantList panes() const;
    QString selectedWindow() const { return m_selectedWindow; }
    QString selectedPane() const { return m_selectedPane; }
    QString selectedText() const;
    int gridWidth() const;
    int gridHeight() const;
    QImage image(const QString &pane) const;

    Q_INVOKABLE bool start(const QString &sessionId, bool writable, bool confirmed);
    Q_INVOKABLE void stop();
    Q_INVOKABLE bool selectWindow(const QString &id);
    Q_INVOKABLE bool selectPane(const QString &id);
    Q_INVOKABLE bool sendText(const QString &paneId, const QString &text, bool confirmed);
    Q_INVOKABLE bool sendKey(const QString &paneId, const QString &key, bool confirmed);
    Q_INVOKABLE void refresh();

    // Public deterministic protocol helpers also exercised with adversarial
    // fixture bytes independently of a running provider.
    static bool validId(const QString &id, QChar prefix);
    static QByteArray literalInputCommand(const QString &paneId, const QString &text);
    static QByteArray keyInputCommand(const QString &paneId, const QString &key);
    static QByteArray styledGrid(const QByteArray &capture, int columns, int rows, int cursorX, int cursorY, bool cursorVisible);
    static QVariantList parseLayout(const QByteArray &data, const QString &session);
Q_SIGNALS:
    void changed();
    void layoutChanged();
    void selectionChanged();
private:
    enum class Command { None, Attach, Layout, Capture, Input };
    struct Pane {
        QVariantMap info;
        QImage image;
        QString text;
        bool valid{};
    };
    bool submit(Command kind, const QByteArray &command);
    void receive();
    void line(const QByteArray &line);
    void reply(bool success, QByteArray result);
    bool applyLayout(const QByteArray &data);
    bool applyCapture(const QByteArray &data);
    void nextCapture();
    void finishCycle();
    void fail(const QString &reason);
    void clear();
    bool targetValid(const QString &id) const;
    QByteArray scopedTarget(const QString &id) const;

    QProcess m_process;
    QTimer m_watchdog, m_poll;
    QByteArray m_buffer, m_guard, m_reply;
    QString m_session, m_selectedWindow, m_selectedPane, m_capturePane, m_cycleWindow, m_status;
    Command m_pending{Command::None};
    QHash<QString, Pane> m_panes;
    QVariantList m_windows;
    QStringList m_order, m_captureQueue;
    bool m_active{}, m_writable{}, m_attached{}, m_inputReady{}, m_layoutDirty{};
};
}
