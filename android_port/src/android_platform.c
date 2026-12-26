/*
 * Android services for nx_platform.c (nx_android.h): the APK's assets as
 * stdio streams, the data folder, the language and the screen's density.
 */
#define _BSD_SOURCE /* funopen */
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <jni.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL.h>
#include <SDL_system.h>

#include "nx_android.h"
#include "nx_http.h"
#include "nx_platform.h"

static AAssetManager *sAssets;
static jobject sAssetsRef; /* keeps the Java AssetManager alive */

static AAssetManager *Assets(void)
{
    JNIEnv *env;
    jobject activity, assets;
    jclass cls;
    jmethodID getAssets;

    if (sAssets != NULL)
        return sAssets;
    env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    activity = (jobject)SDL_AndroidGetActivity();
    if (env == NULL || activity == NULL)
        return NULL;
    cls = (*env)->GetObjectClass(env, activity);
    getAssets = (*env)->GetMethodID(env, cls, "getAssets", "()Landroid/content/res/AssetManager;");
    assets = (*env)->CallObjectMethod(env, activity, getAssets);
    if (assets != NULL)
    {
        sAssetsRef = (*env)->NewGlobalRef(env, assets);
        sAssets = AAssetManager_fromJava(env, sAssetsRef);
        (*env)->DeleteLocalRef(env, assets);
    }
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, activity);
    return sAssets;
}

static int AssetRead(void *cookie, char *buf, int size)
{
    return AAsset_read((AAsset *)cookie, buf, (size_t)size);
}

static fpos_t AssetSeek(void *cookie, fpos_t offset, int whence)
{
    return (fpos_t)AAsset_seek((AAsset *)cookie, (off_t)offset, whence);
}

static int AssetClose(void *cookie)
{
    AAsset_close((AAsset *)cookie);
    return 0;
}

FILE *NxAndroid_OpenAsset(const char *name)
{
    AAssetManager *manager = Assets();
    AAsset *asset;
    FILE *f;

    if (manager == NULL)
        return NULL;
    /* RANDOM: the packs are stored uncompressed (build.gradle), so this
     * maps them rather than inflating. */
    asset = AAssetManager_open(manager, name, AASSET_MODE_RANDOM);
    if (asset == NULL)
        return NULL;
    f = funopen(asset, AssetRead, NULL, AssetSeek, AssetClose);
    if (f == NULL)
        AAsset_close(asset);
    return f;
}

const char *NxAndroid_DataDir(void)
{
    static char dir[512];
    const char *path;

    if (dir[0] != 0)
        return dir;
    path = (SDL_AndroidGetExternalStorageState() & SDL_ANDROID_EXTERNAL_STORAGE_WRITE)
               ? SDL_AndroidGetExternalStoragePath()
               : NULL;
    if (path == NULL)
        path = SDL_AndroidGetInternalStoragePath();
    snprintf(dir, sizeof(dir), "%s", path != NULL ? path : ".");
    return dir;
}

void NxAndroid_Language(char *out, size_t size)
{
    SDL_Locale *locales = SDL_GetPreferredLocales();

    out[0] = 0;
    if (locales != NULL && locales[0].language != NULL)
        snprintf(out, size, "%s%s%s", locales[0].language, locales[0].country != NULL ? "-" : "",
                 locales[0].country != NULL ? locales[0].country : "");
    SDL_free(locales);
}

float NxAndroid_PixelsPerInch(void)
{
    float ddpi = 0, hdpi = 0, vdpi = 0;

    if (SDL_GetDisplayDPI(0, &ddpi, &hdpi, &vdpi) != 0)
        return 160;
    return hdpi > 0 ? (hdpi + vdpi) / 2 : ddpi > 0 ? ddpi : 160;
}

/* PinballActivity's methods without arguments, their answer a number or a
 * text. */
static int Ask(const char *method, const char *signature, char *out, size_t size)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject activity;
    jmethodID id;
    int answer = 0;

    if (out != NULL)
        out[0] = 0;
    if (env == NULL || (*env)->PushLocalFrame(env, 8) != 0)
        return -1;
    activity = (jobject)SDL_AndroidGetActivity();
    id = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), method, signature);
    if (out != NULL)
    {
        jstring text = (jstring)(*env)->CallObjectMethod(env, activity, id);
        const char *chars = text != NULL ? (*env)->GetStringUTFChars(env, text, NULL) : NULL;

        snprintf(out, size, "%s", chars != NULL ? chars : "");
        if (chars != NULL)
            (*env)->ReleaseStringUTFChars(env, text, chars);
    }
    else if (strcmp(signature, "()I") == 0)
        answer = (*env)->CallIntMethod(env, activity, id);
    else
        (*env)->CallVoidMethod(env, activity, id);
    if ((*env)->ExceptionCheck(env))
    {
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
        answer = -1;
    }
    (*env)->DeleteLocalRef(env, activity);
    (*env)->PopLocalFrame(env, NULL);
    return answer;
}

int NxAndroid_Controllers(void)
{
    return Ask("controllers", "()I", NULL, 0);
}

bool NxAndroid_PickFile(void)
{
    return Ask("pickFile", "()V", NULL, 0) == 0;
}

void NxAndroid_PickCancel(void)
{
    Ask("pickCancel", "()V", NULL, 0);
}

int NxAndroid_Picked(char *path, size_t pathSize, char *name, size_t nameSize)
{
    int state = Ask("picked", "()I", NULL, 0);

    if (state > 0)
    {
        Ask("pickedPath", "()Ljava/lang/String;", path, pathSize);
        Ask("pickedName", "()Ljava/lang/String;", name, nameSize);
    }
    return state;
}

bool NxAndroid_IsPicked(const char *path)
{
    char picked[1024];

    Ask("pickedPath", "()Ljava/lang/String;", picked, sizeof(picked));
    return path[0] != 0 && strcmp(path, picked) == 0;
}

#ifdef ROM_IMPORT
bool NxAndroid_Install(const char *path, const char *sha256)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject activity;
    jmethodID id;
    bool good;

    if (env == NULL || (*env)->PushLocalFrame(env, 8) != 0)
        return false;
    activity = (jobject)SDL_AndroidGetActivity();
    id = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), "installUpdate",
                             "(Ljava/lang/String;Ljava/lang/String;)V");
    if (id != NULL)
        (*env)->CallVoidMethod(env, activity, id, (*env)->NewStringUTF(env, path), (*env)->NewStringUTF(env, sha256));
    good = !(*env)->ExceptionCheck(env);
    (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, activity);
    (*env)->PopLocalFrame(env, NULL);
    return good;
}

int NxAndroid_InstallAnswer(void)
{
    return Ask("installAnswer", "()I", NULL, 0);
}

/* nx_http.h by Java's HttpURLConnection (ModelsDownload.java): libcurl is not
 * part of Android. */
int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink)
{
    enum { BLOCK = 64 * 1024 };
    static jbyte block[BLOCK];
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject activity, download;
    jclass cls;
    jmethodID open, next, meaning, closeIt;
    int result = -1;

    if (env == NULL || (*env)->PushLocalFrame(env, 16) != 0)
        return NX_HTTP_CONNECTION;
    activity = (jobject)SDL_AndroidGetActivity();
    open = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), "openDownload",
                               "(Ljava/lang/String;JZ)Ldev/zallax/pinball/ModelsDownload;");
    download = (*env)->CallObjectMethod(env, activity, open, (*env)->NewStringUTF(env, url), (jlong)from, (jboolean)test);
    (*env)->DeleteLocalRef(env, activity);
    if (download == NULL || (*env)->ExceptionCheck(env))
    {
        (*env)->ExceptionClear(env);
        (*env)->PopLocalFrame(env, NULL);
        return NX_HTTP_CONNECTION;
    }
    cls = (*env)->GetObjectClass(env, download);
    next = (*env)->GetMethodID(env, cls, "next", "()[B");
    meaning = (*env)->GetMethodID(env, cls, "meaning", "([B)I");
    closeIt = (*env)->GetMethodID(env, cls, "close", "()V");
    while (result < 0)
    {
        jbyteArray bytes = (jbyteArray)(*env)->CallObjectMethod(env, download, next);
        jsize n = bytes != NULL ? (*env)->GetArrayLength(env, bytes) : 0;

        if (!sink->going(sink->context))
            result = NX_HTTP_STOPPED;
        else if (n > 0 && n <= BLOCK)
        {
            (*env)->GetByteArrayRegion(env, bytes, 0, n, block);
            if (!sink->data(sink->context, block, (size_t)n))
                result = NX_HTTP_STOPPED;
        }
        else if (bytes != NULL)
        {
            int what = (*env)->CallIntMethod(env, download, meaning, bytes);

            if (what == 1)
                result = NX_HTTP_DONE;
            else if (what == 2)
                result = NX_HTTP_CONNECTION;
            else if (what == 3)
                result = NX_HTTP_DATE;
            else if (!sink->head(sink->context,
                                 (*env)->GetIntField(env, download, (*env)->GetFieldID(env, cls, "status", "I")),
                                 (*env)->GetLongField(env, download, (*env)->GetFieldID(env, cls, "from", "J")),
                                 (*env)->GetLongField(env, download, (*env)->GetFieldID(env, cls, "size", "J"))))
                result = NX_HTTP_STOPPED;
        }
        (*env)->DeleteLocalRef(env, bytes);
    }
    (*env)->CallVoidMethod(env, download, closeIt);
    (*env)->PopLocalFrame(env, NULL);
    return result;
}
#endif

/* ── Rumble: Android's vibrators (Rumble.java, through PinballActivity) ── */

int NxAndroid_RumbleKind(void)
{
    return Ask("rumbleKind", "()I", NULL, 0);
}

int NxAndroid_RumbleRoute(char *pads, size_t size)
{
    int route = Ask("rumbleRoute", "()I", NULL, 0);

    Ask("rumblePads", "()Ljava/lang/String;", pads, size);
    return route < 0 ? 0 : route;
}

void NxAndroid_RumbleDevice(char *name, size_t size)
{
    Ask("rumbleDevice", "()Ljava/lang/String;", name, size);
}

void NxAndroid_RumbleStart(int where, int ms, int strength, int level)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject activity;
    jmethodID id;

    if (env == NULL || (*env)->PushLocalFrame(env, 4) != 0)
        return;
    activity = (jobject)SDL_AndroidGetActivity();
    id = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), "rumbleStart", "(IIII)V");
    if (id != NULL)
        (*env)->CallVoidMethod(env, activity, id, (jint)where, (jint)ms, (jint)strength, (jint)level);
    if ((*env)->ExceptionCheck(env))
        (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

void NxAndroid_RumbleEnd(void)
{
    Ask("rumbleEnd", "()V", NULL, 0);
}

void NxAndroid_RumbleStop(void)
{
    Ask("rumbleStop", "()V", NULL, 0);
}
