/* ROM-free macOS bundle exchange test. It runs only synthetic, ad-hoc signed
 * fixture apps with a disposable sibling state directory. */
#import <Foundation/Foundation.h>
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "nx_platform.h"
#include "nx_update_install.h"

void NxLog_Write(int channel, const char *fmt, ...)
{
    (void)channel;
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    va_end(args);
}

bool NxFetch_Stopped(NxFetch *f) { return SDL_AtomicGet(&f->stop) != 0; }
int64_t NxFetch_FileSize(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 ? st.st_size : -1;
}
bool NxFetch_Sum(NxFetch *f, FILE *in, NxSha256 *sha)
{
    size_t n;
    NxSha256_Start(sha);
    while (!NxFetch_Stopped(f) && (n = fread(f->block, 1, sizeof(f->block), in)) > 0)
        NxSha256_Add(sha, f->block, n);
    return !NxFetch_Stopped(f) && !ferror(in);
}

int main(int argc, char **argv)
{
    @autoreleasepool
    {
        assert(argc == 4);
        int code = [NSBundle.mainBundle.infoDictionary[@"CFBundleVersion"] intValue];
        NxInstallFound found = NxInstall_Start(argc, argv, code);
        const char *mode = argv[1];
        if (code == 7)
        {
            assert(found == NX_INSTALL_NEW);
            if (strcmp(mode, "rollback") == 0)
                return 42;
            assert(NxInstall_Confirm());
            puts("new version confirmed");
            return 0;
        }
        assert(code == 6);
        if (found == NX_INSTALL_FAILED)
        {
            assert(strcmp(mode, "rollback") == 0 || strcmp(mode, "interrupt") == 0);
            puts("original version restored");
            return 0;
        }
        assert(found == NX_INSTALL_NOTHING);
        if (strcmp(mode, "foreign") == 0)
        {
            assert(!NxInstall_Able());
            return 0;
        }
        assert(NxInstall_Able());
        static NxFetch f;
        assert(strlen(argv[2]) < sizeof(f.path));
        strcpy(f.path, argv[2]);
        f.sha256 = argv[3];
        f.size = NxFetch_FileSize(f.path);
        assert(f.size > 0);
        if (strcmp(mode, "cancel") == 0)
            SDL_AtomicSet(&f.stop, 1);
        if (strcmp(mode, "bad-hash") == 0 || strcmp(mode, "wrong-id") == 0
            || strcmp(mode, "old-version") == 0 || strcmp(mode, "cancel") == 0)
        {
            assert(!NxInstall_Stage(&f));
            assert(NxInstall_Able());
            return 0;
        }
        assert(NxInstall_Stage(&f));
        /* Simulate termination between staging and swap: old bundle still
         * at its original path, next start can clean the interrupted attempt. */
        if (strcmp(mode, "interrupt") == 0)
            return 0;
        assert(NxInstall_Swap(6, 7));
        NxInstall_Launch();
        return 0;
    }
}
