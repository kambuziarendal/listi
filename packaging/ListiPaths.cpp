// SPDX-License-Identifier: MIT
#include "../include/listi/BuildStamp.h"
LISTI_STAMP(listi_binary_build_v1, "listi-paths");

#include "../src/StdinPathRequest.h"
#include <Application.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <image.h>
#include <Roster.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <limits.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
int Submit(const char *folder, const char *bytes, size_t count, bool nul) {
  BApplication client("application/x-vnd.Listi-Paths");
  BMessage request(nul ? Listi::kOpenNulPaths : Listi::kOpenStdinPaths);
  status_t status = client.InitCheck();
  if (status == B_OK) status = request.AddString("folder", folder);
  if (status == B_OK) status = request.AddData("paths", B_RAW_TYPE, bytes, count);
  // A user MIME hint can name an older development copy of Listi. Address
  // the sibling application from the same installation as this command.
  char appPath[B_PATH_NAME_LENGTH];
  entry_ref app;
  if (status == B_OK)
    status = find_path(B_APP_IMAGE_SYMBOL, B_FIND_PATH_APPS_DIRECTORY, "Listi",
                       appPath, sizeof(appPath));
  if (status == B_OK) status = get_ref_for_path(appPath, &app);
  if (status == B_OK) {
    status = be_roster->Launch(&app, &request);
    if (status == B_OK || status == B_ALREADY_RUNNING) return 0;
  }
  std::fprintf(stderr, "Could not send path list: %s\n", strerror(status));
  return 1;
}
}

int main(int argc, char **argv) {
  const bool nul = argc == 2 && std::strcmp(argv[1], "-0") == 0;
  if ((!nul && argc != 1) || isatty(STDIN_FILENO)) {
    std::fputs("Usage: producer | listi-paths [-0]   (LF lines or NUL-terminated paths)\n", stderr);
    return 2;
  }
  char folder[PATH_MAX];
  if (!getcwd(folder, sizeof(folder))) { std::perror("Working directory"); return 1; }
  char bytes[Listi::kStdinPathsLimit + 1];
  const size_t count = std::fread(bytes, 1, sizeof(bytes), stdin);
  if (std::ferror(stdin)) { std::perror("Read path list"); return 1; }
  if (!Listi::ValidStdinPaths(std::string(bytes, count), nul)) {
    std::fputs("Expected nonempty input up to 32 KiB in the selected format.\n", stderr);
    return 2;
  }
  // Roster launches inherit the dispatcher's process group. Terminal sends
  // SIGHUP to the shell group when its tab closes. Keep the pipeline member
  // in its original job, but dispatch from a new session before starting Kit
  // threads. The shell still receives the actual submission's exit status.
  const pid_t child = fork();
  if (child < 0) { std::perror("Start path request"); return 1; }
  if (child == 0) {
    if (setsid() < 0) { std::perror("Start path request session"); _exit(1); }
    _exit(Submit(folder, bytes, count, nul));
  }
  int status;
  while (waitpid(child, &status, 0) < 0) {
    if (errno == EINTR) continue;
    std::perror("Wait for path request");
    return 1;
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
