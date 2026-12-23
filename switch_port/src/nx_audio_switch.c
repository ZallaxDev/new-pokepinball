/* The Switch's sound output: audren's voice fed from the game's own thread,
 * once a frame, with no thread of its own and no waiting.
 *
 * Why not SDL's: switch-sdl2 (2.28) plays from a thread that, after adding
 * one of its two buffers, waits for that buffer to be "playing". libnx marks a
 * buffer that was played whole between two looks "done", never "playing", so
 * if the thread is kept from running for one buffer's time (21 ms) it waits
 * forever: SDL's queue is never drained again and the game is silent until it
 * is restarted. That happened in Ryujinx right after an import, whose
 * pictures keep the CPU busy just after the sound opens; on a console a
 * thread of the same priority on the same core can be held off as long. */

#ifdef __SWITCH__

#include "nx_audio_switch.h"

#include <malloc.h>
#include <string.h>
#include <switch.h>

enum
{
    RATE = 48000,
    BUFFERS = 16,
    BUFFER_FRAMES = 4096, /* more than NxAudio_Queue gives at once (2600) */
    /* A buffer goes out once it holds two 60 Hz frames: the voice takes four
     * at a time (the rest wait for the next audrvUpdate, made by the game's
     * thread), so what it has covers a late frame or two of the game. */
    SEND_FRAMES = 1600,
    BUFFER_BYTES = BUFFER_FRAMES * 4,
    POOL_BYTES = (BUFFERS * BUFFER_BYTES + AUDREN_MEMPOOL_ALIGNMENT - 1) & ~(AUDREN_MEMPOOL_ALIGNMENT - 1),
};

static const AudioRendererConfig sConfig = {
    .output_rate = AudioRendererOutputRate_48kHz,
    .num_voices = 4, /* (a stereo voice takes two of the renderer's) */
    .num_effects = 0,
    .num_sinks = 1,
    .num_mix_objs = 1,
    .num_mix_buffers = 2,
};

static AudioDriver sDriver;
static AudioDriverWaveBuf sBuffers[BUFFERS];
static uint8_t *sPool;
static bool sRenderer, sDriverOpen, sPaused;
static const char *sFailed; /* the step that failed, for the log */
static int sFilling = -1; /* the buffer being filled, not sent yet */
static uint32_t sFilled;  /* frames in it */

bool NxAudioSwitch_Open(void)
{
    static const u8 channels[] = {0, 1};
    int pool;

    sFailed = "audrenInitialize";
    if (R_FAILED(audrenInitialize(&sConfig)))
        return false;
    sRenderer = true;
    sFailed = "audrvCreate";
    if (R_FAILED(audrvCreate(&sDriver, &sConfig, 2)))
        goto fail;
    sDriverOpen = true;
    sFailed = "memory";
    sPool = memalign(AUDREN_MEMPOOL_ALIGNMENT, POOL_BYTES);
    if (sPool == NULL)
        goto fail;
    memset(sPool, 0, POOL_BYTES);
    armDCacheFlush(sPool, POOL_BYTES);
    sFailed = "the memory pool";
    pool = audrvMemPoolAdd(&sDriver, sPool, POOL_BYTES);
    if (pool < 0 || !audrvMemPoolAttach(&sDriver, pool))
        goto fail;
    sFailed = "the sink";
    if (audrvDeviceSinkAdd(&sDriver, AUDREN_DEFAULT_DEVICE_NAME, 2, channels) < 0)
        goto fail;
    sFailed = "starting the renderer";
    if (R_FAILED(audrvUpdate(&sDriver)) || R_FAILED(audrenStartAudioRenderer()))
        goto fail;
    sFailed = "the voice";
    if (!audrvVoiceInit(&sDriver, 0, 2, PcmFormat_Int16, RATE))
        goto fail;
    audrvVoiceSetDestinationMix(&sDriver, 0, AUDREN_FINAL_MIX_ID);
    audrvVoiceSetMixFactor(&sDriver, 0, 1.0f, 0, 0);
    audrvVoiceSetMixFactor(&sDriver, 0, 0.0f, 0, 1);
    audrvVoiceSetMixFactor(&sDriver, 0, 0.0f, 1, 0);
    audrvVoiceSetMixFactor(&sDriver, 0, 1.0f, 1, 1);
    for (int i = 0; i < BUFFERS; i++)
    {
        memset(&sBuffers[i], 0, sizeof(sBuffers[i]));
        sBuffers[i].data_raw = sPool;
        sBuffers[i].size = POOL_BYTES;
        sBuffers[i].state = AudioDriverWaveBufState_Free;
    }
    /* Paused until the caller has queued enough (NxAudioSwitch_Pause). */
    sFilling = -1, sFilled = 0;
    sPaused = true;
    audrvVoiceSetPaused(&sDriver, 0, true);
    audrvUpdate(&sDriver);
    sFailed = NULL;
    return true;

fail:
    NxAudioSwitch_Close();
    return false;
}

const char *NxAudioSwitch_Failed(void)
{
    return sFailed;
}

int NxAudioSwitch_Rate(void)
{
    return RATE;
}

uint32_t NxAudioSwitch_Queued(void)
{
    uint32_t frames = 0;

    if (!sDriverOpen)
        return 0;
    audrvUpdate(&sDriver);
    for (int i = 0; i < BUFFERS; i++)
        if (sBuffers[i].state == AudioDriverWaveBufState_Waiting || sBuffers[i].state == AudioDriverWaveBufState_Queued ||
            sBuffers[i].state == AudioDriverWaveBufState_Playing)
            frames += (uint32_t)(sBuffers[i].end_sample_offset - sBuffers[i].start_sample_offset);
    return (frames + sFilled) * 4;
}

/* The buffer being filled, to the voice. */
static bool Send(void)
{
    AudioDriverWaveBuf *b = &sBuffers[sFilling];
    uint8_t *at = sPool + (size_t)sFilling * BUFFER_BYTES;

    armDCacheFlush(at, (size_t)sFilled * 4);
    /* Offsets in samples from the pool's start: buffer i is slot i. */
    b->start_sample_offset = (u32)(sFilling * BUFFER_FRAMES);
    b->end_sample_offset = b->start_sample_offset + sFilled;
    sFilling = -1, sFilled = 0;
    if (!audrvVoiceAddWaveBuf(&sDriver, 0, b))
        return false;
    audrvUpdate(&sDriver);
    return true;
}

bool NxAudioSwitch_Queue(const int16_t *samples, int frames)
{
    if (!sDriverOpen || frames <= 0)
        return false;
    if (frames > BUFFER_FRAMES)
        frames = BUFFER_FRAMES;
    if (sFilling >= 0 && sFilled + (uint32_t)frames > BUFFER_FRAMES && !Send())
        return false;
    /* (The states are as NxAudioSwitch_Queued, called first, left them.) */
    for (int i = 0; i < BUFFERS && sFilling < 0; i++)
        if (sBuffers[i].state == AudioDriverWaveBufState_Free || sBuffers[i].state == AudioDriverWaveBufState_Done)
            sFilling = i, sFilled = 0;
    if (sFilling < 0)
        return false;
    memcpy(sPool + (size_t)sFilling * BUFFER_BYTES + (size_t)sFilled * 4, samples, (size_t)frames * 4);
    sFilled += (uint32_t)frames;
    /* (A voice that ran dry plays what it is given next: still "started".) */
    return sFilled < SEND_FRAMES || Send();
}

void NxAudioSwitch_Pause(bool paused)
{
    if (!sDriverOpen)
        return;
    sPaused = paused;
    audrvVoiceSetPaused(&sDriver, 0, paused);
    audrvUpdate(&sDriver);
}

void NxAudioSwitch_Clear(void)
{
    if (!sDriverOpen)
        return;
    /* Stopping drops the queue (each buffer marked done). Paused, until the
     * caller has queued enough again. */
    audrvVoiceStop(&sDriver, 0);
    sFilling = -1, sFilled = 0;
    sPaused = true;
    audrvVoiceSetPaused(&sDriver, 0, true);
    audrvUpdate(&sDriver);
}

void NxAudioSwitch_Close(void)
{
    if (sDriverOpen)
        audrvClose(&sDriver);
    if (sRenderer)
        audrenExit();
    free(sPool);
    sPool = NULL;
    sDriverOpen = sRenderer = false;
}

#endif
