// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import org.kde.ki18n
import io.github.snapetech_org.kwing
import io.github.snapetech_org.kwing.terminal as TerminalComponents

TerminalComponents.Terminal {
    id: root

    property TerminalSession applicationSession: null
    property bool activePane: false
    property url desktopWallpaperSource: ""
    property bool profileBackgroundImageAcrossWindow: false
    readonly property AppSettings settings: applicationSession ? applicationSession.settings : null
    readonly property alias terminal: root.view
    retroTerminalEffect: {
        if (!applicationSession)
            return false;
        if (applicationSession.retroTerminalEffectOverride >= 0)
            return applicationSession.retroTerminalEffectOverride === 1;
        const focused = applicationSession.presetRetroTerminalEffect;
        const unfocused = applicationSession.presetUnfocusedRetroTerminalEffect;
        return !activePane && unfocused >= 0 ? unfocused === 1 : focused === 1;
    }
    backgroundImageAcrossWindow: profileBackgroundImageAcrossWindow

    session: applicationSession
    view.outputWatchHighlightRules: applicationSession ? applicationSession.outputWatchHighlightRules : []
    showScrollBar: applicationSession?.presetScrollbarState.length
        ? applicationSession.presetScrollbarState !== "hidden" : settings ? settings.showScrollBar : true
    autoHideScrollBar: applicationSession?.presetScrollbarState === "always" ? false
        : applicationSession?.presetScrollbarState === "hidden" ? true : settings ? settings.autoHideScrollBar : true
    backgroundImageSource: applicationSession && !profileBackgroundImageAcrossWindow && !applicationSession.backgroundTransparencySuppressed
        ? (!activePane && applicationSession.presetUnfocusedBackgroundImageOverride
            ? (applicationSession.presetUnfocusedBackgroundImageUsesDesktopWallpaper
                ? desktopWallpaperSource : applicationSession.presetUnfocusedBackgroundImageSource)
            : (applicationSession.presetBackgroundImageUsesDesktopWallpaper
                ? desktopWallpaperSource : applicationSession.presetBackgroundImageSource)) : ""
    backgroundImageOpacity: applicationSession && !activePane && applicationSession.presetUnfocusedBackgroundImageOverride
        ? applicationSession.presetUnfocusedBackgroundImageOpacity : applicationSession ? applicationSession.presetBackgroundImageOpacity : 1
    backgroundImageStretchMode: applicationSession && !activePane && applicationSession.presetUnfocusedBackgroundImageOverride
        ? applicationSession.presetUnfocusedBackgroundImageStretchMode : applicationSession ? applicationSession.presetBackgroundImageStretchMode : "uniformToFill"
    backgroundImageAlignment: applicationSession && !activePane && applicationSession.presetUnfocusedBackgroundImageOverride
        ? applicationSession.presetUnfocusedBackgroundImageAlignment : applicationSession ? applicationSession.presetBackgroundImageAlignment : "center"
    visualBell: settings ? settings.visualBell : true
    view.Accessible.name: applicationSession ? KI18n.i18nc("@info:accessibility", "Terminal: %1", applicationSession.title) : KI18n.i18nc("@info:accessibility", "Terminal")
    view.Accessible.description: [
        applicationSession ? (activePane ? KI18n.i18nc("@info:accessibility", "Active pane") : KI18n.i18nc("@info:accessibility", "Inactive pane")) : "",
        applicationSession && applicationSession.readOnly ? KI18n.i18nc("@info:accessibility", "Read-only terminal") : "",
        applicationSession && applicationSession.privatePane ? KI18n.i18nc("@info:accessibility", "Private pane. Excluded from cross-pane tools, automatic capture, and saved layouts.") : "",
        applicationSession && applicationSession.backgroundTransparencySuppressed ? KI18n.i18nc("@info:accessibility", "Terminal background transparency is temporarily off.") : "",
        !applicationSession ? KI18n.i18nc("@info:accessibility", "Terminal output and command input.") : "",
        view.inlineGraphicsDescription
    ].filter(text => text.length > 0).join(" ")
    view.fontFamily: applicationSession?.presetFontFamily.length ? applicationSession.presetFontFamily
        : settings && !settings.useSystemFont ? settings.fontFamily : ""
    view.fontPointSize: applicationSession?.presetFontPointSize > 0 ? applicationSession.presetFontPointSize
        : settings && !settings.useSystemFont ? settings.fontPointSize : 0
    view.fontFeatures: {
        const features = settings ? settings.terminalFont.features : ({});
        return Object.assign({}, features, applicationSession ? applicationSession.presetFontFeatures : ({}));
    }
    view.fontWeight: applicationSession ? applicationSession.presetFontWeight : 0
    view.fontAxes: applicationSession ? applicationSession.presetFontAxes : ({})
    view.colorScheme: {
        if (!settings) return "system";
        const focused = settings.resolveColorScheme(applicationSession?.presetLightColorScheme ?? "",
            applicationSession?.presetDarkColorScheme ?? "",
            applicationSession?.presetColorScheme.length ? applicationSession.presetColorScheme : settings.activeColorScheme);
        return activePane ? focused : settings.resolveColorScheme(applicationSession?.presetUnfocusedLightColorScheme ?? "",
            applicationSession?.presetUnfocusedDarkColorScheme ?? "",
            applicationSession?.presetUnfocusedColorScheme.length ? applicationSession.presetUnfocusedColorScheme : focused);
    }
    view.boldFontEnabled: {
        const style = applicationSession?.presetIntenseTextStyle ?? "";
        if (style.length > 0) return style === "bold" || style === "all";
        return !settings || settings.boldTextStyle !== AppSettings.BrightColors;
    }
    view.boldIsBright: {
        const style = applicationSession?.presetIntenseTextStyle ?? "";
        if (style.length > 0) return style === "bright" || style === "all";
        return settings ? settings.boldTextStyle !== AppSettings.BoldFont : false;
    }
    view.backgroundOpacity: {
        if (applicationSession?.backgroundTransparencySuppressed) return 1;
        const focusedOpacity = applicationSession?.presetBackgroundOpacity >= 0 ? applicationSession.presetBackgroundOpacity
            : settings ? settings.backgroundOpacity : 1;
        return !activePane && applicationSession?.presetUnfocusedBackgroundOpacity >= 0
            ? applicationSession.presetUnfocusedBackgroundOpacity : focusedOpacity;
    }
    view.padding: settings ? settings.padding : 1
    view.paddingMargins: {
        const padding = applicationSession ? applicationSession.presetPadding : "";
        return padding.length ? padding.split(",").map(value => Number(value.trim())) : [];
    }
    view.cursorStyle: {
        const focused = applicationSession?.presetCursorShape.length
            ? applicationSession.presetCursorShape : settings ? settings.cursorStyle : "block";
        const unfocused = !activePane || !view.activeFocus;
        return unfocused && applicationSession?.presetUnfocusedCursorShape.length
            ? applicationSession.presetUnfocusedCursorShape : focused;
    }
    view.cursorHeight: (!activePane || !view.activeFocus) && applicationSession?.presetUnfocusedCursorHeight > 0
        ? applicationSession.presetUnfocusedCursorHeight
        : applicationSession?.presetCursorHeight > 0 ? applicationSession.presetCursorHeight : 25
    view.cursorShapeOverrideWhenUnfocused: applicationSession
        && (applicationSession.presetUnfocusedCursorShape.length > 0 || applicationSession.presetUnfocusedCursorHeight > 0)
    view.cursorBlinking: settings ? settings.cursorBlinking : false
    view.confirmMultilinePaste: settings ? settings.confirmMultilinePaste : true
    view.promptConvertTabsToSpaces: settings ? settings.promptConvertTabsToSpaces : false
    view.copyOnSelect: settings ? settings.copyOnSelect : false
    view.requireCtrlForLinks: settings ? settings.requireCtrlForLinks : true
}
