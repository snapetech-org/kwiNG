// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <string>
#include <string_view>
namespace Kwi::Platform {
constexpr std::size_t MaxEnvelopePlaintext=2*1024*1024;
constexpr std::size_t EnvelopeOverhead=8+16+12+16;
bool seal(std::string_view plaintext,std::string_view passphrase,std::string &out);
bool unseal(std::string_view encrypted,std::string_view passphrase,std::string &out);
}
