# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: CC0-1.0
Name:           kwing
Version:        0.3.81
Release:        1%{?dist}
Summary:        Kwi terminal fork with sidebar tabs and Chocula
License:        GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
URL:            https://github.com/snapetech-org/kwiNG
Source0:        %{url}/archive/refs/tags/v%{version}.tar.gz#/kwiNG-%{version}.tar.gz
BuildRequires:  cmake >= 3.28
BuildRequires:  gcc-c++
BuildRequires:  extra-cmake-modules
BuildRequires:  ncurses
BuildRequires:  gettext
BuildRequires:  openssl-devel
BuildRequires:  yaml-cpp-devel
BuildRequires:  qt6qml(org.kde.desktop)
BuildRequires:  qt6qml(org.kde.kitemmodels)
BuildRequires:  qt6qml(Qt.labs.platform)
BuildRequires:  qt6qml(QtQuick.Dialogs)
BuildRequires:  cmake(Qt6GuiPrivate)
BuildRequires:  cmake(Qt6ShaderTools)
BuildRequires:  cmake(Qt6Svg)
BuildRequires:  cmake(Qt6Quick) >= 6.11
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  kf6-qqc2-desktop-style
BuildRequires:  cmake(KF6Config) >= 6.29
BuildRequires:  cmake(KF6ColorScheme)
BuildRequires:  cmake(KF6CoreAddons)
BuildRequires:  cmake(KF6DBusAddons)
BuildRequires:  cmake(KF6GlobalAccel)
BuildRequires:  cmake(KF6GuiAddons)
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6KIO)
BuildRequires:  cmake(KF6Kirigami)
BuildRequires:  cmake(KF6KirigamiAddons)
BuildRequires:  cmake(KF6KirigamiAppComponents)
BuildRequires:  cmake(KF6Notifications)
BuildRequires:  cmake(KF6Pty)
BuildRequires:  cmake(KF6WindowSystem)
BuildRequires:  cmake(ghostty-vt) >= 1.1.0
BuildRequires:  pkgconfig(x11)
Suggests:       qt6-qtpdf
Requires:       hicolor-icon-theme
Requires:       libghostty-vt%{?_isa} >= 1.1.0
Requires:       qt6qml(org.kde.coreaddons)
Requires:       qt6qml(org.kde.desktop)
Requires:       qt6qml(org.kde.ki18n)
Requires:       qt6qml(org.kde.kirigami.actioncollection)
Requires:       qt6qml(org.kde.kirigamiaddons.settings)
Requires:       qt6qml(org.kde.kitemmodels)
Requires:       qt6qml(org.kde.notification)
Requires:       qt6qml(Qt.labs.platform)
Requires:       qt6qml(QtQuick.Dialogs)
Recommends:     openssh-clients
Recommends:     kio-extras
Recommends:     libsecret
Conflicts:      kwi

%description
kwiNG is SnapeTech's fork of KDE Kwi. It adds horizontal sidebar tabs,
a classic menu bar, and the Chocula theme.

%prep
%autosetup -n kwiNG-%{version}

%build
%cmake -DBUILD_KPART=OFF -DBUILD_TESTING=OFF
%cmake_build

%install
%cmake_install
%find_lang kwi
%find_lang kwi-terminal
cat kwi-terminal.lang >> kwi.lang

%files -f kwi.lang
%license LICENSES
%doc README.md docs/changes.md
%{_bindir}/kwing
%{_libdir}/libkwi-terminal.so*
%{_libdir}/qt6/qml/io/github/snapetech_org/kwing
%{_datadir}/applications/io.github.snapetech_org.kwing.desktop
%{_datadir}/metainfo/io.github.snapetech_org.kwing.metainfo.xml
%{_datadir}/icons/hicolor/*/apps/io.github.snapetech_org.kwing.*
%{_datadir}/color-schemes/Chocula.colors
%{_datadir}/knotifications6/kwi.notifyrc
%{_datadir}/config.kcfg/kwi.kcfg
%{_datadir}/kwi
%{_datadir}/terminfo/*/*
