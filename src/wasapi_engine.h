#pragma once

#include "asio_abi.h"
#include "config.h"
#include "device_discovery.h"
#include "ring_buffer.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <audioclient.h>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace kiwiears {

enum class SampleFormat {
    PCM16,
    PCM24Packed,
    PCM32,
    Float32
};

struct StreamStatus {
    bool     running           = false;
    bool     exclusive         = true;
    bool     captureActive     = false;
    bool     captureExclusive  = false;
    uint32_t sampleRate        = 48000;
    uint32_t asioBufferFrames  = 256;
    uint32_t renderHwFrames    = 0;
    uint32_t captureHwFrames   = 0;
    uint32_t renderBitDepth    = 32;
    uint64_t xrunCount         = 0;
};

class WasapiEngine {
public:
    WasapiEngine();
    ~WasapiEngine();

    WasapiEngine(const WasapiEngine&) = delete;
    WasapiEngine& operator=(const WasapiEngine&) = delete;

    // Prepares WASAPI clients and double-buffers for the given configuration.
    // Populates ASIOBufferInfo::buffers[0..1] for each requested channel.
    bool prepare(const AD1Devices& devices,
                 const DriverConfig& cfg,
                 uint32_t sampleRate,
                 uint32_t asioBufferFrames,
                 ASIOBufferInfo* bufferInfos,
                 long numChannels,
                 const ASIOCallbacks& callbacks,
                 bool hostSupportsTimeInfo,
                 std::string& outError);

    bool start(std::string& outError);
    void stop();
    void dispose();

    long     getInputLatencyFrames() const noexcept;
    long     getOutputLatencyFrames() const noexcept;
    void     getSamplePosition(uint64_t& outSamples, uint64_t& outSystemTimeNs) const noexcept;
    StreamStatus getStatus() const noexcept;

private:
    bool initRenderClient(IMMDevice* device, const DriverConfig& cfg, uint32_t sampleRate,
                          uint32_t asioBufferFrames, std::string& outError);
    bool initCaptureClient(IMMDevice* device, const DriverConfig& cfg, uint32_t sampleRate,
                           uint32_t asioBufferFrames);

    static DWORD WINAPI renderThreadProc(LPVOID param);
    static DWORD WINAPI captureThreadProc(LPVOID param);
    void renderLoop();
    void captureLoop();

    void invokeAsioCallback(long bufIdx);
    static uint64_t nowNanoseconds() noexcept;

    // Configuration & state
    DriverConfig  config_;
    uint32_t      sampleRate_        = 48000;
    uint32_t      asioBufferFrames_  = 256;
    ASIOCallbacks callbacks_         = {};
    bool          hostSupportsTimeInfo_ = false;
    bool          prepared_          = false;
    std::atomic<bool> running_{ false };

    // WASAPI Render
    IAudioClient*       renderClient_   = nullptr;
    IAudioRenderClient* renderService_  = nullptr;
    HANDLE              renderEvent_    = nullptr;
    SampleFormat        renderFormat_   = SampleFormat::PCM32;
    uint32_t            renderChannels_ = 2;
    uint32_t            renderHwFrames_ = 0;
    bool                renderExclusive_ = true;

    // WASAPI Capture
    IAudioClient*        captureClient_   = nullptr;
    IAudioCaptureClient* captureService_  = nullptr;
    HANDLE               captureEvent_    = nullptr;
    SampleFormat         captureFormat_   = SampleFormat::PCM24Packed;
    uint32_t             captureChannels_ = 1;
    uint32_t             captureHwFrames_ = 0;
    bool                 captureActive_   = false;
    bool                 captureExclusive_ = false;

    // Sync & threads
    HANDLE stopEvent_     = nullptr;
    HANDLE renderThread_  = nullptr;
    HANDLE captureThread_ = nullptr;

    // ASIO planar double-buffers (int32_t = ASIOSTInt32LSB)
    std::vector<int32_t> inBuf_[2];
    std::vector<int32_t> outBufL_[2];
    std::vector<int32_t> outBufR_[2];
    bool                 hasInCh_   = false;
    bool                 hasOutL_   = false;
    bool                 hasOutR_   = false;

    // Lock-free bridges & pre-allocated scratch buffers
    AudioRingBuffer      outRing_;
    AudioRingBuffer      inRing_;
    std::vector<int32_t> scratchRenderInterleaved_;
    std::vector<int32_t> scratchCaptureMono_;

    // Timing & telemetry
    std::atomic<uint64_t> samplePos_{ 0 };
    std::atomic<uint64_t> lastSysTimeNs_{ 0 };
    std::atomic<uint64_t> xrunCount_{ 0 };
    uint32_t              renderBitDepth_ = 32;
};

} // namespace kiwiears
