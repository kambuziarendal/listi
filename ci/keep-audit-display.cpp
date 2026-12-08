// SPDX-License-Identifier: MIT
// Run only inside the disposable guest overlay, before the long native audit.
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <cstdio>
#include <cstring>

static status_t DisableBlanking() {
    BPath path;
    status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
    if (status != B_OK || (status = path.Append("ScreenSaver_settings")) != B_OK)
        return status;

    BMessage settings;
    BFile file(path.Path(), B_READ_WRITE | B_CREATE_FILE);
    if (file.InitCheck() != B_OK)
        return file.InitCheck();
    off_t size;
    if ((status = file.GetSize(&size)) != B_OK)
        return status;
    if (size && (status = settings.Unflatten(&file)) != B_OK)
        return status;

    // ScreenSaverFilter watches this node (or its parent if not yet present).
    // Update the same inode so the running filter sees the change.
    if ((status = settings.SetInt32("timeflags", 0)) != B_OK)
        return status;
    if (file.Seek(0, SEEK_SET) < 0)
        return B_IO_ERROR;
    if ((status = settings.Flatten(&file)) != B_OK)
        return status;
    return file.Sync();
}

int main() {
    const status_t status = DisableBlanking();
    if (status != B_OK)
        std::fprintf(stderr, "Cannot disable audit guest screen blanking: %s\n", strerror(status));
    return status == B_OK ? 0 : 1;
}
