// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

#include "TerminalColors.h"

#include <QByteArray>
#include <QColor>
#include <QFile>
#include <QIODevice>
#include <QObject>
#include <QPalette>
#include <QString>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

class TerminalColorsTest : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

private Q_SLOTS:
    void loadsKonsoleColors();
    void loadsCursorAndSelectionColors();
    void loadsExtendedAnsiColors();
};

// Color schemes load correctly without a GUI application.
void TerminalColorsTest::loadsKonsoleColors()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path{directory.filePath(QStringLiteral("test.colorscheme"))};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray contents{"[Foreground]\nColor=17,34,51\n[Background]\nColor=0,0,0\n[Color1]\nColor=201,34,56\n"};
    QCOMPARE(file.write(contents), contents.size());
    file.close();

    const auto palette = Kwi::loadTerminalPaletteFile(path, QPalette{});
    QVERIFY(palette);
    QCOMPARE(palette->colors.foreground, QColor(17, 34, 51));
    QCOMPARE(palette->colors.background, QColor(0, 0, 0));
    QCOMPARE(palette->colors.ansi.at(1), qRgb(201, 34, 56));
}

// Cursor colors are optional and unset when the scheme has no cursor groups.
void TerminalColorsTest::loadsCursorAndSelectionColors()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto load = [&directory](const QString &name, const QByteArray &contents) {
        const QString path{directory.filePath(name)};
        QFile file{path};
        const bool written = file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
        file.close();
        return written ? Kwi::loadTerminalPaletteFile(path, QPalette{}) : std::nullopt;
    };
    const QByteArray base{"[Foreground]\nColor=17,34,51\n[Background]\nColor=0,0,0\n"};

    const auto withCursorAndSelection =
        load(QStringLiteral("cursor.colorscheme"),
             base + "[Cursor]\nColor=255,136,0\n[CursorText]\nColor=0,17,34\n[SelectionForeground]\nColor=28,27,25\n[SelectionBackground]\nColor=252,232,195");
    QVERIFY(withCursorAndSelection);
    QCOMPARE(withCursorAndSelection->colors.cursor, QColor(255, 136, 0));
    QCOMPARE(withCursorAndSelection->colors.cursorText, QColor(0, 17, 34));
    QCOMPARE(withCursorAndSelection->colors.selectionForeground, QColor(28, 27, 25));
    QCOMPARE(withCursorAndSelection->colors.selectionBackground, QColor(252, 232, 195));

    const auto withoutCursorAndSelection = load(QStringLiteral("plain.colorscheme"), base);
    QVERIFY(withoutCursorAndSelection);
    QVERIFY(!withoutCursorAndSelection->colors.cursor.isValid());
    QVERIFY(!withoutCursorAndSelection->colors.cursorText.isValid());

    const auto blankPalette = QPalette{};
    QCOMPARE(withoutCursorAndSelection->colors.selectionForeground, blankPalette.color(QPalette::Active, QPalette::HighlightedText));
    QCOMPARE(withoutCursorAndSelection->colors.selectionBackground, blankPalette.color(QPalette::Active, QPalette::Highlight));
}

void TerminalColorsTest::loadsExtendedAnsiColors()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path{directory.filePath(QStringLiteral("extended.colorscheme"))};
    QFile file{path};
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray contents{"[Foreground]\nColor=255,255,255\n[Background]\nColor=0,0,0\n[ExtendedColors]\nColor255=18,52,86\n"};
    QCOMPARE(file.write(contents), contents.size());
    file.close();

    const auto palette = Kwi::loadTerminalPaletteFile(path, QPalette{});
    QVERIFY(palette);
    QCOMPARE(palette->colors.ansi.size(), 256);
    QCOMPARE(palette->colors.ansi.at(16), qRgb(0, 0, 0));
    QCOMPARE(palette->colors.ansi.at(231), qRgb(255, 255, 255));
    QCOMPARE(palette->colors.ansi.at(255), qRgb(18, 52, 86));
}

QTEST_GUILESS_MAIN(TerminalColorsTest)

#include "terminalcolorstest.moc"
