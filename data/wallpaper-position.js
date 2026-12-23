// SPDX-FileCopyrightText: 2026 Jason A. Donenfeld <Jason@zx2c4.com>
// SPDX-License-Identifier: GPL-2.0-or-later

const tracked = new Map();
const watchedOutputs = new WeakSet();
let layout;

function sendViewport(window, includeLayout) {
    const view = tracked.get(window);
    const {x, y} = window.clientGeometry;
    if (!includeLayout && view.x === x && view.y === y)
        return;

    view.x = x;
    view.y = y;
    const viewport = includeLayout ? {x, y, screens: layout.screens, activity: layout.activity} : {x, y};
    callDBus("io.github.snapetech_org.kwing", view.path, "io.github.snapetech_org.kwing.Wallpaper", "SetViewport", JSON.stringify(viewport));
}

function watchWindow(window) {
    if (window.resourceClass !== "io.github.snapetech_org.kwing")
        return;

    const moved = () => sendViewport(window, false);
    function tagChanged() {
        if (tracked.delete(window))
            window.clientGeometryChanged.disconnect(moved);
        const path = window.tag;
        if (/^\/org\/kde\/kwi\/wallpaper\/w[0-9a-f]{32}$/.test(path)) {
            tracked.set(window, {path});
            window.clientGeometryChanged.connect(moved);
            sendViewport(window, true);
        }
    }

    window.tagChanged.connect(tagChanged);
    tagChanged();
}

function updateLayout() {
    layout = {
        activity: workspace.currentActivity,
        screens: workspace.screenOrder.map(output => ({
            name: output.name, devicePixelRatio: output.devicePixelRatio,
            x: output.geometry.x, y: output.geometry.y,
            width: output.geometry.width, height: output.geometry.height
        }))
    };
    for (const window of tracked.keys())
        sendViewport(window, true);
}

function watchOutputs() {
    for (const output of workspace.screens) {
        if (!watchedOutputs.has(output)) {
            output.geometryChanged.connect(updateLayout);
            output.scaleChanged.connect(updateLayout);
            watchedOutputs.add(output);
        }
    }
    updateLayout();
}

workspace.windowAdded.connect(watchWindow);
workspace.windowRemoved.connect(window => tracked.delete(window));
workspace.screenOrderChanged.connect(updateLayout);
workspace.screensChanged.connect(watchOutputs);
workspace.currentActivityChanged.connect(updateLayout);
watchOutputs();
workspace.windowList().forEach(watchWindow);
