// SPDX-License-Identifier: MIT
#include <AppFileInfo.h>
#include <Application.h>
#include <File.h>
#include <Message.h>
#include <MimeType.h>
#include <cstdio>
#include <cstring>
#include <strings.h>

static const char* kFolder = "application/x-vnd.Be-directory";
static const char* kListi = "application/x-vnd.Kambuzi-Lister";

static bool Contains(const BMessage& message, const char* field, const char* expected)
{
    const char* item;
    for (int32 i = 0; message.FindString(field, i, &item) == B_OK; ++i) {
        if (strcasecmp(item, expected) == 0)
            return true;
    }
    return false;
}

int main(int argc, char** argv)
{
    if (argc > 2)
        return 2;
    BApplication probe("application/x-vnd.Kambuzi-FolderRegistrationTest");
    BMimeType folder(kFolder);
    char preferred[B_MIME_TYPE_LENGTH];
    status_t status = folder.GetPreferredApp(preferred);
    if (status == B_NAME_NOT_FOUND || status == B_ENTRY_NOT_FOUND)
        strcpy(preferred, "-");
    else if (status != B_OK) {
        fprintf(stderr, "Cannot read the preferred folder application: %s\n", strerror(status));
        return 1;
    }
    // Build the registrar's reverse index before pkgman activates the HPKG.
    // GetPreferredApp alone does not exercise the warm-index install path.
    BMessage apps;
    status = folder.GetSupportingApps(&apps);
    if (status != B_OK) {
        fprintf(stderr, "Cannot read Folder supporting applications: %s\n", strerror(status));
        return 1;
    }
    if (argc == 1) {
        puts(preferred);
        return 0;
    }
    if (strcmp(argv[1], "--expect-unlisted") == 0) {
        if (Contains(apps, "applications", kListi))
            return 1;
        puts("PASS old Listi is absent from Folder supporting apps");
        return 0;
    }
    if (strcasecmp(preferred, argv[1]) != 0) {
        fprintf(stderr, "Installation changed the folder application from %s to %s\n",
            argv[1], preferred);
        return 1;
    }

    BFile binary("/boot/system/apps/Listi", B_READ_ONLY);
    BAppFileInfo info(&binary);
    char signature[B_MIME_TYPE_LENGTH];
    BMessage types;
    if (info.GetSignature(signature) != B_OK || strcasecmp(signature, kListi) != 0
        || info.GetSupportedTypes(&types) != B_OK || !Contains(types, "types", kFolder)) {
        fputs("The installed Listi executable does not declare folder support\n", stderr);
        return 1;
    }

    if (!Contains(apps, "applications", kListi)) {
        fputs("Folder does not list Listi among its supporting applications\n", stderr);
        return 1;
    }
    printf("PASS installed Listi supports Folder; preferred application remains %s\n", preferred);
    return 0;
}
