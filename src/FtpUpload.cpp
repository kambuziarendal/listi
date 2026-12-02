// SPDX-License-Identifier: MIT
#include "CurlLibrary.h"
#include "FtpSnapshot.h"
#include "VirtualFile.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <openssl/ssl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace Listi {
namespace {
using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;
void WaitSocket(int fd, short events, const TransferControl &control, Deadline deadline) {
  for (;;) {
    control.Check();
    if (Clock::now() >= deadline)
      throw std::runtime_error("FTP upload connection timed out.");
    pollfd pollFd{fd, events, 0};
    auto result = poll(&pollFd, 1, 100);
    if (result > 0) return; // recv/send gets the actual error or EOF.
    if (result < 0 && errno != EINTR)
      throw std::runtime_error("Cannot wait for FTP upload connection.");
  }
}
void RequireCurl(CURLcode result) {
  if (result != CURLE_OK)
    throw std::runtime_error(LIBCALL(Curl(), curl_easy_strerror)(result));
}
struct Socket {
  int fd = -1;
  ~Socket() { if (fd >= 0) close(fd); }
  Socket() = default;
  Socket(const Socket &) = delete;
  Socket &operator=(const Socket &) = delete;
};

// libcurl authenticates the FTP control channel (including implicit TLS).
// Its high-level upload API always sends STOR/APPE, neither of which can
// reserve a file. CONNECT_ONLY keeps the authenticated channel for RFC 1123 STOU.
class Wire {
public:
  explicit Wire(const TransferControl &control) : control(control) {}
  ~Wire() { LIBCALL(Curl(), curl_easy_cleanup)(curl); }
  Wire(const Wire &) = delete;
  Wire &operator=(const Wire &) = delete;
  template <class T> void Set(CURLoption option, T value) {
    RequireCurl(LIBCALL(Curl(), curl_easy_setopt)(curl, option, value));
  }
  void Connect(const std::string &url) {
    Set(CURLOPT_URL, url.c_str());
    if (url.compare(0, 7, "ftps://") == 0 || url.compare(0, 8, "https://") == 0)
      UseFtpTrustStore(curl);
    Set(CURLOPT_CONNECT_ONLY, 1L);
    Set(CURLOPT_PROXY, ""); // A passive connection must reach the control peer.
    Set(CURLOPT_NOSIGNAL, 1L);
    Set(CURLOPT_CONNECTTIMEOUT, 10L);
    Set(CURLOPT_TIMEOUT, 20L);
    Set(CURLOPT_XFERINFOFUNCTION, &Check);
    Set(CURLOPT_XFERINFODATA, this);
    Set(CURLOPT_NOPROGRESS, 0L);
    control.Check();
    auto result = LIBCALL(Curl(), curl_easy_perform)(curl);
    if (failure) std::rethrow_exception(failure);
    RequireCurl(result);
    RequireCurl(LIBCALL(Curl(), curl_easy_getinfo)(curl, CURLINFO_ACTIVESOCKET, &socket));
    if (socket == CURL_SOCKET_BAD) throw std::runtime_error("FTP socket unavailable.");
  }
  void Send(const char *data, size_t size) {
    auto deadline = Clock::now() + std::chrono::seconds(20);
    while (size) {
      control.Check();
      size_t sent = 0;
      auto result = LIBCALL(Curl(), curl_easy_send)(curl, data, size, &sent);
      if (result == CURLE_AGAIN) {
        WaitSocket(socket, POLLOUT, control, deadline);
        continue;
      }
      RequireCurl(result);
      if (!sent) throw std::runtime_error("FTP upload connection closed while writing.");
      data += sent;
      size -= sent;
      deadline = Clock::now() + std::chrono::seconds(20);
    }
  }
  void FinishWrite(bool tls) {
    if (!tls) {
      if (shutdown(socket, SHUT_WR)) throw std::runtime_error("Cannot finish the FTP data connection.");
      return;
    }
    // Attach the CONNECT_ONLY handle to its data connection even when the
    // source produced no writes. A zero-byte send does not alter the payload.
    size_t sent = 0;
    const auto activated = LIBCALL(Curl(), curl_easy_send)(curl, "", 0, &sent);
    if (activated != CURLE_AGAIN) RequireCurl(activated);
    curl_tlssessioninfo *info = nullptr;
    RequireCurl(LIBCALL(Curl(), curl_easy_getinfo)(curl, CURLINFO_TLS_SSL_PTR, &info));
    if (!info || info->backend != CURLSSLBACKEND_OPENSSL || !info->internals)
      throw std::runtime_error("FTPS upload requires libcurl's OpenSSL data channel.");
    auto *ssl = static_cast<SSL *>(info->internals);
    const auto deadline = Clock::now() + std::chrono::seconds(20);
    for (;;) {
      control.Check();
      const int closed = LIBCALL(Curl(), SSL_shutdown)(ssl);
      if (closed >= 0) return; // close_notify sent; wait for the FTP acknowledgement.
      const int why = LIBCALL(Curl(), SSL_get_error)(ssl, closed);
      if (why != SSL_ERROR_WANT_READ && why != SSL_ERROR_WANT_WRITE)
        throw std::runtime_error("Cannot finish the protected FTP data connection.");
      WaitSocket(socket, why == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, control, deadline);
    }
  }
  std::string Reply() {
    const auto deadline = Clock::now() + std::chrono::seconds(20);
    std::string code;
    size_t total = 0;
    for (;;) {
      auto end = pending.find("\r\n");
      if (end != std::string::npos) {
        auto line = pending.substr(0, end);
        pending.erase(0, end + 2);
        total += end + 2;
        if (total > 65536) throw std::runtime_error("FTP response too large.");
        if (code.empty()) {
          if (line.size() < 4 || line.find_first_not_of("0123456789") != 3 ||
              (line[3] != '-' && line[3] != ' '))
            throw std::runtime_error("Invalid FTP reply.");
          code = line.substr(0, 3);
        }
        if (line.compare(0, 4, code + " ") == 0) return line;
        continue;
      }
      if (pending.size() > 8192) throw std::runtime_error("FTP reply line too long.");
      control.Check();
      char buf[2048];
      size_t received = 0;
      auto result = LIBCALL(Curl(), curl_easy_recv)(curl, buf, sizeof(buf), &received);
      if (result == CURLE_AGAIN) {
        WaitSocket(socket, POLLIN, control, deadline);
        continue;
      }
      RequireCurl(result);
      if (!received) throw std::runtime_error("FTP connection closed before acknowledgement.");
      pending.append(buf, received);
    }
  }
  std::string Command(const std::string &command) {
    if (command.find_first_of("\r\n") != std::string::npos || command.find('\0') != std::string::npos)
      throw std::runtime_error("Line breaks are not supported in FTP commands.");
    const auto line = command + "\r\n";
    Send(line.data(), line.size());
    return Reply();
  }
  curl_socket_t socket = CURL_SOCKET_BAD;
private:
  static int Check(void *user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    auto &self = *static_cast<Wire *>(user);
    try { self.control.Check(); }
    catch (...) { self.failure = std::current_exception(); return 1; }
    return 0;
  }
  CURL *curl = NewCurlHandle();
  const TransferControl &control;
  std::exception_ptr failure;
  std::string pending;
};

bool Code(const std::string &reply, const char *code) { return reply.compare(0, 3, code) == 0; }
void Expect(const std::string &reply, const char *code, const char *operation) {
  if (!Code(reply, code))
    throw std::runtime_error(std::string("FTP server refused ") + operation + " (" + reply.substr(0, 3) + ").");
}
int Number(std::string_view text, int maximum) {
  int n = 0;
  auto result = std::from_chars(text.data(), text.data() + text.size(), n);
  if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || n < 0 || n > maximum)
    throw std::runtime_error("Invalid FTP passive port.");
  return n;
}
uint16_t PassivePort(Wire &ftp) {
  auto reply = ftp.Command("EPSV");
  if (Code(reply, "229")) {
    const auto start = reply.find('('), end = reply.find(')', start);
    if (start != std::string::npos && end != std::string::npos && end > start + 5 &&
        reply[start + 1] == reply[start + 2] && reply[start + 1] == reply[start + 3] &&
        reply[start + 1] == reply[end - 1]) {
      const auto port = Number(std::string_view(reply).substr(start + 4, end - start - 5), 65535);
      if (port) return port;
    }
    throw std::runtime_error("Invalid FTP EPSV reply.");
  }
  if (!Code(reply, "500") && !Code(reply, "502") && !Code(reply, "504") && !Code(reply, "522"))
    throw std::runtime_error("FTP server refused passive mode.");
  reply = ftp.Command("PASV");
  Expect(reply, "227", "passive mode");
  auto start = reply.find('('), end = reply.find(')', start);
  if (start == std::string::npos || end == std::string::npos)
    throw std::runtime_error("Invalid FTP PASV reply.");
  std::array<int, 6> fields;
  for (size_t i = 0; i < fields.size(); ++i) {
    const auto stop = i + 1 == fields.size() ? end : reply.find(',', start + 1);
    if (stop == std::string::npos || stop > end) throw std::runtime_error("Invalid FTP PASV reply.");
    fields[i] = Number(std::string_view(reply).substr(start + 1, stop - start - 1), 255);
    start = stop;
  }
  const auto port = fields[4] * 256 + fields[5];
  if (!port) throw std::runtime_error("Invalid FTP passive port.");
  return port; // Never open a server-supplied address, only its control peer.
}

void ConnectData(Socket &data, Wire &ftp, uint16_t port, const TransferControl &control) {
  sockaddr_storage peer{};
  socklen_t length = sizeof(peer);
  if (getpeername(ftp.socket, reinterpret_cast<sockaddr *>(&peer), &length))
    throw std::runtime_error("Cannot determine FTP control peer.");
  if (peer.ss_family == AF_INET)
    reinterpret_cast<sockaddr_in *>(&peer)->sin_port = htons(port);
  else if (peer.ss_family == AF_INET6)
    reinterpret_cast<sockaddr_in6 *>(&peer)->sin6_port = htons(port);
  else
    throw std::runtime_error("Unsupported FTP address.");
  data.fd = socket(peer.ss_family, SOCK_STREAM, 0);
  if (data.fd < 0 || fcntl(data.fd, F_SETFD, FD_CLOEXEC) < 0 ||
      fcntl(data.fd, F_SETFL, O_NONBLOCK) < 0)
    throw std::runtime_error("Cannot open FTP data connection.");
  if (!connect(data.fd, reinterpret_cast<sockaddr *>(&peer), length)) return;
  if (errno != EINPROGRESS) throw std::runtime_error("FTP data connection failed.");
  WaitSocket(data.fd, POLLOUT, control, Clock::now() + std::chrono::seconds(10));
  int error = 0;
  socklen_t size = sizeof(error);
  if (getsockopt(data.fd, SOL_SOCKET, SO_ERROR, &error, &size) || error)
    throw std::runtime_error("FTP data connection failed.");
}
curl_socket_t AdoptSocket(void *user, curlsocktype, curl_sockaddr *) {
  auto &data = *static_cast<Socket *>(user);
  const int fd = data.fd;
  data.fd = -1;
  return fd;
}
int ConnectedSocket(void *, curl_socket_t, curlsocktype) { return CURL_SOCKOPT_ALREADY_CONNECTED; }

std::string CurrentDirectory(Wire &ftp) {
  const auto reply = ftp.Command("PWD");
  Expect(reply, "257", "current directory");
  std::string directory;
  if (reply.size() > 5 && reply[4] == '"') {
    for (size_t i = 5; i < reply.size(); ++i) {
      if (reply[i] == '"') {
        if (i + 1 == reply.size() || reply[i + 1] != '"') return directory;
        ++i;
      }
      directory += reply[i];
    }
  }
  throw std::runtime_error("FTP server did not identify its current directory.");
}
std::string AssignedPath(const Location &folder, const std::string &cwd, const std::string &reply) {
  if ((!Code(reply, "125") && !Code(reply, "150")) || reply.compare(4, 6, "FILE: ") != 0)
    throw std::runtime_error("FTP server did not identify its unique file (expected FILE:).");
  auto leaf = reply.substr(10);
  if (!leaf.empty() && leaf.front() == '/') {
    const auto prefix = cwd == "/" ? cwd : cwd + "/";
    if (cwd.empty() || leaf.compare(0, prefix.size(), prefix) != 0)
      throw std::runtime_error("The FTP server returned a name outside the selected folder.");
    leaf.erase(0, prefix.size());
  }
  if (leaf.empty() || leaf == "." || leaf == ".." || leaf.find_first_of("/\\") != std::string::npos ||
      std::any_of(leaf.begin(), leaf.end(), [](unsigned char ch){ return ch < 32 || ch == 127; }))
    throw std::runtime_error("FTP server did not return a usable name in the selected folder.");
  return ChildLocation(folder.URL(), leaf);
}
} // namespace

void UploadFtpUnique(const std::string &source, const Location &requested, const TransferControl &control,
                     std::string &assigned, bool &submitted) {
  if (!requested.Ftp()) throw std::runtime_error("Not an FTP upload.");
  const auto folder = ParseLocation(ParentLocation(requested.URL()));
  const auto auth = GetConnection(folder.URL());
  Wire ftp(control);
  ftp.Set(CURLOPT_USERNAME, auth.username.c_str());
  ftp.Set(CURLOPT_PASSWORD, auth.password.c_str());
  if (folder.scheme == "ftps") ftp.Set(CURLOPT_USE_SSL, long(CURLUSESSL_ALL));
  ftp.Connect(folder.Authority() + "/");
  if (folder.path != "/")
    Expect(ftp.Command("CWD " + folder.path.substr(1)), "250", "the selected folder");
  const auto cwd = CurrentDirectory(ftp);
  Expect(ftp.Command("TYPE I"), "200", "binary transfers");
  const auto leaf = LocationLeaf(requested.URL());
  for (bool withHint : {true, false}) {
    const auto port = PassivePort(ftp);
    Socket data;
    ConnectData(data, ftp, port, control);
    control.Check();
    auto readers = FtpSnapshot::Watching(folder);
    submitted = true;
    FtpSnapshot::Failed(readers);
    const auto reply = ftp.Command(withHint ? "STOU " + leaf : "STOU");
    if (reply[0] == '4' || reply[0] == '5') {
      submitted = false; // Definite rejection; never retry a lost acknowledgement.
      if (withHint && (Code(reply, "500") || Code(reply, "501") || Code(reply, "504"))) continue;
      throw std::runtime_error("FTP server refused the unique upload (STOU, " + reply.substr(0, 3) +
                               "). No overwrite was attempted.");
    }
    assigned = AssignedPath(folder, cwd, reply);
    Wire stream(control);
    stream.Set(CURLOPT_OPENSOCKETFUNCTION, &AdoptSocket);
    stream.Set(CURLOPT_OPENSOCKETDATA, &data);
    stream.Set(CURLOPT_SOCKOPTFUNCTION, &ConnectedSocket);
    stream.Set(CURLOPT_SSL_ENABLE_ALPN, 0L);
    // Only TLS (and the original certificate hostname), never HTTP traffic.
    const bool tls = folder.scheme == "ftps";
    stream.Connect((tls ? "https://" : "http://") + folder.host + ":" + std::to_string(port) + "/");
    ReadFile(source, [&](const char *bytes, size_t n) { stream.Send(bytes, n); }, control);
    stream.FinishWrite(tls);
    auto final = ftp.Reply();
    if (!Code(final, "226") && !Code(final, "250"))
      throw std::runtime_error("FTP upload was not acknowledged (" + final.substr(0, 3) + ").");
    return;
  }
}
} // namespace Listi
