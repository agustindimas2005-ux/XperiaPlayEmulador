#pragma once

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Audio queue SPSC: el core escribe y el callback de OpenSL ES lee.
// Cada muestra es int16_t; el audio se almacena intercalado L/R.
static constexpr uint32_t AUDIO_RING_CAPACITY = 32768; // muestras int16_t; potencia de 2
static constexpr uint32_t AUDIO_RING_MASK = AUDIO_RING_CAPACITY - 1;
static_assert((AUDIO_RING_CAPACITY & AUDIO_RING_MASK) == 0,
              "AUDIO_RING_CAPACITY debe ser potencia de dos");

static int16_t audioRingBuffer[AUDIO_RING_CAPACITY] = {};
static std::atomic<uint32_t> audioWriteIndex{0};
static std::atomic<uint32_t> audioReadIndex{0};

static SLObjectItf slEngineObj = nullptr;
static SLEngineItf slEngine = nullptr;
static SLObjectItf slOutputMix = nullptr;
static SLObjectItf slPlayerObj = nullptr;
static SLPlayItf slPlayer = nullptr;
static SLAndroidSimpleBufferQueueItf slBufferQueue = nullptr;

// 1024 frames estéreo por buffer: aproximadamente 23,2 ms a 44,1 kHz.
static constexpr size_t AUDIO_CHUNK_SAMPLES = 2048;
static constexpr int AUDIO_BUFFER_COUNT = 3;
static int16_t playbackBuf[AUDIO_BUFFER_COUNT][AUDIO_CHUNK_SAMPLES] = {};
static int currentBufIdx = 0;
static int16_t lastL = 0;
static int16_t lastR = 0;

// Número de muestras int16_t pendientes. Sólo se usa como lectura de estado.
static inline uint32_t audioQueuedSamples() {
    const uint32_t write = audioWriteIndex.load(std::memory_order_acquire);
    const uint32_t read = audioReadIndex.load(std::memory_order_acquire);
    return write - read;
}

// Llamar antes de iniciar el core y después de detener la reproducción,
// cuando ya no haya productor ni callback activos.
static inline void audioResetQueue() {
    audioReadIndex.store(0, std::memory_order_relaxed);
    audioWriteIndex.store(0, std::memory_order_relaxed);
    std::memset(audioRingBuffer, 0, sizeof(audioRingBuffer));
    lastL = 0;
    lastR = 0;
}

static inline size_t audioPushSamples(const int16_t* data, size_t frames) {
    if (!data || frames == 0) return 0;

    const uint32_t write = audioWriteIndex.load(std::memory_order_relaxed);
    const uint32_t read = audioReadIndex.load(std::memory_order_acquire);
    const uint32_t used = write - read;
    const uint32_t freeSamples =
        (used >= AUDIO_RING_CAPACITY) ? 0 : AUDIO_RING_CAPACITY - used;
    const size_t acceptedFrames =
        std::min(frames, static_cast<size_t>(freeSamples / 2));

    const size_t samples = acceptedFrames * 2;
    for (size_t i = 0; i < samples; ++i) {
        audioRingBuffer[(write + static_cast<uint32_t>(i)) & AUDIO_RING_MASK] = data[i];
    }

    if (samples != 0) {
        audioWriteIndex.store(write + static_cast<uint32_t>(samples),
                              std::memory_order_release);
    }
    return acceptedFrames;
}

static inline void audioPushSample(int16_t left, int16_t right) {
    const uint32_t write = audioWriteIndex.load(std::memory_order_relaxed);
    const uint32_t read = audioReadIndex.load(std::memory_order_acquire);
    if (write - read > AUDIO_RING_CAPACITY - 2) return;

    audioRingBuffer[write & AUDIO_RING_MASK] = left;
    audioRingBuffer[(write + 1) & AUDIO_RING_MASK] = right;
    audioWriteIndex.store(write + 2, std::memory_order_release);
}

static void slBufferCallback(SLAndroidSimpleBufferQueueItf bq, void*) {
    int16_t* target = playbackBuf[currentBufIdx];
    currentBufIdx = (currentBufIdx + 1) % AUDIO_BUFFER_COUNT;

    const uint32_t read = audioReadIndex.load(std::memory_order_relaxed);
    const uint32_t write = audioWriteIndex.load(std::memory_order_acquire);
    const uint32_t available = write - read;
    const size_t toCopy = std::min(
        static_cast<size_t>(available & ~1u), AUDIO_CHUNK_SAMPLES);

    for (size_t i = 0; i < toCopy; ++i) {
        target[i] = audioRingBuffer[(read + static_cast<uint32_t>(i)) & AUDIO_RING_MASK];
    }

    if (toCopy >= 2) {
        lastL = target[toCopy - 2];
        lastR = target[toCopy - 1];
    }

    // Si falta audio, atenuar gradualmente la última muestra para evitar clics.
    for (size_t i = toCopy; i < AUDIO_CHUNK_SAMPLES; i += 2) {
        lastL = static_cast<int16_t>((static_cast<int32_t>(lastL) * 7) / 8);
        lastR = static_cast<int16_t>((static_cast<int32_t>(lastR) * 7) / 8);
        target[i] = lastL;
        target[i + 1] = lastR;
    }

    if (toCopy != 0) {
        audioReadIndex.store(read + static_cast<uint32_t>(toCopy),
                             std::memory_order_release);
    }

    (*bq)->Enqueue(bq, target,
                   static_cast<SLuint32>(AUDIO_CHUNK_SAMPLES * sizeof(int16_t)));
}

static bool initOpenSL() {
    SLresult result = slCreateEngine(&slEngineObj, 0, nullptr, 0, nullptr, nullptr);
    if (result != SL_RESULT_SUCCESS || !slEngineObj) return false;

    result = (*slEngineObj)->Realize(slEngineObj, SL_BOOLEAN_FALSE);
    if (result != SL_RESULT_SUCCESS) return false;

    result = (*slEngineObj)->GetInterface(slEngineObj, SL_IID_ENGINE, &slEngine);
    if (result != SL_RESULT_SUCCESS || !slEngine) return false;

    result = (*slEngine)->CreateOutputMix(slEngine, &slOutputMix, 0, nullptr, nullptr);
    if (result != SL_RESULT_SUCCESS || !slOutputMix) return false;

    result = (*slOutputMix)->Realize(slOutputMix, SL_BOOLEAN_FALSE);
    if (result != SL_RESULT_SUCCESS) return false;

    SLDataLocator_AndroidSimpleBufferQueue locBufq = {
        SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, AUDIO_BUFFER_COUNT
    };
    SLDataFormat_PCM formatPcm = {
        SL_DATAFORMAT_PCM, 2, SL_SAMPLINGRATE_44_1,
        SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16,
        SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT,
        SL_BYTEORDER_LITTLEENDIAN
    };
    SLDataSource audioSrc = {&locBufq, &formatPcm};
    SLDataLocator_OutputMix locOutmix = {SL_DATALOCATOR_OUTPUTMIX, slOutputMix};
    SLDataSink audioSnk = {&locOutmix, nullptr};

    const SLInterfaceID ids[] = {SL_IID_BUFFERQUEUE};
    const SLboolean req[] = {SL_BOOLEAN_TRUE};

    result = (*slEngine)->CreateAudioPlayer(
        slEngine, &slPlayerObj, &audioSrc, &audioSnk, 1, ids, req);
    if (result != SL_RESULT_SUCCESS || !slPlayerObj) return false;

    result = (*slPlayerObj)->Realize(slPlayerObj, SL_BOOLEAN_FALSE);
    if (result != SL_RESULT_SUCCESS) return false;

    result = (*slPlayerObj)->GetInterface(slPlayerObj, SL_IID_PLAY, &slPlayer);
    if (result != SL_RESULT_SUCCESS || !slPlayer) return false;

    result = (*slPlayerObj)->GetInterface(
        slPlayerObj, SL_IID_BUFFERQUEUE, &slBufferQueue);
    if (result != SL_RESULT_SUCCESS || !slBufferQueue) return false;

    result = (*slBufferQueue)->RegisterCallback(
        slBufferQueue, slBufferCallback, nullptr);
    if (result != SL_RESULT_SUCCESS) return false;

    std::memset(playbackBuf, 0, sizeof(playbackBuf));
    currentBufIdx = 0;
    for (int i = 0; i < AUDIO_BUFFER_COUNT; ++i) {
        result = (*slBufferQueue)->Enqueue(
            slBufferQueue, playbackBuf[i],
            static_cast<SLuint32>(AUDIO_CHUNK_SAMPLES * sizeof(int16_t)));
        if (result != SL_RESULT_SUCCESS) return false;
    }

    result = (*slPlayer)->SetPlayState(slPlayer, SL_PLAYSTATE_PLAYING);
    return result == SL_RESULT_SUCCESS;
}

static void shutdownOpenSL() {
    if (slPlayerObj) {
        (*slPlayerObj)->Destroy(slPlayerObj);
        slPlayerObj = nullptr;
    }
    slPlayer = nullptr;
    slBufferQueue = nullptr;

    if (slOutputMix) {
        (*slOutputMix)->Destroy(slOutputMix);
        slOutputMix = nullptr;
    }

    if (slEngineObj) {
        (*slEngineObj)->Destroy(slEngineObj);
        slEngineObj = nullptr;
    }

    slEngine = nullptr;
    audioResetQueue();
}
