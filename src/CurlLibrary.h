// SPDX-License-Identifier: MIT
#pragma once
#include "DynamicLibrary.h"
#include <curl/curl.h>
#include <mutex>
#include <cstdlib>

namespace Listi {
inline DynamicLibrary &Curl() {
  static DynamicLibrary lib({"libcurl.so", "libcurl.so.4"});
  return lib;
}
// libcurl builds that set a compiled-in CA file do not consult OpenSSL's
// SSL_CERT_FILE automatically. Use the configured trust store equally for
// FTPS browsing, upload and verification; certificate/hostname checks stay on.
inline void UseFtpTrustStore(CURL *handle) {
  const char *certs = std::getenv("SSL_CERT_FILE");
  if (certs && *certs && LIBCALL(Curl(), curl_easy_setopt)(handle, CURLOPT_CAINFO, certs) != CURLE_OK)
    throw std::runtime_error("Cannot configure the FTPS trust store.");
}
inline CURL *NewCurlHandle() {
  auto &lib = Curl();
  if (!lib.Available())
    throw std::runtime_error("Install curl from HaikuDepot for FTP and SFTP");
  static std::once_flag initialized;
  std::call_once(initialized, [&] {
    if (LIBCALL(lib, curl_global_init)(CURL_GLOBAL_DEFAULT) != CURLE_OK)
      throw std::runtime_error("curl initialization failed");
  });
  auto *handle = LIBCALL(lib, curl_easy_init)();
  if (!handle)
    throw std::runtime_error("Could not allocate network connection");
  return handle;
}
}
