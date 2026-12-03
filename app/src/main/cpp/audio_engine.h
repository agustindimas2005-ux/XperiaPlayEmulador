#pragma once
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <cstring>
#include <cstdint>
#include <mutex>
#include <deque>

static SLObjectItf slEngineObj = nullptr;
static SLEngineItf slEngine = nullptr;
static SLObjectItf slOutputMix = nullptr;
static SLObjectItf slPlayerObj = nullptr;
static SLPlayItf slPlayer = nullptr;
static SLAndroidSimpleBufferQueueItf slBufferQueue = nullptr;
static std::mutex audioMutex;
static std::deque<int16_t> audioRingBuffer;
static const size_t AUDIO_CHUNK_SAMPLES = 4096;
static int16_t playbackBuf[3][AUDIO_CHUNK_SAMPLES];
static int currentBufIdx = 0;
static int16_t lastL = 0, lastR = 0;

static void slBufferCallback(SLAndroidSimpleBufferQueueItf bq, void*) {
    audioMutex.lock();
    int16_t* target = playbackBuf[currentBufIdx];
    currentBufIdx = (currentBufIdx + 1) % 3;
    size_t avail = audioRingBuffer.size();
    size_t toCopy = (avail >= AUDIO_CHUNK_SAMPLES) ? AUDIO_CHUNK_SAMPLES : (avail & ~1);
    for (size_t i = 0; i < toCopy; i++) {
        target[i] = audioRingBuffer.front();
        audioRingBuffer.pop_front();
    }
    if (toCopy >= 2) { lastL = target[toCopy - 2]; lastR = target[toCopy - 1]; }
    // Atenuacion suave hacia cero si falta un milisegundo (evita chasquidos)
    for (size_t i = toCopy; i < AUDIO_CHUNK_SAMPLES; i += 2) {
        lastL = (lastL * 7) / 8;
        lastR = (lastR * 7) / 8;
        target[i] = lastL;
        target[i + 1] = lastR;
    }
    audioMutex.unlock();
    (*bq)->Enqueue(bq, target, AUDIO_CHUNK_SAMPLES * sizeof(int16_t));
}

static void initOpenSL() {
    slCreateEngine(&slEngineObj, 0, nullptr, 0, nullptr, nullptr);
    (*slEngineObj)->Realize(slEngineObj, SL_BOOLEAN_FALSE);
    (*slEngineObj)->GetInterface(slEngineObj, SL_IID_ENGINE, &slEngine);
    (*slEngine)->CreateOutputMix(slEngine, &slOutputMix, 0, nullptr, nullptr);
    (*slOutputMix)->Realize(slOutputMix, SL_BOOLEAN_FALSE);
    SLDataLocator_AndroidSimpleBufferQueue locBufq = {SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, 3};
    SLDataFormat_PCM formatPcm = {SL_DATAFORMAT_PCM, 2, SL_SAMPLINGRATE_44_1, SL_PCMSAMPLEFORMAT_FIXED_16, SL_PCMSAMPLEFORMAT_FIXED_16, SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT, SL_BYTEORDER_LITTLEENDIAN};
    SLDataSource audioSrc = {&locBufq, &formatPcm};
    SLDataLocator_OutputMix locOutmix = {SL_DATALOCATOR_OUTPUTMIX, slOutputMix};
    SLDataSink audioSnk = {&locOutmix, nullptr};
    const SLInterfaceID ids[1] = {SL_IID_BUFFERQUEUE};
    const SLboolean req[1] = {SL_BOOLEAN_TRUE};
    (*slEngine)->CreateAudioPlayer(slEngine, &slPlayerObj, &audioSrc, &audioSnk, 1, ids, req);
    (*slPlayerObj)->Realize(slPlayerObj, SL_BOOLEAN_FALSE);
    (*slPlayerObj)->GetInterface(slPlayerObj, SL_IID_PLAY, &slPlayer);
    (*slPlayerObj)->GetInterface(slPlayerObj, SL_IID_BUFFERQUEUE, &slBufferQueue);
    (*slBufferQueue)->RegisterCallback(slBufferQueue, slBufferCallback, nullptr);
    (*slPlayer)->SetPlayState(slPlayer, SL_PLAYSTATE_PLAYING);
    std::memset(playbackBuf, 0, sizeof(playbackBuf));
    for (int i = 0; i < 3; i++) {
        (*slBufferQueue)->Enqueue(slBufferQueue, playbackBuf[i], AUDIO_CHUNK_SAMPLES * sizeof(int16_t));
    }
}

static void shutdownOpenSL() {
    if (slPlayerObj) { (*slPlayerObj)->Destroy(slPlayerObj); slPlayerObj = nullptr; }
    if (slOutputMix) { (*slOutputMix)->Destroy(slOutputMix); slOutputMix = nullptr; }
    if (slEngineObj) { (*slEngineObj)->Destroy(slEngineObj); slEngineObj = nullptr; }
    audioMutex.lock(); audioRingBuffer.clear(); audioMutex.unlock();
}
