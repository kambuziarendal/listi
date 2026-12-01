// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include <SupportDefs.h>

namespace Listi {
constexpr uint32 kGitHubAccount = 'ghac', kGitHubChanged = 'ghch';
void OpenGitHubAccount();
struct GitHubAccess {
  uint64_t epoch;
  std::string token;
};
GitHubAccess CurrentGitHubAccess();
// Only these fixed endpoints are used in the login flow. The bearer is
// accepted only for /user. Device requests never carry an access token.
enum class GitHubLoginEndpoint { DeviceCode, Exchange, User };
std::string GitHubLoginRequest(GitHubLoginEndpoint, const std::string &form,
                               const std::string &token, const TransferControl &);
}
