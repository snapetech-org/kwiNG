// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <QHash>
#include <QImage>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QQueue>
#include <memory>

class QKeyEvent;
namespace GhosttyQt { struct Frame; }
#include <QtQmlIntegration/qqmlintegration.h>

namespace Kwi {
class ReplayBuffer;
// A real tmux control client. Authoritative capture-pane grids avoid trying
// to infer the current tmux screen from an incomplete raw VT stream.
class TmuxControl : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool writable READ writable NOTIFY changed)
    Q_PROPERTY(bool copyMode READ copyMode NOTIFY changed)
    Q_PROPERTY(QVariantMap copyState READ copyState NOTIFY changed)
    Q_PROPERTY(QVariantMap inputCapabilities READ inputCapabilities NOTIFY changed)
    Q_PROPERTY(bool directInput READ directInput NOTIFY changed)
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
    bool copyMode() const;
    Q_INVOKABLE bool copyModeAction(const QString &action, bool confirmed);
    Q_INVOKABLE bool copyModeSearch(const QString &query, bool backwards, bool regularExpression, bool confirmed);
    QVariantMap copyState() const;
    QVariantMap inputCapabilities() const;
    bool directInput() const { return !m_directPane.isEmpty(); }
    bool directKey(const QString &paneId, const QKeyEvent &event);
    bool directText(const QString &paneId, const QString &text);
    bool directMouse(const QString &paneId, QPointF position, Qt::MouseButton button, Qt::MouseButtons buttons,
                     Qt::KeyboardModifiers modifiers, int action, int wheel = 0, bool horizontal = false);
    Q_INVOKABLE bool armDirect(bool confirmed);
    Q_INVOKABLE void disarmDirect();
    static QByteArray decodeOutput(const QByteArray &escaped, bool *ok);
    static QByteArray extendedOutput(const QByteArray &record);
    static QByteArray extendedKeyReport(int scalar,Qt::KeyboardModifiers modifiers,const QString &format);
    static QByteArray mouseReport(int code, int x, int y, bool release, bool sgr, bool utf8);
    static int wheelButton(int delta,bool horizontal);
    static QByteArray searchInputCommand(const QString &paneId, const QString &query, bool backwards, bool regularExpression);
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
    Q_INVOKABLE bool pasteText(const QString &paneId,const QString &text,bool confirmed);
    Q_INVOKABLE int pasteByteCount(const QString &text) const;
    Q_INVOKABLE bool sendKey(const QString &paneId, const QString &key, bool confirmed);
    Q_INVOKABLE void refresh();

    // Public deterministic protocol helpers also exercised with adversarial
    // fixture bytes independently of a running provider.
    static bool validId(const QString &id, QChar prefix);
    static QByteArray literalInputCommand(const QString &paneId, const QString &text);
    static QByteArray pasteInputCommand(const QString &paneId,const QString &text);
    static QByteArray keyInputCommand(const QString &paneId, const QString &key);
    static bool sameCaptureCells(const GhosttyQt::Frame &capture, const GhosttyQt::Frame &live);
    static QByteArray styledGrid(const QByteArray &capture, int columns, int rows, int cursorX, int cursorY, bool cursorVisible);
    static QVariantList parseLayout(const QByteArray &data, const QString &session);
Q_SIGNALS:
    void changed();
    void layoutChanged();
    void selectionChanged();
private:
    enum class Command { None, Attach, Layout, Capture, CaptureHistory, Resume, Input, ConditionalInput };
    struct Pane {
        QVariantMap info;
        QImage image;
        QString text;
        QByteArray capture;
        std::shared_ptr<ReplayBuffer> replay;
        bool streamDirty{}, streamSinceCapture{}, historyFallback{}, reconcileDeferred{}, historyReplayAvailable{};
        bool valid{};
        int imageCount{};
    };
    bool submit(Command kind, const QByteArray &command);
    void receive();
    void line(const QByteArray &line);
    void reply(bool success, QByteArray result);
    bool applyLayout(const QByteArray &data);
    bool applyCapture(const QByteArray &data);
    void nextCapture();
    bool submitCopyAction(QByteArray command, bool enter = false);
    void invalidateStream(const QString &id);
    bool recoverStreams();
    void streamOutput(const QByteArray &data);
    void repaintStreams();
    bool renderPane(Pane &pane,const GhosttyQt::Frame *captured=nullptr);
    bool directTarget(const QString &id) const;
    bool queueInput(const QString &id, QByteArray command);
    QByteArray guardedInput(const QString &id,const QByteArray &command) const;
    bool drainInput();
    void finishCycle();
    void fail(const QString &reason);
    void clear();
    bool targetValid(const QString &id) const;
    QByteArray scopedTarget(const QString &id) const;

    QProcess m_process;
    QTimer m_watchdog, m_poll, m_repaint;
    QQueue<QByteArray> m_inputQueue;
    QString m_directPane;
    QByteArray m_buffer, m_guard, m_reply;
    QString m_session, m_selectedWindow, m_selectedPane, m_capturePane, m_cycleWindow, m_status;
    Command m_pending{Command::None};
    QHash<QString, Pane> m_panes;
    QVariantList m_windows;
    QStringList m_order, m_captureQueue, m_pausedPanes;
    bool m_receiveScheduled{}, m_active{}, m_writable{}, m_attached{}, m_inputReady{}, m_layoutDirty{}, m_conditionalChild{};
};
}
