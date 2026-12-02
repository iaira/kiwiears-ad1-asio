#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <unknwn.h>
#include <cstdint>

// {7A4E9C21-3B8D-4F16-9E52-AD10330220E3}
static constexpr CLSID CLSID_KiwiEarsAD1ASIO = {
    0x7a4e9c21, 0x3b8d, 0x4f16, { 0x9e, 0x52, 0xad, 0x10, 0x33, 0x02, 0x20, 0xe3 }
};

static constexpr wchar_t kKiwiEarsAD1AsioClsidStr[] = L"{7A4E9C21-3B8D-4F16-9E52-AD10330220E3}";
static constexpr wchar_t kKiwiEarsAD1AsioRegName[]  = L"Kiwi Ears AD1 ASIO";
static constexpr char    kKiwiEarsAD1AsioNameA[]    = "Kiwi Ears AD1 ASIO";

#pragma pack(push, 4)

typedef long ASIOBool;
enum : ASIOBool {
    ASIOFalse = 0,
    ASIOTrue  = 1
};

typedef double ASIOSampleRate;

typedef struct ASIOSamples {
    unsigned long hi;
    unsigned long lo;
} ASIOSamples;

typedef struct ASIOTimeStamp {
    unsigned long hi;
    unsigned long lo;
} ASIOTimeStamp;

typedef long ASIOSampleType;
enum : ASIOSampleType {
    ASIOSTInt16MSB   = 0,
    ASIOSTInt24MSB   = 1,
    ASIOSTInt32MSB   = 2,
    ASIOSTFloat32MSB = 3,
    ASIOSTFloat64MSB = 4,

    ASIOSTInt32MSB16 = 8,
    ASIOSTInt32MSB18 = 9,
    ASIOSTInt32MSB20 = 10,
    ASIOSTInt32MSB24 = 11,

    ASIOSTInt16LSB   = 16,
    ASIOSTInt24LSB   = 17,
    ASIOSTInt32LSB   = 18,
    ASIOSTFloat32LSB = 19,
    ASIOSTFloat64LSB = 20,

    ASIOSTInt32LSB16 = 24,
    ASIOSTInt32LSB18 = 25,
    ASIOSTInt32LSB20 = 26,
    ASIOSTInt32LSB24 = 27,

    ASIOSTDSDInt8LSB1 = 32,
    ASIOSTDSDInt8MSB1 = 33,
    ASIOSTDSDInt8NER8 = 40
};

typedef long ASIOError;
enum : ASIOError {
    ASE_OK               = 0,
    ASE_SUCCESS          = 0x3f4847a0,
    ASE_NotPresent       = -1000,
    ASE_HWMalfunction    = -999,
    ASE_InvalidParameter = -998,
    ASE_InvalidMode      = -997,
    ASE_SPNotAdvancing   = -996,
    ASE_NoClock          = -995,
    ASE_NoMemory         = -994
};

typedef struct ASIODriverInfo {
    long asioVersion;
    long driverVersion;
    char name[32];
    char errorMessage[124];
    void* sysRef;
} ASIODriverInfo;

typedef struct ASIOClockSource {
    long index;
    long associatedChannel;
    long associatedGroup;
    ASIOBool isCurrentSource;
    char name[32];
} ASIOClockSource;

typedef struct ASIOChannelInfo {
    long channel;
    ASIOBool isInput;
    ASIOBool isActive;
    long channelGroup;
    ASIOSampleType type;
    char name[32];
} ASIOChannelInfo;

typedef struct ASIOBufferInfo {
    ASIOBool isInput;
    long channelNum;
    void* buffers[2];
} ASIOBufferInfo;

typedef enum AsioTimeInfoFlags : unsigned long {
    kSystemTimeValid     = 1u,
    kSamplePositionValid = 1u << 1,
    kSampleRateValid     = 1u << 2,
    kSpeedValid          = 1u << 3,
    kSampleRateChanged   = 1u << 4,
    kClockSourceChanged  = 1u << 5
} AsioTimeInfoFlags;

typedef enum ASIOTimeCodeFlags : unsigned long {
    kTcValid      = 1u,
    kTcRunning    = 1u << 1,
    kTcReverse    = 1u << 2,
    kTcOnspeed    = 1u << 3,
    kTcStill      = 1u << 4,
    kTcSpeedValid = 1u << 8
} ASIOTimeCodeFlags;

typedef struct AsioTimeInfo {
    double speed;
    ASIOTimeStamp systemTime;
    ASIOSamples samplePosition;
    ASIOSampleRate sampleRate;
    unsigned long flags;
    char reserved[12];
} AsioTimeInfo;

typedef struct ASIOTimeCode {
    double speed;
    ASIOSamples timeCodeSamples;
    unsigned long flags;
    char future[64];
} ASIOTimeCode;

typedef struct ASIOTime {
    long reserved[4];
    AsioTimeInfo timeInfo;
    ASIOTimeCode timeCode;
} ASIOTime;

typedef struct ASIOCallbacks {
    void (*bufferSwitch)(long doubleBufferIndex, ASIOBool directProcess);
    void (*sampleRateDidChange)(ASIOSampleRate sRate);
    long (*asioMessage)(long selector, long value, void* message, double* opt);
    ASIOTime* (*bufferSwitchTimeInfo)(ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess);
} ASIOCallbacks;

enum AsioMessageSelector : long {
    kAsioSelectorSupported    = 1,
    kAsioEngineVersion        = 2,
    kAsioResetRequest         = 3,
    kAsioBufferSizeChange     = 4,
    kAsioResyncRequest        = 5,
    kAsioLatenciesChanged     = 6,
    kAsioSupportsTimeInfo     = 7,
    kAsioSupportsTimeCode     = 8,
    kAsioMMCCommand           = 9,
    kAsioSupportsInputMonitor = 10,
    kAsioSupportsInputGain    = 11,
    kAsioSupportsInputMeter   = 12,
    kAsioSupportsOutputGain   = 13,
    kAsioSupportsOutputMeter  = 14,
    kAsioOverload             = 15
};

enum AsioFutureSelector : long {
    kAsioEnableTimeCodeRead      = 1,
    kAsioDisableTimeCodeRead     = 2,
    kAsioSetInputMonitor         = 3,
    kAsioTransport               = 4,
    kAsioSetInputGain            = 5,
    kAsioGetInputMeter           = 6,
    kAsioSetOutputGain           = 7,
    kAsioGetOutputMeter          = 8,
    kAsioCanInputMonitor         = 9,
    kAsioCanTimeInfo             = 10,
    kAsioCanTimeCode             = 11,
    kAsioCanTransport            = 12,
    kAsioCanInputGain            = 13,
    kAsioCanInputMeter           = 14,
    kAsioCanOutputGain           = 15,
    kAsioCanOutputMeter          = 16,
    kAsioOptionalOne             = 17,
    kAsioSetIoFormat             = 0x23111961,
    kAsioGetIoFormat             = 0x23111983,
    kAsioCanDoIoFormat           = 0x23112004,
    kAsioCanReportOverload       = 0x24042012,
    kAsioGetInternalBufferSamples = 0x25042012
};

#pragma pack(pop)

// ABI verification static assertions (matches Steinberg ASIO 2.3 SDK on MSVC x86/x64)
static_assert(sizeof(ASIOSamples) == 8, "ASIOSamples must be 8 bytes");
static_assert(sizeof(ASIOTimeStamp) == 8, "ASIOTimeStamp must be 8 bytes");
static_assert(sizeof(ASIOChannelInfo) == 52, "ASIOChannelInfo must be 52 bytes");
static_assert(sizeof(ASIOClockSource) == 48, "ASIOClockSource must be 48 bytes");
static_assert(sizeof(AsioTimeInfo) == 48, "AsioTimeInfo must be 48 bytes");
static_assert(sizeof(ASIOTimeCode) == 84, "ASIOTimeCode must be 84 bytes");
static_assert(sizeof(ASIOTime) == 148, "ASIOTime must be 148 bytes");
#if defined(_WIN64)
static_assert(sizeof(ASIOBufferInfo) == 24, "ASIOBufferInfo must be 24 bytes on x64");
static_assert(sizeof(ASIOCallbacks) == 32, "ASIOCallbacks must be 32 bytes on x64");
#else
static_assert(sizeof(ASIOBufferInfo) == 16, "ASIOBufferInfo must be 16 bytes on x86");
static_assert(sizeof(ASIOCallbacks) == 16, "ASIOCallbacks must be 16 bytes on x86");
#endif

inline ASIOSamples makeAsioSamples(uint64_t v) noexcept {
    ASIOSamples s;
    s.hi = static_cast<unsigned long>((v >> 32) & 0xFFFFFFFFULL);
    s.lo = static_cast<unsigned long>(v & 0xFFFFFFFFULL);
    return s;
}

inline ASIOTimeStamp makeAsioTimeStamp(uint64_t ns) noexcept {
    ASIOTimeStamp t;
    t.hi = static_cast<unsigned long>((ns >> 32) & 0xFFFFFFFFULL);
    t.lo = static_cast<unsigned long>(ns & 0xFFFFFFFFULL);
    return t;
}

inline uint64_t asioSamplesToU64(const ASIOSamples& s) noexcept {
    return (static_cast<uint64_t>(s.hi) << 32) | static_cast<uint64_t>(s.lo);
}

inline uint64_t asioTimeStampToU64(const ASIOTimeStamp& t) noexcept {
    return (static_cast<uint64_t>(t.hi) << 32) | static_cast<uint64_t>(t.lo);
}

// Steinberg IASIO COM interface (vtable slots 0..2 from IUnknown, 3..23 below).
// On MSVC x86, IUnknown methods use __stdcall and IASIO methods use __thiscall.
// On MSVC x64, all methods use the standard x64 calling convention.
interface IASIO : public IUnknown {
    virtual ASIOBool  init(void* sysHandle) = 0;
    virtual void      getDriverName(char* name) = 0;
    virtual long      getDriverVersion() = 0;
    virtual void      getErrorMessage(char* string) = 0;
    virtual ASIOError start() = 0;
    virtual ASIOError stop() = 0;
    virtual ASIOError getChannels(long* numInputChannels, long* numOutputChannels) = 0;
    virtual ASIOError getLatencies(long* inputLatency, long* outputLatency) = 0;
    virtual ASIOError getBufferSize(long* minSize, long* maxSize, long* preferredSize, long* granularity) = 0;
    virtual ASIOError canSampleRate(ASIOSampleRate sampleRate) = 0;
    virtual ASIOError getSampleRate(ASIOSampleRate* sampleRate) = 0;
    virtual ASIOError setSampleRate(ASIOSampleRate sampleRate) = 0;
    virtual ASIOError getClockSources(ASIOClockSource* clocks, long* numSources) = 0;
    virtual ASIOError setClockSource(long reference) = 0;
    virtual ASIOError getSamplePosition(ASIOSamples* sPos, ASIOTimeStamp* tStamp) = 0;
    virtual ASIOError getChannelInfo(ASIOChannelInfo* info) = 0;
    virtual ASIOError createBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks) = 0;
    virtual ASIOError disposeBuffers() = 0;
    virtual ASIOError controlPanel() = 0;
    virtual ASIOError future(long selector, void* opt) = 0;
    virtual ASIOError outputReady() = 0;
};
