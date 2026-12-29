// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls

Controls.Menu {
    id: menu

    // Keep menus on the same window as the terminal. A native modal popup
    // can block its owner and disable the actions we just offered.
    popupType: Controls.Popup.Item
    modal: false
    dim: false
    margins: 4
    readonly property ListView menuList: contentItem as ListView

    onOpened: {
        if (!menuList) return;
        menuList.Accessible.role = Accessible.PopupMenu;
        menuList.Accessible.name = title;
        menuList.cacheBuffer = Math.ceil(menuList.contentHeight);
        menuList.positionViewAtBeginning();
    }

    // Follow keyboard selection, without undoing a wheel scroll when an
    // item passes under the pointer. The active style supplies the list.
    Binding {
        target: menu.menuList
        property: "highlightFollowsCurrentItem"
        value: false
        when: menu.menuList !== null
    }
    Binding {
        target: menu.menuList
        property: "keyNavigationEnabled"
        value: false
        when: menu.menuList !== null
    }
    onCurrentIndexChanged: {
        const item = itemAt(currentIndex) as Controls.MenuItem;
        if (item && (item.focusReason === Qt.TabFocusReason || item.focusReason === Qt.BacktabFocusReason))
            menuList?.positionViewAtIndex(currentIndex, ListView.Contain);
    }
}
