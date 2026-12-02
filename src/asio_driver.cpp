#include "asio_driver.h"
#include "control_panel.h"

#include <cmath>
#include <cstring>

namespace kiwiears {

static constexpr uint32_t kSupportedRates[] = {
    44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000
};

KiwiEarsAD1AsioDriver::KiwiEarsAD1AsioDriver() {
    dllAddRef();
    config_ = loadDriverConfig();
}

KiwiEarsAD1AsioDriver::~KiwiEarsAD1AsioDriver() {
    engine_.dispose();
    devices_.release();
    dllRelease();
}

void KiwiEarsAD1AsioDriver::setError(const std::string& msg) {
    errorMessage_ = msg;
}

bool KiwiEarsAD1AsioDriver::isSupportedHardwareRate(uint32_t rate) noexcept {
    for (uint32_t r : kSupportedRates) {
        if (r == rate) return true;
    }
    return false;
}

// ============================================================================
// IUnknown
// ============================================================================

HRESULT STDMETHODCALLTYPE KiwiEarsAD1AsioDriver::QueryInterface(REFIID riid, void** ppvObject) {
    if (!ppvObject) return E_POINTER;
    *ppvObject = nullptr;

    // ASIO hosts pass the driver's own CLSID as the requested IID!
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualGUID(riid, CLSID_KiwiEarsAD1ASIO)) {
        *ppvObject = static_cast<IASIO*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE KiwiEarsAD1AsioDriver::AddRef() {
    return refCount_.fetch_add(1, std::memory_order_relaxed) + 1;
}

ULONG STDMETHODCALLTYPE KiwiEarsAD1AsioDriver::Release() {
    const ULONG c = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (c == 0) {
        delete this;
    }
    return c;
}

// ============================================================================
// IASIO
// ============================================================================

ASIOBool KiwiEarsAD1AsioDriver::init(void* sysHandle) {
    std::lock_guard<std::mutex> lock(mutex_);

    sysHandle_ = static_cast<HWND>(sysHandle);
    config_ = loadDriverConfig();
    errorMessage_.clear();

    if (!discoverAD1Devices(devices_)) {
        setError("Kiwi Ears AD1 (USB\\VID_3302&PID_20E3) not found. Please connect the device.");
        initialized_ = false;
        return ASIOFalse;
    }

    initialized_ = true;
    return ASIOTrue;
}

void KiwiEarsAD1AsioDriver::getDriverName(char* name) {
    if (!name) return;
    strncpy_s(name, 32, kKiwiEarsAD1AsioNameA, _TRUNCATE);
}

long KiwiEarsAD1AsioDriver::getDriverVersion() {
    return 100; // v1.0.0
}

void KiwiEarsAD1AsioDriver::getErrorMessage(char* string) {
    if (!string) return;
    std::lock_guard<std::mutex> lock(mutex_);
    strncpy_s(string, 124, errorMessage_.c_str(), _TRUNCATE);
}

ASIOError KiwiEarsAD1AsioDriver::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_ || !buffersCreated_) {
        setError("Driver not initialized or buffers not created.");
        return ASE_NotPresent;
    }
    std::string err;
    if (!engine_.start(err)) {
        setError(err);
        return ASE_HWMalfunction;
    }
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    engine_.stop();
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::getChannels(long* numInputChannels, long* numOutputChannels) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (numInputChannels) {
        *numInputChannels = (config_.enableInput && devices_.capture.device != nullptr) ? 1 : 0;
    }
    if (numOutputChannels) {
        *numOutputChannels = 2;
    }
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::getLatencies(long* inputLatency, long* outputLatency) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (inputLatency) {
        *inputLatency = buffersCreated_
            ? engine_.getInputLatencyFrames()
            : static_cast<long>(config_.preferredBufferFrames);
    }
    if (outputLatency) {
        *outputLatency = buffersCreated_
            ? engine_.getOutputLatencyFrames()
            : static_cast<long>(config_.preferredBufferFrames * 2);
    }
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::getBufferSize(long* minSize, long* maxSize,
                                               long* preferredSize, long* granularity) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (minSize)       *minSize       = 128;
    if (maxSize)       *maxSize       = 2048;
    if (preferredSize) *preferredSize = static_cast<long>(config_.preferredBufferFrames);
    if (granularity)   *granularity   = -1; // Power-of-two steps (DAWs like Pro Tools love this)
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::canSampleRate(ASIOSampleRate sampleRate) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (sampleRate <= 0.0 || !std::isfinite(sampleRate)) return ASE_NoClock;

    const uint32_t rounded = static_cast<uint32_t>(std::llround(sampleRate));
    if (std::fabs(sampleRate - static_cast<double>(rounded)) > 1.0) {
        return ASE_NoClock;
    }
    return isSupportedHardwareRate(rounded) ? ASE_OK : ASE_NoClock;
}

ASIOError KiwiEarsAD1AsioDriver::getSampleRate(ASIOSampleRate* sampleRate) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (!sampleRate) return ASE_InvalidParameter;
    *sampleRate = static_cast<ASIOSampleRate>(sampleRate_);
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::setSampleRate(ASIOSampleRate sampleRate) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (sampleRate <= 0.0 || !std::isfinite(sampleRate)) return ASE_NoClock;

    const uint32_t rounded = static_cast<uint32_t>(std::llround(sampleRate));
    if (std::fabs(sampleRate - static_cast<double>(rounded)) > 1.0 ||
        !isSupportedHardwareRate(rounded)) {
        setError("Unsupported sample rate requested.");
        return ASE_NoClock;
    }

    if (sampleRate_ != rounded) {
        sampleRate_ = rounded;
        if (hasCallbacks_ && callbacks_.sampleRateDidChange) {
            callbacks_.sampleRateDidChange(static_cast<ASIOSampleRate>(sampleRate_));
        }
    }
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::getClockSources(ASIOClockSource* clocks, long* numSources) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (!clocks || !numSources || *numSources < 1) return ASE_InvalidParameter;

    clocks[0].index             = 0;
    clocks[0].associatedChannel = -1;
    clocks[0].associatedGroup   = -1;
    clocks[0].isCurrentSource   = ASIOTrue;
    strncpy_s(clocks[0].name, sizeof(clocks[0].name), "AD1 Internal USB Clock", _TRUNCATE);
    *numSources = 1;
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::setClockSource(long reference) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    return (reference == 0) ? ASE_OK : ASE_InvalidParameter;
}

ASIOError KiwiEarsAD1AsioDriver::getSamplePosition(ASIOSamples* sPos, ASIOTimeStamp* tStamp) {
    if (!initialized_) return ASE_NotPresent;
    if (!sPos || !tStamp) return ASE_InvalidParameter;

    uint64_t samples = 0, ns = 0;
    engine_.getSamplePosition(samples, ns);
    *sPos   = makeAsioSamples(samples);
    *tStamp = makeAsioTimeStamp(ns);
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::getChannelInfo(ASIOChannelInfo* info) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (!info) return ASE_InvalidParameter;

    info->channelGroup = 0;
    info->type         = ASIOSTInt32LSB;

    if (info->isInput == ASIOTrue) {
        const long maxIn = (config_.enableInput && devices_.capture.device != nullptr) ? 1 : 0;
        if (info->channel < 0 || info->channel >= maxIn) {
            return ASE_InvalidParameter;
        }
        info->isActive = inActive_ ? ASIOTrue : ASIOFalse;
        strncpy_s(info->name, sizeof(info->name), "AD1 Mic In 1", _TRUNCATE);
        return ASE_OK;
    } else {
        if (info->channel < 0 || info->channel >= 2) {
            return ASE_InvalidParameter;
        }
        if (info->channel == 0) {
            info->isActive = outLActive_ ? ASIOTrue : ASIOFalse;
            strncpy_s(info->name, sizeof(info->name), "AD1 Out L", _TRUNCATE);
        } else {
            info->isActive = outRActive_ ? ASIOTrue : ASIOFalse;
            strncpy_s(info->name, sizeof(info->name), "AD1 Out R", _TRUNCATE);
        }
        return ASE_OK;
    }
}

ASIOError KiwiEarsAD1AsioDriver::createBuffers(ASIOBufferInfo* bufferInfos, long numChannels,
                                               long bufferSize, ASIOCallbacks* callbacks) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return ASE_NotPresent;
    if (!bufferInfos || numChannels <= 0 || !callbacks) {
        setError("Invalid parameters passed to createBuffers().");
        return ASE_InvalidParameter;
    }
    if (bufferSize < 64 || bufferSize > 8192) {
        setError("Requested buffer size out of range [64..8192].");
        return ASE_InvalidParameter;
    }

    // Reload latest config & refresh device handles in case user re-plugged AD1
    config_ = loadDriverConfig();
    if (!devices_.render.device && !discoverAD1Devices(devices_)) {
        setError("Kiwi Ears AD1 disconnected.");
        return ASE_NotPresent;
    }

    callbacks_ = *callbacks;
    hasCallbacks_ = true;

    bool hostTimeInfo = false;
    if (callbacks_.asioMessage && callbacks_.bufferSwitchTimeInfo) {
        if (callbacks_.asioMessage(kAsioSelectorSupported, kAsioSupportsTimeInfo, nullptr, nullptr) == 1 &&
            callbacks_.asioMessage(kAsioSupportsTimeInfo, 0, nullptr, nullptr) == 1) {
            hostTimeInfo = true;
        }
    }

    std::string err;
    if (!engine_.prepare(devices_, config_, sampleRate_, static_cast<uint32_t>(bufferSize),
                         bufferInfos, numChannels, callbacks_, hostTimeInfo, err)) {
        setError(err);
        buffersCreated_ = false;
        return ASE_InvalidMode;
    }

    inActive_ = false;
    outLActive_ = false;
    outRActive_ = false;
    for (long i = 0; i < numChannels; ++i) {
        if (bufferInfos[i].isInput == ASIOTrue && bufferInfos[i].channelNum == 0) inActive_ = true;
        if (bufferInfos[i].isInput == ASIOFalse && bufferInfos[i].channelNum == 0) outLActive_ = true;
        if (bufferInfos[i].isInput == ASIOFalse && bufferInfos[i].channelNum == 1) outRActive_ = true;
    }

    buffersCreated_ = true;
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::disposeBuffers() {
    std::lock_guard<std::mutex> lock(mutex_);
    engine_.dispose();
    buffersCreated_ = false;
    inActive_ = false;
    outLActive_ = false;
    outRActive_ = false;
    hasCallbacks_ = false;
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::controlPanel() {
    DriverConfig cfgCopy;
    ControlPanelInfo panelInfo;
    HWND parent = nullptr;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        cfgCopy = loadDriverConfig();
        panelInfo.deviceConnected = (devices_.render.device != nullptr);
        panelInfo.renderName      = devices_.render.friendlyName;
        panelInfo.captureName     = devices_.capture.friendlyName;
        panelInfo.pnpId           = devices_.render.pnpId;
        panelInfo.status          = engine_.getStatus();
        if (panelInfo.status.sampleRate == 0) {
            panelInfo.status.sampleRate = sampleRate_;
        }
        parent = sysHandle_;
    }

    const bool changed = showControlPanelDialog(parent, cfgCopy, panelInfo);
    if (changed) {
        ASIOCallbacks cbCopy = {};
        bool notifyReset = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            config_ = cfgCopy;
            if (hasCallbacks_ && callbacks_.asioMessage) {
                cbCopy = callbacks_;
                notifyReset = true;
            }
        }
        if (notifyReset) {
            if (cbCopy.asioMessage(kAsioSelectorSupported, kAsioResetRequest, nullptr, nullptr) == 1) {
                cbCopy.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
            }
        }
    }
    return ASE_OK;
}

ASIOError KiwiEarsAD1AsioDriver::future(long selector, void* /*opt*/) {
    switch (selector) {
    case kAsioCanTimeInfo:
        return ASE_SUCCESS;
    case kAsioCanTimeCode:
    case kAsioCanInputMonitor:
    case kAsioCanTransport:
    case kAsioCanInputGain:
    case kAsioCanInputMeter:
    case kAsioCanOutputGain:
    case kAsioCanOutputMeter:
    default:
        return ASE_InvalidParameter;
    }
}

ASIOError KiwiEarsAD1AsioDriver::outputReady() {
    // We consume output buffers synchronously right after bufferSwitch/bufferSwitchTimeInfo returns.
    // Returning ASE_NotPresent tells the host per ASIO 2.x spec that outputReady() is not needed.
    return ASE_NotPresent;
}

} // namespace kiwiears
