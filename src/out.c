// the sound card, without miniaudio: the mixer in audio.c fills 44.1 kHz stereo float blocks, this just plays them
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#define FR 1024
typedef void (*fill_fn)(float *out, unsigned frames);
static fill_fn fill;

#ifdef _WIN32
#include <windows.h>
#define NB 3
static short pcm[NB][FR * 2];
static WAVEHDR hdr[NB];
static HWAVEOUT wo;
static HANDLE played, stopped, worker;

static void mix(WAVEHDR *h)
{
    float f[FR * 2];
    short *s = (short *)h->lpData;
    fill(f, FR);
    for (int i = 0; i < FR * 2; i++) s[i] = f[i] > 1 ? 32767 : f[i] < -1 ? -32767 : (short)(f[i] * 32767);
}

static DWORD WINAPI play_buffers(void *unused)
{
    (void)unused;
    HANDLE events[] = { stopped, played };
    unsigned next = 0;
    while (WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
        while (hdr[next].dwFlags & WHDR_DONE) {
            mix(&hdr[next]);
            if (waveOutWrite(wo, &hdr[next], sizeof hdr[next]) != MMSYSERR_NOERROR) return 1;
            next = (next + 1) % NB;
        }
    }
    return 0;
}

void out_close(void)
{
    if (worker) {
        SetEvent(stopped);
        WaitForSingleObject(worker, INFINITE);
        CloseHandle(worker);
    }
    if (wo) {
        waveOutReset(wo);
        for (int i = 0; i < NB; i++)
            if (hdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(wo, &hdr[i], sizeof hdr[i]);
        waveOutClose(wo);
    }
    if (played) CloseHandle(played);
    if (stopped) CloseHandle(stopped);
    played = stopped = worker = NULL;
    wo = NULL;
}

int out_open(fill_fn f)
{
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0 };
    fill = f;
    played = CreateEventW(NULL, FALSE, FALSE, NULL);
    stopped = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!played || !stopped) goto fail;
    // The driver signals completion. A normal thread resubmits buffers outside its callback.
    if (waveOutOpen(&wo, WAVE_MAPPER, &wf, (DWORD_PTR)played, 0, CALLBACK_EVENT)) goto fail;
    for (int i = 0; i < NB; i++) {
        hdr[i] = (WAVEHDR){ .lpData = (char *)pcm[i], .dwBufferLength = sizeof pcm[i] };
        if (waveOutPrepareHeader(wo, &hdr[i], sizeof hdr[i])) goto fail;
        mix(&hdr[i]);
        if (waveOutWrite(wo, &hdr[i], sizeof hdr[i])) goto fail;
    }
    worker = CreateThread(NULL, 0, play_buffers, NULL, 0, NULL);
    if (worker) return 1;
fail:
    out_close();
    return 0;
}
#elif defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>

static void cb(void *u, AudioQueueRef q, AudioQueueBufferRef b)
{
    fill(b->mAudioData, FR);
    b->mAudioDataByteSize = FR * 8;
    AudioQueueEnqueueBuffer(q, b, 0, NULL);
}

int out_open(fill_fn f)
{
    AudioStreamBasicDescription d = { 44100, kAudioFormatLinearPCM, kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked, 8, 1, 8, 2, 32, 0 };
    AudioQueueRef q;
    fill = f;
    if (AudioQueueNewOutput(&d, cb, NULL, NULL, NULL, 0, &q)) return 0;
    for (int i = 0; i < 4; i++) {
        AudioQueueBufferRef b;
        AudioQueueAllocateBuffer(q, FR * 8, &b);
        cb(NULL, q, b);
    }
    return !AudioQueueStart(q, NULL);
}
#else
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>

static int (*snd_open)(void **, const char *, int, int);
static int (*snd_params)(void *, int, int, unsigned, unsigned, int, unsigned);
static long (*snd_writei)(void *, const void *, unsigned long);
static int (*snd_recover)(void *, int, int);
static int (*snd_close)(void *);
static void *pcm;
static void *lib;
static pthread_t worker;
static atomic_bool stopped;
static bool running;

static void *run(void *u)
{
    float f[FR * 2];
    short s[FR * 2];
    while (!atomic_load(&stopped)) {
        fill(f, FR);
        for (int i = 0; i < FR * 2; i++) s[i] = f[i] > 1 ? 32767 : f[i] < -1 ? -32767 : (short)(f[i] * 32767);
        for (long offset = 0; offset < FR && !atomic_load(&stopped);) {
            long n = snd_writei(pcm, s + 2*offset, FR - offset);
            if (n > 0) offset += n;
            else if (!n || snd_recover(pcm, (int)n, 1) < 0) return NULL;
        }
    }
    return NULL;
}

void out_close(void)
{
    if (running) {
        atomic_store(&stopped, true);
        pthread_join(worker, NULL);
        running = false;
    }
    if (pcm) { snd_close(pcm); pcm = NULL; }
    if (lib) { dlclose(lib); lib = NULL; }
}

int out_open(fill_fn f)
{
    lib = dlopen("libasound.so.2", RTLD_LAZY);
    fill = f;
    if (!lib) return 0;
    snd_open = dlsym(lib, "snd_pcm_open");
    snd_params = dlsym(lib, "snd_pcm_set_params");
    snd_writei = dlsym(lib, "snd_pcm_writei");
    snd_recover = dlsym(lib, "snd_pcm_recover");
    snd_close = dlsym(lib, "snd_pcm_close");
    if (!snd_open || !snd_params || !snd_writei || !snd_recover || !snd_close) goto fail;
    // format 2 is S16_LE, access 3 is interleaved
    if (snd_open(&pcm, "default", 0, 0) || snd_params(pcm, 2, 3, 2, 44100, 1, 100000)) goto fail;
    atomic_store(&stopped, false);
    running = pthread_create(&worker, NULL, run, NULL) == 0;
    if (running) return 1;
fail:
    out_close();
    return 0;
}
#endif
