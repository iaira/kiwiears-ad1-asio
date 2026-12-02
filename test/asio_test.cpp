#include "asio_abi.h"
#include "../src/config.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using DllGetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, LPVOID*);
using DllCanUnloadNowFn   = HRESULT(STDAPICALLTYPE*)();

struct TestHostState {
    ASIOBufferInfo*       buffers = nullptr;
    long                  numChannels = 0;
    long                  bufferSize = 256;
    double                sampleRate = 48000.0;
    bool                  playTone = false;
    double                phase = 0.0;
    std::atomic<uint64_t> callbackCount{ 0 };
    std::atomic<uint64_t> lastSamplePos{ 0 };
    std::atomic<uint64_t> lastSysTimeNs{ 0 };
    std::atomic<bool>     monotonicOk{ true };
    std::atomic<bool>     timeInfoValid{ true };
    std::atomic<uint64_t> nonZeroInputSamples{ 0 };
};

TestHostState g_host;

void processBuffers(long doubleBufferIndex) {
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kAmp = 0.063095734448; // -24 dBFS gentle test tone
    const double phaseInc = 2.0 * kPi * 440.0 / g_host.sampleRate;

    for (long ch = 0; ch < g_host.numChannels; ++ch) {
        auto* buf = static_cast<int32_t*>(g_host.buffers[ch].buffers[doubleBufferIndex]);
        if (!buf) continue;

        if (g_host.buffers[ch].isInput == ASIOTrue) {
            uint64_t nz = 0;
            for (long i = 0; i < g_host.bufferSize; ++i) {
                if (buf[i] != 0) ++nz;
            }
            if (nz > 0) g_host.nonZeroInputSamples.fetch_add(nz, std::memory_order_relaxed);
        } else {
            if (!g_host.playTone) {
                std::memset(buf, 0, static_cast<size_t>(g_host.bufferSize) * sizeof(int32_t));
            } else {
                double p = g_host.phase;
                for (long i = 0; i < g_host.bufferSize; ++i) {
                    const double s = std::sin(p) * kAmp;
                    buf[i] = static_cast<int32_t>(s * 2147483647.0);
                    p += phaseInc;
                    if (p >= 2.0 * kPi) p -= 2.0 * kPi;
                }
                if (ch == g_host.numChannels - 1) {
                    g_host.phase = p;
                }
            }
        }
    }
}

void cbBufferSwitch(long doubleBufferIndex, ASIOBool /*directProcess*/) {
    g_host.callbackCount.fetch_add(1, std::memory_order_relaxed);
    processBuffers(doubleBufferIndex);
}

ASIOTime* cbBufferSwitchTimeInfo(ASIOTime* params, long doubleBufferIndex, ASIOBool /*directProcess*/) {
    const uint64_t cnt = g_host.callbackCount.fetch_add(1, std::memory_order_relaxed);
    if (params) {
        const uint64_t pos = asioSamplesToU64(params->timeInfo.samplePosition);
        const uint64_t ns  = asioTimeStampToU64(params->timeInfo.systemTime);
        const uint64_t prevPos = g_host.lastSamplePos.exchange(pos, std::memory_order_relaxed);
        g_host.lastSysTimeNs.store(ns, std::memory_order_relaxed);

        if (cnt > 0 && pos <= prevPos) {
            g_host.monotonicOk.store(false, std::memory_order_relaxed);
        }
        const unsigned long reqFlags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid;
        if ((params->timeInfo.flags & reqFlags) != reqFlags || ns == 0) {
            g_host.timeInfoValid.store(false, std::memory_order_relaxed);
        }
    }
    processBuffers(doubleBufferIndex);
    return params;
}

void cbSampleRateDidChange(ASIOSampleRate sRate) {
    printf("  [cb] sampleRateDidChange -> %.0f Hz\n", sRate);
}

long cbAsioMessage(long selector, long value, void* /*message*/, double* /*opt*/) {
    switch (selector) {
    case kAsioSelectorSupported:
        if (value == kAsioEngineVersion || value == kAsioResetRequest ||
            value == kAsioSupportsTimeInfo) {
            return 1;
        }
        return 0;
    case kAsioEngineVersion:
        return 2;
    case kAsioSupportsTimeInfo:
        return 1;
    case kAsioResetRequest:
        printf("  [cb] kAsioResetRequest received\n");
        return 1;
    default:
        return 0;
    }
}

bool runStreamTest(IASIO* drv, const char* label, double rate, long bufSize,
                   bool includeInput, int durationMs, bool playTone) {
    printf("\n--- Test: %s (%.0f Hz, %ld frames, in=%s, %d ms) ---\n",
           label, rate, bufSize, includeInput ? "YES" : "NO", durationMs);

    ASIOError err = drv->setSampleRate(rate);
    if (err != ASE_OK) {
        char msg[128] = {};
        drv->getErrorMessage(msg);
        printf("  FAIL: setSampleRate(%.0f) -> %ld (%s)\n", rate, err, msg);
        return false;
    }

    std::vector<ASIOBufferInfo> infos;
    if (includeInput) {
        ASIOBufferInfo in0 = {};
        in0.isInput = ASIOTrue;
        in0.channelNum = 0;
        infos.push_back(in0);
    }
    for (long c = 0; c < 2; ++c) {
        ASIOBufferInfo outC = {};
        outC.isInput = ASIOFalse;
        outC.channelNum = c;
        infos.push_back(outC);
    }

    g_host.buffers = infos.data();
    g_host.numChannels = static_cast<long>(infos.size());
    g_host.bufferSize = bufSize;
    g_host.sampleRate = rate;
    g_host.playTone = playTone;
    g_host.phase = 0.0;
    g_host.callbackCount.store(0);
    g_host.lastSamplePos.store(0);
    g_host.lastSysTimeNs.store(0);
    g_host.monotonicOk.store(true);
    g_host.timeInfoValid.store(true);
    g_host.nonZeroInputSamples.store(0);

    ASIOCallbacks cbs = {};
    cbs.bufferSwitch = cbBufferSwitch;
    cbs.sampleRateDidChange = cbSampleRateDidChange;
    cbs.asioMessage = cbAsioMessage;
    cbs.bufferSwitchTimeInfo = cbBufferSwitchTimeInfo;

    err = drv->createBuffers(infos.data(), static_cast<long>(infos.size()), bufSize, &cbs);
    if (err != ASE_OK) {
        char msg[128] = {};
        drv->getErrorMessage(msg);
        printf("  FAIL: createBuffers -> %ld (%s)\n", err, msg);
        return false;
    }

    long inLat = 0, outLat = 0;
    drv->getLatencies(&inLat, &outLat);
    printf("  Latencies: in=%ld frames (%.2f ms), out=%ld frames (%.2f ms)\n",
           inLat, (inLat * 1000.0) / rate, outLat, (outLat * 1000.0) / rate);

    err = drv->start();
    if (err != ASE_OK) {
        char msg[128] = {};
        drv->getErrorMessage(msg);
        printf("  FAIL: start() -> %ld (%s)\n", err, msg);
        drv->disposeBuffers();
        return false;
    }

    Sleep(static_cast<DWORD>(durationMs));

    ASIOSamples sPos = {};
    ASIOTimeStamp tStamp = {};
    drv->getSamplePosition(&sPos, &tStamp);

    drv->stop();
    drv->disposeBuffers();

    const uint64_t cbsCount = g_host.callbackCount.load();
    const bool mono = g_host.monotonicOk.load();
    const bool tValid = g_host.timeInfoValid.load();
    printf("  Callbacks: %llu | SamplePos: %llu | Monotonic: %s | TimeInfoValid: %s\n",
           static_cast<unsigned long long>(cbsCount),
           static_cast<unsigned long long>(asioSamplesToU64(sPos)),
           mono ? "OK" : "FAIL",
           tValid ? "OK" : "FAIL");
    if (includeInput) {
        printf("  Capture non-zero samples observed: %llu\n",
               static_cast<unsigned long long>(g_host.nonZeroInputSamples.load()));
    }

    if (cbsCount < 10 || !mono || !tValid || outLat <= 0) {
        printf("  FAIL: Callback or timing assertion failed!\n");
        return false;
    }
    printf("  PASS\n");
    return true;
}

} // namespace

int main(int argc, char** argv) {
    bool openPanel = false;
    bool playTone = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--panel") == 0) openPanel = true;
        if (std::strcmp(argv[i], "--tone") == 0)  playTone = true;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    // Resolve DLL path next to asio_test.exe
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring dir(exePath);
    const size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir.resize(slash + 1);

#if defined(_WIN64)
    const std::wstring dllPath = dir + L"KiwiEarsAD1ASIO_x64.dll";
    printf("=== Kiwi Ears AD1 ASIO Driver Test Harness (x64) ===\n");
#else
    const std::wstring dllPath = dir + L"KiwiEarsAD1ASIO_x86.dll";
    printf("=== Kiwi Ears AD1 ASIO Driver Test Harness (x86) ===\n");
#endif

    HMODULE hDll = LoadLibraryW(dllPath.c_str());
    if (!hDll) {
        printf("FAIL: Could not load DLL (%ls), err=%lu\n", dllPath.c_str(), GetLastError());
        CoUninitialize();
        return 1;
    }

    auto pGetClassObj = reinterpret_cast<DllGetClassObjectFn>(GetProcAddress(hDll, "DllGetClassObject"));
    auto pCanUnload   = reinterpret_cast<DllCanUnloadNowFn>(GetProcAddress(hDll, "DllCanUnloadNow"));
    if (!pGetClassObj || !pCanUnload) {
        printf("FAIL: Missing COM exports (DllGetClassObject / DllCanUnloadNow)\n");
        FreeLibrary(hDll);
        CoUninitialize();
        return 1;
    }

    // Save existing user config so test doesn't clobber it
    const kiwiears::DriverConfig savedCfg = kiwiears::loadDriverConfig();
    kiwiears::DriverConfig testCfg;
    testCfg.exclusiveMode = true;
    testCfg.preferredBufferFrames = 256;
    testCfg.bitDepth = 32;
    testCfg.enableInput = true;
    testCfg.matchHardwareBuffer = false;
    kiwiears::saveDriverConfig(testCfg);

    bool allPass = true;

    IClassFactory* factory = nullptr;
    HRESULT hr = pGetClassObj(CLSID_KiwiEarsAD1ASIO, IID_IClassFactory, reinterpret_cast<void**>(&factory));
    if (FAILED(hr) || !factory) {
        printf("FAIL: DllGetClassObject failed (HR=0x%08lX)\n", hr);
        allPass = false;
    } else {
        IASIO* drv = nullptr;
        // Steinberg ASIO hosts pass CLSID as the IID!
        hr = factory->CreateInstance(nullptr, CLSID_KiwiEarsAD1ASIO, reinterpret_cast<void**>(&drv));
        factory->Release();

        if (FAILED(hr) || !drv) {
            printf("FAIL: CreateInstance(CLSID_KiwiEarsAD1ASIO) failed (HR=0x%08lX)\n", hr);
            allPass = false;
        } else {
            // Verify QueryInterface(IID_IUnknown)
            IUnknown* unk = nullptr;
            if (FAILED(drv->QueryInterface(IID_IUnknown, reinterpret_cast<void**>(&unk))) || !unk) {
                printf("FAIL: QueryInterface(IID_IUnknown) failed\n");
                allPass = false;
            } else {
                unk->Release();
            }

            if (drv->init(nullptr) != ASIOTrue) {
                char msg[128] = {};
                drv->getErrorMessage(msg);
                printf("FAIL: init() returned ASIOFalse: %s\n", msg);
                allPass = false;
            } else {
                char name[32] = {};
                drv->getDriverName(name);
                printf("Driver: %s (version %ld)\n", name, drv->getDriverVersion());

                long inCh = 0, outCh = 0;
                drv->getChannels(&inCh, &outCh);
                printf("Channels: %ld in, %ld out\n", inCh, outCh);
                if (outCh != 2) allPass = false;

                long minS = 0, maxS = 0, prefS = 0, gran = 0;
                drv->getBufferSize(&minS, &maxS, &prefS, &gran);
                printf("Buffer sizes: min=%ld max=%ld preferred=%ld granularity=%ld\n", minS, maxS, prefS, gran);

                ASIOClockSource clk = {};
                long nClk = 1;
                drv->getClockSources(&clk, &nClk);
                printf("Clock: %s (count=%ld)\n", clk.name, nClk);

                for (long c = 0; c < outCh; ++c) {
                    ASIOChannelInfo ci = {};
                    ci.isInput = ASIOFalse;
                    ci.channel = c;
                    drv->getChannelInfo(&ci);
                    printf("  Out %ld: %s (type=%ld)\n", c, ci.name, ci.type);
                }
                for (long c = 0; c < inCh; ++c) {
                    ASIOChannelInfo ci = {};
                    ci.isInput = ASIOTrue;
                    ci.channel = c;
                    drv->getChannelInfo(&ci);
                    printf("  In  %ld: %s (type=%ld)\n", c, ci.name, ci.type);
                }

                // Sample rate matrix check
                const double validRates[] = { 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000 };
                for (double r : validRates) {
                    if (drv->canSampleRate(r) != ASE_OK) {
                        printf("FAIL: canSampleRate(%.0f) did not return ASE_OK\n", r);
                        allPass = false;
                    }
                }
                if (drv->canSampleRate(12345.0) == ASE_OK) {
                    printf("FAIL: canSampleRate(12345) should have been rejected\n");
                    allPass = false;
                } else {
                    printf("Sample rate checks (44.1k..384k + invalid rejection): PASS\n");
                }

                if (openPanel) {
                    drv->controlPanel();
                } else if (playTone) {
                    allPass &= runStreamTest(drv, "Exclusive 48kHz Test Tone (-24 dBFS)", 48000.0, 256, false, 1500, true);
                } else {
                    // Automated live hardware silence tests
                    allPass &= runStreamTest(drv, "Exclusive 48 kHz Output", 48000.0, 256, false, 400, false);
                    allPass &= runStreamTest(drv, "Exclusive 44.1 kHz Output", 44100.0, 256, false, 300, false);
                    allPass &= runStreamTest(drv, "Exclusive 96 kHz Output", 96000.0, 256, false, 300, false);
                    if (inCh > 0) {
                        allPass &= runStreamTest(drv, "Exclusive 48 kHz Full-Duplex (1 in / 2 out)", 48000.0, 256, true, 400, false);
                    }

                    // Shared mode test
                    testCfg.exclusiveMode = false;
                    kiwiears::saveDriverConfig(testCfg);
                    allPass &= runStreamTest(drv, "Shared 48 kHz Output", 48000.0, 256, false, 300, false);
                }
            }

            drv->Release();
        }
    }

    // Restore original user config
    kiwiears::saveDriverConfig(savedCfg);

    HRESULT unloadHr = pCanUnload();
    printf("\nDllCanUnloadNow(): %s\n", (unloadHr == S_OK) ? "S_OK (no COM leaks)" : "S_FALSE (LEAK!)");
    if (unloadHr != S_OK) allPass = false;

    FreeLibrary(hDll);
    CoUninitialize();

    printf("\n=== OVERALL RESULT: %s ===\n", allPass ? "ALL TESTS PASSED" : "FAILED");
    return allPass ? 0 : 1;
}
