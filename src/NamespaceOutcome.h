// SPDX-License-Identifier: MIT
#pragma once
#include <cerrno>

namespace Listi {
// Local name-changing calls can lose an acknowledgement (e.g. an I/O error).
// These ordinary rejections, unlike a transport/device error, establish that
// the requested mutation was refused. This is reporting, not permission to retry.
inline bool NamespaceOutcomeUncertain(int error) {
  return error != EACCES && error != EPERM && error != EEXIST && error != ENOENT &&
         error != ENOTDIR && error != EISDIR && error != ENOTEMPTY && error != EXDEV &&
         error != EROFS && error != EINVAL && error != ENAMETOOLONG;
}
} // namespace Listi
