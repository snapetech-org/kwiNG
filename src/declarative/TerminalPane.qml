// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import org.kde.ki18n
import io.github.snapetech_org.kwing
import io.github.snapetech_org.kwing.terminal as TerminalComponents

TerminalComponents.Terminal {
    id: root

    property TerminalSession applicationSession: null
    bellSource: () => root.applicationSession?.bellLocation() ?? ""
    property bool activePane: false
    readonly property AppSettings settings: applicationSession ? applicationSession.settings : null
    readonly property alias terminal: root.view
    function profileSetting(name, fallback) {
        const overrides = applicationSession?.outputWatchProfileSettings ?? ({})
        if (overrides[name] !== undefined)
            return overrides[name]
        const preset = applicationSession?.presetProfileSettings ?? ({})
        return preset[name] === undefined ? fallback : preset[name]
    }

    session: applicationSession
    showScrollBar: root.profileSetting("show-scrollbar", settings ? settings.showScrollBar : true)
    autoHideScrollBar: root.profileSetting("auto-hide-scrollbar", settings ? settings.autoHideScrollBar : true)
    visualBell: root.profileSetting("visual-bell", settings ? settings.visualBell : true)
    // A bell that rang while this window was inactive is still pending on
    // return. Observe input without consuming it or treating shortcuts such
    // as Ctrl+Shift+O (Search Tabs) as an acknowledgement.
    view.Keys.enabled: applicationSession?.bellPending ?? false
    view.Keys.onPressed: event => {
        event.accepted = false;
        if (![Qt.Key_Control, Qt.Key_Shift, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr].includes(event.key))
            root.applicationSession.attention = false;
    }
    TapHandler {
        parent: root.view
        enabled: root.applicationSession?.bellPending ?? false
        onPressedChanged: {
            if (pressed)
                root.applicationSession.attention = false;
        }
    }

    view.Accessible.name: applicationSession ? KI18n.i18nc("@info:accessibility", "Terminal: %1", applicationSession.title) : KI18n.i18nc("@info:accessibility", "Terminal")
    view.Accessible.description: [
        root.selecting ? root.selectionHint : "",
        applicationSession ? (activePane ? KI18n.i18nc("@info:accessibility", "Active pane") : KI18n.i18nc("@info:accessibility", "Inactive pane")) : "",
        applicationSession?.privilegeLabel ?? "",
        applicationSession && applicationSession.readOnly ? KI18n.i18nc("@info:accessibility", "Read-only terminal") : "",
        applicationSession && applicationSession.privatePane ? KI18n.i18nc("@info:accessibility", "Private pane. Excluded from cross-pane tools, automatic capture, and saved layouts.") : "",
        applicationSession?.inputBuffering ? KI18n.i18nc("@info:accessibility", "Input buffering is active. %1 bytes are held and not yet sent.", applicationSession.bufferedInputBytes) : "",
        applicationSession?.outputWatchIdleInhibitActive ? KI18n.i18nc("@info:accessibility", "Desktop idle actions are inhibited while this foreground job runs.") : "",
        applicationSession && applicationSession.backgroundTransparencySuppressed ? KI18n.i18nc("@info:accessibility", "Terminal background transparency is temporarily off.") : "",
        !applicationSession ? KI18n.i18nc("@info:accessibility", "Terminal output and command input.") : "",
        view.inlineGraphicsDescription
    ].filter(text => text.length > 0).join(" ")
    view.fontFamily: applicationSession?.presetFontFamily.length ? applicationSession.presetFontFamily
        : settings && !settings.useSystemFont ? settings.fontFamily : ""
    view.fontPointSize: applicationSession?.presetFontPointSize > 0 ? applicationSession.presetFontPointSize
        : settings && !settings.followsSystemFontSize ? settings.fontPointSize : 0
    view.fontFeatures: settings ? settings.terminalFont.features : ({})
    view.colorScheme: settings ? settings.resolveColorScheme(applicationSession?.presetLightColorScheme ?? "",
        applicationSession?.presetDarkColorScheme ?? "",
        applicationSession?.presetColorScheme.length ? applicationSession.presetColorScheme : settings.activeColorScheme) : "system"
    view.boldFontEnabled: root.profileSetting("bold-font", !settings || settings.boldTextStyle !== AppSettings.BrightColors)
    view.boldIsBright: root.profileSetting("bold-bright-colors", settings ? settings.boldTextStyle !== AppSettings.BoldFont : false)
    view.backgroundOpacity: applicationSession?.backgroundTransparencySuppressed ? 1
        : applicationSession?.presetBackgroundOpacity >= 0 ? applicationSession.presetBackgroundOpacity
        : settings ? settings.backgroundOpacity : 1
    view.padding: settings ? settings.padding : 1
    view.cursorStyle: applicationSession?.presetCursorStyle.length ? applicationSession.presetCursorStyle
        : settings ? settings.cursorStyle : "block"
    view.cursorBlinking: root.profileSetting("cursor-blink", applicationSession?.presetCursorBlinking >= 0
        ? applicationSession.presetCursorBlinking === 1 : settings ? settings.cursorBlinking : false)
    view.confirmMultilinePaste: !!applicationSession?.privilegeBoundary
        || root.profileSetting("confirm-multiline-paste", settings ? settings.confirmMultilinePaste : true)
    view.confirmControlCodePaste: !!applicationSession?.privilegeBoundary
        || root.profileSetting("confirm-control-code-paste", true)
    view.confirmLargePaste: !!applicationSession?.privilegeBoundary
        || root.profileSetting("confirm-large-paste", false)
    view.copyOnSelect: root.profileSetting("copy-on-select", settings ? settings.copyOnSelect : false)
    view.shortcutMode: settings ? settings.shortcutMode : 0
    view.requireCtrlForLinks: root.profileSetting("require-ctrl-for-links", settings ? settings.requireCtrlForLinks : true)

    Rectangle {
        objectName: "inactivePaneDimOverlay"
        parent: root.view
        anchors.fill: parent
        z: 100
        visible: !root.activePane && root.settings && root.settings.inactivePaneDim > 0
        color: root.view.backgroundColor
        opacity: root.settings ? root.settings.inactivePaneDim / 100 : 0
        enabled: false
        Accessible.ignored: true
    }

    Rectangle {
        id: inputBufferBadge
        objectName: "inputBufferBadge"
        visible: root.applicationSession?.inputBuffering ?? false
        z: 10
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 8
        radius: 4
        color: "#9a3412"
        implicitWidth: inputBufferBadgeText.implicitWidth + 16
        implicitHeight: inputBufferBadgeText.implicitHeight + 8
        Accessible.role: Accessible.AlertMessage
        Accessible.name: KI18n.i18nc("@info:accessibility", "Buffered terminal input")
        Accessible.description: KI18n.i18nc("@info:accessibility", "%1 bytes held in memory", root.applicationSession?.bufferedInputBytes ?? 0)

        Text {
            id: inputBufferBadgeText
            anchors.centerIn: parent
            color: "white"
            text: KI18n.i18nc("@info", "Input buffered · %1 B", root.applicationSession?.bufferedInputBytes ?? 0)
            font.bold: true
        }
    }
}
