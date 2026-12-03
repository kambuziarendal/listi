// SPDX-License-Identifier: MIT
#include "RemovableCopy.h"
#include "Sha256.h"
#include <optional>
#include "StagingSpace.h"
#include "VirtualFile.h"
#ifdef __HAIKU__
#include <Errors.h>
#endif
#include <array>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace Listi {
namespace {
struct Descriptors {
  int source, staging;
  ~Descriptors() {
    if (source >= 0)
      close(source);
    if (staging >= 0)
      close(staging);
  }
};

// One chunk at a time: the queue owns pause/cancel, device checks and progress.
// No callback, queue pointer, path or permission to rename reaches this thread.
struct Transfer {
  std::array<char, 128 * 1024> buffer;
  std::mutex mutex;
  std::condition_variable changed;
  bool permit = true, finished = false;
  std::atomic<bool> stop{false};
  size_t bytes = 0;
  int error = 0, closeError = 0;
  bool modeUnsupported = false;
  bool readFailed = false;
  TransferEndpoint FailedEndpoint() const {
    if (readFailed && IsRemovableIOError(error))
      return IsRemovableIOError(closeError) ? TransferEndpoint::Both : TransferEndpoint::Source;
    return TransferEndpoint::Destination;
  }
  std::optional<Sha256> digest;

  bool Next() {
    std::unique_lock<std::mutex> lock(mutex);
    changed.wait(lock, [&] { return permit || stop; });
    permit = false;
    return !stop;
  }

  void Progress(size_t count) {
    std::lock_guard<std::mutex> lock(mutex);
    bytes = count;
    changed.notify_one();
  }
};

int Stream(const Descriptors &fd, const struct stat &before, Transfer &state,
           bool privateStaging, StagingPermissions permissions, bool flushBeforeTimes) {
  auto &buffer = state.buffer;
  while (state.Next()) {
    ssize_t count;
    do {
      if (state.stop)
        return ECANCELED;
      count = read(fd.source, buffer.data(), buffer.size());
    } while (count < 0 && errno == EINTR);
    if (count < 0) {
      state.readFailed = true;
      return errno;
    }
    if (!count) {
      const struct timespec times[] = {before.st_atim, before.st_mtim};
      if (state.stop)
        return ECANCELED;
      if (permissions != StagingPermissions::KeepCreationMode &&
          fchmod(fd.staging, before.st_mode & 07777)) {
#ifdef __HAIKU__
        if (errno != B_UNSUPPORTED)
          return errno;
        state.modeUnsupported = true;
        if (permissions != StagingPermissions::PreserveIfSupported)
          return B_UNSUPPORTED;
#else
        return errno;
#endif
      }
      if (state.stop)
        return ECANCELED;
      // Haiku NTFS updates mtime when dirty data pages are written.
      if (flushBeforeTimes && fsync(fd.staging))
        return errno;
      if (state.stop)
        return ECANCELED;
      if (futimens(fd.staging, times))
        return errno;
      if (state.stop)
        return ECANCELED;
      if (fsync(fd.staging))
        return errno;
      return 0;
    }
    ssize_t offset = 0;
    while (offset < count) {
      if (state.stop)
        return ECANCELED;
      const auto n = privateStaging
                         ? WriteStaging(fd.staging, buffer.data() + offset, count - offset)
                         : write(fd.staging, buffer.data() + offset, count - offset);
      if (n < 0 && errno == EINTR)
        continue;
      if (n <= 0)
        return n < 0 ? errno : EIO;
      offset += n;
    }
    if (state.digest) state.digest->Update(buffer.data(), count);
    state.Progress(count);
  }
  return ECANCELED;
}
void AwaitIO(std::thread &io, const std::shared_ptr<Transfer> &state,
             const std::function<void(size_t)> &checkpoint,
             const char *pendingMessage, const char *mediaFailure) {
  try {
    for (;;) {
      std::unique_lock<std::mutex> lock(state->mutex);
      state->changed.wait_for(lock, std::chrono::milliseconds(100),
                              [&] { return state->finished || state->bytes; });
      const auto bytes = state->bytes;
      const bool finished = state->finished;
      state->bytes = 0;
      const bool deviceFailed = finished &&
          (IsRemovableIOError(state->error) || IsRemovableIOError(state->closeError));
      lock.unlock();
      if (deviceFailed)
        break; // No new endpoint probe after a returned media error.
      checkpoint(bytes);
      if (finished)
        break;
      if (bytes) {
        lock.lock();
        state->permit = true;
        state->changed.notify_one();
      }
    }
  } catch (...) {
    std::unique_lock<std::mutex> lock(state->mutex);
    state->stop = true;
    state->changed.notify_one();
    // Ordinary cancellation drains promptly and permits normal stage cleanup.
    // Never touch the suspect mount to clean up if the kernel is still stuck.
    const bool drained = state->changed.wait_for(
        lock, std::chrono::milliseconds(250), [&] { return state->finished; });
    lock.unlock();
    if (!drained) {
      io.detach();
      throw RemovableCopyInterrupted(pendingMessage);
    }
    io.join();
    // A cancel request does not make a returned device error disappear.
    // Keep other checkpoint exceptions, especially a known changed endpoint.
    try {
      throw;
    } catch (const Cancelled &) {
      if (IsRemovableIOError(state->error) || IsRemovableIOError(state->closeError))
        throw RemovableCopyInterrupted(mediaFailure, state->FailedEndpoint());
      throw;
    }
  }
  io.join();
}
} // namespace

bool IsRemovableIOError(int error) {
#ifdef __HAIKU__
  if (error == B_IO_ERROR || error == B_DEV_NOT_READY || error == B_DEV_MEDIA_CHANGED ||
      error == B_DEV_NO_MEDIA)
    return true;
#endif
  return error == EIO || error == ENODEV || error == ENXIO;
}

bool WriteRemovableStagingFile(int source, int staging, const struct stat &before,
                               const std::function<void(size_t)> &checkpoint,
                               bool privateStaging, StagingPermissions permissions,
                               bool flushBeforeTimes, Sha256 *digest) {
  // Allocate ownership before starting the thread. Even a spawn failure closes
  // both descriptors. A blocked close belongs to the I/O worker too.
  Descriptors owned{source, staging};
  auto state = std::make_shared<Transfer>();
  if (digest) state->digest.emplace();
  std::thread io([source, staging, before, state, privateStaging, permissions, flushBeforeTimes] {
    int error, closeError;
    {
      Descriptors fd{source, staging};
      error = Stream(fd, before, *state, privateStaging, permissions, flushBeforeTimes);
      closeError = close(fd.staging) ? errno : 0;
      fd.staging = -1;
    }
    std::lock_guard<std::mutex> lock(state->mutex);
    state->error = error;
    state->closeError = closeError;
    state->finished = true;
    state->changed.notify_one();
  });
  owned.source = owned.staging = -1;
  constexpr char mediaFailure[] = "Removable disk I/O failed; no final file was published for this "
                                  "entry. Check for a temporary copy after reconnecting.";
  AwaitIO(io, state, checkpoint,
          "Transfer stopped; disk I/O is still pending. No final file was "
          "published for this entry. Check the disk for a temporary copy "
          "after reconnecting.", mediaFailure);
  // The driver can fail the descriptor before its devfs node disappears.
  // Suspend the suspected endpoint even if the last devfs checkpoint passed.
  if (IsRemovableIOError(state->error) || IsRemovableIOError(state->closeError))
    throw RemovableCopyInterrupted(mediaFailure, state->FailedEndpoint());
  if (state->modeUnsupported && permissions == StagingPermissions::Preserve)
    throw std::runtime_error("The destination driver cannot preserve the source permissions. "
                             "The transfer did not complete.");
  const int error = state->error ? state->error : state->closeError;
  if (error)
    throw std::runtime_error(std::string("Transfer involving removable disk: ") +
                             strerror(error));
  if (digest) *digest = *state->digest;
  return !state->modeUnsupported;
}
void VerifyDeliveredBytes(int source, int destination, off_t size,
                          const std::function<void(size_t)> &checkpoint) {
  Descriptors owned{source, destination};
  auto state = std::make_shared<Transfer>();
  std::thread reader([source, destination, size, state] {
    Descriptors files{source, destination};
    std::array<char, 64 * 1024> other;
    int error = 0;
    // A positive short read is legal. Fill each side independently, comparing
    // precisely the size whose identity and revision the caller checked.
    for (off_t offset = 0; offset < size && !error && state->Next();) {
      const size_t chunk = std::min<off_t>(other.size(), size - offset);
      for (int side = 0; side < 2 && !error; ++side) {
        char *buffer = side ? other.data() : state->buffer.data();
        size_t filled = 0;
        while (filled < chunk && !state->stop) {
          auto n = pread(side ? destination : source, buffer + filled,
                         chunk - filled, offset + filled);
          if (n < 0 && errno == EINTR) continue;
          if (n <= 0) {
            error = n < 0 ? errno : EBADMSG;
            state->readFailed = side == 0;
            break;
          }
          filled += n;
        }
      }
      if (state->stop) break;
      if (!error && memcmp(state->buffer.data(), other.data(), chunk))
        error = EBADMSG;
      if (!error) state->Progress(chunk);
      offset += chunk;
    }
    int closeError = close(files.staging) ? errno : 0;
    files.staging = -1;
    if (close(files.source) && !error) {
      error = errno;
      state->readFailed = true;
    }
    files.source = -1;
    std::lock_guard<std::mutex> lock(state->mutex);
    state->error = error;
    state->closeError = closeError;
    state->finished = true;
    state->changed.notify_one();
  });
  owned.source = owned.staging = -1;
  constexpr char mediaFailure[] = "Disk readback failed; original retained.";
  AwaitIO(reader, state, checkpoint, "Disk readback still pending; original retained.", mediaFailure);
  if (IsRemovableIOError(state->error) || IsRemovableIOError(state->closeError))
    throw RemovableCopyInterrupted(mediaFailure, state->FailedEndpoint());
  const int error = state->error ? state->error : state->closeError;
  if (error == EBADMSG) throw std::runtime_error("Published file bytes differ; original retained.");
  if (error) throw std::runtime_error(std::string("Readback failed; original retained: ") + strerror(error));
}

int FlushRemovableDirectory(int descriptor, const std::function<void()> &checkpoint,
                            int &closeError) {
  Descriptors owned{-1, descriptor};
  const std::function<void(size_t)> poll = [&](size_t) { checkpoint(); };
  auto state = std::make_shared<Transfer>();
  std::thread io([descriptor, state] {
    const int syncError = fsync(descriptor) ? errno : 0;
    const int closeError = close(descriptor) ? errno : 0;
    std::lock_guard<std::mutex> lock(state->mutex);
    state->error = syncError;
    state->closeError = closeError;
    state->finished = true;
    state->changed.notify_one();
  });
  owned.staging = -1;
  AwaitIO(io, state, poll,
          "Directory flush interrupted; disk I/O is still pending. "
          "Durability after restart is unknown. Check both locations after reconnecting.",
          "Removable directory flush failed. Durability after restart is unknown.");
  closeError = state->closeError;
  return state->error;
}
} // namespace Listi
