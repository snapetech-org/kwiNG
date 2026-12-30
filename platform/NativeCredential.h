// SPDX-License-Identifier: BSD-2-Clause
#pragma once
#include <string>
namespace Kwi {
enum class CredentialAction { Store, Remove, Read };
enum class CredentialStatus { Success, NotFound, AccessDenied, Cancelled, Locked, Unavailable, Failed };
// Access the same per-user native vault as the desktop application.
// On Read, secret is replaced with the credential only on success.
bool nativeCredential(CredentialAction action, const std::string &name, std::string &secret);
// A separate fixed service namespace keeps non-pasteable application secrets
// (e.g. account sync) out of the user credential vault.
bool nativeCredentialForService(CredentialAction action, const std::string &service, const std::string &name,
    std::string &secret, CredentialStatus *status=nullptr);
}
