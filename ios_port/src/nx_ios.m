/*
 * The phone's services for the shared code (android_port/include/nx_android.h,
 * whose names are kept: they are a phone's, not only Android's), on iOS.
 */
#import <CoreHaptics/CoreHaptics.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <stdio.h>
#include <string.h>

#include "nx_android.h"
#include "nx_http.h"
#include "nx_ios.h"
#include "nx_platform.h"

/* ── Files ────────────────────────────────────────────────────────────── */

/* The app's Documents, which the Files app shows (Info.plist): the save can be
 * copied from there, or put back. */
const char *NxAndroid_DataDir(void)
{
    static char dir[1024];

    if (dir[0] == 0)
    {
        NSURL *documents = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory
                                                                inDomains:NSUserDomainMask].firstObject;

        snprintf(dir, sizeof(dir), "%s", documents.path.fileSystemRepresentation);
    }
    return dir;
}

FILE *NxAndroid_OpenAsset(const char *name)
{
    NSString *path = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@(name)];

    return fopen(path.fileSystemRepresentation, "rb");
}

void NxAndroid_Language(char *out, size_t size)
{
    snprintf(out, size, "%s", (NSLocale.preferredLanguages.firstObject ?: @"en").UTF8String);
}

/* No way to ask: the iPhones with three pixels a point have 460 of them an
 * inch, within a few (both of the Duo's screens as they are drawn); those
 * with two, 326. */
float NxAndroid_PixelsPerInch(void)
{
    CGFloat scale = NxIos_View().contentScaleFactor;

    if (UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad)
        return 264;
    return scale > 2.5 ? 460 : 326;
}

int NxAndroid_Controllers(void)
{
    return NxIos_Pads();
}

/* ── The player's file ────────────────────────────────────────────────── */

@interface NXPicker : NSObject <UIDocumentPickerDelegate>
@end

static NXPicker *sPicker;
static UIDocumentPickerViewController *sShown;
static int sPickState; /* 0 none yet, 1 chosen, -1 closed without one */
static char sPickPath[1024], sPickName[256];

@implementation NXPicker

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSURL *url = urls.firstObject;
    NSString *copy = [NSTemporaryDirectory() stringByAppendingPathComponent:@"picked.gba"];
    NSError *error = nil;
    BOOL scoped = [url startAccessingSecurityScopedResource];

    sShown = nil;
    [NSFileManager.defaultManager removeItemAtPath:copy error:nil];
    if (url != nil && [NSFileManager.defaultManager copyItemAtPath:url.path toPath:copy error:&error])
    {
        snprintf(sPickPath, sizeof(sPickPath), "%s", copy.fileSystemRepresentation);
        snprintf(sPickName, sizeof(sPickName), "%s", url.lastPathComponent.UTF8String);
        sPickState = 1;
    }
    else
    {
        NxLog_Write(NX_LOG_ERROR, "file: %s", error.localizedDescription.UTF8String ?: "none");
        sPickState = -1;
    }
    if (scoped)
        [url stopAccessingSecurityScopedResource];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller
{
    sShown = nil;
    sPickState = -1;
}

@end

bool NxAndroid_PickFile(void)
{
    UIViewController *over = NxIos_Controller();

    if (over == nil || over.presentedViewController != nil)
        return sShown != nil;
    sPickState = 0, sPickPath[0] = 0;
    sPicker = sPicker ?: [NXPicker new];
    sShown = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeItem ] asCopy:YES];
    sShown.delegate = sPicker;
    sShown.modalPresentationStyle = UIModalPresentationFormSheet;
    /* (Closed only by its buttons, which say so.) */
    sShown.modalInPresentation = YES;
    [over presentViewController:sShown animated:YES completion:nil];
    return true;
}

int NxAndroid_Picked(char *path, size_t pathSize, char *name, size_t nameSize)
{
    int state = sPickState;

    if (state > 0)
    {
        snprintf(path, pathSize, "%s", sPickPath);
        snprintf(name, nameSize, "%s", sPickName);
    }
    sPickState = 0; /* told once */
    return state;
}

void NxAndroid_PickCancel(void)
{
    [sShown dismissViewControllerAnimated:YES completion:nil];
    sShown = nil;
    sPickState = 0;
}

bool NxAndroid_IsPicked(const char *path)
{
    return path[0] != 0 && strcmp(path, sPickPath) == 0;
}

/* (An app cannot replace itself here: nx_update.c.) */
bool NxAndroid_Install(const char *path, const char *sha256)
{
    return false;
}

int NxAndroid_InstallAnswer(void)
{
    return -1;
}

/* ── Vibration ────────────────────────────────────────────────────────── */

static CHHapticEngine *sEngine;
static bool sEngineOn;

static bool EngineReady(void)
{
    NSError *error = nil;

    if (sEngine == nil)
    {
        sEngine = [[CHHapticEngine alloc] initAndReturnError:&error];
        sEngine.playsHapticsOnly = YES;
        sEngine.stoppedHandler = ^(CHHapticEngineStoppedReason reason) { sEngineOn = false; };
        sEngine.resetHandler = ^{ sEngineOn = false; };
    }
    if (sEngine != nil && !sEngineOn)
        sEngineOn = [sEngine startAndReturnError:&error];
    return sEngineOn;
}

int NxAndroid_RumbleKind(void)
{
    /* Knocks of its own, at a strength. */
    return CHHapticEngine.capabilitiesForHardware.supportsHaptics ? 3 : 0;
}

/* The controllers' own goes through SDL's calls (sdl_ios.m); the rest, here. */
int NxAndroid_RumbleRoute(char *pads, size_t size)
{
    if (size > 0)
        pads[0] = 0;
    return 0;
}

void NxAndroid_RumbleDevice(char *name, size_t size)
{
    snprintf(name, size, "iPhone");
}

void NxAndroid_RumbleStart(int where, int ms, int strength, int level)
{
    @autoreleasepool
    {
        float force = strength / 255.0f;
        NSError *error = nil;

        if (!EngineReady())
            return;
        CHHapticEventParameter *(^p)(CHHapticEventParameterID, float) = ^(CHHapticEventParameterID which, float value) {
            return [[CHHapticEventParameter alloc] initWithParameterID:which value:value];
        };
        /* The knock, and the body of the motor behind it. */
        CHHapticEvent *knock = [[CHHapticEvent alloc]
            initWithEventType:CHHapticEventTypeHapticTransient
                   parameters:@[ p(CHHapticEventParameterIDHapticIntensity, force), p(CHHapticEventParameterIDHapticSharpness, 0.45f) ]
                 relativeTime:0];
        CHHapticEvent *body = [[CHHapticEvent alloc]
            initWithEventType:CHHapticEventTypeHapticContinuous
                   parameters:@[ p(CHHapticEventParameterIDHapticIntensity, force * 0.55f), p(CHHapticEventParameterIDHapticSharpness, 0.2f) ]
                 relativeTime:0
                     duration:ms / 1000.0 * 0.7];
        CHHapticPattern *pattern = [[CHHapticPattern alloc] initWithEvents:@[ knock, body ] parameters:@[] error:&error];
        id<CHHapticPatternPlayer> player = pattern != nil ? [sEngine createPlayerWithPattern:pattern error:&error] : nil;

        [player startAtTime:CHHapticTimeImmediate error:&error];
    }
}

void NxAndroid_RumbleEnd(void)
{
    /* (A knock plays out: it is a tenth of a second.) */
}

void NxAndroid_RumbleStop(void)
{
    [sEngine stopWithCompletionHandler:nil];
    sEngineOn = false;
}

/* ── HTTPS (nx_http.h) ────────────────────────────────────────────────── */

/* One request: NSURLSession's blocks, on its queue, taken here by the
 * download's thread, which so can stop at any moment. */
@interface NXRequest : NSObject <NSURLSessionDataDelegate>
@property(nonatomic) NSCondition *lock;
@property(nonatomic) NSMutableArray<NSData *> *blocks;
@property(nonatomic) NSHTTPURLResponse *answer;
@property(nonatomic) NSError *error;
@property(nonatomic) BOOL done;
@end

@implementation NXRequest

- (instancetype)init
{
    if ((self = [super init]))
    {
        _lock = [NSCondition new];
        _blocks = [NSMutableArray array];
    }
    return self;
}

- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task
    didReceiveResponse:(NSURLResponse *)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completion
{
    [self.lock lock];
    if ([response isKindOfClass:NSHTTPURLResponse.class])
        self.answer = (NSHTTPURLResponse *)response;
    [self.lock signal];
    [self.lock unlock];
    completion(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveData:(NSData *)data
{
    [self.lock lock];
    [self.blocks addObject:data];
    [self.lock signal];
    [self.lock unlock];
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error
{
    [self.lock lock];
    self.error = error;
    self.done = YES;
    [self.lock signal];
    [self.lock unlock];
}

@end

static bool TellHead(const NxHttpSink *sink, NSHTTPURLResponse *answer)
{
    int64_t from = 0, size = answer.expectedContentLength;
    long long first = 0, last = 0, whole = 0;
    NSString *range = [answer valueForHTTPHeaderField:@"Content-Range"];

    if (answer.statusCode == 206 && range != nil)
    {
        int found = sscanf(range.UTF8String, "bytes %lld-%lld/%lld", &first, &last, &whole);
        from = found >= 1 ? first : 0;
        size = found == 3 ? whole : -1;
    }
    return sink->head(sink->context, (int)answer.statusCode, from, size > 0 ? size : -1);
}

int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink)
{
    int result = -1;

    @autoreleasepool
    {
        NSURL *address = [NSURL URLWithString:@(url)];
        NSURLSessionConfiguration *configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
        NXRequest *request = [NXRequest new];
        NSMutableURLRequest *asked;
        NSURLSession *session;
        bool told = false;

        if (address == nil || (!test && ![address.scheme isEqualToString:@"https"]))
            return NX_HTTP_CONNECTION;
        asked = [NSMutableURLRequest requestWithURL:address cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                    timeoutInterval:30];
        if (from > 0)
            [asked setValue:[NSString stringWithFormat:@"bytes=%lld-", (long long)from] forHTTPHeaderField:@"Range"];
        /* As it is: its size and its places are the file's. */
        [asked setValue:@"identity" forHTTPHeaderField:@"Accept-Encoding"];
        session = [NSURLSession sessionWithConfiguration:configuration delegate:request delegateQueue:nil];
        [[session dataTaskWithRequest:asked] resume];
        while (result < 0)
        {
            @autoreleasepool
            {
                NSArray<NSData *> *blocks;
                NSHTTPURLResponse *answer;
                NSError *error;
                BOOL done;

                [request.lock lock];
                if (request.blocks.count == 0 && !request.done && (told || request.answer == nil))
                    [request.lock waitUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.25]];
                blocks = [request.blocks copy];
                [request.blocks removeAllObjects];
                answer = request.answer, error = request.error, done = request.done;
                [request.lock unlock];

                if (!sink->going(sink->context))
                    result = NX_HTTP_STOPPED;
                if (result < 0 && !told && answer != nil)
                {
                    told = true;
                    if (!TellHead(sink, answer))
                        result = NX_HTTP_STOPPED;
                }
                for (NSData *block in blocks)
                    if (result < 0 && !sink->data(sink->context, block.bytes, block.length))
                        result = NX_HTTP_STOPPED;
                if (result < 0 && done)
                {
                    bool date = error.code == NSURLErrorServerCertificateHasBadDate
                                || error.code == NSURLErrorServerCertificateNotYetValid;

                    if (error == nil)
                        result = told ? NX_HTTP_DONE : NX_HTTP_CONNECTION;
                    else
                    {
                        NxLog_Write(NX_LOG_INFO, "download: %s", error.localizedDescription.UTF8String);
                        result = date && NxHttp_BlameClock(-1, true) ? NX_HTTP_DATE : NX_HTTP_CONNECTION;
                    }
                }
            }
        }
        [session invalidateAndCancel];
    }
    return result;
}
