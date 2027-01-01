// SPDX-FileCopyrightText: 2027 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QStringList>

namespace Kwi::SshProxyHelper
{
// Internal OpenSSH ProxyCommand entry point. It accepts only a reviewed proxy
// endpoint and one destination, then relays SSH bytes without interpreting them.
int run(const QStringList &arguments);
}
