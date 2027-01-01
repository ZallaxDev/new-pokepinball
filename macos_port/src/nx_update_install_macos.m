/*
 * macOS counterpart to nx_update_install.c. The signed manifest authenticates
 * the DMG; the private copy is summed again before mounting, and the copied
 * bundle is validated before it is exchanged with the installed bundle.
 * No privileged helper, shell, quarantine changes or writes to the data
 * directory other than the updater's existing download.
 */
#import <Foundation/Foundation.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "nx_platform.h"
#include "nx_update_install.h"

static NSString *sApp, *sWork, *sIdentifier;
static char **sArgv;
static int sLock = -1, sCode;
static bool sSwapped;
extern char **environ;

static NSString *Path(NSString *name)
{
    return [sWork stringByAppendingPathComponent:name];
}

static bool Exists(NSString *path)
{
    struct stat st;
    return lstat(path.fileSystemRepresentation, &st) == 0;
}

/* Only operate on the updater's own private, real directory. A foreign
 * directory, link, or uncertain prior transaction is never overwritten. */
static bool PrivateWork(void)
{
    struct stat st;
    return sWork != nil && lstat(sWork.fileSystemRepresentation, &st) == 0
           && S_ISDIR(st.st_mode) && st.st_uid == geteuid() && (st.st_mode & 077) == 0;
}

static bool Lock(bool create)
{
    if (!PrivateWork() || sLock >= 0)
        return false;
    int fd = open(Path(@"lock").fileSystemRepresentation,
                  O_RDWR | O_NOFOLLOW | O_CLOEXEC | (create ? O_CREAT | O_EXCL : 0), 0600);
    struct stat st;
    if (fd < 0)
        return false;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid()
        || st.st_nlink != 1 || flock(fd, LOCK_EX | LOCK_NB) != 0)
    {
        close(fd);
        return false;
    }
    sLock = fd;
    return true;
}

static void Unlock(void)
{
    if (sLock >= 0)
        close(sLock), sLock = -1;
}

static bool ReadState(char phase[16], int *from, int *to)
{
    char extra;
    int fd = open(Path(@"state").fileSystemRepresentation, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return false;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > 128)
    {
        close(fd);
        return false;
    }
    FILE *f = fdopen(fd, "r");
    if (f == NULL)
    {
        close(fd);
        return false;
    }
    bool good = fscanf(f, "%15s %9d %9d %c", phase, from, to, &extra) == 3
                && *from > 0 && (*to > *from || (strcmp(phase, "staging") == 0 && *to == 0))
                && (strcmp(phase, "staging") == 0 || strcmp(phase, "staged") == 0
                    || strcmp(phase, "installing") == 0 || strcmp(phase, "failed") == 0);
    fclose(f);
    return good;
}

static bool WriteState(const char *phase, int from, int to)
{
    if (sLock < 0)
        return false;
    NSString *tmpPath = Path(@"state.tmp"), *statePath = Path(@"state");
    const char *tmp = tmpPath.fileSystemRepresentation;
    const char *state = statePath.fileSystemRepresentation;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    FILE *f = fdopen(fd, "w");
    bool good = false;
    if (f != NULL)
    {
        good = fprintf(f, "%s %d %d\n", phase, from, to) > 0;
        good = fflush(f) == 0 && good;
        good = fsync(fd) == 0 && good;
        good = fclose(f) == 0 && good;
    }
    else
        close(fd);
    good = good && rename(tmp, state) == 0;
    if (!good)
        unlink(tmp);
    else
    {
        int dir = open(sWork.fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
        if (dir >= 0)
        {
            (void)fsync(dir);
            close(dir);
        }
    }
    return good;
}

/* Do not trust a cached NSBundle after exchanging the directories. Read the
 * plist anew; require the same bundle identity, an actual executable and
 * a positive decimal build code. */
static int BundleCode(NSString *app)
{
    struct stat st;
    if (lstat(app.fileSystemRepresentation, &st) != 0 || !S_ISDIR(st.st_mode))
        return 0;
    NSDictionary *p = [NSDictionary dictionaryWithContentsOfFile:[app stringByAppendingPathComponent:@"Contents/Info.plist"]];
    NSString *identifier = p[@"CFBundleIdentifier"];
    NSString *executable = p[@"CFBundleExecutable"];
    NSString *code = p[@"CFBundleVersion"];
    if (![identifier isKindOfClass:NSString.class] || ![identifier isEqualToString:sIdentifier]
        || ![executable isKindOfClass:NSString.class] || ![executable isEqualToString:@"pinballnx"]
        || ![code isKindOfClass:NSString.class] || code.length == 0 || code.length > 9
        || [code rangeOfCharacterFromSet:[[NSCharacterSet characterSetWithCharactersInString:@"0123456789"] invertedSet]].location != NSNotFound)
        return 0;
    NSString *binary = [app stringByAppendingPathComponent:@"Contents/MacOS/pinballnx"];
    if (lstat(binary.fileSystemRepresentation, &st) != 0 || !S_ISREG(st.st_mode)
        || access(binary.fileSystemRepresentation, X_OK) != 0)
        return 0;
    return code.intValue;
}

/* No shell or interpolated command lines. All tools are macOS system tools;
 * stdin is closed to prevent interactive commands blocking the update. */
static bool Run(NSString *tool, NSArray<NSString *> *args, NxFetch *fetch)
{
    NSTask *task = [[NSTask alloc] init];
    task.executableURL = [NSURL fileURLWithPath:tool];
    task.arguments = args;
    task.standardInput = [NSFileHandle fileHandleWithNullDevice];
    task.standardOutput = [NSFileHandle fileHandleWithNullDevice];
    task.standardError = [NSFileHandle fileHandleWithNullDevice];
    NSError *error = nil;
    if (![task launchAndReturnError:&error])
        return false;
    /* The normal DMG is small. Bound external commands even if the OS
     * helper stops answering; cancellation never reaches the swap. */
    double deadline = [NSProcessInfo processInfo].systemUptime + 180;
    while (task.running && [NSProcessInfo processInfo].systemUptime < deadline
           && (fetch == NULL || !NxFetch_Stopped(fetch)))
        usleep(50000);
    if (task.running)
    {
        [task terminate];
        for (int i = 0; i < 20 && task.running; ++i)
            usleep(50000);
        if (task.running)
            kill(task.processIdentifier, SIGKILL);
        [task waitUntilExit];
        return false;
    }
    return task.terminationStatus == 0;
}

static bool Mounted(void)
{
    struct statfs fs;
    char actual[PATH_MAX];
    const char *mount = Path(@"mount").fileSystemRepresentation;
    return realpath(mount, actual) != NULL && statfs(actual, &fs) == 0
           && strcmp(fs.f_mntonname, actual) == 0;
}

static bool Unmount(void)
{
    return !Mounted() || (Run(@"/usr/bin/hdiutil", @[@"detach", Path(@"mount")], NULL) && !Mounted());
}

/* Remove only files we own, never recursively remove a mount point. Keep the
 * marker and lock if cleanup cannot finish, so a later start can retry. */
static bool Clean(void)
{
    if (sLock < 0 || !PrivateWork() || !Unmount())
        return false;
    if (Exists(Path(@"mount")) && rmdir(Path(@"mount").fileSystemRepresentation) != 0)
        return false;
    NSFileManager *fm = NSFileManager.defaultManager;
    if (Exists(Path(@"staged.app")) && ![fm removeItemAtPath:Path(@"staged.app") error:NULL])
        return false;
    if (Exists(Path(@"image.dmg")) && unlink(Path(@"image.dmg").fileSystemRepresentation) != 0)
        return false;
    if (Exists(Path(@"state.tmp")) && unlink(Path(@"state.tmp").fileSystemRepresentation) != 0)
        return false;
    if (Exists(Path(@"state")) && unlink(Path(@"state").fileSystemRepresentation) != 0)
        return false;
    if (unlink(Path(@"lock").fileSystemRepresentation) != 0)
        return false;
    return rmdir(sWork.fileSystemRepresentation) == 0;
}

static bool Exchange(void)
{
    /* Atomic directory exchange on the same filesystem. If the filesystem
     * cannot do this, fail rather than leave a gap at the original path. */
    return renameatx_np(AT_FDCWD, sApp.fileSystemRepresentation, AT_FDCWD,
                        Path(@"staged.app").fileSystemRepresentation, RENAME_SWAP) == 0;
}

NxInstallFound NxInstall_Start(int argc, char **argv, int code)
{
    @autoreleasepool
    {
        (void)argc;
        sArgv = argv;
        sCode = code;
        NSBundle *bundle = NSBundle.mainBundle;
        NSString *app = bundle.bundlePath.stringByResolvingSymlinksInPath;
        sIdentifier = bundle.bundleIdentifier;
        if (![[app.pathExtension lowercaseString] isEqualToString:@"app"] || sIdentifier.length == 0
            || BundleCode(app) != code)
            return NX_INSTALL_NOTHING;
        sApp = app;
        sWork = [app.stringByDeletingLastPathComponent
                 stringByAppendingPathComponent:[NSString stringWithFormat:@".%@.update", app.lastPathComponent]];
        if (!Lock(false))
            return NX_INSTALL_NOTHING;
        char phase[16];
        int from, to;
        NxInstallFound found = NX_INSTALL_NOTHING;
        if (ReadState(phase, &from, &to))
        {
            if (code == to && strcmp(phase, "installing") == 0)
                found = NX_INSTALL_NEW;
            else if (code == from)
            {
                /* Exchange had not happened, or the previous version was
                 * restored; the installed bundle is the original. */
                (void)Clean();
                found = NX_INSTALL_FAILED;
            }
        }
        Unlock();
        return found;
    }
}

bool NxInstall_Able(void)
{
    @autoreleasepool
    {
        /* Only use the atomic exchange on the normal local filesystems.
         * Network, read-only, translocated and unsupported installs fall
         * back to the release page before downloading anything. */
        struct statfs fs;
        id supportsSwap = nil;
        NSURL *parent = [NSURL fileURLWithPath:sApp.stringByDeletingLastPathComponent ?: @"/"];
        return sApp != nil && !Exists(sWork) && BundleCode(sApp) == sCode
               && statfs(parent.fileSystemRepresentation, &fs) == 0 && (fs.f_flags & MNT_LOCAL)
               && !(fs.f_flags & MNT_RDONLY) && strcmp(fs.f_fstypename, "apfs") == 0
               && [parent getResourceValue:&supportsSwap forKey:NSURLVolumeSupportsSwapRenamingKey error:NULL]
               && [supportsSwap isKindOfClass:NSNumber.class] && [supportsSwap boolValue]
               && access(parent.fileSystemRepresentation, W_OK | X_OK) == 0;
    }
}

bool NxInstall_Stage(NxFetch *f)
{
    @autoreleasepool
    {
        if (!NxInstall_Able() || mkdir(sWork.fileSystemRepresentation, 0700) != 0 || !Lock(true))
        {
            SDL_AtomicSet(&f->error, NX_GET_DISK);
            return false;
        }
        bool good = WriteState("staging", sCode, 0);
        NxGetError why = NX_GET_DISK;
        NSString *image = Path(@"image.dmg");
        NSString *mount = Path(@"mount");
        NSString *candidate = Path(@"staged.app");
        NSString *source = [mount stringByAppendingPathComponent:@"New Pokepinball.app"];
        int next = 0;
        NSString *download = [NSString stringWithUTF8String:f->path];
        if (good)
            good = download != nil && [NSFileManager.defaultManager copyItemAtPath:download toPath:image error:NULL];
        if (good)
        {
            NxSha256 sum;
            char hex[65];
            FILE *in = fopen(image.fileSystemRepresentation, "rb");
            why = NX_GET_WRONG;
            good = in != NULL && NxFetch_FileSize(image.fileSystemRepresentation) == f->size
                   && NxFetch_Sum(f, in, &sum);
            if (in != NULL)
                fclose(in);
            if (good)
            {
                NxSha256_Hex(&sum, hex);
                good = strcmp(hex, f->sha256) == 0;
            }
        }
        if (good && !NxFetch_Stopped(f))
            good = mkdir(mount.fileSystemRepresentation, 0700) == 0
                   && Run(@"/usr/bin/hdiutil", @[@"attach", @"-readonly", @"-nobrowse", @"-noautoopen",
                                                @"-mountpoint", mount, image], f) && Mounted();
        else
            good = false;
        if (good)
        {
            next = BundleCode(source);
            good = next > sCode
                   && Run(@"/usr/bin/ditto", @[source, candidate], f)
                   && BundleCode(candidate) == next
                   && Run(@"/usr/bin/codesign", @[@"--verify", @"--deep", @"--strict", candidate], f);
        }
        good = Unmount() && good && !NxFetch_Stopped(f);
        if (good)
            good = WriteState("staged", sCode, next);
        if (!good)
        {
            (void)Clean();
            Unlock();
            if (!NxFetch_Stopped(f))
                SDL_AtomicSet(&f->error, why);
            return false;
        }
        /* Keep the verified download available on failure; DropPackages
         * removes it only once the newer version has started. */
        return true;
    }
}

bool NxInstall_Swap(int from, int to)
{
    @autoreleasepool
    {
        char phase[16];
        int oldCode, newCode;
        sSwapped = sLock >= 0 && ReadState(phase, &oldCode, &newCode)
                   && strcmp(phase, "staged") == 0 && oldCode == from && newCode == to
                   && BundleCode(sApp) == from && BundleCode(Path(@"staged.app")) == to
                   && WriteState("installing", from, to) && Exchange();
        if (!sSwapped && sLock >= 0)
            (void)WriteState("failed", from, to);
        Unlock();
        NxLog_Write(sSwapped ? NX_LOG_INFO : NX_LOG_ERROR, "update: macOS bundle exchange %s",
                    sSwapped ? "complete" : "failed");
        return sSwapped;
    }
}

bool NxInstall_Confirm(void)
{
    @autoreleasepool
    {
        if (!Exists(sWork))
            return true;
        if (!Lock(false))
            return false;
        char phase[16];
        int from, to;
        bool good = ReadState(phase, &from, &to) && strcmp(phase, "installing") == 0
                    && sCode == to && BundleCode(sApp) == to && Clean();
        Unlock();
        return good;
    }
}

static bool RollBack(void)
{
    if (!Lock(false))
        return false;
    char phase[16];
    int from, to;
    bool good = ReadState(phase, &from, &to) && strcmp(phase, "installing") == 0
                && BundleCode(sApp) == to && BundleCode(Path(@"staged.app")) == from && Exchange();
    if (good)
        (void)WriteState("failed", from, to);
    Unlock();
    return good;
}

void NxInstall_Launch(void)
{
    @autoreleasepool
    {
        if (sApp == nil)
            return;
        NSString *binary = [sApp stringByAppendingPathComponent:@"Contents/MacOS/pinballnx"];
        if (!sSwapped)
        {
            execv(binary.fileSystemRepresentation, sArgv);
            return;
        }
        pid_t child;
        int status;
        bool started = posix_spawn(&child, binary.fileSystemRepresentation, NULL, NULL, sArgv, environ) == 0;
        double deadline = [NSProcessInfo processInfo].systemUptime + 180;
        while (started && Exists(Path(@"state")) && [NSProcessInfo processInfo].systemUptime < deadline)
        {
            pid_t result = waitpid(child, &status, WNOHANG);
            if (result == child || (result < 0 && errno != EINTR))
            {
                started = false;
                break;
            }
            usleep(100000);
        }
        /* The child is still running but not yet confirmed: do not kill
         * it or delete the old bundle. It can confirm later. */
        if (!started && Exists(Path(@"state")) && RollBack())
            execv(binary.fileSystemRepresentation, sArgv);
    }
}
