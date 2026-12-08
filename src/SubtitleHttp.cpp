// SPDX-License-Identifier: MIT
#include "SubtitleHttp.h"
#include "CurlLibrary.h"
#include <algorithm>
#include <chrono>
#include <memory>
#include <string_view>

namespace Listi {
namespace {
enum class Service { Commons, Archive };

Service Origin(const std::string& url) {
  if (url.size() > 8192 || url.compare(0, 8, "https://") ||
      url.find_first_of("\\#") != std::string::npos ||
      std::any_of(url.begin(), url.end(), [](unsigned char c) { return c <= 32 || c >= 127; }))
    throw std::runtime_error("Invalid subtitle download address.");
  const auto slash = url.find('/', 8);
  const auto host = url.substr(8, slash - 8);
  if (host == "commons.wikimedia.org") return Service::Commons;
  constexpr std::string_view domain = ".archive.org";
  if (host == "archive.org" ||
      (host.size() > domain.size() && host.compare(host.size() - domain.size(), domain.size(), domain) == 0 &&
       host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") == std::string::npos))
    return Service::Archive;
  throw std::runtime_error("The subtitle service redirected outside its own site.");
}

struct Body {
  std::string bytes;
  size_t limit;
};
size_t Receive(char* data, size_t size, size_t count, void* opaque) noexcept {
  auto& body = *static_cast<Body*>(opaque);
  if (!size || count > (body.limit - body.bytes.size()) / size) return 0;
  try { body.bytes.append(data, size * count); }
  catch (...) { return 0; }
  return size * count;
}
}

std::string SubtitleEncode(const std::string& value) {
  constexpr char hex[] = "0123456789ABCDEF";
  std::string result;
  for (unsigned char c : value) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') {
      result += char(c);
    } else {
      result += '%';
      result += hex[c >> 4];
      result += hex[c & 15];
    }
  }
  return result;
}

std::string SubtitleGet(const std::string& url, size_t limit, size_t timeoutSeconds) {
  using Clock = std::chrono::steady_clock;
  const auto deadline = Clock::now() + std::chrono::seconds(std::min<size_t>(timeoutSeconds, 30));
  auto current = url;
  const auto service = Origin(url);
  auto close = LIBCALL(Curl(), curl_easy_cleanup);
  std::unique_ptr<CURL, decltype(close)> handle(NewCurlHandle(), close);
  auto set = [&](auto option, auto value) {
    if (LIBCALL(Curl(), curl_easy_setopt)(handle.get(), option, value) != CURLE_OK)
      throw std::runtime_error("Cannot configure subtitle download.");
  };
  UseFtpTrustStore(handle.get());
  set(CURLOPT_NOSIGNAL, 1L);
  set(CURLOPT_USERAGENT, "Listi/0.38 (https://github.com/kambuziarendal/listi)");
  set(CURLOPT_WRITEFUNCTION, &Receive);
  for (unsigned hop = 0; hop <= 4; ++hop) {
    const long ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    if (ms <= 0) throw std::runtime_error("Subtitle request timed out.");
    Body body{{}, limit};
    set(CURLOPT_TIMEOUT_MS, ms);
    set(CURLOPT_CONNECTTIMEOUT_MS, std::min(5000L, ms));
    set(CURLOPT_WRITEDATA, &body);
    set(CURLOPT_URL, current.c_str());
    const auto status = LIBCALL(Curl(), curl_easy_perform)(handle.get());
    if (status != CURLE_OK)
      throw std::runtime_error(std::string("Subtitle request failed: ") + LIBCALL(Curl(), curl_easy_strerror)(status));
    long code = 0;
    auto info = LIBCALL(Curl(), curl_easy_getinfo);
    if (info(handle.get(), CURLINFO_RESPONSE_CODE, &code) != CURLE_OK)
      throw std::runtime_error("No HTTP status from subtitle service.");
    if (code == 200) return body.bytes;
    if (service == Service::Archive && (code == 301 || code == 302 || code == 303 || code == 307 || code == 308)) {
      char* next = nullptr;
      if (info(handle.get(), CURLINFO_REDIRECT_URL, &next) == CURLE_OK && next && Origin(next) == service) {
        current = next;
        continue;
      }
    }
    throw std::runtime_error("Subtitle service returned HTTP " + std::to_string(code) + ".");
  }
  throw std::runtime_error("Too many subtitle service redirects.");
}
}
