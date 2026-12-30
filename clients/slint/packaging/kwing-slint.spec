# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
Name:           kwing-slint
Version:        %{_kwing_version}
Release:        1%{?dist}
Summary:        Cross-platform terminal client
License:        GPL-3.0-only
URL:            https://github.com/snapetech-org/kwiNG
Source0:        kwing-slint
Source1:        kwing-slint.desktop
Source2:        kwing-slint.png
Source3:        GPL-3.0-only.txt
Source4:        README
Requires:       fontconfig

%description
Native terminal sessions, pinned SSH connections, searchable scrollback and
portable workspaces in a Slint desktop client.

%install
install -Dpm0755 %{SOURCE0} %{buildroot}%{_bindir}/kwing-slint
install -Dpm0644 %{SOURCE1} %{buildroot}%{_datadir}/applications/io.github.snapetech_org.kwing.desktop
install -Dpm0644 %{SOURCE2} %{buildroot}%{_datadir}/icons/hicolor/48x48/apps/io.github.snapetech_org.kwing.png
install -Dpm0644 %{SOURCE3} %{buildroot}%{_datadir}/licenses/kwing-slint/GPL-3.0-only.txt
install -Dpm0644 %{SOURCE4} %{buildroot}%{_datadir}/doc/kwing-slint/README

%files
%{_bindir}/kwing-slint
%{_datadir}/applications/io.github.snapetech_org.kwing.desktop
%{_datadir}/icons/hicolor/48x48/apps/io.github.snapetech_org.kwing.png
%license %{_datadir}/licenses/kwing-slint/GPL-3.0-only.txt
%doc %{_datadir}/doc/kwing-slint/README
