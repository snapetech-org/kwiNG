// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import org.kde.ki18n
import io.github.snapetech_org.kwing.terminal

/*!
    \qmltype Terminal
    \inqmlmodule io.github.snapetech_org.kwing.terminal
    \inherits FocusScope
    \brief A terminal view with a scrollbar and visual feedback.

    Set \l session to a \l Session to display its contents. The session must be
    started explicitly. Configure fonts, colors and input behavior through \l view.

    Terminal provides a scrollbar, an optional visual bell and a keyboard
    selection cursor. It forwards context menu, link activation and paste
    confirmation requests to the embedding application.
*/
FocusScope {
    id: root

    /*!
        \qmlproperty Session Terminal::session
        Alias for \l {TerminalView::session}{view.session}.
    */
    property alias session: terminal.session
    /*!
        \qmlproperty TerminalView Terminal::view
        \readonly
        The contained terminal view. Use it to configure appearance and input
        behavior, and to invoke terminal actions such as \l {TerminalView::copy()}{copy},
        \l {TerminalView::paste()}{paste} and \l {TerminalView::find()}{search}.
    */
    readonly property alias view: terminal

    /*!
        \qmlproperty bool Terminal::showScrollBar
        Whether to show the scrollbar beside the terminal view. The default is true.
    */
    property bool showScrollBar: true

    /*!
        \qmlproperty bool Terminal::autoHideScrollBar
        Whether to hide the scrollbar when the scrollback buffer is empty.
        The default is true.
    */
    property bool autoHideScrollBar: true

    /*!
        \qmlproperty bool Terminal::visualBell
        Whether to flash a border around the terminal view when the session
        rings the bell. Assistive technologies are told about the bell either
        way. The default is true.
    */
    property bool visualBell: true

    /*! The local profile background image, if any. */
    property url backgroundImageSource: ""
    /*! Opacity applied to the profile background image. */
    property real backgroundImageOpacity: 1
    /*! Windows Terminal compatible image scaling mode. */
    property string backgroundImageStretchMode: "uniformToFill"
    /*! Windows Terminal compatible image alignment. */
    property string backgroundImageAlignment: "center"
    /*! Show the active profile image beneath all embedded terminal panes. */
    property bool backgroundImageAcrossWindow: false
    /*! Apply the low-cost CRT scanline and soft-focus treatment. */
    property bool retroTerminalEffect: false

    // Announce only the transition from no visible graphics to graphics. The
    // accessible description reports count changes without repeating an
    // announcement while scrolling among graphic placements.
    property bool inlineGraphicsWereVisible: false

    /*!
        \qmlmethod size Terminal::sizeForGrid(int columns, int rows)
        Returns the size from \l {TerminalView::sizeForGrid()}{view.sizeForGrid()}
        for \a columns and \a rows, including the scrollbar width when shown.
    */
    function sizeForGrid(columns: int, rows: int): size {
        const viewSize = terminal.sizeForGrid(columns, rows);
        return viewSize.width < 0 ? viewSize : Qt.size(viewSize.width + scrollbar.width, viewSize.height);
    }

    /*!
        \qmlsignal Terminal::multilinePasteRequested(Session origin, string text)
        Forwards \l {TerminalView::multilinePasteRequested()}{view.multilinePasteRequested()}
        with \a origin and \a text unchanged.
    */
    signal multilinePasteRequested(Session origin, string text)
    /*! Forwards a paced multiline paste review request from the contained view. */
    signal slowMultilinePasteRequested(Session origin, string text)
    /*! Forwards a tab conversion prompt request from the contained view. */
    signal tabsToSpacesPasteRequested(Session origin, string text, bool slowPaste)
    /*! Forwards live progress for an OSC 1337 non-inline file transfer. */
    signal fileTransferProgressReceived(Session origin, int transferId, string fileName, int receivedBytes, int advertisedSize, bool active)
    /*! Forwards a validated OSC 1337 non-inline file transfer from the session. */
    signal fileTransferReceived(Session origin, int transferId, string fileName, var contents, int byteCount)
    /*! Forwards a bounded UTF-8 OSC 1337 inline document from the session. */
    signal inlineDocumentReceived(Session origin, string fileName, string sourcePath, string text, string mode, bool markdown)
    signal fileTransferProgressCancelled(Session origin)
    /*!
        \qmlsignal Terminal::contextMenuRequested(point position)
        Forwards \l {TerminalView::contextMenuRequested()}{view.contextMenuRequested()}
        with \a position in \l view coordinates.
    */
    signal contextMenuRequested(point position)
    /*!
        \qmlsignal Terminal::linkActivated(url url)
        Forwards \l {TerminalView::linkActivated()}{view.linkActivated()}
        with \a url unchanged.
    */
    signal linkActivated(url url)

    Connections {
        target: root.session

        function onFileTransferProgress(transferId, fileName, receivedBytes, advertisedSize, active): void {
            root.fileTransferProgressReceived(root.session, transferId, fileName, receivedBytes, advertisedSize, active);
        }

        function onFileTransferReceived(transferId, fileName, contents, byteCount): void {
            root.fileTransferReceived(root.session, transferId, fileName, contents, byteCount);
        }

        function onInlineDocumentReceived(fileName, sourcePath, text, mode, markdown): void {
            root.inlineDocumentReceived(root.session, fileName, sourcePath, text, mode, markdown);
        }

        function onStateChanged(): void {
            if (root.session.finished)
                root.fileTransferProgressCancelled(root.session);
        }
    }

    KI18nContext {
        id: translations
        translationDomain: "kwi-terminal"
    }

    Image {
        id: backgroundImage

        anchors.fill: parent
        source: root.backgroundImageSource
        opacity: root.backgroundImageOpacity
        asynchronous: true
        cache: true
        fillMode: root.backgroundImageStretchMode === "none" ? Image.Pad
            : root.backgroundImageStretchMode === "fill" ? Image.Stretch
            : root.backgroundImageStretchMode === "uniform" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        horizontalAlignment: root.backgroundImageAlignment.endsWith("Left") || root.backgroundImageAlignment === "left"
            ? Image.AlignLeft : root.backgroundImageAlignment.endsWith("Right") || root.backgroundImageAlignment === "right"
                ? Image.AlignRight : Image.AlignHCenter
        verticalAlignment: root.backgroundImageAlignment.startsWith("top") || root.backgroundImageAlignment === "top"
            ? Image.AlignTop : root.backgroundImageAlignment.startsWith("bottom") || root.backgroundImageAlignment === "bottom"
                ? Image.AlignBottom : Image.AlignVCenter
        Accessible.ignored: true
    }

    TerminalView {
        id: terminal

        objectName: "terminalView"
        anchors.fill: parent
        anchors.rightMargin: scrollbar.width
        backgroundImageVisible: root.backgroundImageAcrossWindow || (backgroundImage.status === Image.Ready && root.backgroundImageOpacity > 0)
        layer.enabled: root.retroTerminalEffect
        layer.effect: MultiEffect {
            blurEnabled: root.retroTerminalEffect
            blur: root.retroTerminalEffect ? 0.08 : 0
            blurMax: 1
            autoPaddingEnabled: false
        }
        focus: true
        Accessible.role: Accessible.EditableText
        Accessible.name: session ? translations.i18nc("@info:accessibility", "Terminal: %1", (session.applicationTitle || session.launchedProgramName)) : translations.i18nc("@info:accessibility", "Terminal")
        Accessible.description: [
            translations.i18nc("@info:accessibility", "Terminal output and command input."),
            terminal.inlineGraphicsDescription
        ].filter(text => text.length > 0).join(" ")

        onMultilinePasteRequested: (origin, text) => root.multilinePasteRequested(origin, text)
        onSlowMultilinePasteRequested: (origin, text) => root.slowMultilinePasteRequested(origin, text)
        onTabsToSpacesPasteRequested: (origin, text, slowPaste) => root.tabsToSpacesPasteRequested(origin, text, slowPaste)
        onLinkActivated: url => root.linkActivated(url)

        TapHandler {
            enabled: terminal.session && terminal.session.state === Session.Running && !terminal.session.readOnly

            onTapped: {
                terminal.forceActiveFocus(Qt.MouseFocusReason);
                InputMethod.show();
            }
        }
    }

    Canvas {
        objectName: "retroScanlinesOverlay"
        x: terminal.x
        y: terminal.y
        width: terminal.width
        height: terminal.height
        visible: root.retroTerminalEffect
        enabled: false
        Accessible.ignored: true

        onPaint: {
            const context = getContext("2d");
            context.clearRect(0, 0, width, height);
            context.fillStyle = "rgba(0, 0, 0, 0.12)";
            for (let y = 2; y < height; y += 4)
                context.fillRect(0, y, width, 1);
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: requestPaint()
    }

    Rectangle {
        x: terminal.x + terminal.selectionCursorRectangle.x
        y: terminal.y + terminal.selectionCursorRectangle.y
        width: terminal.selectionCursorRectangle.width
        height: terminal.selectionCursorRectangle.height
        visible: terminal.keyboardSelectionMode
        color: "transparent"
        border.color: Kirigami.Theme.highlightColor
        border.width: 2
        Accessible.ignored: true
    }

    Rectangle {
        objectName: "visualBell"
        anchors.fill: terminal
        color: "transparent"
        border.color: Kirigami.Theme.highlightColor
        border.width: 2
        visible: bellPulse.running
        Accessible.ignored: true

        Timer {
            id: bellPulse

            interval: 150
        }

        Timer {
            id: bellAnnouncement

            interval: bellPulse.interval
        }

        Connections {
            target: root.session

            function onBell(): void {
                if (!bellAnnouncement.running) {
                    terminal.Accessible.announce(translations.i18nc("@info:accessibility", "Terminal bell"), Accessible.Polite);
                }

                bellAnnouncement.restart();

                if (root.visualBell) {
                    bellPulse.restart();
                }
            }
        }

        Connections {
            target: terminal

            function onInlineGraphicsDescriptionChanged(): void {
                const visible = terminal.inlineGraphicsDescription.length > 0;
                if (visible && !root.inlineGraphicsWereVisible && terminal.activeFocus) {
                    terminal.Accessible.announce(terminal.inlineGraphicsDescription, Accessible.Polite);
                }
                root.inlineGraphicsWereVisible = visible;
            }
        }
    }

    Controls.Control {
        id: sizeHint

        objectName: "sizeHintTooltip"
        anchors.centerIn: terminal

        property string text: ""

        Connections {
            target: root.session

            function onGridSizeChanged(): void {
                sizeHint.text = translations.i18nc("@info:tooltip", "Size: %1 × %2", session.gridSize.width, session.gridSize.height);
                sizeHintClearTimer.restart();
            }
        }

        Timer {
            id: sizeHintClearTimer
            interval: Kirigami.Units.humanMoment / 2

            onTriggered: {
                sizeHint.text = "";
            }
        }

        opacity: text.length === 0 ? 0 : 1
        Behavior on opacity {
            NumberAnimation {
                duration: Kirigami.Units.shortDuration
                easing.type: Easing.InOutQuad
            }
        }
        visible: opacity > 0

        padding: Kirigami.Units.smallSpacing + background.border.width

        background: Rectangle {
            color: Kirigami.Theme.backgroundColor
            radius: Kirigami.Units.cornerRadius
            border.width: 1
            border.color: Kirigami.ColorUtils.linearInterpolation(
                Kirigami.Theme.backgroundColor,
                Kirigami.Theme.textColor,
                Kirigami.Theme.frameContrast
            )
        }

        contentItem: Controls.Label {
            text: sizeHint.text
            maximumLineCount: 1
            elide: Text.ElideMiddle
        }
    }

    Rectangle {
        anchors.fill: scrollbar
        visible: root.showScrollBar && (!root.autoHideScrollBar || terminal.scrollPosition > 0)
        color: scrollbar.Kirigami.Theme.backgroundColor
        Accessible.ignored: true
    }

    Controls.ScrollBar {
        id: scrollbar

        objectName: "terminalScrollBar"
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: root.showScrollBar && (!root.autoHideScrollBar || terminal.scrollPosition > 0) ? implicitWidth : 0
        orientation: Qt.Vertical

        Kirigami.Theme.inherit: false
        Kirigami.Theme.backgroundColor: Qt.alpha(terminal.colorScheme === "system" ? root.Kirigami.Theme.backgroundColor : terminal.backgroundColor, terminal.backgroundOpacity)
        Kirigami.Theme.textColor: terminal.colorScheme === "system" ? root.Kirigami.Theme.textColor : terminal.foregroundColor

        // HACK: The desktop style hides size == 1 even with AlwaysOn. One representable
        // step below 1 still rounds to zero scroll range. Remove when the style honors AlwaysOn.
        size: Math.min(terminal.scrollSize, 1 - Number.EPSILON / 2)
        stepSize: terminal.scrollStepSize
        policy: root.showScrollBar ? Controls.ScrollBar.AlwaysOn : Controls.ScrollBar.AlwaysOff
        interactive: true

        Accessible.ignored: terminal.scrollSize === 1

        // Desktop styles also move the bar through arrow/page buttons and
        // middle clicks, without setting ScrollBar.pressed.
        onPositionChanged: terminal.scrollTo(position)

        onPressedChanged: {
            if (!pressed) {
                terminal.scrollTo(position);
            }
        }

        Connections {
            target: terminal

            function onScrollChanged(): void {
                if (!scrollbar.pressed) {
                    scrollbar.position = terminal.scrollPosition;
                }
            }
        }

        WheelHandler {
            target: null
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad

            onWheel: event => terminal.scrollHistory(event.pixelDelta, event.angleDelta, event.modifiers)
        }
    }
}
