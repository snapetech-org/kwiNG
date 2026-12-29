// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include <KLocalizedString>
#include <KParts/ReadOnlyPart>
#include <KPluginFactory>
#include <KPluginMetaData>
#include <KPtyDevice>
#include <KPtyProcess>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QIODevice>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QTabBar>
#include <QKeyEvent>
#include <QKeySequence>
#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <cerrno>
#include <kde_terminal_interface.h>
#include <signal.h>
#include <utility>

class KwiPartPluginTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void cleanup();
    void multipleInstancesAndChildTeardown();
    void tabStatusOverlay();
    void tabMenuAndLiteralTitle();
    void fontSizeMenu();
    void tabBarWheel();
    void callerOwnedPty();
    void hostShortcutNegotiation();
    void overrideKey(QKeyEvent *, bool &override);

private:
    KParts::ReadOnlyPart *createPart();
    QList<QPointer<KParts::ReadOnlyPart>> m_parts;
    QList<int> m_children;
    bool m_allowTerminalShortcut{false};
};

static QString pluginPath()
{
    return qEnvironmentVariable("KWI_TEST_PART_PLUGIN", QStringLiteral(KWI_PART_PLUGIN_PATH));
}

KParts::ReadOnlyPart *KwiPartPluginTest::createPart()
{
    const auto result = KPluginFactory::instantiatePlugin<KParts::ReadOnlyPart>(KPluginMetaData(pluginPath()), this);

    if (!result) {
        qWarning() << result.errorString;

        return nullptr;
    }

    m_parts.append(result.plugin);
    return result.plugin;
}

void KwiPartPluginTest::cleanup()
{
    for (const auto &part : std::as_const(m_parts)) {
        delete part;
    }

    m_parts.clear();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    const auto children = std::exchange(m_children, {});

    for (const int pid : children) {
        QTRY_VERIFY_WITH_TIMEOUT(kill(pid_t(pid), 0) < 0 && errno == ESRCH, 3000);
    }
}

// Deleting one Part reaps its child and leaves another Part's terminal usable.
void KwiPartPluginTest::multipleInstancesAndChildTeardown()
{
    QTemporaryDir directory{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/kpartplugintest-XXXXXX")};
    QVERIFY(directory.isValid());
    QWidget host;
    QVBoxLayout layout{&host};
    auto *first = createPart();
    auto *second = createPart();
    QVERIFY(first && second);
    layout.addWidget(first->widget());
    layout.addWidget(second->widget());
    auto *firstTerminal = qobject_cast<TerminalInterface *>(first);
    auto *secondTerminal = qobject_cast<TerminalInterface *>(second);
    QVERIFY(firstTerminal && secondTerminal);
    firstTerminal->showShellInDir(directory.path());
    QTRY_VERIFY_WITH_TIMEOUT(firstTerminal->terminalProcessId() > 0, 3000);
    const int firstPid{firstTerminal->terminalProcessId()};
    m_children.append(firstPid);

    const QString output{directory.filePath(QStringLiteral("received-input"))};
    secondTerminal->startProgram(QStringLiteral("/bin/sh"),
                                 {QStringLiteral("kwi-plugin-probe"),
                                  QStringLiteral("-c"),
                                  QStringLiteral("while IFS= read -r value; do printf '%s\\n' \"$value\" >> \"$1\"; done"),
                                  QStringLiteral("probe"),
                                  output});
    host.resize(700, 600);
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host));
    QTRY_VERIFY_WITH_TIMEOUT(secondTerminal->terminalProcessId() > 0, 3000);
    const int secondPid{secondTerminal->terminalProcessId()};
    m_children.append(secondPid);
    secondTerminal->sendInput(QStringLiteral("plugin input 水\n"));
    const auto received = [&output] {
        QFile file{output};

        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    QTRY_COMPARE_WITH_TIMEOUT(received(), QByteArray("plugin input 水\n"), 3000);
    delete first;
    QTRY_VERIFY_WITH_TIMEOUT(kill(pid_t(firstPid), 0) < 0 && errno == ESRCH, 3000);
    m_children.removeAll(firstPid);
    secondTerminal->sendInput(QStringLiteral("surviving input\n"));
    QTRY_COMPARE_WITH_TIMEOUT(received(), QByteArray("plugin input 水\nsurviving input\n"), 3000);

    delete second;
    QTRY_VERIFY_WITH_TIMEOUT(kill(pid_t(secondPid), 0) < 0 && errno == ESRCH, 3000);
    m_children.removeAll(secondPid);
}

void KwiPartPluginTest::fontSizeMenu()
{
    const auto openMenu = [](KParts::ReadOnlyPart *part) -> QMenu * {
        auto *widget = part->widget();
        widget->show();
        auto *terminal = widget->findChild<QWidget *>(QStringLiteral("kwiPartTerminal"));
        if (!terminal || !QTest::qWaitForWindowExposed(widget)
            || !QMetaObject::invokeMethod(terminal, "contextMenuRequested", Q_ARG(QPoint, QPoint(20, 20)), Q_ARG(QUrl, QUrl{}))) {
            return nullptr;
        }
        return widget->findChild<QMenu *>(QStringLiteral("fontSizeMenu"));
    };
    auto *part = createPart();
    QVERIFY(part);
    auto *font = openMenu(part);
    QVERIFY(font);
    auto *save = font->findChild<QAction *>(QStringLiteral("saveFontSizeAction"));
    QVERIFY(save && save->isEnabled());
    font->actions().first()->trigger();
    save->trigger();
    delete part;

    // A fresh host reads the saved point size and starts without any zoom.
    auto *fresh = createPart();
    QVERIFY(fresh);
    auto *reopened = openMenu(fresh);
    QVERIFY(reopened);
    auto *again = reopened->findChild<QAction *>(QStringLiteral("saveFontSizeAction"));
    QVERIFY(again && !again->isEnabled());
}

void KwiPartPluginTest::tabMenuAndLiteralTitle()
{
    auto *part = createPart();
    QVERIFY(part);
    auto *tabs = qobject_cast<QTabWidget *>(part->widget());
    QVERIFY(tabs && tabs->count() == 1);
    tabs->show();
    QVERIFY(QTest::qWaitForWindowExposed(tabs));
    QVERIFY(QMetaObject::invokeMethod(tabs, "tabBarDoubleClicked", Q_ARG(int, 0)));
    auto *rename = tabs->findChild<QInputDialog *>();
    QVERIFY(rename);
    rename->setTextValue(QStringLiteral("R&D"));
    rename->accept();
    QTRY_COMPARE(tabs->tabText(0), QStringLiteral("R&&D"));
    QVERIFY(tabs->tabBar()->accessibleTabName(0).contains(QStringLiteral("R&D")));

    // The search field accepts the user's label, without Qt mnemonic escaping.
    QVERIFY(QMetaObject::invokeMethod(tabs->tabBar(), "customContextMenuRequested", Q_ARG(QPoint, QPoint(-1, -1))));
    auto *strip = tabs->findChild<QMenu *>(QStringLiteral("tabStripContextMenu"));
    QVERIFY(strip);
    auto *search = strip->findChild<QLineEdit *>();
    QVERIFY(search);
    auto *results = qobject_cast<QMenu *>(search->parentWidget());
    QVERIFY(results);
    QCOMPARE(results->actions().size(), 2);
    auto *result = results->actions().constLast();
    QCOMPARE(result->text(), QStringLiteral("R&&D"));
    search->setText(QStringLiteral("unmatched"));
    QVERIFY(!result->isVisible());
    search->setText(QStringLiteral("r&d"));
    QVERIFY(result->isVisible());
    strip->close();

    QTest::keyClick(tabs->tabBar(), Qt::Key_F10, Qt::ShiftModifier);
    auto *menu = tabs->findChild<QMenu *>(QStringLiteral("tabContextMenu"));
    QVERIFY(menu);
    QTRY_VERIFY(menu->isVisible());
    auto *folder = menu->findChild<QAction *>(QStringLiteral("tabIconChoice-folder"));
    auto *reset = menu->findChild<QAction *>(QStringLiteral("tabContextResetTitle"));
    QVERIFY(folder && reset && reset->isEnabled());
    const auto initial = tabs->tabIcon(0).pixmap(QSize(16, 16)).toImage();
    folder->trigger();
    QTRY_VERIFY(tabs->tabIcon(0).pixmap(QSize(16, 16)).toImage() != initial);
    reset->trigger();
    menu->close();
    QTRY_VERIFY(tabs->tabText(0) != QStringLiteral("R&&D"));
    QTRY_VERIFY(!tabs->findChild<QMenu *>(QStringLiteral("tabContextMenu")));

    QVERIFY(QMetaObject::invokeMethod(part, "newTab"));
    QTRY_COMPARE(tabs->currentIndex(), 1);
    auto *second = tabs->currentWidget();
    QTest::keyClick(tabs->tabBar(), Qt::Key_F10, Qt::ShiftModifier);
    menu = tabs->findChild<QMenu *>(QStringLiteral("tabContextMenu"));
    QVERIFY(menu);
    auto *pin = menu->findChild<QAction *>(QStringLiteral("tabContextPin"));
    QVERIFY(pin);
    pin->trigger();
    QTRY_COMPARE(tabs->widget(0), second);
    QCOMPARE(tabs->currentWidget(), second);
    tabs->tabBar()->moveTab(0, 1);
    QCOMPARE(tabs->widget(0), second);
    QCOMPARE(tabs->currentWidget(), second);
}

void KwiPartPluginTest::tabBarWheel()
{
    auto *part = createPart();
    QVERIFY(part);
    auto *tabs = qobject_cast<QTabWidget *>(part->widget());
    QVERIFY(tabs);
    auto *bar = tabs->tabBar();
    tabs->resize(320, 240);
    tabs->show();
    QVERIFY(QTest::qWaitForWindowExposed(tabs));
    for (int i = 1; i < 8; ++i) {
        QVERIFY(QMetaObject::invokeMethod(part, "newTab"));
    }
    tabs->setCurrentIndex(0);
    QSignalSpy changes(tabs, &QTabWidget::currentChanged);
    const auto wheel = [bar](int angle) {
        const auto point = bar->rect().center();
        QWheelEvent event(point, bar->mapToGlobal(point), {}, QPoint(0, angle), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(bar, &event);
        QVERIFY(event.isAccepted());
    };

    for (auto position : {QTabWidget::West, QTabWidget::North, QTabWidget::South}) {
        tabs->setTabPosition(position);
        tabs->setLayoutDirection(position == QTabWidget::South ? Qt::RightToLeft : Qt::LeftToRight);
        QTRY_VERIFY(bar->rect().contains(bar->tabRect(0).center()));
        const auto start = bar->tabRect(0);
        wheel(-60);
        QCOMPARE(bar->tabRect(0), start);
        wheel(-60);
        QVERIFY(bar->tabRect(0) != start);
        for (int i = 0; i < bar->count(); ++i) {
            wheel(-120);
        }
        QVERIFY(bar->rect().contains(bar->tabRect(bar->count() - 1).center()));
        for (int i = 0; i < bar->count(); ++i) {
            wheel(120);
        }
        QCOMPARE(bar->tabRect(0), start);
        QCOMPARE(changes.count(), 0);
    }
}

void KwiPartPluginTest::tabStatusOverlay()
{
    auto *part = createPart();
    QVERIFY(part);
    auto *tabs = qobject_cast<QTabWidget *>(part->widget());
    auto *terminal = qobject_cast<TerminalInterface *>(part);
    QVERIFY(tabs && terminal);
    terminal->startProgram(QStringLiteral("/bin/sh"),
                           {QStringLiteral("sh"), QStringLiteral("-c"),
                            QStringLiteral("read first; printf '\\033]9;4;4;32\\033\\\\'; "
                                           "read second; printf '\\033]9;4;0;0\\033\\\\'; exec sleep 30")});
    QTRY_VERIFY(terminal->terminalProcessId() > 0);
    m_children.append(terminal->terminalProcessId());
    const auto image = [tabs] {
        return tabs->tabIcon(tabs->currentIndex()).pixmap(QSize(16, 16), 1).toImage();
    };
    const auto normal = image();
    QVERIFY(!normal.isNull());
    terminal->sendInput(QStringLiteral("pause\n"));
    QTRY_VERIFY(image() != normal);
    QCOMPARE(image().copy(0, 0, 16, 6), normal.copy(0, 0, 16, 6));
    terminal->sendInput(QStringLiteral("clear\n"));
    QTRY_COMPARE(image(), normal);
}

// Attaching and deleting a Part preserve the caller's PTY and KWI_SESSION_ID.
void KwiPartPluginTest::callerOwnedPty()
{
    QTemporaryDir directory{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/kpartplugintest-XXXXXX")};
    QVERIFY(directory.isValid());
    const QString output{directory.filePath(QStringLiteral("received-input"))};
    KPtyProcess process;
    process.setEnv(QStringLiteral("KWI_SESSION_ID"), QStringLiteral("caller-owned"));
    process.setProgram(QStringLiteral("/bin/sh"),
                       {QStringLiteral("-c"),
                        QStringLiteral("IFS= read -r line; printf '%s\\n' \"$KWI_SESSION_ID\" \"$line\" > \"$1\"; "
                                       "IFS= read -r line; printf '%s\\n' \"$KWI_SESSION_ID\" \"$line\" >> \"$1\"; exec sleep 30"),
                        QStringLiteral("external-pty"),
                        output});
    process.setPtyChannels(KPtyProcess::AllChannels);
    process.pty()->setSuspended(true);
    process.start();
    const auto stop = qScopeGuard([&process] {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(5000);
        }
    });
    QVERIFY(process.waitForStarted());
    const int master{process.pty()->masterFd()};
    auto *part = createPart();
    QVERIFY(part);
    QVERIFY(QMetaObject::invokeMethod(part, "openTeletype", Q_ARG(int, master), Q_ARG(bool, false)));
    auto *terminal = qobject_cast<TerminalInterface *>(part);
    QVERIFY(terminal);
    terminal->sendInput(QStringLiteral("caller-owned 水\n"));
    const auto received = [&output] {
        QFile file{output};

        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    QTRY_COMPARE(received(), QByteArray("caller-owned\ncaller-owned 水\n"));
    delete part;
    const QByteArray callerInput{"after detach\n"};
    QCOMPARE(process.pty()->write(callerInput), callerInput.size());
    QTRY_COMPARE(received(), QByteArray("caller-owned\ncaller-owned 水\ncaller-owned\nafter detach\n"));
    process.kill();
    QVERIFY(process.waitForFinished(5000));
}

void KwiPartPluginTest::overrideKey(QKeyEvent *, bool &override)
{
    override = m_allowTerminalShortcut;
}

// Protected keys bypass host actions. The host still negotiates other shortcuts.
void KwiPartPluginTest::hostShortcutNegotiation()
{
    QTemporaryDir directory{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/kpartplugintest-XXXXXX")};
    QVERIFY(directory.isValid());
    const QString output{directory.filePath(QStringLiteral("received-key"))};
    const QString ready{directory.filePath(QStringLiteral("ready"))};
    QWidget host;
    QVBoxLayout layout{&host};
    auto *part = createPart();
    QVERIFY(part);
    layout.addWidget(part->widget());
    auto *terminal = qobject_cast<TerminalInterface *>(part);
    QVERIFY(terminal);
    terminal->startProgram(QStringLiteral("/bin/sh"),
                           {QStringLiteral("sh"),
                            QStringLiteral("-c"),
                            QStringLiteral("stty raw -echo; : > \"$2\"; dd bs=1 count=15 of=\"$1\" 2>/dev/null; exec sleep 30"),
                            QStringLiteral("keyboard-host"),
                            output,
                            ready});
    QTRY_VERIFY(terminal->terminalProcessId() > 0);
    m_children.append(terminal->terminalProcessId());
    QTRY_VERIFY(QFile::exists(ready));
    QVERIFY(connect(part, SIGNAL(overrideShortcut(QKeyEvent *, bool &)), this, SLOT(overrideKey(QKeyEvent *, bool &)), Qt::DirectConnection));
    QAction action{&host};
    action.setShortcuts({QKeySequence{Qt::CTRL | Qt::Key_K}, QKeySequence{Qt::CTRL | Qt::Key_L},
                         QKeySequence{Qt::CTRL | Qt::Key_C}, QKeySequence{Qt::ALT | Qt::Key_C},
                         QKeySequence{Qt::Key_F3}, QKeySequence{Qt::SHIFT | Qt::Key_F3}, QKeySequence{Qt::META | Qt::Key_K}});
    host.addAction(&action);
    QSignalSpy triggered{&action, &QAction::triggered};
    host.resize(700, 400);
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host));
    host.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&host));
    auto *focus = part->widget()->focusWidget();
    QVERIFY(focus);
    focus->setFocus();
    // Open the embedded guide without leaking any of its shortcuts into the PTY.
    QTest::keyClick(focus, Qt::Key_F1, Qt::ControlModifier | Qt::ShiftModifier);
    auto *help = host.findChild<QDialog *>(QStringLiteral("embeddedTerminalHelp"));
    QVERIFY(help);
    QTRY_VERIFY(help->isVisible());
    auto *guide = help->findChild<QTextBrowser *>();
    QVERIFY(guide && !guide->accessibleName().isEmpty());
    QVERIFY(guide->toPlainText().contains(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D).toString(QKeySequence::NativeText)));
    QTest::keyClick(guide, Qt::Key_Escape);
    QTRY_VERIFY(!host.findChild<QDialog *>(QStringLiteral("embeddedTerminalHelp")));
    host.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&host));
    focus->setFocus();
    m_allowTerminalShortcut = false;
    QTest::keyClick(focus, Qt::Key_K, Qt::ControlModifier);
    QTest::keyClick(focus, Qt::Key_C, Qt::AltModifier);
    QTest::keyClick(focus, Qt::Key_F3);
    QTest::keyClick(focus, Qt::Key_F3, Qt::ShiftModifier);
    QTest::keyClick(focus, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(triggered.size(), 0);
    QTest::keyClick(focus, Qt::Key_K, Qt::MetaModifier);
    QTRY_COMPARE(triggered.size(), 1);

    m_allowTerminalShortcut = true;
    QTest::keyClick(focus, Qt::Key_L, Qt::ControlModifier);
    const auto received = [&output] {
        QFile file{output};

        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    QTRY_COMPARE(received(), QByteArray::fromHex("0b1b631b4f521b5b31333b327e030c"));
    QCOMPARE(triggered.size(), 1);
}

int main(int argc, char **argv)
{
    QTemporaryDir config{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/kpartplugintest-XXXXXX")};
    QTemporaryDir data{QDir{QDir::tempPath()}.canonicalPath() + QStringLiteral("/kpartplugintest-XXXXXX")};

    if (!config.isValid() || !data.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    qputenv("SHELL", "/bin/sh");
    qputenv("ENV", "");
    qputenv("BASH_ENV", "");
    QApplication application{argc, argv};
    application.setApplicationName(QStringLiteral("kwi-plugin-test-host"));
    application.setDesktopFileName(QStringLiteral("io.github.snapetech_org.kwing-plugin-test-host"));
    KLocalizedString::setApplicationDomain("kwi-plugin-test-host");
    KwiPartPluginTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "kpartplugintest.moc"
