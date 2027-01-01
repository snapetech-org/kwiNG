// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "CommandTimeline.h"
#include "Elevation.h"
#include <QTest>
#include <QUrl>

using namespace Kwi;

class TerminalContextTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void nested()
    {
        CommandTimeline timeline;
        bool failed = false;
        const QByteArray stream("\x1b]3008;start=a;targethost=build;type=remote\a"
                                "\x1b]3008;start=b;type=elevate\x1b\\"
                                "\x1b]3008;start=c;targetuser=svc;type=chpriv\a");
        for (const char ch : stream) timeline.feed(QByteArray(1, ch), QSize(80, 24), failed);
        QVERIFY(timeline.context().sensitive());
        QVERIFY(timeline.context().trail() == "SSH build / ROOT / USER svc");
        QVERIFY(timeline.entries().isEmpty());
        const auto rev = timeline.context().revision;
        timeline.feed("\x1b" "c\x1b]3008;end=unknown\a", {}, failed);
        QCOMPARE(timeline.context().revision, rev);
        timeline.clear();
        timeline.feed("\x1b]3008;end=c\a", {}, failed);
        QVERIFY(timeline.context().trail() == "SSH build / ROOT");
        timeline.feed("\x1b]3008;start=a;type=remote;targethost=other\a", {}, failed);
        QVERIFY(!timeline.context().sensitive());
        QVERIFY(timeline.context().trail() == "SSH other");
        timeline.resetContext();
        QVERIFY(timeline.context().trail().empty());
    }

    void shortPrivilegeTransition()
    {
        CommandTimeline timeline;
        bool failed = false;
        timeline.feed("\x1b]3008;start=ssh;type=remote;targetuser=root;targethost=lab\a"
                      "\x1b]3008;end=ssh\a", {}, failed);
        QCOMPARE(timeline.context().privilegeEntries, std::uint64_t{1});
        QVERIFY(!timeline.context().sensitive());
    }

    void directoryContextFollowsOsc7StreamOrder()
    {
        CommandTimeline timeline;
        timeline.start(false, true);
        bool failed = false;
        const QByteArray stream("\x1b]133;A\a\x1b]633;E;cd\\x20/opt/new\a\x1b]133;C\a"
                                "\x1b]7;file://build.example/opt/new\a\x1b]133;D;0\a"
                                "\x1b]133;A\a\x1b]633;E;pwd\a\x1b]133;C\a\x1b]133;D;0\a");
        timeline.feed(stream, QSize(80, 24), failed, nullptr, nullptr, true, true, {},
            QStringLiteral("ops"), QStringLiteral("build.example"),
            QStringLiteral("file://build.example/opt/old"), true);
        QVERIFY(!failed);
        const auto entries = timeline.entries();
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("remoteDirectory")).toString(),
            QStringLiteral("file://build.example/opt/new"));
        QCOMPARE(entries.at(1).toMap().value(QStringLiteral("remoteDirectory")).toString(),
            QStringLiteral("file://build.example/opt/old"));

        timeline.clear();
        timeline.feed("\x1b]133;A\a\x1b]133;C\a\x1b]7;https://build.example/elsewhere\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("ops"),
            QStringLiteral("build.example"), {}, true);
        QCOMPARE(timeline.entries().first().toMap().value(QStringLiteral("remoteDirectory")).toString(), QString{});
    }

    void osc99DirectoryReportsFollowCommandBoundaries()
    {
        CommandTimeline timeline;
        timeline.start(false, true);
        bool failed = false;
#if defined(Q_OS_WIN)
        const QByteArray firstDirectory("C:\\work\\first build");
        const QByteArray secondDirectory("D:\\work\\next build");
        const QString fallbackDirectory = QStringLiteral("C:/srv/fallback");
#else
        const QByteArray firstDirectory("/srv/first build");
        const QByteArray secondDirectory("/srv/next build");
        const QString fallbackDirectory = QStringLiteral("/srv/fallback");
#endif
        const QByteArray stream = QByteArray("\x1b]9;9;\"") + firstDirectory + "\"\a"
            + "\x1b]133;A\a\x1b]633;E;make\a\x1b]133;C\a\x1b]133;D;0\a"
            + QByteArray("\x1b]9;9;") + secondDirectory + "\x1b\\"
            + "\x1b]133;A\a\x1b]633;E;pwd\a\x1b]133;C\a\x1b]133;D;0\a";
        timeline.feed(stream, QSize(80, 24), failed, nullptr, nullptr, true, true,
            fallbackDirectory);
        QVERIFY(!failed);
        const auto entries = timeline.entries();
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("directory")).toString(),
            QString::fromUtf8(secondDirectory));
        QCOMPARE(entries.at(1).toMap().value(QStringLiteral("directory")).toString(),
            QString::fromUtf8(firstDirectory));

        timeline.clear();
        timeline.feed("\x1b]9;9;relative\a\x1b]133;A\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, fallbackDirectory);
        QCOMPARE(timeline.entries().first().toMap().value(QStringLiteral("directory")).toString(),
            fallbackDirectory);
    }

    void osc99RemoteDirectoryReportsBecomeInertRemoteUrls()
    {
        CommandTimeline timeline;
        timeline.start(false, true);
        bool failed = false;
        timeline.feed("\x1b]9;9;\"/srv/repo tree\"\a"
                      "\x1b]133;A\a\x1b]633;E;pwd\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("ops"),
            QStringLiteral("build.example"), {}, true);
        QVERIFY(!failed);
        auto entries = timeline.entries();
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.first().toMap().value(QStringLiteral("directory")).toString(), QString{});
        const QUrl posixUrl(entries.first().toMap().value(QStringLiteral("remoteDirectory")).toString(), QUrl::StrictMode);
        QCOMPARE(posixUrl.scheme(), QStringLiteral("file"));
        QCOMPARE(posixUrl.host(), QStringLiteral("build.example"));
        QCOMPARE(posixUrl.path(), QStringLiteral("/srv/repo tree"));

        timeline.clear();
        timeline.feed("\x1b]9;9;C:\\work\\next build\a"
                      "\x1b]133;A\a\x1b]633;E;git\\x20status\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("svc"),
            QStringLiteral("nested.example"), {}, true);
        entries = timeline.entries();
        const QUrl windowsUrl(entries.first().toMap().value(QStringLiteral("remoteDirectory")).toString(), QUrl::StrictMode);
        QCOMPARE(windowsUrl.host(), QStringLiteral("nested.example"));
        QCOMPARE(windowsUrl.path(), QStringLiteral("/C:/work/next build"));
        QCOMPARE(entries.first().toMap().value(QStringLiteral("sshUser")).toString(), QStringLiteral("svc"));

        timeline.clear();
        timeline.feed("\x1b]9;9;../../outside\a"
                      "\x1b]133;A\a\x1b]633;E;pwd\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("svc"),
            QStringLiteral("nested.example"), {}, true);
        QCOMPARE(timeline.entries().first().toMap().value(QStringLiteral("remoteDirectory")).toString(), QString{});

        timeline.clear();
        timeline.feed("\x1b]133;A\a\x1b]633;E;pwd\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("svc"),
            QStringLiteral("nested.example"), QStringLiteral("file://localhost/local/work"), true);
        QCOMPARE(timeline.entries().first().toMap().value(QStringLiteral("remoteDirectory")).toString(), QString{});

        timeline.clear();
        timeline.feed("\x1b]9;9;/srv/remote\a\x1b]133;A\a\x1b]633;E;pwd\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("svc"), {}, {}, true);
        QCOMPARE(timeline.entries().first().toMap().value(QStringLiteral("remoteDirectory")).toString(), QString{});
    }

    void nestedReportedSshIdentityIsCapturedAtEachCommandBoundary()
    {
        CommandTimeline timeline;
        timeline.start(false, true);
        bool failed = false;
        timeline.feed("\x1b]133;A\a\x1b]633;E;ssh\\x20build\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("alice"),
            QStringLiteral("gateway.example"), {}, true);
        timeline.feed("\x1b]133;A\a\x1b]633;E;make\\x20test\a\x1b]133;C\a\x1b]133;D;0\a",
            QSize(80, 24), failed, nullptr, nullptr, true, true, {}, QStringLiteral("builder"),
            QStringLiteral("build.example"), QStringLiteral("file://build.example/work"), true);
        const auto entries = timeline.entries();
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("sshUser")).toString(), QStringLiteral("builder"));
        QCOMPARE(entries.at(0).toMap().value(QStringLiteral("sshHost")).toString(), QStringLiteral("build.example"));
        QCOMPARE(entries.at(1).toMap().value(QStringLiteral("sshUser")).toString(), QStringLiteral("alice"));
        QCOMPARE(entries.at(1).toMap().value(QStringLiteral("sshHost")).toString(), QStringLiteral("gateway.example"));
    }

    void captureSettingsCanChangePerCommandBoundary()
    {
        CommandTimeline timeline;
        timeline.start(false, false);
        bool failed = false;
        timeline.setCaptureOutput(true);
        timeline.setCaptureCommandText(true);
        timeline.feed("\x1b]133;A\a\x1b]633;E;secret-command\a\x1b]133;C\a", QSize(80, 24), failed);
        timeline.feed("unfinished sensitive output", QSize(80, 24), failed);
        timeline.setCaptureOutput(false);
        timeline.setCaptureCommandText(false);
        timeline.feed("\x1b]133;D;0\a", QSize(80, 24), failed);
        auto entries = timeline.entries();
        QCOMPARE(entries.size(), 1);
        QVERIFY(!entries.first().toMap().value(QStringLiteral("captured")).toBool());
        QVERIFY(!entries.first().toMap().value(QStringLiteral("commandCaptured")).toBool());
        QCOMPARE(entries.first().toMap().value(QStringLiteral("command")).toString(), QString{});
        QCOMPARE(entries.first().toMap().value(QStringLiteral("bytes")).toInt(), 0);

        timeline.setCaptureOutput(true);
        timeline.setCaptureCommandText(true);
        timeline.feed("\x1b]133;A\a\x1b]633;E;echo\\x20safe\a\x1b]133;C\a", QSize(80, 24), failed);
        timeline.feed("safe output", QSize(80, 24), failed);
        timeline.feed("\x1b]133;D;0\a", QSize(80, 24), failed);
        entries = timeline.entries();
        QCOMPARE(entries.size(), 2);
        QVERIFY(entries.first().toMap().value(QStringLiteral("captured")).toBool());
        QVERIFY(entries.first().toMap().value(QStringLiteral("commandCaptured")).toBool());
        QCOMPARE(entries.first().toMap().value(QStringLiteral("command")).toString(), QStringLiteral("echo safe"));
        const auto preview = timeline.preview(entries.first().toMap().value(QStringLiteral("id")).toString());
        QVERIFY(preview.value(QStringLiteral("ok")).toBool());
        QCOMPARE(preview.value(QStringLiteral("text")).toString(), QStringLiteral("safe output"));
    }

    void limits()
    {
        CommandTimeline timeline;
        bool failed = false;
        timeline.feed("\x1bP\x1b]3008;start=x;type=elevate\a\x1b\\", {}, failed);
        timeline.feed("\x1b]3008;start=x;type=elevate\x18", {}, failed);
        timeline.feed("\x1b]3008;start=x;type=elevate;extra=" + QByteArray(65536, 'x') + "\a", {}, failed);
        QVERIFY(!timeline.context().sensitive());
        timeline.feed("\x1b]3008;start=parent;type=elevate\a", {}, failed);
        for (int i = 0; i < 64; ++i)
            timeline.feed("\x1b]3008;start=" + QByteArray::number(i) + ";type=app\a", {}, failed);
        QVERIFY(timeline.context().sensitive());
        QVERIFY(!timeline.context().contains("63"));
        timeline.feed("\x1b]3008;end=parent\a", {}, failed);
        QVERIFY(!timeline.context().sensitive());
    }

    void timeline()
    {
        for (bool marks : {false, true}) {
            CommandTimeline timeline;
            timeline.start(true, false);
            bool failed = false;
            if (marks) timeline.feed("\x1b]133;A\a\x1b]133;C\a", {80,24}, failed);
            const auto rev = timeline.context().revision;
            timeline.feed("\x1b]3008;start=a;type=command;cmdline=secret\a"
                          "\x1b]3008;start=b;type=elevate\aok\x1b]3008;end=b\a"
                          "\x1b]3008;end=a;status=7\a", {80,24}, failed);
            if (marks) timeline.feed("\x1b]133;D;7\a", {80,24}, failed);
            QVERIFY(failed);
            QVERIFY(timeline.context().revision != rev);
            QCOMPARE(timeline.entries().size(), 1);
            const auto entry = timeline.entries().first().toMap();
            QVERIFY(entry.value(QStringLiteral("privilegeBoundary")).toBool());
            QVERIFY(entry.value(QStringLiteral("command")).toString().isEmpty());
            QCOMPARE(entry.value(QStringLiteral("bytes")).toInt(), 2);
            QCOMPARE(entry.value(QStringLiteral("status")).toInt(), 7);
        }
    }

    void helperMarksRunningCommand()
    {
        CommandTimeline timeline;
        timeline.start(false, false);
        bool failed = false;
        timeline.feed("\x1b]133;A\a\x1b]133;C\a", {80,24}, failed);
        QVERIFY(timeline.setLocalBoundary(true));
        QVERIFY(!timeline.setLocalBoundary(false));
        timeline.feed("\x1b]133;D;0\a", {80,24}, failed);
        QVERIFY(timeline.entries().first().toMap().value(QStringLiteral("privilegeBoundary")).toBool());
        QVERIFY(!timeline.setLocalBoundary(true));
    }

    void requestValidation()
    {
        const auto root = QStringLiteral("root");
        const auto provider = QStringLiteral("sudo");
        QVERIFY(Elevation::command(QStringLiteral("other"), root, {}).isEmpty());
        for (const auto name : {"", "-i", "a b", "user;id", "bad\n", "$(id)"})
            QVERIFY(Elevation::command(provider, QString::fromLatin1(name), {}).isEmpty());
        for (const auto path : {"--help", "relative", "/etc/test\nname", "/etc/abc\tdef"})
            QVERIFY(Elevation::command(provider, root, QString::fromLatin1(path)).isEmpty());
        const auto path = QStringLiteral("/etc/a b;$HOME");
        const auto binary = Elevation::binary(provider);
        if (!binary.isEmpty()) {
            const QStringList expected{binary, QStringLiteral("-e"), QStringLiteral("-u"), root, QStringLiteral("--"), path};
            QCOMPARE(Elevation::command(provider, root, path), expected);
        }
        const auto run0 = Elevation::binary(QStringLiteral("run0"));
        if (!run0.isEmpty()) {
            const QStringList expected{run0, QStringLiteral("-u"), root};
            QCOMPARE(Elevation::command(QStringLiteral("run0"), root, {}), expected);
        }
    }
};

QTEST_GUILESS_MAIN(TerminalContextTest)
#include "terminalcontexttest.moc"
