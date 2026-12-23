// SPDX-FileCopyrightText: 2026 Jason A. Donenfeld <Jason@zx2c4.com>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import org.kde.plasma.wallpapers.image as Wallpaper

Item {
    id: root

    required property var wallpaper
    required property real outputScale
    readonly property int mode: wallpaper.fillMode ?? Image.PreserveAspectCrop
    readonly property var snapshot: (schedule.item as Wallpaper.DayNightWallpaper)?.snapshot
    readonly property bool ready: baseImage.ready && (!topImage.active || topImage.ready)

    Wallpaper.MediaProxy {
        id: media
        source: root.wallpaper.source ?? ""
        targetSize: Qt.size(root.width * root.outputScale, root.height * root.outputScale)
    }

    Loader {
        id: schedule
        active: media.backgroundType === Wallpaper.BackgroundType.DayNight
        sourceComponent: Wallpaper.DayNightWallpaper {
            initialState: root.wallpaper.scheduleState ?? ""
            source: media.source
        }
    }

    component WallpaperImage: Loader {
        id: view

        required property url image
        readonly property bool localFile: image.toString().startsWith("file:")
        readonly property bool ready: localFile ? (item as Image)?.status === Image.Ready
                                                : (item as Wallpaper.TransientImage)?.status === Wallpaper.TransientImage.Ready

        anchors.centerIn: parent
        scale: localFile && root.mode === Image.Pad ? 1 / root.outputScale : 1
        width: root.width / scale
        height: root.height / scale
        active: !!image.toString() && width > 0 && height > 0
        sourceComponent: localFile ? cachedImage : packageImage

        Component {
            id: cachedImage

            Image {
                // MediaProxy adds a timestamp to package URLs. Share the decoded file across windows.
                source: media.providerType === Wallpaper.Provider.Package ? view.image.toString().split("?")[0] : view.image
                sourceSize: root.mode === Image.Pad ? Qt.size(-1, -1) : media.targetSize
                fillMode: root.mode
                asynchronous: true
                autoTransform: true
                retainWhileLoading: true
            }
        }

        Component {
            id: packageImage

            Wallpaper.TransientImage {
                source: view.image
                fillMode: root.mode
            }
        }
    }

    Loader {
        anchors.fill: parent
        active: baseImage.ready && root.wallpaper.blur && (root.mode === Image.PreserveAspectFit || root.mode === Image.Pad)
        sourceComponent: MultiEffect {
            source: ShaderEffectSource {
                sourceItem: baseImage
                textureSize: media.targetSize
                sourceRect: {
                    const image = baseImage.item as Item;
                    const xScale = baseImage.width / image.implicitWidth;
                    const yScale = baseImage.height / image.implicitHeight;
                    const crop = (root.mode === Image.Pad ? 1 : Math.min(xScale, yScale)) / Math.max(xScale, yScale);
                    return Qt.rect(baseImage.width * (1 - crop) / 2, baseImage.height * (1 - crop) / 2,
                                   baseImage.width * crop, baseImage.height * crop);
                }
            }
            blurEnabled: true
            blur: 1
            blurMax: 32
            autoPaddingEnabled: false
        }
    }

    WallpaperImage {
        id: baseImage

        image: schedule.active ? (root.snapshot?.bottom ?? "") : media.modelImage
    }

    WallpaperImage {
        id: topImage

        image: root.snapshot?.top ?? ""
        opacity: root.snapshot?.blendFactor ?? 0
    }
}
