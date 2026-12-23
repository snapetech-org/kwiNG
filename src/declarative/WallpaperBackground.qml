// SPDX-FileCopyrightText: 2026 Jason A. Donenfeld <Jason@zx2c4.com>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import io.github.snapetech_org.kwing

DesktopWallpaper {
    id: root

    objectName: "desktopWallpaper"

    required property color fallbackColor
    required property bool blur
    readonly property bool available: positioned && catalog.available
    readonly property bool ready: {
        if (!available)
            return false;
        let found = false;
        for (let i = 0; i < outputs.count; ++i) {
            const output = outputs.itemAt(i) as WallpaperOutput;
            if (output?.intersectsViewport(0)) {
                if (!output.ready)
                    return false;
                found = true;
            }
        }
        return found;
    }

    clip: true
    Accessible.ignored: true

    Rectangle {
        anchors.fill: parent
        color: Qt.rgba(root.fallbackColor.r, root.fallbackColor.g, root.fallbackColor.b, 1)
    }

    Item {
        id: desktop

        x: -root.origin.x
        y: -root.origin.y

        Repeater {
            id: outputs

            model: root.catalog?.screens.length ?? 0

            delegate: WallpaperOutput {}

            component WallpaperOutput: Rectangle {
                id: output

                required property int index
                readonly property var screenInfo: root.catalog.screens[index]
                readonly property var wallpaper: root.catalog.wallpapers[screenInfo.name]
                readonly property var plasmaImage: imageLoader.item
                readonly property bool ready: {
                    if (!wallpaper || wallpaper.image === undefined)
                        return false;
                    if (!wallpaper.image)
                        return true;
                    if (imageLoader.status === Loader.Error)
                        return fallback.status === Image.Ready;
                    return plasmaImage?.ready ?? false;
                }

                function intersectsViewport(margin: real): bool {
                    return x < root.origin.x + root.width + margin && x + width > root.origin.x - margin
                        && y < root.origin.y + root.height + margin && y + height > root.origin.y - margin;
                }

                x: screenInfo.x
                y: screenInfo.y
                width: screenInfo.width
                height: screenInfo.height
                clip: true
                color: wallpaper?.color ?? root.fallbackColor
                visible: root.positioned && intersectsViewport(0)
                layer.enabled: visible && root.blur && !!wallpaper?.image
                layer.effect: MultiEffect {
                    blurEnabled: true
                    blur: 1
                    blurMax: 32
                    autoPaddingEnabled: false
                }

                Loader {
                    id: imageLoader

                    anchors.fill: parent
                    // Warm the next output as the window approaches its edge.
                    active: !!output.wallpaper?.image && output.intersectsViewport(Math.max(root.width, root.height))
                    Component.onCompleted: setSource("PlasmaWallpaperImage.qml", {
                        wallpaper: Qt.binding(() => output.wallpaper ?? {}),
                        outputScale: Qt.binding(() => output.screenInfo.devicePixelRatio)
                    })
                }

                Image {
                    id: fallback

                    anchors.fill: parent
                    source: imageLoader.active && imageLoader.status === Loader.Error ? (output.wallpaper?.source ?? "") : ""
                    fillMode: output.wallpaper?.fillMode ?? Image.PreserveAspectCrop
                    asynchronous: true
                    autoTransform: true
                }
            }
        }
    }
}
