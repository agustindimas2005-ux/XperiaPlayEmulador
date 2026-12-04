#pragma once

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Cola SPSC: el hilo del core escribe y el callback de OpenSL ES consume.
// Las muestras estéreo se almacenan intercaladas: L, R, L, R...
static constexpr uint32_t AUDIO_RING_CAPACITY = 32768; // muestras int16_t (16384 frames)
static constexpr uint32_t AUDIO_RING_MASK = AUDIO_RING_CAPACITY - 1;
static_assert((AUDIO_RING_CAPACITY & AUDIO_RING_MASK) == 0,
              "AUDIO_RING_CAPACITY debe ser potencia de dos");

static int16_t audioRingBuffer[AUDIO_RING_CAPACITY] = {};
static std::atomic<uint32_t> audioWriteIndex{0};
static std::atomic<uint32_t> audioReadIndex{0};
static std::atomic<uint32_t> audioDroppedFrames{0};
static std::atomic<uint32_t> audioUnderrunFrames{0};
static std::atomic<uint32_t> audioEnqueueErrors{0};

static SLObjectItf slEngineObj = nullptr;
static SLEngineItf slEngine = nullptr;
static SLObjectItf slOutputMix = nullptr;
static SLObjectItf slPlayerObj = nullptr;
static SLPlayItf slPlayer = nullptr;
static SLAndroidSimpleBufferQueueItf slBufferQueue = nullptr;

// 768 frames estéreo por buffer: ~17,4 ms a 44,1 kHz.
// Cuatro buffers ofrecen más margen ante picos breves de carga del emulador.
// La cola mayor suaviza jitter temporal, pero no puede compensar una CPU
// que no consiga ejecutar el core a velocidad real de forma sostenida.
static constexpr size_t AUDIO_CHUNK_SAMPLES = 1536;
static constexpr int AUDIO_BUFFER_COUNT = 4;
static int16_t playbackBuf[AUDIO_BUFFER_COUNT][AUDIO_CHUNK_SAMPLES] = {};
static int currentBufIdx = 0;
static int16_t lastL = 0;
static int16_t lastR = 0;

static inline uint32_t audioQueuedSamples() {
    const uint32_t write = audioWriteIndex.load(std::memory_order_acquire);
    const uint32_t read = audioReadIndex.load(std::memory_order_acquire);
    return write - read;
}

// Sólo llamar cuando el productor y el callback de OpenSL ES estén detenidos.
static inline void audioResetQueue() {
    audioReadIndex.store(0, std::memory_order_relaxed);
    audioWriteIndex.store(0, std::memory_order_relaxed);
    audioDroppedFrames.store(0, std::memory_order_relaxed);
    audioUnderrunFrames.store(0, std::memory_order_relaxed);
    audioEnqueueErrors.store(0, std::memory_order_relaxed);
    std::memset(audioRingBuffer, 0, sizeof(audioRingBuffer));
    std::memset(playbackBuf, 0, sizeof(playbackBuf));
    currentBufIdx = 0;
    lastL = 0;
    lastR = 0;
}

// El core PCSX-ReARMed no debe recibir un lote parcialmente aceptado:
// su snd_feed actual ignora el retorno del callback. Aceptamos el lote
// completo o ninguno, evitando cortar una tanda por la mitad.
static inline size_t audioPushSamples(const int16_t* data, size_t frames) {
    if (!data || frames == 0) return 0;

    if (frames > (AUDIO_RING_CAPACITY / 2)) {
        audioDroppedFrames.fetch_add(
            static_cast<uint32_t>(std::min<size_t>(frames, 0xFFFFFFFFu)),
            std::memory_order_relaxed);
        return 0;
    }

    const uint32_t write = audioWriteIndex.load(std::memory_order_relaxed);
    const uint32_t read = audioReadIndex.load(std::memory_order_acquire);
    const uint32_t used = write - read;
    const uint32_t freeSamples =
        (used <= AUDIO_RING_CAPACITY) ? AUDIO_RING_CAPACITY - used : 0;
    const size_t requiredSamples = frames * 2;

    if (requiredSamples > freeSamples) {
        audioDroppedFrames.fetch_add(
            static_cast<uint32_t>(std::min<size_t>(frames, 0xFFFFFFFFu)),
            std::memory_order_relaxed);
        return 0;
    }

    for (size_t i = 0; i < requiredSamples; ++i) {
        audioRingBuffer[(write + static_cast<uint32_t>(i)) & AUDIO_RING_MASK] = data[i];
    }

    audioWriteIndex.store(write + static_cast<uint32_t>(requiredSamples),
                          std::memory_order_release);
    return frames;
}

static inline void audioPushSample(int16_t left, int16_t right) {
    const uint32_t write = audioWriteIndex.load(std::memory_order_relaxed);
    const uint32_t read = audioReadIndex.load(std::memory_order_acquire);
    const uint32_t used = write - read;

    if (used > AUDIO_RING_CAPACITY - 2) {
        audioDroppedFrames.fetch_add(1, std::memory_order_relaxed);
        return;
    }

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

    const size_t missingFrames = (AUDIO_CHUNK_SAMPLES - toCopy) / 2;
    if (missingFrames != 0) {
        audioUnderrunFrames.fetch_add(
            static_cast<uint32_t>(missingFrames), std::memory_order_relaxed);

        // Rampa lineal corta para evitar un salto brusco; después queda silencio
        // real, en vez de prolongar artificialmente la última muestra.
        const size_t fadeFrames = std::min<size_t>(missingFrames, 128);
        for (size_t frame = 0; frame < missingFrames; ++frame) {
            int16_t outL = 0;
            int16_t outR = 0;
            if (frame < fadeFrames) {
                const int32_t remaining =
                    static_cast<int32_t>(fadeFrames - frame - 1);
                outL = static_cast<int16_t>(
                    (static_cast<int32_t>(lastL) * remaining) /
                    static_cast<int32_t>(fadeFrames));
                outR = static_cast<int16_t>(
                    (static_cast<int32_t>(lastR) * remaining) /
                    static_cast<int32_t>(fadeFrames));
            }
            const size_t index = toCopy + frame * 2;
            target[index] = outL;
            target[index + 1] = outR;
        }
        lastL = 0;
        lastR = 0;
    }

    if (toCopy != 0) {
        audioReadIndex.store(read + static_cast<uint32_t>(toCopy),
                             std::memory_order_release);
    }

    const SLresult result = (*bq)->Enqueue(
        bq, target,
        static_cast<SLuint32>(AUDIO_CHUNK_SAMPLES * sizeof(int16_t)));
    if (result != SL_RESULT_SUCCESS) {
        audioEnqueueErrors.fetch_add(1, std::memory_order_relaxed);
    }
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
    // Destruir el reproductor detiene su cola y sus callbacks antes del reset.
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
