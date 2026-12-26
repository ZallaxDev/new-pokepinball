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
 *
 * There are two voices, each with its decoder and its ring. One plays; the
 * other is only for a song heard now as one recording, now as another (the
 * choice of table: NxMusicBgm.blends). They cross over, and the one that went
 * silent keeps its place, with its ring full, to go on from there.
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
    VOICES = 2,
};

#define BLEND_SECONDS 1.2f /* from one recording to the other */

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

/* A voice's recording, decoded ahead. */
typedef struct
{
    int want;          /* the track wanted, -1: none */
    unsigned wantGen;  /* one more for every start */
    unsigned haveGen;  /* the start the ring's frames belong to */
    int rate;          /* their rate (0 until the track is open) */
    bool ended;        /* the recording has no more (one that does not loop) */
    unsigned rd, wr;   /* frames taken and written, mod 2^32 */
    int16_t ring[RING * 2];
} Stream;

/* Shared with the thread, under its lock. */
static struct
{
    SDL_mutex *lock;
    SDL_sem *wake;
    SDL_cond *decoded; /* the thread got further (WaitDecoded's) */
    SDL_Thread *thread;
    bool quit;
    bool failed[MAX_TRACKS];
    Stream streams[VOICES];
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

/* What the thread has of a stream. */
typedef struct
{
    Decoder dec;
    FILE *pack; /* its own: a decoder reads on from where it left the file */
    bool open;
    unsigned gen;
    int track;
    uint32_t pos; /* the next frame to decode */
} Reader;

/* One step for a stream: its song opened, or a chunk decoded. false: it has
 * nothing to do now. */
static bool Read(Reader *r, Stream *m)
{
    static int16_t chunk[CHUNK * 2];
    unsigned space;
    bool ended, fresh = false;
    const Track *t;
    int want, got;

    SDL_LockMutex(M.lock);
    if (m->wantGen != r->gen)
    {
        r->gen = m->wantGen, r->track = m->want;
        m->haveGen = r->gen, m->rd = m->wr = 0, m->ended = false, m->rate = 0;
        fresh = true;
    }
    space = RING - (m->wr - m->rd);
    ended = m->ended;
    SDL_UnlockMutex(M.lock);

    if (fresh)
    {
        if (r->open)
            DecoderClose(&r->dec);
        r->open = false, r->pos = 0;
        if (r->track < 0)
            return true;
        if (r->pack == NULL)
            r->pack = NxPlatform_OpenBundled("music.pack");
        r->open = r->pack != NULL && DecoderOpen(&r->dec, r->pack, &sTracks[r->track]);
        SDL_LockMutex(M.lock);
        if (!r->open)
            M.failed[r->track] = true;
        else if (m->wantGen == r->gen)
            m->rate = r->dec.rate;
        SDL_CondSignal(M.decoded);
        SDL_UnlockMutex(M.lock);
        if (!r->open)
            NxLog_Write(NX_LOG_ERROR, "music.pack: song 0x%02X could not be read: its original plays",
                        sTracks[r->track].song);
        return true;
    }
    if (!r->open || ended || space < CHUNK)
        return false;
    t = &sTracks[r->track];
    want = CHUNK;
    if ((t->flags & 1) && t->loopEnd > r->pos && t->loopEnd - r->pos < (uint32_t)want)
        want = (int)(t->loopEnd - r->pos);
    got = DecoderRead(&r->dec, chunk, want);
    if (got < 0)
    {
        /* The original takes over where the game's player is. */
        NxLog_Write(NX_LOG_ERROR, "music.pack: song 0x%02X: a decoding error: its original plays", t->song);
        SDL_LockMutex(M.lock);
        M.failed[r->track] = true;
        SDL_CondSignal(M.decoded);
        SDL_UnlockMutex(M.lock);
        DecoderClose(&r->dec);
        r->open = false;
        return true;
    }
    r->pos += (uint32_t)got;
    /* At the loop's end (or the file's, if that comes first): back to
     * its start. */
    if ((t->flags & 1) && (r->pos >= t->loopEnd || got == 0))
    {
        if (DecoderSeek(&r->dec, t->loopStart))
            r->pos = t->loopStart;
        else
            got = 0, ended = true;
    }
    else if (got == 0)
        ended = true;
    SDL_LockMutex(M.lock);
    if (m->wantGen == r->gen)
    {
        for (int i = 0; i < got; i++)
        {
            unsigned at = (m->wr + (unsigned)i) & (RING - 1);
            m->ring[at * 2] = chunk[i * 2];
            m->ring[at * 2 + 1] = chunk[i * 2 + 1];
        }
        m->wr += (unsigned)got;
        m->ended = ended;
    }
    SDL_CondSignal(M.decoded);
    SDL_UnlockMutex(M.lock);
    return true;
}

static int Work(void *unused)
{
    static Reader readers[VOICES];
    bool quit = false;

    (void)unused;
    for (int i = 0; i < VOICES; i++)
        readers[i].track = -1;
    while (!quit)
    {
        bool busy = false;

        for (int i = 0; i < VOICES; i++)
            busy |= Read(&readers[i], &M.streams[i]);
        if (!busy)
            SDL_SemWaitTimeout(M.wake, 20);
        SDL_LockMutex(M.lock);
        quit = M.quit;
        SDL_UnlockMutex(M.lock);
    }
    for (int i = 0; i < VOICES; i++)
    {
        if (readers[i].open)
            DecoderClose(&readers[i].dec);
        if (readers[i].pack != NULL)
            fclose(readers[i].pack);
    }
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
    for (int i = 0; i < VOICES; i++)
        M.streams[i].want = -1;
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

static bool CanPlay(int track)
{
    bool failed;

    if (track < 0)
        return false;
    SDL_LockMutex(M.lock);
    failed = M.failed[track];
    SDL_UnlockMutex(M.lock);
    return !failed;
}

/* The recording heard now, -1: none, the original plays. A Game Boy table's own
 * first; one that is not there leaves the song's. */
static int TrackOf(const NxMusicBgm *bgm)
{
    int track;

    if (sCount == 0 || bgm->classic || gNxSettings.classicMusic)
        return -1;
    if (bgm->table && CanPlay(track = Find(bgm->table)))
        return track;
    return CanPlay(track = Find(bgm->song)) ? track : -1;
}

bool NxMusic_Replaces(const NxMusicBgm *bgm)
{
    return TrackOf(bgm) >= 0;
}

/* ---- following the music player (the game's thread) ---- */

typedef struct
{
    Stream *stream;
    int track;          /* the one asked for, -1: none */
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
} Voice;

static Voice sVoices[VOICES] = {
    {.stream = &M.streams[0], .track = -1},
    {.stream = &M.streams[1], .track = -1},
};

static struct
{
    int voice;          /* the one that follows the player: the other is silent, or going */
    float in;           /* how far it has come in over the other, 0..1 */
    uint32_t starts;
    int volume;         /* the player's volume while it last played */
    bool faded;         /* its tracks stopped by a fade: silent till a start */
} R = {.in = 1};

static void BuildTable(Voice *v, int rate, int outRate)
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
            float h = (fabsf(x) >= TAPS / 2 ? 0 : w) * (x == 0 ? 1 : sinf(t) / t);

            v->table[p][k] = h;
            sum += h;
        }
        for (int k = 0; k < TAPS; k++)
            v->table[p][k] /= sum;
    }
    v->rate = rate, v->outRate = outRate;
}

static void Ask(Voice *v, int track)
{
    SDL_LockMutex(M.lock);
    v->stream->want = track;
    v->gen = ++v->stream->wantGen;
    SDL_UnlockMutex(M.lock);
    SDL_SemPost(M.wake);
    v->track = track;
    v->started = false, v->owed = 0;
    /* The conversion starts from silence. */
    memset(v->inL, 0, sizeof(v->inL));
    memset(v->inR, 0, sizeof(v->inR));
    v->have = TAPS;
    v->pos = TAPS / 2 - 1;
}

/* The song started, or another plays: from its beginning, at once. */
static void Start(int track)
{
    Voice *other = &sVoices[!R.voice];

    Ask(&sVoices[R.voice], track);
    if (other->track >= 0)
        Ask(other, -1);
    other->gain = 0;
    R.in = 1, R.volume = 64, R.faded = false;
}

/* The same song goes on as another recording: that one comes in over this,
 * from where it was left (or its beginning). */
static void Blend(int track)
{
    R.voice = !R.voice;
    R.in = 1 - R.in; /* (turned back halfway: from the levels they are at) */
    if (sVoices[R.voice].track != track)
        Ask(&sVoices[R.voice], track), sVoices[R.voice].gain = 0, R.in = 0;
}

/* The frames of the recording still to take for this many of the output. */
static int Needed(const Voice *v, int frames, float step)
{
    int need = (int)(v->pos + (frames - 1) * (double)step) + TAPS / 2 + 1 - v->have;

    return need > IN_MAX + TAPS - v->have ? IN_MAX + TAPS - v->have : need;
}

/* With M.lock held: until the thread has all that this output takes, or the
 * recording ends before, or cannot be read. */
static void WaitDecoded(const Voice *v, int frames, int rate)
{
    const Stream *m = v->stream;

    while (!M.failed[v->track])
    {
        if (m->haveGen == v->gen && m->rate != 0 &&
            (m->ended || (int)(m->wr - m->rd) >= Needed(v, frames, (float)m->rate / rate)))
            break;
        SDL_SemPost(M.wake);
        SDL_CondWait(M.decoded, M.lock);
    }
}

/* Adds a voice to the output, as much of it as part says (0..1). false: its
 * song cannot start yet. */
static bool MixVoice(Voice *v, int16_t *stereo, int frames, int rate, int volume, float part)
{
    Stream *m = v->stream;
    int rate0, need, got = 0, out;
    float gain, step = 0;
    bool wake = false, ended = false;

    /* Pull rate, skip owed frames, and copy what this output needs in one lock. */
    SDL_LockMutex(M.lock);
    if (sWaits)
        WaitDecoded(v, frames, rate);
    rate0 = m->haveGen == v->gen ? m->rate : 0;
    if (rate0 != 0)
    {
        step = (float)rate0 / rate;
        if (v->owed >= 1)
        {
            unsigned filled = m->wr - m->rd, skip = (unsigned)v->owed;

            if (skip > filled)
                skip = filled;
            m->rd += skip;
            v->owed -= skip;
        }
        need = Needed(v, frames, step);
        if (need > 0)
        {
            unsigned filled = m->wr - m->rd;

            got = need < (int)filled ? need : (int)filled;
            for (int i = 0; i < got; i++)
            {
                unsigned at = (m->rd + (unsigned)i) & (RING - 1);
                v->inL[v->have + i] = m->ring[at * 2];
                v->inR[v->have + i] = m->ring[at * 2 + 1];
            }
            m->rd += (unsigned)got;
            v->have += got;
        }
        ended = m->ended && m->wr == m->rd;
        wake = !m->ended && (RING - (m->wr - m->rd)) >= CHUNK;
    }
    SDL_UnlockMutex(M.lock);
    if (rate0 == 0)
        return false; /* not open yet: the song begins a frame later */
    if (wake)
        SDL_SemPost(M.wake);
    if (rate0 != v->rate || rate != v->outRate)
        BuildTable(v, rate0, rate);
    /* Not enough decoded for a song's first frame: it waits, so that it
     * starts whole, unless the recording has ended. Later, a short ring
     * (the thread held up) leaves the rest of the frame silent. */
    if (!v->started && (int)(v->pos + (frames - 1) * (double)step) + TAPS / 2 >= v->have && !ended)
        return false;

    /* The song's level, its player's volume and fades, the game's volume:
     * glided across the frame. */
    gain = sTracks[v->track].gain * volume / 64.0f * gNxSettings.volume / 100.0f * part;
    float gainStep = (gain - v->gain) / (float)frames;
    float g = v->gain;
    for (out = 0; out < frames; out++)
    {
        int base = (int)v->pos;
        float frac = (float)(v->pos - base) * PHASES, t, l = 0, r = 0;
        int phase = (int)frac;
        const float *h0, *h1, *xL, *xR;

        if (base + TAPS / 2 >= v->have)
        {
            v->owed += (frames - out) * (double)step; /* the ring ran short */
            break;
        }
        t = frac - phase;
        h0 = v->table[phase], h1 = v->table[phase + 1];
        xL = &v->inL[base - TAPS / 2 + 1];
        xR = &v->inR[base - TAPS / 2 + 1];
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
        v->pos += step;
    }
    v->gain = gain;
    v->started = true;
    /* Keep the frames the next output needs. */
    {
        int drop = (int)v->pos - (TAPS / 2 - 1);

        if (drop > 0)
        {
            if (drop > v->have)
                drop = v->have;
            memmove(v->inL, &v->inL[drop], (size_t)(v->have - drop) * sizeof(float));
            memmove(v->inR, &v->inR[drop], (size_t)(v->have - drop) * sizeof(float));
            v->have -= drop;
            v->pos -= drop;
        }
    }
    return true;
}

void NxMusic_Mix(int16_t *stereo, int frames, int rate)
{
    NxMusicBgm bgm;
    Voice *now = &sVoices[R.voice], *other;
    int track;

    if (sCount == 0 || frames <= 0)
        return;
    NxBridge_MusicBgm(&bgm);
    track = TrackOf(&bgm);
    if (track >= 0 && now->track >= 0 && track != now->track && bgm.blends && bgm.starts == R.starts)
        Blend(track);
    else if (track != now->track || (track >= 0 && bgm.starts != R.starts))
        Start(track);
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

    now = &sVoices[R.voice], other = &sVoices[!R.voice];
    if (R.in >= 1)
    {
        MixVoice(now, stereo, frames, rate, bgm.volume, 1);
        return;
    }
    /* Crossing over, as loud all along; the other waits for this one to be
     * decoded, and at the end stays where it is. */
    if (MixVoice(now, stereo, frames, rate, bgm.volume, sinf(R.in * 1.5707963f)))
        R.in += (float)frames / (rate * BLEND_SECONDS);
    if (R.in > 1)
        R.in = 1;
    MixVoice(other, stereo, frames, rate, bgm.volume, R.in >= 1 ? 0 : cosf(R.in * 1.5707963f));
}
