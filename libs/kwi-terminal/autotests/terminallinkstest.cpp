// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "Session.h"
#include "TerminalView.h"

#include <KLocalizedString>
#include <QByteArray>
#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1Char>
#include <QMouseEvent>
#include <QObject>
#include <QPointF>
#include <QQuickWindow>
#include <QRectF>
#include <QSignalSpy>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>
#include <QtQuickTest/quicktest.h>

using namespace Kwi;

class TerminalLinksTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void fileLinks_data();
    void fileLinks();
    void explicitHyperlinkHints();
    void quickSelectNumericTargets();
    void quickSelectCompilerLocationHints();
    void quickSelectNamedRegexTargets();
    void quickSelectCustomMatcherRanges();
};

// File links resolve to the expected paths.
void TerminalLinksTest::fileLinks_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("pattern");
    QTest::addColumn<bool>("exists");
    QTest::addColumn<bool>("absolute");
    QTest::addColumn<bool>("hasDirectory");

    QTest::newRow("relative-file") << QStringLiteral("example.cpp") << QStringLiteral("%1") << true << false << true;
    QTest::newRow("relative-location") << QStringLiteral("example.cpp") << QStringLiteral("%1:12:3") << true << false << true;
    QTest::newRow("missing-relative-file") << QStringLiteral("missing.cpp") << QStringLiteral("%1") << false << false << true;
    QTest::newRow("missing-relative-location") << QStringLiteral("missing.cpp") << QStringLiteral("%1:12:3") << false << false << true;
    QTest::newRow("colon-file") << QStringLiteral(":example.cpp") << QStringLiteral("%1") << true << false << true;
    QTest::newRow("colon-location") << QStringLiteral(":example.cpp") << QStringLiteral("%1:12:3") << true << false << true;
    QTest::newRow("quoted-colon-file") << QStringLiteral(":example file.cpp") << QStringLiteral("\"%1\"") << true << false << true;
    QTest::newRow("missing-colon-file") << QStringLiteral(":missing.cpp") << QStringLiteral("%1") << false << false << true;
    QTest::newRow("quoted-missing-colon-file") << QStringLiteral(":missing file.cpp") << QStringLiteral("'%1'") << false << false << true;
    QTest::newRow("resource-path") << QStringLiteral(":/qt/qml/missing.qml") << QStringLiteral("%1") << false << false << true;
    QTest::newRow("colon-without-cwd") << QStringLiteral(":missing.cpp") << QStringLiteral("%1") << false << false << false;
    QTest::newRow("missing-absolute-file") << QStringLiteral("missing.cpp") << QStringLiteral("%1") << false << true << true;
    QTest::newRow("missing-absolute-location") << QStringLiteral("missing.cpp") << QStringLiteral("%1:12:3") << false << true << true;
    QTest::newRow("quoted-absolute-file") << QStringLiteral("missing file.cpp") << QStringLiteral("\"%1\"") << false << true << true;
    QTest::newRow("absolute-without-cwd") << QStringLiteral("missing.cpp") << QStringLiteral("%1") << false << true << false;
    QTest::newRow("after-prompt") << QStringLiteral("missing.cpp") << QStringLiteral("\x1b]133;A\x07$\x1b]133;B\x07%1") << false << true << true;
    QTest::newRow("ascii-art") << QStringLiteral(":cccccccccccccc;MMM.;cccccccccccccccc:") << QStringLiteral("%1") << false << false << true;
}

void TerminalLinksTest::fileLinks()
{
    QFETCH(QString, name);
    QFETCH(QString, pattern);
    QFETCH(bool, exists);
    QFETCH(bool, absolute);
    QFETCH(bool, hasDirectory);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path{directory.path() + QLatin1Char('/') + name};

    if (exists) {
        QFile file{path};
        QVERIFY(file.open(QIODevice::WriteOnly));
    }

    Session session;
    QQuickWindow window;
    TerminalView view{window.contentItem()};
    window.resize(1280, 400);
    view.setSize(QSizeF(window.size()));
    view.setSession(&session);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(QQuickTest::qWaitForPolish(&view));
    const QRectF cell{view.inputMethodQuery(Qt::ImCursorRectangle).toRectF()};

    if (hasDirectory) {
        session.feed(QByteArray("\x1b]7;") + QUrl::fromLocalFile(directory.path()).toEncoded() + QByteArray("\x1b\\"));
        QCOMPARE(session.workingDirectory(), directory.path());
    } else {
        QVERIFY(session.workingDirectory().isEmpty());
    }

    session.feed(pattern.arg(absolute ? path : name).toUtf8());
    QVERIFY(QQuickTest::qWaitForPolish(&view));
    const QUrl expected{absolute || (exists && hasDirectory) ? QUrl::fromLocalFile(path) : QUrl()};
    const auto links = view.links();
    QCOMPARE(links.size(), expected.isEmpty() ? 0 : 1);

    if (!expected.isEmpty()) {
        QCOMPARE(links.first().toMap().value(QStringLiteral("url")).toUrl(), expected);
    }

    const QPointF position{cell.topLeft() + QPointF(2.5 * cell.width(), 0.5 * cell.height())};
    QHoverEvent hover{QEvent::HoverMove, position, position, position, Qt::ControlModifier};
    QCoreApplication::sendEvent(&view, &hover);
    QCOMPARE(view.hoveredLink(), expected);
    QSignalSpy activated{&view, &TerminalView::linkActivated};
    QMouseEvent press{QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier};
    QCoreApplication::sendEvent(&view, &press);
    QMouseEvent release{QEvent::MouseButtonRelease, position, position, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier};
    QCoreApplication::sendEvent(&view, &release);
    QCOMPARE(activated.size(), expected.isEmpty() ? 0 : 1);

    if (!expected.isEmpty()) {
        QCOMPARE(activated.first().first().toUrl(), expected);
    }
}

// Quick Select keeps the displayed label and the destination of an OSC 8 link.
void TerminalLinksTest::explicitHyperlinkHints()
{
    Session session;
    QQuickWindow window;
    TerminalView view{window.contentItem()};
    window.resize(1280, 400);
    view.setSize(QSizeF(window.size()));
    view.setSession(&session);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    const QUrl destination{QStringLiteral("https://example.org/build/42")};
    session.feed("\x1b]8;;https://example.org/build/42\x07" "docs\x1b]8;;\x07");
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    const auto hints = view.quickSelectHints(false, QStringLiteral("docs"));
    QCOMPARE(hints.size(), 1);
    const auto hint = hints.first().toMap();
    QCOMPARE(hint.value(QStringLiteral("kind")).toString(), QStringLiteral("url"));
    QCOMPARE(hint.value(QStringLiteral("text")).toString(), QStringLiteral("docs"));
    QCOMPARE(hint.value(QStringLiteral("url")).toUrl(), destination);
    QVERIFY(view.selectTextHint(hint));
    QCOMPARE(view.selectedText(), QStringLiteral("docs"));
}

// Numeric hints keep standalone values distinct from IPv4 addresses and hashes.
void TerminalLinksTest::quickSelectNumericTargets()
{
    Session session;
    QQuickWindow window;
    TerminalView view{window.contentItem()};
    window.resize(1280, 400);
    view.setSize(QSizeF(window.size()));
    view.setSession(&session);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    session.feed("port=22 ratio=-1.25 scale=2e3 address=192.0.2.10 hash=deadbeef version=v1.2.3 offset=-7");
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    const auto hints = view.quickSelectHints();
    QStringList numbers;
    bool sawAddress{false};
    bool sawHash{false};
    for (const auto &entry : hints) {
        const auto hint = entry.toMap();
        const QString kind = hint.value(QStringLiteral("kind")).toString();
        const QString text = hint.value(QStringLiteral("text")).toString();
        if (kind == QLatin1String("number")) {
            numbers.append(text);
        } else if (kind == QLatin1String("ip") && text == QLatin1String("192.0.2.10")) {
            sawAddress = true;
        } else if (kind == QLatin1String("hash") && text == QLatin1String("deadbeef")) {
            sawHash = true;
        }
    }

    QCOMPARE(numbers, (QStringList{QStringLiteral("22"), QStringLiteral("-1.25"), QStringLiteral("2e3"), QStringLiteral("-7")}));
    QVERIFY(sawAddress);
    QVERIFY(sawHash);
}

// Quick Select recognizes compiler and managed-runtime file locations as editor targets.
void TerminalLinksTest::quickSelectCompilerLocationHints()
{
    Session session;
    QQuickWindow window;
    TerminalView view{window.contentItem()};
    window.resize(1280, 400);
    view.setSize(QSizeF(window.size()));
    view.setSession(&session);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    session.feed("C:/Build Output/source file.cpp(23,7): error C2143\n"
                 "src/Feature Module/test file.cpp(5): error\n"
                 "   at Demo.Run() in /tmp/My Project/Program.cs :line 41");
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    QStringList locations;
    for (const auto &entry : view.quickSelectHints()) {
        const auto hint = entry.toMap();
        if (hint.value(QStringLiteral("kind")).toString() == QLatin1String("path-line")) {
            locations.append(hint.value(QStringLiteral("text")).toString());
        }
    }

    QCOMPARE(locations, (QStringList{QStringLiteral("C:/Build Output/source file.cpp(23,7)"),
                                    QStringLiteral("src/Feature Module/test file.cpp(5)"),
                                    QStringLiteral("/tmp/My Project/Program.cs :line 41")}));
}

// A named custom target capture selects only its group; uncaptured patterns keep the full match.
void TerminalLinksTest::quickSelectNamedRegexTargets()
{
    Session session;
    QQuickWindow window;
    TerminalView view{window.contentItem()};
    window.resize(1280, 400);
    view.setSize(QSizeF(window.size()));
    view.setSession(&session);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    session.feed("record=BUG-READY owner=alice empty= fallback-name");
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    const QString patterns{QStringLiteral("record=(?<target>[A-Z]+-[A-Z]+) owner=(?<owner>[a-z]+)\nempty=(?<target>)\nfallback-[a-z]+")};
    const auto hints = view.quickSelectHints(false, patterns);
    QStringList targets;
    QVariantMap selectedTarget;
    for (const auto &entry : hints) {
        const auto hint = entry.toMap();
        if (hint.value(QStringLiteral("kind")).toString() == QLatin1String("custom")) {
            targets.append(hint.value(QStringLiteral("text")).toString());
            if (hint.value(QStringLiteral("text")).toString() == QLatin1String("BUG-READY")) {
                selectedTarget = hint;
            }
        }
    }

    QCOMPARE(targets, (QStringList{QStringLiteral("BUG-READY"), QStringLiteral("fallback-name")}));
    const QVariantMap captures{selectedTarget.value(QStringLiteral("captures")).toMap()};
    QCOMPARE(captures.value(QStringLiteral("target")).toString(), QStringLiteral("BUG-READY"));
    QCOMPARE(captures.value(QStringLiteral("owner")).toString(), QStringLiteral("alice"));
    QVERIFY(view.selectTextHint(selectedTarget));
    QCOMPARE(view.selectedText(), QStringLiteral("BUG-READY"));
}

// Custom matcher offsets count Unicode scalar values and map back to live cells.
void TerminalLinksTest::quickSelectCustomMatcherRanges()
{
    Session session;
    QQuickWindow window;
    TerminalView view{window.contentItem()};
    window.resize(1280, 400);
    view.setSize(QSizeF(window.size()));
    view.setSession(&session);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(QQuickTest::qWaitForPolish(&view));

    session.feed(QStringLiteral("emoji=😀 ticket=BUG-42 owner=alice").toUtf8());
    QVERIFY(QQuickTest::qWaitForPolish(&view));
    QString revision;
    const QString visibleText{view.quickSelectMatcherText(&revision)};
    const qsizetype utf16Start{visibleText.indexOf(QStringLiteral("BUG-42"))};
    QVERIFY(utf16Start >= 0);
    const qsizetype scalarStart{visibleText.left(utf16Start).toUcs4().size()};
    const QJsonObject match{{QStringLiteral("start"), static_cast<double>(scalarStart)},
                            {QStringLiteral("end"), static_cast<double>(scalarStart + 6)},
                            {QStringLiteral("captures"), QJsonObject{{QStringLiteral("ticket"), QStringLiteral("BUG-42")}}},
                            {QStringLiteral("metadata"), QJsonObject{{QStringLiteral("owner"), QStringLiteral("alice")},
                                                                     {QStringLiteral("rank"), 2},
                                                                     {QStringLiteral("labels"), QJsonArray{QStringLiteral("issue"), QStringLiteral("release")}},
                                                                     {QStringLiteral("details"), QJsonObject{{QStringLiteral("flags"), QJsonArray{true, 2}}}}}}};
    QJsonArray matches;
    matches.append(QJsonValue{match});
    const QByteArray response{QJsonDocument{QJsonObject{{QStringLiteral("version"), 1},
                                                        {QStringLiteral("matches"), matches}}}
                                  .toJson(QJsonDocument::Compact)};

    QVariantList hints;
    QString error;
    QVERIFY2(view.quickSelectMatcherHints(response, revision, &hints, &error), qPrintable(error));
    QCOMPARE(hints.size(), 1);
    const QVariantMap hint{hints.constFirst().toMap()};
    QCOMPARE(hint.value(QStringLiteral("text")).toString(), QStringLiteral("BUG-42"));
    QCOMPARE(hint.value(QStringLiteral("captures")).toMap().value(QStringLiteral("ticket")).toString(), QStringLiteral("BUG-42"));
    const QVariantMap metadata{hint.value(QStringLiteral("metadata")).toMap()};
    QCOMPARE(metadata.value(QStringLiteral("owner")).toString(), QStringLiteral("alice"));
    QCOMPARE(metadata.value(QStringLiteral("labels")).toStringList(), (QStringList{QStringLiteral("issue"), QStringLiteral("release")}));
    QCOMPARE(metadata.value(QStringLiteral("details")).toMap().value(QStringLiteral("flags")).toList(), (QVariantList{true, 2}));
    QVERIFY(view.selectTextHint(hint));
    QCOMPARE(view.selectedText(), QStringLiteral("BUG-42"));

    QVERIFY(!view.quickSelectMatcherHints(response, QStringLiteral("stale"), &hints, &error));
    QVERIFY(hints.isEmpty());
    QVERIFY(error.contains(QStringLiteral("changed"), Qt::CaseInsensitive));
}

int main(int argc, char **argv)
{
    QTemporaryDir configuration;

    if (!configuration.isValid()) {
        return 1;
    }

    qputenv("XDG_CONFIG_HOME", QFile::encodeName(configuration.path()));
    QGuiApplication application(argc, argv);
    KLocalizedString::setApplicationDomain("kwi");
    TerminalLinksTest test;

    return QTest::qExec(&test, argc, argv);
}

#include "terminallinkstest.moc"
