/*
 * The remastered soundtrack (nx_music.h, MUSIC.md).
 *
 * music.pack (scripts/music_pack.py): "NXM1", u32 count, then per song 24
 * bytes, little endian: u16 song, u16 flags (bit 0: it loops), u32 loop start,
 * u32 loop end (frames of the recording: at the end it goes on from the
 * start), f32 gain, u32 offset and u32 size of its Ogg Vorbis file in the
 * pack. The files follow.
 *
 * A thread of its own decodes the song being played into a ring a little
 * ahead (the files are read and their loops sought there, never on the
 * game's thread), and the game's audio, once a frame, takes from the ring
 * what that frame needs, converted to the game's rate. A song that is not
 * decoded yet when it starts begins a frame or two late; nothing waits.
 * (Only NxMusic_WaitForDecoder's runs do: how late depends on how busy the
 * computer is, and a song that began late is late to its end.)
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "nx_music.h"
#include "nx_platform.h"
#include "nx_settings.h"

#if defined(NX_MUSIC_VORBISFILE)
#define OV_EXCLUDE_STATIC_CALLBACKS   /* unused, and a warning in its header */
#include <vorbis/vorbisfile.h>
#define HAVE_DECODER 1
#elif defined(NX_MUSIC_STB)
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_COMMENTS
#define STB_VORBIS_NO_INTEGER_CONVERSION /* and its macros L, C, R */
#include <stb_vorbis.c>   /* third_party/stb_vorbis */
#define HAVE_DECODER 1
#endif

enum
{
    MAX_TRACKS = 128,
    RING = 1 << 15,   /* frames decoded ahead: 0.68 s at 48 kHz */
    CHUNK = 2048,     /* frames the thread decodes at a time */
    TAPS = 16,        /* the conversion to the game's rate (as nx_platform.c's) */
    PHASES = 256,
    IN_MAX = 4096,    /* frames of the recording one game frame may take */
};

typedef struct
{
    uint16_t song, flags;
    uint32_t loopStart, loopEnd;
    float gain;
    uint32_t offset, size;
    int rate; /* 0 until first opened */
} Track;

static Track sTracks[MAX_TRACKS];
static int sCount;
static bool sLoaded;
static bool sWaits; /* NxMusic_WaitForDecoder */

/* Shared with the thread, under sLock. */
static struct
{
    SDL_mutex *lock;
    SDL_sem *wake;
    SDL_cond *decoded; /* the thread got further (WaitDecoded's) */
    SDL_Thread *thread;
    bool quit;
    int want;          /* the track wanted, -1: none */
    unsigned wantGen;  /* one more for every start */
    unsigned haveGen;  /* the start the ring's frames belong to */
    int rate;          /* their rate (0 until the track is open) */
    bool ended;        /* the recording has no more (one that does not loop) */
    bool failed[MAX_TRACKS];
    unsigned rd, wr;   /* frames taken and written, mod 2^32 */
    int16_t ring[RING * 2];
} M;

/* ---- decoding (the thread's) ---- */

#ifdef HAVE_DECODER
/* One song's file within the pack. */
typedef struct
{
    FILE *f;
    long start, size, pos;
#if defined(NX_MUSIC_VORBISFILE)
    OggVorbis_File vf;
#else
    stb_vorbis *v;
#endif
    int channels, rate;
} Decoder;

#if defined(NX_MUSIC_VORBISFILE)
static size_t SectionRead(void *out, size_t size, size_t count, void *user)
{
    Decoder *d = user;
    size_t want = size * count, got;

    if ((long)want > d->size - d->pos)
        want = (size_t)(d->size - d->pos);
    got = want ? fread(out, 1, want, d->f) : 0;
    d->pos += (long)got;
    return size ? got / size : 0;
}

static int SectionSeek(void *user, ogg_int64_t offset, int whence)
{
    Decoder *d = user;
    long to = whence == SEEK_SET ? (long)offset : whence == SEEK_CUR ? d->pos + (long)offset : d->size + (long)offset;

    if (to < 0 || to > d->size || fseek(d->f, d->start + to, SEEK_SET) != 0)
        return -1;
    d->pos = to;
    return 0;
}

static long SectionTell(void *user)
{
    return ((Decoder *)user)->pos;
}
#endif

static bool DecoderOpen(Decoder *d, FILE *f, const Track *t)
{
    memset(d, 0, sizeof(*d));
    d->f = f, d->start = (long)t->offset, d->size = (long)t->size;
    if (fseek(f, d->start, SEEK_SET) != 0)
        return false;
#if defined(NX_MUSIC_VORBISFILE)
    {
        ov_callbacks io = {SectionRead, SectionSeek, NULL, SectionTell};
        vorbis_info *info;

        if (ov_open_callbacks(d, &d->vf, NULL, 0, io) != 0)
            return false;
        info = ov_info(&d->vf, -1);
        d->channels = info->channels, d->rate = (int)info->rate;
    }
#else
    {
        int error;
        stb_vorbis_info info;

        d->v = stb_vorbis_open_file_section(f, 0, &error, NULL, (unsigned)t->size);
        if (d->v == NULL)
            return false;
        info = stb_vorbis_get_info(d->v);
        d->channels = info.channels, d->rate = (int)info.sample_rate;
    }
#endif
    if (d->channels < 1 || d->channels > 2 || d->rate < 8000 || d->rate > 96000)
    {
#if defined(NX_MUSIC_VORBISFILE)
        ov_clear(&d->vf);
#else
        stb_vorbis_close(d->v);
#endif
        return false;
    }
    return true;
}

static void DecoderClose(Decoder *d)
{
#if defined(NX_MUSIC_VORBISFILE)
    ov_clear(&d->vf);
#else
    stb_vorbis_close(d->v);
#endif
}

/* Up to frames stereo frames; 0 at the end, < 0 on an error. */
static int DecoderRead(Decoder *d, int16_t *stereo, int frames)
{
    int got;

#if defined(NX_MUSIC_VORBISFILE)
    {
        int section;
        long bytes;

        do /* a hole (a page lost) is passed over, as players do */
            bytes = ov_read(&d->vf, (char *)stereo, frames * d->channels * 2, 0, 2, 1, &section);
        while (bytes == OV_HOLE);

        if (bytes < 0)
            return -1;
        got = (int)(bytes / (2 * d->channels));
    }
#else
    {
        float pcm[2 * 1024];

        got = 0;
        while (got < frames)
        {
            int want = frames - got < 1024 ? frames - got : 1024;
            int n = stb_vorbis_get_samples_float_interleaved(d->v, d->channels, pcm, want * d->channels);

            if (n <= 0)
                break;
            for (int i = 0; i < n * d->channels; i++)
            {
                float v = pcm[i] * 32767.0f;
                stereo[got * d->channels + i] = (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
            }
            got += n;
        }
    }
#endif
    if (d->channels == 1)
        for (int i = got - 1; i >= 0; i--)
            stereo[i * 2] = stereo[i * 2 + 1] = stereo[i];
    return got;
}

static bool DecoderSeek(Decoder *d, uint32_t frame)
{
#if defined(NX_MUSIC_VORBISFILE)
    return ov_pcm_seek(&d->vf, (ogg_int64_t)frame) == 0;
#else
    return stb_vorbis_seek(d->v, frame) != 0;
#endif
}

static int Work(void *unused)
{
    static int16_t chunk[CHUNK * 2];
    Decoder dec;
    bool open = false, fresh = false;
    unsigned gen = 0;
    int track = -1;
    uint32_t pos = 0; /* the next frame to decode */
    FILE *pack = NULL;

    (void)unused;
    for (;;)
    {
        unsigned space;
        bool ended;
        const Track *t;
        int want, got;

        SDL_LockMutex(M.lock);
        if (M.quit)
        {
            SDL_UnlockMutex(M.lock);
            break;
        }
        if (M.wantGen != gen)
        {
            gen = M.wantGen, track = M.want;
            M.haveGen = gen, M.rd = M.wr = 0, M.ended = false, M.rate = 0;
            fresh = true;
        }
        space = RING - (M.wr - M.rd);
        ended = M.ended;
        SDL_UnlockMutex(M.lock);

        if (fresh)
        {
            fresh = false;
            if (open)
                DecoderClose(&dec);
            open = false, pos = 0;
            if (track < 0)
                continue;
            if (pack == NULL)
                pack = NxPlatform_OpenBundled("music.pack");
            open = pack != NULL && DecoderOpen(&dec, pack, &sTracks[track]);
            SDL_LockMutex(M.lock);
            if (!open)
                M.failed[track] = true;
            else if (M.wantGen == gen)
                M.rate = dec.rate;
            SDL_CondSignal(M.decoded);
            SDL_UnlockMutex(M.lock);
            if (!open)
                NxLog_Write(NX_LOG_ERROR, "music.pack: song 0x%02X could not be read: its original plays",
                            sTracks[track].song);
            continue;
        }
        if (!open || ended || space < CHUNK)
        {
            SDL_SemWaitTimeout(M.wake, 20);
            continue;
        }
        t = &sTracks[track];
        want = CHUNK;
        if ((t->flags & 1) && t->loopEnd > pos && t->loopEnd - pos < (uint32_t)want)
            want = (int)(t->loopEnd - pos);
        got = DecoderRead(&dec, chunk, want);
        if (got < 0)
        {
            /* The original takes over where the game's player is. */
            NxLog_Write(NX_LOG_ERROR, "music.pack: song 0x%02X: a decoding error: its original plays", t->song);
            SDL_LockMutex(M.lock);
            M.failed[track] = true;
            SDL_CondSignal(M.decoded);
            SDL_UnlockMutex(M.lock);
            DecoderClose(&dec);
            open = false;
            continue;
        }
        pos += (uint32_t)got;
        /* At the loop's end (or the file's, if that comes first): back to
         * its start. */
        if ((t->flags & 1) && (pos >= t->loopEnd || got == 0))
        {
            if (DecoderSeek(&dec, t->loopStart))
                pos = t->loopStart;
            else
                got = 0, ended = true;
        }
        else if (got == 0)
            ended = true;
        SDL_LockMutex(M.lock);
        if (M.wantGen == gen)
        {
            for (int i = 0; i < got; i++)
            {
                unsigned at = (M.wr + (unsigned)i) & (RING - 1);
                M.ring[at * 2] = chunk[i * 2];
                M.ring[at * 2 + 1] = chunk[i * 2 + 1];
            }
            M.wr += (unsigned)got;
            M.ended = ended;
        }
        SDL_CondSignal(M.decoded);
        SDL_UnlockMutex(M.lock);
    }
    if (open)
        DecoderClose(&dec);
    if (pack != NULL)
        fclose(pack);
    return 0;
}
#endif

/* ---- the list ---- */

static uint32_t Get32(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

void NxMusic_Load(void)
{
    FILE *f;
    unsigned char head[8], entry[24];
    uint32_t count;

    if (sLoaded)
        return;
    sLoaded = true;
    if ((f = NxPlatform_OpenBundled("music.pack")) == NULL)
    {
        NxLog_Write(NX_LOG_AUDIO, "no music.pack: the original music plays");
        return;
    }
    if (fread(head, 1, 8, f) != 8 || memcmp(head, "NXM1", 4) != 0)
    {
        NxLog_Write(NX_LOG_ERROR, "music.pack: unreadable");
        fclose(f);
        return;
    }
    count = Get32(head + 4);
    for (uint32_t i = 0; i < count && sCount < MAX_TRACKS && fread(entry, 1, 24, f) == 24; i++)
    {
        Track *t = &sTracks[sCount];
        uint32_t gain = Get32(entry + 12);

        t->song = (uint16_t)(entry[0] | entry[1] << 8);
        t->flags = (uint16_t)(entry[2] | entry[3] << 8);
        t->loopStart = Get32(entry + 4);
        t->loopEnd = Get32(entry + 8);
        memcpy(&t->gain, &gain, 4);
        t->offset = Get32(entry + 16);
        t->size = Get32(entry + 20);
        if ((t->flags & 1) && t->loopEnd <= t->loopStart)
            t->flags &= (uint16_t)~1;
        if (!(t->gain >= 0 && t->gain <= 16))
            t->gain = 1;
        sCount++;
    }
    fclose(f);
#ifdef HAVE_DECODER
    if (sCount == 0)
        return;
    M.lock = SDL_CreateMutex();
    M.wake = SDL_CreateSemaphore(0);
    M.decoded = SDL_CreateCond();
    M.want = -1;
    if (M.lock != NULL && M.wake != NULL && M.decoded != NULL)
        M.thread = SDL_CreateThreadWithStackSize(Work, "music", 256 * 1024, NULL);
    if (M.thread == NULL)
    {
        NxLog_Write(NX_LOG_ERROR, "music: no thread (%s): the original music plays", SDL_GetError());
        sCount = 0;
        return;
    }
    NxLog_Write(NX_LOG_AUDIO, "music.pack: %d remastered songs", sCount);
#else
    NxLog_Write(NX_LOG_AUDIO, "music.pack has %d songs, but this build has no decoder: the original music plays",
                sCount);
    sCount = 0;
#endif
}

void NxMusic_WaitForDecoder(void)
{
    sWaits = true;
}

void NxMusic_Shutdown(void)
{
    if (M.thread == NULL)
        return;
    SDL_LockMutex(M.lock);
    M.quit = true;
    SDL_UnlockMutex(M.lock);
    SDL_SemPost(M.wake);
    SDL_WaitThread(M.thread, NULL);
    M.thread = NULL;
}

static int Find(int song)
{
    for (int i = 0; i < sCount; i++)
        if (sTracks[i].song == song)
            return i;
    return -1;
}

bool NxMusic_Replaces(const NxMusicBgm *bgm)
{
    int i;
    bool failed;

    if (sCount == 0 || bgm->classic || gNxSettings.classicMusic || (i = Find(bgm->song)) < 0)
        return false;
    SDL_LockMutex(M.lock);
    failed = M.failed[i];
    SDL_UnlockMutex(M.lock);
    return !failed;
}

/* ---- following the music player (the game's thread) ---- */

static struct
{
    int track;          /* the one asked for, -1: none */
    uint32_t starts;
    unsigned gen;
    int rate;           /* the recording's, once known; the table's */
    int outRate;
    float table[PHASES + 1][TAPS];
    float inL[TAPS + IN_MAX], inR[TAPS + IN_MAX];
    int have;           /* frames in inL/inR */
    double pos;         /* in[] position of the next output frame */
    float gain;         /* the last frame's, to glide from */
    bool started;       /* a whole frame played since the start */
    double owed;        /* frames of the recording the output went without */
    int volume;         /* the player's volume while it last played */
    bool faded;         /* its tracks stopped by a fade: silent till a start */
} R = {.track = -1};

static void BuildTable(int rate, int outRate)
{
    /* Blackman-windowed sinc, cut a little under the lower Nyquist rate. */
    float cutoff = 0.95f * (outRate < rate ? (float)outRate / rate : 1.0f);

    for (int p = 0; p <= PHASES; p++)
    {
        float sum = 0;

        for (int k = 0; k < TAPS; k++)
        {
            float x = (float)(k - TAPS / 2 + 1) - (float)p / PHASES;
            float w = 0.42f + 0.5f * cosf(3.14159265f * x / (TAPS / 2)) + 0.08f * cosf(2 * 3.14159265f * x / (TAPS / 2));
            float t = 3.14159265f * cutoff * x;
            float v = (fabsf(x) >= TAPS / 2 ? 0 : w) * (x == 0 ? 1 : sinf(t) / t);

            R.table[p][k] = v;
            sum += v;
        }
        for (int k = 0; k < TAPS; k++)
            R.table[p][k] /= sum;
    }
    R.rate = rate, R.outRate = outRate;
}

static void Ask(int track)
{
    SDL_LockMutex(M.lock);
    M.want = track;
    R.gen = ++M.wantGen;
    SDL_UnlockMutex(M.lock);
    SDL_SemPost(M.wake);
    R.track = track;
    R.started = false, R.owed = 0, R.volume = 64, R.faded = false;
    /* The conversion starts from silence. */
    memset(R.inL, 0, sizeof(R.inL));
    memset(R.inR, 0, sizeof(R.inR));
    R.have = TAPS;
    R.pos = TAPS / 2 - 1;
}

/* The frames of the recording still to take for this many of the output. */
static int Needed(int frames, float step)
{
    int need = (int)(R.pos + (frames - 1) * (double)step) + TAPS / 2 + 1 - R.have;

    return need > IN_MAX + TAPS - R.have ? IN_MAX + TAPS - R.have : need;
}

/* With M.lock held: until the thread has all that this output takes, or the
 * recording ends before, or cannot be read. */
static void WaitDecoded(int track, int frames, int rate)
{
    while (!M.failed[track])
    {
        if (M.haveGen == R.gen && M.rate != 0 &&
            (M.ended || (int)(M.wr - M.rd) >= Needed(frames, (float)M.rate / rate)))
            break;
        SDL_SemPost(M.wake);
        SDL_CondWait(M.decoded, M.lock);
    }
}

void NxMusic_Mix(int16_t *stereo, int frames, int rate)
{
    NxMusicBgm bgm;
    int track, rate0, need, got = 0, out;
    float gain, step;

    if (sCount == 0)
        return;
    NxBridge_MusicBgm(&bgm);
    track = NxMusic_Replaces(&bgm) ? Find(bgm.song) : -1;
    if (track != R.track || (track >= 0 && bgm.starts != R.starts))
        Ask(track);
    R.starts = bgm.starts;
    if (track < 0 || bgm.paused)
        return;
    /* A song ended by a fade, its player then let go on, has nothing left
     * to play (one that ends by itself plays its recording to the end). */
    if (bgm.playing)
        R.volume = bgm.volume;
    else if (R.volume < 64)
        R.faded = true;
    if (R.faded)
        return;

    /* Pull rate, skip owed frames, and copy what this output needs in one lock. */
    bool wake = false, ended = false;
    SDL_LockMutex(M.lock);
    if (sWaits)
        WaitDecoded(track, frames, rate);
    rate0 = M.haveGen == R.gen ? M.rate : 0;
    if (rate0 != 0)
    {
        step = (float)rate0 / rate;
        if (R.owed >= 1)
        {
            unsigned filled = M.wr - M.rd, skip = (unsigned)R.owed;

            if (skip > filled)
                skip = filled;
            M.rd += skip;
            R.owed -= skip;
        }
        need = Needed(frames, step);
        if (need > 0)
        {
            unsigned filled = M.wr - M.rd;

            got = need < (int)filled ? need : (int)filled;
            for (int i = 0; i < got; i++)
            {
                unsigned at = (M.rd + (unsigned)i) & (RING - 1);
                R.inL[R.have + i] = M.ring[at * 2];
                R.inR[R.have + i] = M.ring[at * 2 + 1];
            }
            M.rd += (unsigned)got;
            R.have += got;
        }
        ended = M.ended && M.wr == M.rd;
        wake = !M.ended && (RING - (M.wr - M.rd)) >= CHUNK;
    }
    SDL_UnlockMutex(M.lock);
    if (rate0 == 0)
        return; /* not open yet: the song begins a frame later */
    if (wake)
        SDL_SemPost(M.wake);
    if (rate0 != R.rate || rate != R.outRate)
        BuildTable(rate0, rate);
    /* Not enough decoded for a song's first frame: it waits, so that it
     * starts whole, unless the recording has ended. Later, a short ring
     * (the thread held up) leaves the rest of the frame silent. */
    if (!R.started && (int)(R.pos + (frames - 1) * (double)step) + TAPS / 2 >= R.have && !ended)
        return;

    /* The song's level, its player's volume and fades, the game's volume:
     * glided across the frame. */
    gain = sTracks[track].gain * bgm.volume / 64.0f * gNxSettings.volume / 100.0f;
    float gainStep = (gain - R.gain) / (float)frames;
    float g = R.gain;
    for (out = 0; out < frames; out++)
    {
        int base = (int)R.pos;
        float frac = (float)(R.pos - base) * PHASES, t, l = 0, r = 0;
        int phase = (int)frac;
        const float *h0, *h1, *xL, *xR;

        if (base + TAPS / 2 >= R.have)
        {
            R.owed += (frames - out) * (double)step; /* the ring ran short */
            break;
        }
        t = frac - phase;
        h0 = R.table[phase], h1 = R.table[phase + 1];
        xL = &R.inL[base - TAPS / 2 + 1];
        xR = &R.inR[base - TAPS / 2 + 1];
        for (int k = 0; k < TAPS; k++)
        {
            float h = h0[k] + (h1[k] - h0[k]) * t;
            l += xL[k] * h;
            r += xR[k] * h;
        }
        g += gainStep;
        int mL = stereo[out * 2] + (int)lrintf(l * g);
        int mR = stereo[out * 2 + 1] + (int)lrintf(r * g);
        stereo[out * 2] = (int16_t)(mL > 32767 ? 32767 : mL < -32768 ? -32768 : mL);
        stereo[out * 2 + 1] = (int16_t)(mR > 32767 ? 32767 : mR < -32768 ? -32768 : mR);
        R.pos += step;
    }
    R.gain = gain;
    R.started = true;
    /* Keep the frames the next output needs. */
    {
        int drop = (int)R.pos - (TAPS / 2 - 1);

        if (drop > 0)
        {
            if (drop > R.have)
                drop = R.have;
            memmove(R.inL, &R.inL[drop], (size_t)(R.have - drop) * sizeof(float));
            memmove(R.inR, &R.inR[drop], (size_t)(R.have - drop) * sizeof(float));
            R.have -= drop;
            R.pos -= drop;
        }
    }
}
