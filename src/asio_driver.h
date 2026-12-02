#pragma once

#include "asio_abi.h"
#include "config.h"
#include "device_discovery.h"
#include "wasapi_engine.h"

#include <atomic>
#include <mutex>
#include <string>

namespace kiwiears {

void dllAddRef() noexcept;
void dllRelease() noexcept;

class KiwiEarsAD1AsioDriver final : public IASIO {
public:
    KiwiEarsAD1AsioDriver();
    ~KiwiEarsAD1AsioDriver();

    KiwiEarsAD1AsioDriver(const KiwiEarsAD1AsioDriver&) = delete;
    KiwiEarsAD1AsioDriver& operator=(const KiwiEarsAD1AsioDriver&) = delete;

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override;
    ULONG   STDMETHODCALLTYPE AddRef() override;
    ULONG   STDMETHODCALLTYPE Release() override;

    // IASIO
    ASIOBool  init(void* sysHandle) override;
    void      getDriverName(char* name) override;
    long      getDriverVersion() override;
    void      getErrorMessage(char* string) override;
    ASIOError start() override;
    ASIOError stop() override;
    ASIOError getChannels(long* numInputChannels, long* numOutputChannels) override;
    ASIOError getLatencies(long* inputLatency, long* outputLatency) override;
    ASIOError getBufferSize(long* minSize, long* maxSize, long* preferredSize, long* granularity) override;
    ASIOError canSampleRate(ASIOSampleRate sampleRate) override;
    ASIOError getSampleRate(ASIOSampleRate* sampleRate) override;
    ASIOError setSampleRate(ASIOSampleRate sampleRate) override;
    ASIOError getClockSources(ASIOClockSource* clocks, long* numSources) override;
    ASIOError setClockSource(long reference) override;
    ASIOError getSamplePosition(ASIOSamples* sPos, ASIOTimeStamp* tStamp) override;
    ASIOError getChannelInfo(ASIOChannelInfo* info) override;
    ASIOError createBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks) override;
    ASIOError disposeBuffers() override;
    ASIOError controlPanel() override;
    ASIOError future(long selector, void* opt) override;
    ASIOError outputReady() override;

private:
    void setError(const std::string& msg);
    static bool isSupportedHardwareRate(uint32_t rate) noexcept;

    std::atomic<ULONG> refCount_{ 1 };
    mutable std::mutex mutex_;

    HWND          sysHandle_ = nullptr;
    bool          initialized_ = false;
    bool          buffersCreated_ = false;
    bool          inActive_ = false;
    bool          outLActive_ = false;
    bool          outRActive_ = false;

    DriverConfig  config_;
    AD1Devices    devices_;
    WasapiEngine  engine_;
    uint32_t      sampleRate_ = 48000;
    ASIOCallbacks callbacks_  = {};
    bool          hasCallbacks_ = false;
    std::string   errorMessage_;
};

} // namespace kiwiears
