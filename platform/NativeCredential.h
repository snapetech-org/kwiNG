// SPDX-License-Identifier: BSD-2-Clause
#pragma once
#include <string>
namespace Kwi {
enum class CredentialAction { Store, Remove, Read };
// Access the same per-user native vault as the desktop application.
// On Read, secret is replaced with the credential only on success.
bool nativeCredential(CredentialAction action, const std::string &name, std::string &secret);
}
