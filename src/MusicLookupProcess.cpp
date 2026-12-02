// SPDX-License-Identifier: MIT
#include "MusicLookupProcess.h"
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace Listi {
namespace {

constexpr size_t kMaxResponseBytes = 4 * 1024 * 1024;

struct Channel {
  int fd[2] = {-1, -1};
  Channel() {
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fd) < 0)
      throw std::runtime_error("Cannot open a private channel to the music helper.");
    // A launch without standard streams must still leave 0, 1 and 2 available
    // for the child's ordered file actions (dup2 to the same fd keeps CLOEXEC).
    for (int& end : fd) {
      if (end > STDERR_FILENO) continue;
      const int moved = fcntl(end, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
      if (moved < 0) {
        close(fd[0]);
        close(fd[1]);
        throw std::runtime_error("Cannot configure the private music helper channel.");
      }
      close(end);
      end = moved;
    }
  }
  void CloseChildEnd() {
    close(fd[1]);
    fd[1] = -1;
  }
  ~Channel() {
    close(fd[0]);
    if (fd[1] >= 0)
      close(fd[1]);
  }
};

void CheckCancelled(const std::atomic<bool> &cancel) {
  if (cancel.load())
    throw std::runtime_error("Music recognition cancelled.");
}

// The child may not have reached setpgid yet when startup is cancelled.
// Its PID stays ours until waitpid, so both targets are safe here.
void Stop(pid_t child) {
  kill(child, SIGKILL);
  kill(-child, SIGKILL);
  while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
}

pid_t Start(const std::string &python, const std::string &helper, Channel &channel,
            const std::atomic<bool> &cancel) {
  if (access(python.c_str(), X_OK) != 0)
    throw std::runtime_error("Install Python 3 in HaikuDepot to use music recognition.");
  if (access(helper.c_str(), R_OK) != 0)
    throw std::runtime_error("The Listi music lookup helper is missing. Reinstall the Listi package.");
  // Haiku's posix_spawn with fd actions uses vfork, without the allocator
  // repair hooks of fork(). exec can then deadlock before Python even starts.
  int statusPipe[2];
  if (pipe2(statusPipe, O_CLOEXEC) < 0)
    throw std::runtime_error("Cannot prepare the music helper.");
  if (statusPipe[1] <= STDERR_FILENO) {
    const int moved = fcntl(statusPipe[1], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    close(statusPipe[1]);
    if (moved < 0) {
      close(statusPipe[0]);
      throw std::runtime_error("Cannot prepare the music helper.");
    }
    statusPipe[1] = moved;
  }

  const char* executable = python.c_str();
  char isolated[] = "-I";
  char* const argv[] = {const_cast<char*>(executable), isolated,
                        const_cast<char*>(helper.c_str()), nullptr};
  const pid_t child = fork();
  if (child == 0) {
    close(statusPipe[0]);
    close(channel.fd[0]);
    if (setpgid(0, 0) == 0 && dup2(channel.fd[1], STDIN_FILENO) >= 0 &&
        dup2(channel.fd[1], STDOUT_FILENO) >= 0) {
      close(channel.fd[1]);
      close(STDERR_FILENO);
      if (open("/dev/null", O_WRONLY) == STDERR_FILENO)
        execv(executable, argv);
    }
    const char failed = 1;
    while (write(statusPipe[1], &failed, 1) < 0 && errno == EINTR) {}
    _exit(127);
  }
  close(statusPipe[1]);
  channel.CloseChildEnd();
  try {
    if (child < 0)
      throw std::runtime_error("Could not start Python 3 for music recognition.");
    // EOF on the CLOEXEC pipe means exec completed. An explicit failure byte
    // is distinct from a successfully launched helper returning exit code 127.
    for (;;) {
      CheckCancelled(cancel);
      pollfd watch{statusPipe[0], POLLIN, 0};
      const int ready = poll(&watch, 1, 100);
      if (ready == 0 || (ready < 0 && errno == EINTR))
        continue;
      char failed;
      if (ready > 0) {
        const auto count = read(statusPipe[0], &failed, 1);
        if (count == 0) break;
        if (count < 0 && errno == EINTR) continue;
      }
      throw std::runtime_error("Could not start Python 3 for music recognition.");
    }
  } catch (...) {
    close(statusPipe[0]);
    if (child > 0) Stop(child);
    throw;
  }
  close(statusPipe[0]);
  return child;
}

} // namespace

MusicLookupReply RunMusicLookup(const std::string &python, const std::string &helper,
                                const std::string &request, const std::atomic<bool> &cancel) {
  CheckCancelled(cancel);
  Channel channel;
  const int flags = fcntl(channel.fd[0], F_GETFL);
  if (flags < 0 || fcntl(channel.fd[0], F_SETFL, flags | O_NONBLOCK) < 0)
    throw std::runtime_error("Cannot configure communication with the music helper.");
  const auto child = Start(python, helper, channel, cancel);
  bool owned = true;
  try {
    std::string reply;
    size_t sent = 0;
    bool writing = true;
    char buffer[16384];
    for (;;) {
      CheckCancelled(cancel);
      if (writing && sent == request.size()) {
        if (shutdown(channel.fd[0], SHUT_WR) < 0)
          throw std::runtime_error("Cannot finish sending the music lookup.");
        writing = false;
      }
      pollfd watch{channel.fd[0], static_cast<short>(POLLIN | (writing ? POLLOUT : 0)), 0};
      const int ready = poll(&watch, 1, 100);
      if (ready < 0 && errno != EINTR)
        throw std::runtime_error("Lost contact with the music helper.");
      if (ready <= 0)
        continue;
      if (watch.revents & (POLLERR | POLLNVAL))
        throw std::runtime_error("Lost contact with the music helper.");
      if (writing && (watch.revents & POLLOUT)) {
        const auto n = send(watch.fd, request.data() + sent, request.size() - sent, MSG_NOSIGNAL);
        if (n > 0)
          sent += static_cast<size_t>(n);
        else if (n < 0 && errno != EAGAIN && errno != EINTR)
          throw std::runtime_error("The music helper stopped reading its request.");
      }
      if (watch.revents & (POLLIN | POLLHUP)) {
        const auto n = recv(watch.fd, buffer, sizeof(buffer), 0);
        if (n == 0)
          break;
        if (n < 0) {
          if (errno != EAGAIN && errno != EINTR)
            throw std::runtime_error("Cannot read the music helper's response.");
        } else {
          if (static_cast<size_t>(n) > kMaxResponseBytes - reply.size())
            throw std::runtime_error("Too many recognition results. Select fewer tracks.");
          reply.append(buffer, n);
        }
      }
    }
    int status;
    for (;;) {
      CheckCancelled(cancel);
      const auto waited = waitpid(child, &status, WNOHANG);
      if (waited == child)
        break;
      if (waited < 0 && errno != EINTR) {
        owned = errno != ECHILD;
        throw std::runtime_error("Could not verify the music helper's exit.");
      }
      usleep(20000);
    }
    owned = false;
    return {std::move(reply), WIFEXITED(status) && WEXITSTATUS(status) == 0};
  } catch (...) {
    if (owned) {
      // The group includes the local fingerprint decoder, not just Python.
      Stop(child);
    }
    throw;
  }
}

} // namespace Listi
