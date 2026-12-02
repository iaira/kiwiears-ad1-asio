#include "control_panel.h"

#include <commctrl.h>
#include <cstdio>
#include <vector>

namespace kiwiears {

namespace {

enum ControlId : int {
    IDC_STATUS_LABEL   = 1001,
    IDC_RADIO_EXCL     = 1002,
    IDC_RADIO_SHARED   = 1003,
    IDC_COMBO_BUFFER   = 1004,
    IDC_LATENCY_LABEL  = 1005,
    IDC_COMBO_BITDEPTH = 1006,
    IDC_CHECK_INPUT    = 1007,
    IDC_CHECK_MATCHHW  = 1008,
    IDC_BTN_OK         = IDOK,
    IDC_BTN_CANCEL     = IDCANCEL
};

static const uint32_t kBufferSizes[] = { 128, 192, 256, 512, 1024, 2048 };
static const uint32_t kBitDepths[]   = { 32, 24, 16 };

struct DialogState {
    DriverConfig*           cfg = nullptr;
    const ControlPanelInfo* info = nullptr;
    bool                    changed = false;
    HFONT                   font = nullptr;
};

void updateLatencyLabel(HWND dlg, const DialogState* st) {
    HWND cb = GetDlgItem(dlg, IDC_COMBO_BUFFER);
    int sel = static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0));
    uint32_t buf = (sel >= 0 && sel < static_cast<int>(std::size(kBufferSizes)))
        ? kBufferSizes[sel]
        : st->cfg->preferredBufferFrames;
    uint32_t sr = (st->info && st->info->status.sampleRate > 0) ? st->info->status.sampleRate : 48000;
    double ms = (static_cast<double>(buf) * 1000.0) / static_cast<double>(sr);
    wchar_t text[128] = {};
    swprintf_s(text, L"~%.2f ms @ %u Hz", ms, sr);
    SetDlgItemTextW(dlg, IDC_LATENCY_LABEL, text);
}

void updateBitDepthEnabled(HWND dlg) {
    BOOL excl = (IsDlgButtonChecked(dlg, IDC_RADIO_EXCL) == BST_CHECKED);
    EnableWindow(GetDlgItem(dlg, IDC_COMBO_BITDEPTH), excl);
    EnableWindow(GetDlgItem(dlg, IDC_CHECK_MATCHHW), excl);
}

INT_PTR CALLBACK dialogProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dlg, DWLP_USER));

    switch (msg) {
    case WM_INITDIALOG: {
        st = reinterpret_cast<DialogState*>(lParam);
        SetWindowLongPtrW(dlg, DWLP_USER, reinterpret_cast<LONG_PTR>(st));

        // Create clean Segoe UI font
        NONCLIENTMETRICSW ncm = {};
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
            st->font = CreateFontIndirectW(&ncm.lfMessageFont);
        }

        auto mkCtrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                          int x, int y, int w, int h, int id) -> HWND {
            HWND hCtrl = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                                         x, y, w, h, dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                         nullptr, nullptr);
            if (hCtrl && st->font) {
                SendMessageW(hCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
            }
            return hCtrl;
        };

        // Title / Device Status Group
        mkCtrl(L"BUTTON", L"Kiwi Ears AD1 Hardware Status", BS_GROUPBOX, 12, 10, 396, 76, 0);

        std::wstring statusText;
        if (st->info && st->info->deviceConnected) {
            wchar_t line[256] = {};
            const uint32_t sr = st->info->status.sampleRate ? st->info->status.sampleRate : 48000;
            swprintf_s(line, L"Status: Connected (USB\\VID_3302&PID_20E3)\r\n"
                             L"Output: %ls  |  Rate: %u Hz  |  HW Period: %u frames",
                       st->info->renderName.empty() ? L"Headphones (AD1)" : st->info->renderName.c_str(),
                       sr, st->info->status.renderHwFrames);
            statusText = line;
        } else {
            statusText = L"Status: Not Connected\r\nConnect your Kiwi Ears AD1 (VID_3302&PID_20E3) via USB-C.";
        }
        mkCtrl(L"STATIC", statusText.c_str(), SS_LEFT, 24, 30, 372, 46, IDC_STATUS_LABEL);

        // Mode Group
        mkCtrl(L"BUTTON", L"WASAPI Backend Mode", BS_GROUPBOX, 12, 94, 396, 68, 0);
        mkCtrl(L"BUTTON", L"Exclusive Mode (Bit-Perfect, Lowest Latency, 44.1 - 384 kHz)",
               BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 24, 114, 372, 20, IDC_RADIO_EXCL);
        mkCtrl(L"BUTTON", L"Shared Mode (Multi-App Audio with Windows Mixer)",
               BS_AUTORADIOBUTTON | WS_TABSTOP, 24, 136, 372, 20, IDC_RADIO_SHARED);

        CheckRadioButton(dlg, IDC_RADIO_EXCL, IDC_RADIO_SHARED,
                         st->cfg->exclusiveMode ? IDC_RADIO_EXCL : IDC_RADIO_SHARED);

        // Audio Settings Group
        mkCtrl(L"BUTTON", L"Stream Configuration", BS_GROUPBOX, 12, 170, 396, 132, 0);

        mkCtrl(L"STATIC", L"Preferred Buffer Size:", SS_LEFT, 24, 194, 130, 20, 0);
        HWND cbBuf = mkCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                            160, 190, 100, 150, IDC_COMBO_BUFFER);
        int bufSel = 2; // 256 default
        for (int i = 0; i < static_cast<int>(std::size(kBufferSizes)); ++i) {
            wchar_t item[32] = {};
            swprintf_s(item, L"%u samples", kBufferSizes[i]);
            SendMessageW(cbBuf, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
            if (kBufferSizes[i] == st->cfg->preferredBufferFrames) bufSel = i;
        }
        SendMessageW(cbBuf, CB_SETCURSEL, bufSel, 0);
        mkCtrl(L"STATIC", L"", SS_LEFT, 270, 194, 126, 20, IDC_LATENCY_LABEL);

        mkCtrl(L"STATIC", L"Exclusive Bit Depth:", SS_LEFT, 24, 224, 130, 20, 0);
        HWND cbBit = mkCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                            160, 220, 160, 120, IDC_COMBO_BITDEPTH);
        SendMessageW(cbBit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"32-bit Integer (Native)"));
        SendMessageW(cbBit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"24-bit Packed"));
        SendMessageW(cbBit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"16-bit Integer"));
        int bitSel = (st->cfg->bitDepth == 16) ? 2 : (st->cfg->bitDepth == 24 ? 1 : 0);
        SendMessageW(cbBit, CB_SETCURSEL, bitSel, 0);

        mkCtrl(L"BUTTON", L"Enable AD1 Microphone Input (1 ch mono, native 48 kHz)",
               BS_AUTOCHECKBOX | WS_TABSTOP, 24, 252, 372, 20, IDC_CHECK_INPUT);
        CheckDlgButton(dlg, IDC_CHECK_INPUT, st->cfg->enableInput ? BST_CHECKED : BST_UNCHECKED);

        mkCtrl(L"BUTTON", L"Use Minimum Hardware Period (Lowest Latency, ~3 ms)",
               BS_AUTOCHECKBOX | WS_TABSTOP, 24, 274, 372, 20, IDC_CHECK_MATCHHW);
        CheckDlgButton(dlg, IDC_CHECK_MATCHHW, st->cfg->matchHardwareBuffer ? BST_CHECKED : BST_UNCHECKED);

        // Buttons
        mkCtrl(L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 240, 314, 80, 26, IDC_BTN_OK);
        mkCtrl(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 328, 314, 80, 26, IDC_BTN_CANCEL);

        updateLatencyLabel(dlg, st);
        updateBitDepthEnabled(dlg);

        // Resize & center dialog
        RECT rc = { 0, 0, 420, 352 };
        AdjustWindowRectEx(&rc, GetWindowLongW(dlg, GWL_STYLE), FALSE, GetWindowLongW(dlg, GWL_EXSTYLE));
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        const int sx = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        const int sy = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
        SetWindowPos(dlg, nullptr, sx, sy, w, h, SWP_NOZORDER);
        return TRUE;
    }

    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id == IDC_COMBO_BUFFER && code == CBN_SELCHANGE && st) {
            updateLatencyLabel(dlg, st);
            return TRUE;
        }
        if (id == IDC_RADIO_EXCL || id == IDC_RADIO_SHARED) {
            updateBitDepthEnabled(dlg);
            return TRUE;
        }
        if (id == IDC_BTN_OK && st) {
            DriverConfig next = *st->cfg;
            next.exclusiveMode = (IsDlgButtonChecked(dlg, IDC_RADIO_EXCL) == BST_CHECKED);

            int bufSel = static_cast<int>(SendDlgItemMessageW(dlg, IDC_COMBO_BUFFER, CB_GETCURSEL, 0, 0));
            if (bufSel >= 0 && bufSel < static_cast<int>(std::size(kBufferSizes))) {
                next.preferredBufferFrames = kBufferSizes[bufSel];
            }

            int bitSel = static_cast<int>(SendDlgItemMessageW(dlg, IDC_COMBO_BITDEPTH, CB_GETCURSEL, 0, 0));
            if (bitSel >= 0 && bitSel < static_cast<int>(std::size(kBitDepths))) {
                next.bitDepth = kBitDepths[bitSel];
            }

            next.enableInput = (IsDlgButtonChecked(dlg, IDC_CHECK_INPUT) == BST_CHECKED);
            next.matchHardwareBuffer = (IsDlgButtonChecked(dlg, IDC_CHECK_MATCHHW) == BST_CHECKED);

            if (next != *st->cfg) {
                *st->cfg = next;
                saveDriverConfig(next);
                st->changed = true;
            }
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (id == IDC_BTN_CANCEL) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }

    case WM_DESTROY:
        if (st && st->font) {
            DeleteObject(st->font);
            st->font = nullptr;
        }
        break;
    }
    return FALSE;
}

} // namespace

bool showControlPanelDialog(HWND parentHwnd, DriverConfig& inOutConfig, const ControlPanelInfo& info) {
    // Build a minimal empty DLGTEMPLATE in memory (controls created in WM_INITDIALOG)
    std::vector<uint8_t> buf(sizeof(DLGTEMPLATE) + 128, 0);
    auto* tmpl = reinterpret_cast<DLGTEMPLATE*>(buf.data());
    tmpl->style = DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    tmpl->dwExtendedStyle = 0;
    tmpl->cdit = 0;
    tmpl->x = 0;
    tmpl->y = 0;
    tmpl->cx = 220;
    tmpl->cy = 180;

    auto* p = reinterpret_cast<WORD*>(tmpl + 1);
    *p++ = 0; // no menu
    *p++ = 0; // default dialog class
    const wchar_t title[] = L"Kiwi Ears AD1 ASIO Control Panel";
    std::memcpy(p, title, sizeof(title));

    DialogState state;
    state.cfg = &inOutConfig;
    state.info = &info;
    state.changed = false;

    DialogBoxIndirectParamW(
        GetModuleHandleW(nullptr),
        tmpl,
        parentHwnd,
        dialogProc,
        reinterpret_cast<LPARAM>(&state));

    return state.changed;
}

} // namespace kiwiears
