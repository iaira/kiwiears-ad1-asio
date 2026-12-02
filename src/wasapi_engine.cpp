#include "wasapi_engine.h"

#include <avrt.h>
#include <ksmedia.h>
#include <mmsystem.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>
#include <iomanip>

namespace kiwiears {

static std::string hrToHex(HRESULT hr) {
    std::ostringstream oss;
    oss << "0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0')
        << static_cast<uint32_t>(hr);
    return oss.str();
}

static REFERENCE_TIME framesToHns(uint32_t frames, uint32_t sampleRate) noexcept {
    return static_cast<REFERENCE_TIME>(
        (10000000.0 * static_cast<double>(frames) / static_cast<double>(sampleRate)) + 0.5);
}

static WAVEFORMATEXTENSIBLE makePcmFormat(uint16_t channels, uint32_t sampleRate,
                                          uint16_t bitsPerSample, uint16_t validBits) noexcept {
    WAVEFORMATEXTENSIBLE wf = {};
    wf.Format.wFormatTag      = WAVE_FORMAT_EXTENSIBLE;
    wf.Format.nChannels       = channels;
    wf.Format.nSamplesPerSec  = sampleRate;
    wf.Format.wBitsPerSample  = bitsPerSample;
    wf.Format.nBlockAlign     = static_cast<WORD>(channels * (bitsPerSample / 8));
    wf.Format.nAvgBytesPerSec = sampleRate * wf.Format.nBlockAlign;
    wf.Format.cbSize          = 22;
    wf.Samples.wValidBitsPerSample = validBits;
    wf.dwChannelMask          = (channels == 1) ? SPEAKER_FRONT_CENTER
                                                : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    wf.SubFormat              = KSDATAFORMAT_SUBTYPE_PCM;
    return wf;
}

static WAVEFORMATEXTENSIBLE makeFloatFormat(uint16_t channels, uint32_t sampleRate) noexcept {
    WAVEFORMATEXTENSIBLE wf = {};
    wf.Format.wFormatTag      = WAVE_FORMAT_EXTENSIBLE;
    wf.Format.nChannels       = channels;
    wf.Format.nSamplesPerSec  = sampleRate;
    wf.Format.wBitsPerSample  = 32;
    wf.Format.nBlockAlign     = static_cast<WORD>(channels * 4);
    wf.Format.nAvgBytesPerSec = sampleRate * wf.Format.nBlockAlign;
    wf.Format.cbSize          = 22;
    wf.Samples.wValidBitsPerSample = 32;
    wf.dwChannelMask          = (channels == 1) ? SPEAKER_FRONT_CENTER
                                                : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
    wf.SubFormat              = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    return wf;
}

static inline int32_t floatToInt32(float f) noexcept {
    if (f >= 1.0f) return INT32_MAX;
    if (f <= -1.0f) return INT32_MIN;
    return static_cast<int32_t>(f * 2147483647.0f);
}

static inline float int32ToFloat(int32_t s) noexcept {
    return static_cast<float>(s) * (1.0f / 2147483648.0f);
}

static void convertInterleavedInt32ToOut(const int32_t* src, uint8_t* dst,
                                         uint32_t frames, uint32_t channels,
                                         SampleFormat fmt) noexcept {
    const uint32_t totalSamples = frames * channels;
    switch (fmt) {
    case SampleFormat::PCM32:
        std::memcpy(dst, src, static_cast<size_t>(totalSamples) * sizeof(int32_t));
        break;
    case SampleFormat::PCM24Packed: {
        uint8_t* p = dst;
        for (uint32_t i = 0; i < totalSamples; ++i) {
            const uint32_t v = static_cast<uint32_t>(src[i]);
            p[0] = static_cast<uint8_t>((v >> 8) & 0xFFu);
            p[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
            p[2] = static_cast<uint8_t>((v >> 24) & 0xFFu);
            p += 3;
        }
        break;
    }
    case SampleFormat::PCM16: {
        auto* p = reinterpret_cast<int16_t*>(dst);
        for (uint32_t i = 0; i < totalSamples; ++i) {
            p[i] = static_cast<int16_t>(src[i] >> 16);
        }
        break;
    }
    case SampleFormat::Float32: {
        auto* p = reinterpret_cast<float*>(dst);
        for (uint32_t i = 0; i < totalSamples; ++i) {
            p[i] = int32ToFloat(src[i]);
        }
        break;
    }
    }
}

static void convertPlanarStereoInt32ToOut(const int32_t* left, const int32_t* right,
                                          uint8_t* dst, uint32_t frames,
                                          SampleFormat fmt) noexcept {
    switch (fmt) {
    case SampleFormat::PCM32: {
        auto* p = reinterpret_cast<int32_t*>(dst);
        for (uint32_t i = 0; i < frames; ++i) {
            p[i * 2]     = left  ? left[i]  : 0;
            p[i * 2 + 1] = right ? right[i] : 0;
        }
        break;
    }
    case SampleFormat::PCM24Packed: {
        uint8_t* p = dst;
        for (uint32_t i = 0; i < frames; ++i) {
            const uint32_t l = static_cast<uint32_t>(left  ? left[i]  : 0);
            const uint32_t r = static_cast<uint32_t>(right ? right[i] : 0);
            p[0] = static_cast<uint8_t>((l >> 8) & 0xFFu);
            p[1] = static_cast<uint8_t>((l >> 16) & 0xFFu);
            p[2] = static_cast<uint8_t>((l >> 24) & 0xFFu);
            p[3] = static_cast<uint8_t>((r >> 8) & 0xFFu);
            p[4] = static_cast<uint8_t>((r >> 16) & 0xFFu);
            p[5] = static_cast<uint8_t>((r >> 24) & 0xFFu);
            p += 6;
        }
        break;
    }
    case SampleFormat::PCM16: {
        auto* p = reinterpret_cast<int16_t*>(dst);
        for (uint32_t i = 0; i < frames; ++i) {
            p[i * 2]     = static_cast<int16_t>((left  ? left[i]  : 0) >> 16);
            p[i * 2 + 1] = static_cast<int16_t>((right ? right[i] : 0) >> 16);
        }
        break;
    }
    case SampleFormat::Float32: {
        auto* p = reinterpret_cast<float*>(dst);
        for (uint32_t i = 0; i < frames; ++i) {
            p[i * 2]     = int32ToFloat(left  ? left[i]  : 0);
            p[i * 2 + 1] = int32ToFloat(right ? right[i] : 0);
        }
        break;
    }
    }
}

static void convertCaptureToMonoInt32(const uint8_t* src, int32_t* dst,
                                      uint32_t frames, uint32_t srcChannels,
                                      SampleFormat fmt) noexcept {
    if (srcChannels == 0) return;
    switch (fmt) {
    case SampleFormat::PCM24Packed: {
        const uint32_t stride = srcChannels * 3;
        for (uint32_t i = 0; i < frames; ++i) {
            const uint8_t* p = src + static_cast<size_t>(i) * stride;
            const uint32_t v = (static_cast<uint32_t>(p[0]) << 8) |
                               (static_cast<uint32_t>(p[1]) << 16) |
                               (static_cast<uint32_t>(p[2]) << 24);
            dst[i] = static_cast<int32_t>(v);
        }
        break;
    }
    case SampleFormat::PCM16: {
        const auto* p = reinterpret_cast<const int16_t*>(src);
        for (uint32_t i = 0; i < frames; ++i) {
            dst[i] = static_cast<int32_t>(p[static_cast<size_t>(i) * srcChannels]) << 16;
        }
        break;
    }
    case SampleFormat::PCM32: {
        const auto* p = reinterpret_cast<const int32_t*>(src);
        for (uint32_t i = 0; i < frames; ++i) {
            dst[i] = p[static_cast<size_t>(i) * srcChannels];
        }
        break;
    }
    case SampleFormat::Float32: {
        const auto* p = reinterpret_cast<const float*>(src);
        for (uint32_t i = 0; i < frames; ++i) {
            dst[i] = floatToInt32(p[static_cast<size_t>(i) * srcChannels]);
        }
        break;
    }
    }
}

WasapiEngine::WasapiEngine() = default;

WasapiEngine::~WasapiEngine() {
    dispose();
}

uint64_t WasapiEngine::nowNanoseconds() noexcept {
    static LARGE_INTEGER freq = []() {
        LARGE_INTEGER f = {};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    const uint64_t f = static_cast<uint64_t>(freq.QuadPart);
    const uint64_t c = static_cast<uint64_t>(now.QuadPart);
    if (f == 0) return 0;
    return (c / f) * 1000000000ULL + ((c % f) * 1000000000ULL) / f;
}

bool WasapiEngine::initRenderClient(IMMDevice* device, const DriverConfig& cfg,
                                    uint32_t sampleRate, uint32_t asioBufferFrames,
                                    std::string& outError) {
    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(&renderClient_));
    if (FAILED(hr) || !renderClient_) {
        outError = "Failed to activate AD1 render IAudioClient (HR=" + hrToHex(hr) + ")";
        return false;
    }

    REFERENCE_TIME defPeriod = 0, minPeriod = 0;
    renderClient_->GetDevicePeriod(&defPeriod, &minPeriod);
    if (minPeriod <= 0) minPeriod = 30000; // 3ms fallback

    renderExclusive_ = cfg.exclusiveMode;

    if (cfg.exclusiveMode) {
        // Select best supported Exclusive format starting from user's preferred bit depth
        struct Candidate { uint16_t bits; SampleFormat fmt; };
        std::vector<Candidate> candidates;
        if (cfg.bitDepth == 16) {
            candidates = { {16, SampleFormat::PCM16}, {24, SampleFormat::PCM24Packed}, {32, SampleFormat::PCM32} };
        } else if (cfg.bitDepth == 24) {
            candidates = { {24, SampleFormat::PCM24Packed}, {32, SampleFormat::PCM32}, {16, SampleFormat::PCM16} };
        } else {
            candidates = { {32, SampleFormat::PCM32}, {24, SampleFormat::PCM24Packed}, {16, SampleFormat::PCM16} };
        }

        WAVEFORMATEXTENSIBLE chosenFmt = {};
        bool foundFmt = false;
        for (const auto& c : candidates) {
            WAVEFORMATEXTENSIBLE wf = makePcmFormat(2, sampleRate, c.bits, c.bits);
            WAVEFORMATEX* closest = nullptr;
            HRESULT fhr = renderClient_->IsFormatSupported(
                AUDCLNT_SHAREMODE_EXCLUSIVE, reinterpret_cast<const WAVEFORMATEX*>(&wf), &closest);
            if (closest) CoTaskMemFree(closest);
            if (fhr == S_OK) {
                chosenFmt = wf;
                renderFormat_ = c.fmt;
                renderBitDepth_ = c.bits;
                renderChannels_ = 2;
                foundFmt = true;
                break;
            }
        }

        if (!foundFmt) {
            outError = "AD1 does not support Exclusive mode at " + std::to_string(sampleRate) + " Hz";
            return false;
        }

        REFERENCE_TIME reqHns = cfg.matchHardwareBuffer
            ? minPeriod
            : (std::max)(minPeriod, framesToHns(asioBufferFrames, sampleRate));

        hr = renderClient_->Initialize(
            AUDCLNT_SHAREMODE_EXCLUSIVE,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
            reqHns,
            reqHns,
            reinterpret_cast<const WAVEFORMATEX*>(&chosenFmt),
            nullptr);

        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
            UINT32 alignedFrames = 0;
            hr = renderClient_->GetBufferSize(&alignedFrames);
            if (FAILED(hr) || alignedFrames == 0) {
                outError = "AD1 GetBufferSize failed during alignment recovery (HR=" + hrToHex(hr) + ")";
                return false;
            }
            const REFERENCE_TIME alignedHns = framesToHns(alignedFrames, sampleRate);
            renderClient_->Release();
            renderClient_ = nullptr;

            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(&renderClient_));
            if (FAILED(hr) || !renderClient_) {
                outError = "AD1 re-Activate failed after alignment (HR=" + hrToHex(hr) + ")";
                return false;
            }
            hr = renderClient_->Initialize(
                AUDCLNT_SHAREMODE_EXCLUSIVE,
                AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                alignedHns,
                alignedHns,
                reinterpret_cast<const WAVEFORMATEX*>(&chosenFmt),
                nullptr);
        }

        if (FAILED(hr)) {
            if (hr == AUDCLNT_E_DEVICE_IN_USE) {
                outError = "AD1 is currently in Exclusive use by another application.";
            } else {
                outError = "AD1 Exclusive Initialize failed (HR=" + hrToHex(hr) + ")";
            }
            return false;
        }
    } else {
        // Shared mode (event-driven, multi-app)
        WAVEFORMATEXTENSIBLE wf = makeFloatFormat(2, sampleRate);
        renderFormat_ = SampleFormat::Float32;
        renderBitDepth_ = 32;
        renderChannels_ = 2;

        // Try IAudioClient3 lowest-latency shared stream if sampleRate matches mix format
        bool initializedShared3 = false;
        IAudioClient3* client3 = nullptr;
        if (SUCCEEDED(renderClient_->QueryInterface(__uuidof(IAudioClient3),
                                                    reinterpret_cast<void**>(&client3))) && client3) {
            WAVEFORMATEX* mixFmt = nullptr;
            if (SUCCEEDED(client3->GetMixFormat(&mixFmt)) && mixFmt) {
                if (mixFmt->nSamplesPerSec == sampleRate && mixFmt->nChannels == 2 &&
                    mixFmt->wBitsPerSample == 32) {
                    UINT32 defF = 0, fundF = 0, minF = 0, maxF = 0;
                    if (SUCCEEDED(client3->GetSharedModeEnginePeriod(mixFmt, &defF, &fundF, &minF, &maxF)) &&
                        minF > 0) {
                        UINT32 targetF = (std::max)(minF, (std::min)(maxF, asioBufferFrames));
                        if (fundF > 0) {
                            targetF = ((targetF + fundF - 1) / fundF) * fundF;
                            if (targetF > maxF) targetF = maxF;
                        }
                        HRESULT hr3 = client3->InitializeSharedAudioStream(
                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK, targetF, mixFmt, nullptr);
                        if (SUCCEEDED(hr3)) {
                            initializedShared3 = true;
                        }
                    }
                }
                CoTaskMemFree(mixFmt);
            }
            client3->Release();
        }

        if (!initializedShared3) {
            const REFERENCE_TIME reqHns = (std::max)(defPeriod, framesToHns(asioBufferFrames, sampleRate));
            const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                                AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            hr = renderClient_->Initialize(
                AUDCLNT_SHAREMODE_SHARED,
                flags,
                reqHns,
                0,
                reinterpret_cast<const WAVEFORMATEX*>(&wf),
                nullptr);
            if (FAILED(hr)) {
                outError = "AD1 Shared Initialize failed (HR=" + hrToHex(hr) + ")";
                return false;
            }
        }
    }

    UINT32 hwFrames = 0;
    hr = renderClient_->GetBufferSize(&hwFrames);
    if (FAILED(hr) || hwFrames == 0) {
        outError = "AD1 GetBufferSize failed (HR=" + hrToHex(hr) + ")";
        return false;
    }
    renderHwFrames_ = hwFrames;

    renderEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!renderEvent_) {
        outError = "Failed to create render event handle";
        return false;
    }
    hr = renderClient_->SetEventHandle(renderEvent_);
    if (FAILED(hr)) {
        outError = "AD1 SetEventHandle failed (HR=" + hrToHex(hr) + ")";
        return false;
    }

    hr = renderClient_->GetService(__uuidof(IAudioRenderClient),
                                   reinterpret_cast<void**>(&renderService_));
    if (FAILED(hr) || !renderService_) {
        outError = "AD1 GetService(IAudioRenderClient) failed (HR=" + hrToHex(hr) + ")";
        return false;
    }

    return true;
}

bool WasapiEngine::initCaptureClient(IMMDevice* device, const DriverConfig& cfg,
                                     uint32_t sampleRate, uint32_t asioBufferFrames) {
    if (!device) return false;

    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(&captureClient_));
    if (FAILED(hr) || !captureClient_) {
        return false;
    }

    REFERENCE_TIME defPeriod = 0, minPeriod = 0;
    captureClient_->GetDevicePeriod(&defPeriod, &minPeriod);
    if (minPeriod <= 0) minPeriod = 30000;

    bool initialized = false;

    // Try Exclusive 48 kHz mono PCM24p -> PCM16 when in Exclusive mode and rate == 48000
    if (cfg.exclusiveMode && sampleRate == 48000) {
        struct CapCand { uint16_t bits; SampleFormat fmt; };
        const CapCand cands[] = { {24, SampleFormat::PCM24Packed}, {16, SampleFormat::PCM16} };

        for (const auto& c : cands) {
            WAVEFORMATEXTENSIBLE wf = makePcmFormat(1, sampleRate, c.bits, c.bits);
            WAVEFORMATEX* closest = nullptr;
            HRESULT fhr = captureClient_->IsFormatSupported(
                AUDCLNT_SHAREMODE_EXCLUSIVE, reinterpret_cast<const WAVEFORMATEX*>(&wf), &closest);
            if (closest) CoTaskMemFree(closest);
            if (fhr != S_OK) continue;

            REFERENCE_TIME reqHns = (std::max)(minPeriod, framesToHns(asioBufferFrames, sampleRate));
            hr = captureClient_->Initialize(
                AUDCLNT_SHAREMODE_EXCLUSIVE,
                AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                reqHns,
                reqHns,
                reinterpret_cast<const WAVEFORMATEX*>(&wf),
                nullptr);

            if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
                UINT32 alignedFrames = 0;
                if (SUCCEEDED(captureClient_->GetBufferSize(&alignedFrames)) && alignedFrames > 0) {
                    const REFERENCE_TIME alignedHns = framesToHns(alignedFrames, sampleRate);
                    captureClient_->Release();
                    captureClient_ = nullptr;
                    if (SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                                   reinterpret_cast<void**>(&captureClient_))) && captureClient_) {
                        hr = captureClient_->Initialize(
                            AUDCLNT_SHAREMODE_EXCLUSIVE,
                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                            alignedHns,
                            alignedHns,
                            reinterpret_cast<const WAVEFORMATEX*>(&wf),
                            nullptr);
                    }
                }
            }

            if (SUCCEEDED(hr)) {
                captureFormat_ = c.fmt;
                captureChannels_ = 1;
                captureExclusive_ = true;
                initialized = true;
                break;
            }

            // Re-activate for next attempt if Initialize failed
            if (captureClient_) {
                captureClient_->Release();
                captureClient_ = nullptr;
            }
            if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                        reinterpret_cast<void**>(&captureClient_))) || !captureClient_) {
                return false;
            }
        }
    }

    // Graceful fallback: Shared mode with AUTOCONVERTPCM (supports all sample rates 44.1..384 kHz)
    if (!initialized && captureClient_) {
        WAVEFORMATEXTENSIBLE wf = makeFloatFormat(1, sampleRate);
        const REFERENCE_TIME reqHns = (std::max)(defPeriod, framesToHns(asioBufferFrames, sampleRate));
        const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = captureClient_->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            flags,
            reqHns,
            0,
            reinterpret_cast<const WAVEFORMATEX*>(&wf),
            nullptr);
        if (SUCCEEDED(hr)) {
            captureFormat_ = SampleFormat::Float32;
            captureChannels_ = 1;
            captureExclusive_ = false;
            initialized = true;
        }
    }

    if (!initialized) {
        if (captureClient_) {
            captureClient_->Release();
            captureClient_ = nullptr;
        }
        return false;
    }

    UINT32 hwFrames = 0;
    if (FAILED(captureClient_->GetBufferSize(&hwFrames)) || hwFrames == 0) {
        captureClient_->Release();
        captureClient_ = nullptr;
        return false;
    }
    captureHwFrames_ = hwFrames;

    captureEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!captureEvent_ || FAILED(captureClient_->SetEventHandle(captureEvent_))) {
        if (captureEvent_) { CloseHandle(captureEvent_); captureEvent_ = nullptr; }
        captureClient_->Release();
        captureClient_ = nullptr;
        return false;
    }

    if (FAILED(captureClient_->GetService(__uuidof(IAudioCaptureClient),
                                          reinterpret_cast<void**>(&captureService_))) || !captureService_) {
        CloseHandle(captureEvent_);
        captureEvent_ = nullptr;
        captureClient_->Release();
        captureClient_ = nullptr;
        return false;
    }

    captureActive_ = true;
    return true;
}

bool WasapiEngine::prepare(const AD1Devices& devices,
                           const DriverConfig& cfg,
                           uint32_t sampleRate,
                           uint32_t asioBufferFrames,
                           ASIOBufferInfo* bufferInfos,
                           long numChannels,
                           const ASIOCallbacks& callbacks,
                           bool hostSupportsTimeInfo,
                           std::string& outError) {
    dispose();

    if (!devices.render.device) {
        outError = "Kiwi Ears AD1 render endpoint is not available.";
        return false;
    }
    if (asioBufferFrames < 32 || asioBufferFrames > 8192) {
        outError = "Unsupported ASIO buffer size: " + std::to_string(asioBufferFrames);
        return false;
    }

    config_ = cfg;
    sampleRate_ = sampleRate;
    asioBufferFrames_ = asioBufferFrames;
    callbacks_ = callbacks;
    hostSupportsTimeInfo_ = hostSupportsTimeInfo;

    // Allocate ASIO planar double buffers
    for (int i = 0; i < 2; ++i) {
        inBuf_[i].assign(asioBufferFrames, 0);
        outBufL_[i].assign(asioBufferFrames, 0);
        outBufR_[i].assign(asioBufferFrames, 0);
    }

    hasInCh_ = false;
    hasOutL_ = false;
    hasOutR_ = false;

    for (long i = 0; i < numChannels; ++i) {
        ASIOBufferInfo& info = bufferInfos[i];
        if (info.isInput == ASIOTrue) {
            if (info.channelNum == 0) {
                hasInCh_ = true;
                info.buffers[0] = inBuf_[0].data();
                info.buffers[1] = inBuf_[1].data();
            } else {
                outError = "Invalid input channel index requested.";
                dispose();
                return false;
            }
        } else {
            if (info.channelNum == 0) {
                hasOutL_ = true;
                info.buffers[0] = outBufL_[0].data();
                info.buffers[1] = outBufL_[1].data();
            } else if (info.channelNum == 1) {
                hasOutR_ = true;
                info.buffers[0] = outBufR_[0].data();
                info.buffers[1] = outBufR_[1].data();
            } else {
                outError = "Invalid output channel index requested.";
                dispose();
                return false;
            }
        }
    }

    if (!initRenderClient(devices.render.device, cfg, sampleRate, asioBufferFrames, outError)) {
        dispose();
        return false;
    }

    if (hasInCh_ && cfg.enableInput && devices.capture.device) {
        // Best-effort capture init: if mic endpoint is busy or unavailable, playback still succeeds
        initCaptureClient(devices.capture.device, cfg, sampleRate, asioBufferFrames);
    }

    const uint32_t ringCap = (std::max)(asioBufferFrames_, renderHwFrames_) * 8u;
    outRing_.init(ringCap, 2);
    inRing_.init(ringCap, 1);
    scratchRenderInterleaved_.assign(static_cast<size_t>(renderHwFrames_) * 2u, 0);
    scratchCaptureMono_.assign((std::max)(captureHwFrames_, asioBufferFrames_) * 2u, 0);

    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent_) {
        outError = "Failed to create stop event.";
        dispose();
        return false;
    }

    samplePos_.store(0, std::memory_order_relaxed);
    lastSysTimeNs_.store(nowNanoseconds(), std::memory_order_relaxed);
    xrunCount_.store(0, std::memory_order_relaxed);

    prepared_ = true;
    return true;
}

bool WasapiEngine::start(std::string& outError) {
    if (!prepared_) {
        outError = "Buffers not created before start().";
        return false;
    }
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }

    ResetEvent(stopEvent_);
    outRing_.clear();
    inRing_.clear();
    samplePos_.store(0, std::memory_order_relaxed);
    lastSysTimeNs_.store(nowNanoseconds(), std::memory_order_relaxed);
    xrunCount_.store(0, std::memory_order_relaxed);

    // Prime render buffer with silence before calling Start() (required for Exclusive event-driven mode)
    BYTE* pData = nullptr;
    HRESULT hr = renderService_->GetBuffer(renderHwFrames_, &pData);
    if (SUCCEEDED(hr) && pData) {
        renderService_->ReleaseBuffer(renderHwFrames_, AUDCLNT_BUFFERFLAGS_SILENT);
    }

    running_.store(true, std::memory_order_release);

    if (captureActive_ && captureClient_) {
        if (SUCCEEDED(captureClient_->Start())) {
            captureThread_ = CreateThread(nullptr, 0, captureThreadProc, this, 0, nullptr);
        } else {
            captureActive_ = false;
        }
    }

    hr = renderClient_->Start();
    if (FAILED(hr)) {
        running_.store(false, std::memory_order_release);
        SetEvent(stopEvent_);
        if (captureThread_) {
            WaitForSingleObject(captureThread_, 2000);
            CloseHandle(captureThread_);
            captureThread_ = nullptr;
        }
        if (captureClient_) captureClient_->Stop();
        outError = "AD1 IAudioClient::Start failed (HR=" + hrToHex(hr) + ")";
        return false;
    }

    renderThread_ = CreateThread(nullptr, 0, renderThreadProc, this, 0, nullptr);
    if (!renderThread_) {
        running_.store(false, std::memory_order_release);
        renderClient_->Stop();
        SetEvent(stopEvent_);
        if (captureThread_) {
            WaitForSingleObject(captureThread_, 2000);
            CloseHandle(captureThread_);
            captureThread_ = nullptr;
        }
        if (captureClient_) captureClient_->Stop();
        outError = "Failed to create audio render thread.";
        return false;
    }

    return true;
}

void WasapiEngine::stop() {
    if (!running_.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    if (stopEvent_) {
        SetEvent(stopEvent_);
    }

    if (renderThread_) {
        WaitForSingleObject(renderThread_, 3000);
        CloseHandle(renderThread_);
        renderThread_ = nullptr;
    }
    if (captureThread_) {
        WaitForSingleObject(captureThread_, 3000);
        CloseHandle(captureThread_);
        captureThread_ = nullptr;
    }

    if (renderClient_) {
        renderClient_->Stop();
        renderClient_->Reset();
    }
    if (captureClient_) {
        captureClient_->Stop();
        captureClient_->Reset();
    }
}

void WasapiEngine::dispose() {
    stop();

    if (renderService_)  { renderService_->Release();  renderService_ = nullptr; }
    if (renderClient_)   { renderClient_->Release();   renderClient_ = nullptr; }
    if (captureService_) { captureService_->Release(); captureService_ = nullptr; }
    if (captureClient_)  { captureClient_->Release();  captureClient_ = nullptr; }

    if (renderEvent_)  { CloseHandle(renderEvent_);  renderEvent_ = nullptr; }
    if (captureEvent_) { CloseHandle(captureEvent_); captureEvent_ = nullptr; }
    if (stopEvent_)    { CloseHandle(stopEvent_);    stopEvent_ = nullptr; }

    for (int i = 0; i < 2; ++i) {
        inBuf_[i].clear();
        outBufL_[i].clear();
        outBufR_[i].clear();
    }

    captureActive_ = false;
    captureExclusive_ = false;
    renderHwFrames_ = 0;
    captureHwFrames_ = 0;
    prepared_ = false;
}

long WasapiEngine::getInputLatencyFrames() const noexcept {
    if (!hasInCh_) return 0;
    const uint32_t hw = captureActive_ ? captureHwFrames_ : 0;
    return static_cast<long>(asioBufferFrames_ + hw);
}

long WasapiEngine::getOutputLatencyFrames() const noexcept {
    const uint32_t hw = renderHwFrames_ > 0 ? renderHwFrames_ : asioBufferFrames_;
    if (renderExclusive_) {
        // Exclusive double-buffered: 1 hardware period + bridge overhead (0 if exact match)
        const uint32_t bridge = (asioBufferFrames_ == hw) ? 0u : asioBufferFrames_;
        return static_cast<long>(hw + bridge);
    }
    return static_cast<long>(hw + asioBufferFrames_);
}

void WasapiEngine::getSamplePosition(uint64_t& outSamples, uint64_t& outSystemTimeNs) const noexcept {
    outSamples = samplePos_.load(std::memory_order_acquire);
    outSystemTimeNs = lastSysTimeNs_.load(std::memory_order_acquire);
}

StreamStatus WasapiEngine::getStatus() const noexcept {
    StreamStatus st;
    st.running          = running_.load(std::memory_order_acquire);
    st.exclusive        = renderExclusive_;
    st.captureActive    = captureActive_;
    st.captureExclusive = captureExclusive_;
    st.sampleRate       = sampleRate_;
    st.asioBufferFrames = asioBufferFrames_;
    st.renderHwFrames   = renderHwFrames_;
    st.captureHwFrames  = captureHwFrames_;
    st.renderBitDepth   = renderBitDepth_;
    st.xrunCount        = xrunCount_.load(std::memory_order_relaxed);
    return st;
}

void WasapiEngine::invokeAsioCallback(long bufIdx) {
    // Pull mono input samples for the host if input is active
    if (hasInCh_) {
        int32_t* dst = inBuf_[bufIdx].data();
        const uint32_t got = inRing_.readInterleaved(dst, asioBufferFrames_);
        if (got < asioBufferFrames_) {
            std::memset(dst + got, 0, static_cast<size_t>(asioBufferFrames_ - got) * sizeof(int32_t));
        }
    }

    const uint64_t nowNs = nowNanoseconds();
    const uint64_t pos   = samplePos_.fetch_add(asioBufferFrames_, std::memory_order_acq_rel);
    lastSysTimeNs_.store(nowNs, std::memory_order_release);

    if (hostSupportsTimeInfo_ && callbacks_.bufferSwitchTimeInfo) {
        ASIOTime t = {};
        t.timeInfo.speed          = 1.0;
        t.timeInfo.systemTime     = makeAsioTimeStamp(nowNs);
        t.timeInfo.samplePosition = makeAsioSamples(pos);
        t.timeInfo.sampleRate     = static_cast<ASIOSampleRate>(sampleRate_);
        t.timeInfo.flags          = kSystemTimeValid | kSamplePositionValid | kSampleRateValid | kSpeedValid;
        callbacks_.bufferSwitchTimeInfo(&t, bufIdx, ASIOTrue);
    } else if (callbacks_.bufferSwitch) {
        callbacks_.bufferSwitch(bufIdx, ASIOTrue);
    }
}

DWORD WINAPI WasapiEngine::renderThreadProc(LPVOID param) {
    auto* self = static_cast<WasapiEngine*>(param);
    self->renderLoop();
    return 0;
}

DWORD WINAPI WasapiEngine::captureThreadProc(LPVOID param) {
    auto* self = static_cast<WasapiEngine*>(param);
    self->captureLoop();
    return 0;
}

void WasapiEngine::renderLoop() {
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    timeBeginPeriod(1);

    DWORD taskIndex = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    if (mmcss) {
        AvSetMmThreadPriority(mmcss, AVRT_PRIORITY_CRITICAL);
    } else {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    }

    HANDLE waitHandles[2] = { stopEvent_, renderEvent_ };
    long bufIdx = 0;

    while (running_.load(std::memory_order_acquire)) {
        const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 2000);
        if (waitRes == WAIT_OBJECT_0) {
            break; // stopEvent_ signaled
        }
        if (waitRes == WAIT_TIMEOUT) {
            xrunCount_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        if (waitRes != WAIT_OBJECT_0 + 1) {
            break;
        }

        UINT32 framesToWrite = renderHwFrames_;
        if (!renderExclusive_) {
            UINT32 padding = 0;
            if (FAILED(renderClient_->GetCurrentPadding(&padding))) {
                break;
            }
            if (padding >= renderHwFrames_) {
                continue;
            }
            framesToWrite = renderHwFrames_ - padding;
        }
        if (framesToWrite == 0) {
            continue;
        }

        BYTE* pData = nullptr;
        HRESULT hr = renderService_->GetBuffer(framesToWrite, &pData);
        if (FAILED(hr) || !pData) {
            if (hr == AUDCLNT_E_DEVICE_INVALIDATED) {
                break;
            }
            xrunCount_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }

        // Fast zero-copy path when ASIO buffer size matches WASAPI period exactly
        if (framesToWrite == asioBufferFrames_ && outRing_.availableRead() == 0) {
            invokeAsioCallback(bufIdx);
            convertPlanarStereoInt32ToOut(
                hasOutL_ ? outBufL_[bufIdx].data() : nullptr,
                hasOutR_ ? outBufR_[bufIdx].data() : nullptr,
                pData,
                framesToWrite,
                renderFormat_);
            bufIdx ^= 1;
        } else {
            // Ring-buffer bridge for arbitrary power-of-2 DAW buffer sizes
            while (outRing_.availableRead() < framesToWrite && running_.load(std::memory_order_acquire)) {
                invokeAsioCallback(bufIdx);
                outRing_.writeStereoPlanar(
                    hasOutL_ ? outBufL_[bufIdx].data() : nullptr,
                    hasOutR_ ? outBufR_[bufIdx].data() : nullptr,
                    asioBufferFrames_);
                bufIdx ^= 1;
            }

            if (scratchRenderInterleaved_.size() < static_cast<size_t>(framesToWrite) * 2u) {
                // Defensive check (pre-allocated in prepare())
                renderService_->ReleaseBuffer(framesToWrite, AUDCLNT_BUFFERFLAGS_SILENT);
                continue;
            }

            const uint32_t readFrames = outRing_.readInterleaved(scratchRenderInterleaved_.data(), framesToWrite);
            if (readFrames < framesToWrite) {
                std::memset(
                    scratchRenderInterleaved_.data() + static_cast<size_t>(readFrames) * 2u,
                    0,
                    static_cast<size_t>(framesToWrite - readFrames) * 2u * sizeof(int32_t));
                xrunCount_.fetch_add(1, std::memory_order_relaxed);
            }

            convertInterleavedInt32ToOut(
                scratchRenderInterleaved_.data(),
                pData,
                framesToWrite,
                2,
                renderFormat_);
        }

        renderService_->ReleaseBuffer(framesToWrite, 0);
    }

    if (mmcss) {
        AvRevertMmThreadCharacteristics(mmcss);
    }
    timeEndPeriod(1);
    if (SUCCEEDED(coHr)) {
        CoUninitialize();
    }
}

void WasapiEngine::captureLoop() {
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    DWORD taskIndex = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    if (mmcss) {
        AvSetMmThreadPriority(mmcss, AVRT_PRIORITY_CRITICAL);
    }

    HANDLE waitHandles[2] = { stopEvent_, captureEvent_ };
    const uint32_t maxBufferedFrames = (std::max)(asioBufferFrames_, captureHwFrames_) * 4u;

    while (running_.load(std::memory_order_acquire)) {
        const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 1000);
        if (waitRes == WAIT_OBJECT_0) {
            break;
        }
        if (waitRes != WAIT_OBJECT_0 + 1) {
            continue;
        }

        UINT32 packetLength = 0;
        while (SUCCEEDED(captureService_->GetNextPacketSize(&packetLength)) && packetLength > 0) {
            BYTE* pData = nullptr;
            UINT32 numFrames = 0;
            DWORD flags = 0;
            HRESULT hr = captureService_->GetBuffer(&pData, &numFrames, &flags, nullptr, nullptr);
            if (FAILED(hr)) break;

            if (numFrames > 0) {
                const uint32_t chunkMax = static_cast<uint32_t>(scratchCaptureMono_.size());
                const uint32_t toProcess = (numFrames < chunkMax) ? numFrames : chunkMax;

                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) || !pData) {
                    std::memset(scratchCaptureMono_.data(), 0, static_cast<size_t>(toProcess) * sizeof(int32_t));
                } else {
                    convertCaptureToMonoInt32(pData, scratchCaptureMono_.data(), toProcess,
                                              captureChannels_, captureFormat_);
                }

                // Bound drift if capture slightly outpaces render
                const uint32_t curAvail = inRing_.availableRead();
                if (curAvail > maxBufferedFrames) {
                    inRing_.drop(curAvail - asioBufferFrames_);
                }
                inRing_.writeInterleaved(scratchCaptureMono_.data(), toProcess);
            }

            captureService_->ReleaseBuffer(numFrames);
        }
    }

    if (mmcss) {
        AvRevertMmThreadCharacteristics(mmcss);
    }
    if (SUCCEEDED(coHr)) {
        CoUninitialize();
    }
}

} // namespace kiwiears
