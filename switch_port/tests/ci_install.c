/* Exercise the Linux one-file updater against disposable synthetic files.
 * Include the implementation to call the real rollback path, without replacing
 * or launching the test runner itself. */
#define NX_XDG_DATA
#include "../src/nx_update_install.c"
#include <assert.h>

static NxFetch f;
void NxLog_Write(int channel, const char *fmt, ...) { (void)channel; (void)fmt; }
bool NxFetch_Stopped(NxFetch *fetch) { return SDL_AtomicGet(&fetch->stop) != 0; }

int main(int argc, char **argv)
{
    assert(argc == 3);
    assert(NxInstall_Start(argc, argv, 5) == NX_INSTALL_NOTHING);
    assert(NxInstall_Able());
    snprintf(f.path, sizeof(f.path), "%s", argv[2]);
    f.sha256 = getenv("CI_PAYLOAD_SHA");
    assert(f.sha256);
    if (strcmp(argv[1], "failed") == 0)
    {
        assert(!NxInstall_Swap(5, 6)); /* missing staged file */
        assert(NxInstall_Start(argc, argv, 5) == NX_INSTALL_FAILED);
        assert(NxInstall_Able());
        return 0;
    }
    assert(NxInstall_Stage(&f));
    assert(NxInstall_Swap(5, 6));
    assert(NxInstall_Start(argc, argv, 6) == NX_INSTALL_NEW);
    assert(!NxInstall_Able()); /* old copy must remain until confirm or rollback */
    if (strcmp(argv[1], "rollback") == 0)
    {
        assert(GoBack()); /* invoked by the production launcher on failed start */
        assert(NxInstall_Start(argc, argv, 5) == NX_INSTALL_FAILED);
    }
    else
        assert(NxInstall_Confirm());
    assert(NxInstall_Able());
    return 0;
}
