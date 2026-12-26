#include "prop_page.h"
#include "hash_engine.h"
#include "resource.h"
#include "settings.h"
#include "shell_ext.h"

#include <commctrl.h>
#include <commdlg.h>
#include <shlwapi.h>

#include <atomic>
#include <cstdio>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hashpeek {

namespace {

constexpr UINT WM_APP_HASH_PROGRESS   = WM_APP + 1;
constexpr UINT WM_APP_HASH_DONE       = WM_APP + 2;
constexpr UINT WM_APP_COMPARE_DONE    = WM_APP + 3;

enum class CompareState {
    Neutral,
    Match,
    Mismatch
};

struct PageContext {
    HINSTANCE hInstance = nullptr;
    HWND hDlg = nullptr;
    std::wstring filePath;
    Settings settings;

    std::atomic<bool> cancelHash{false};
    std::thread hashThread;
    std::mutex resultMutex;
    FileHashOutput latestOutput;

    std::atomic<bool> cancelCompare{false};
    std::thread compareThread;
    bool compareFileMatch = false;
    bool compareFileValid = false;
    std::wstring compareFileError;

    CompareState compareState = CompareState::Neutral;

    void StopHashWorker() {
        cancelHash.store(true, std::memory_order_relaxed);
        if (hashThread.joinable()) {
            hashThread.join();
        }
        cancelHash.store(false, std::memory_order_relaxed);
    }

    void StopCompareWorker() {
        cancelCompare.store(true, std::memory_order_relaxed);
        if (compareThread.joinable()) {
            compareThread.join();
        }
        cancelCompare.store(false, std::memory_order_relaxed);
    }

    ~PageContext() {
        StopHashWorker();
        StopCompareWorker();
    }
};

// ---------------------------------------------------------------------------
// Clipboard helper
// ---------------------------------------------------------------------------
bool CopyTextToClipboard(HWND hwnd, const std::wstring& text) {
    if (!OpenClipboard(hwnd)) return false;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) {
        CloseClipboard();
        return false;
    }
    void* ptr = GlobalLock(hMem);
    if (ptr) {
        std::memcpy(ptr, text.c_str(), bytes);
        GlobalUnlock(hMem);
        SetClipboardData(CF_UNICODETEXT, hMem);
    } else {
        GlobalFree(hMem);
    }
    CloseClipboard();
    return true;
}

// ---------------------------------------------------------------------------
// ListView population & formatting
// ---------------------------------------------------------------------------
std::wstring GetFormattedHash(const HashResult& r, bool uppercase) {
    return uppercase ? r.hexUpper : r.hexLower;
}

void PopulateListView(PageContext* ctx) {
    HWND hList = GetDlgItem(ctx->hDlg, IDC_LIST_HASHES);
    if (!hList) return;

    int prevSel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    ListView_DeleteAllItems(hList);

    std::lock_guard<std::mutex> lock(ctx->resultMutex);
    const auto& results = ctx->latestOutput.results;
    for (int i = 0; i < static_cast<int>(results.size()); ++i) {
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = i;
        item.iSubItem = 0;
        item.pszText = const_cast<LPWSTR>(results[i].name.c_str());
        ListView_InsertItem(hList, &item);

        std::wstring val = GetFormattedHash(results[i], ctx->settings.uppercase);
        ListView_SetItemText(hList, i, 1, const_cast<LPWSTR>(val.c_str()));
    }

    if (prevSel >= 0 && prevSel < static_cast<int>(results.size())) {
        ListView_SetItemState(hList, prevSel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    } else if (!results.empty()) {
        ListView_SetItemState(hList, 0, LVIS_SELECTED, LVIS_SELECTED);
    }
}

void UpdateComparisonStatus(PageContext* ctx) {
    const auto& s = GetStrings();
    HWND hEdit = GetDlgItem(ctx->hDlg, IDC_EDIT_COMPARE);
    HWND hRes = GetDlgItem(ctx->hDlg, IDC_STATIC_COMPARE_RESULT);
    if (!hEdit || !hRes) return;

    int len = GetWindowTextLengthW(hEdit);
    std::wstring raw(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hEdit, raw.data(), len + 1);
    raw.resize(static_cast<size_t>(len));

    std::wstring norm = NormalizeHashInput(raw);
    if (norm.empty()) {
        ctx->compareState = CompareState::Neutral;
        SetWindowTextW(hRes, s.compareEmpty);
        InvalidateRect(hRes, nullptr, TRUE);
        return;
    }

    std::lock_guard<std::mutex> lock(ctx->resultMutex);
    for (const auto& r : ctx->latestOutput.results) {
        if (r.hexLower == norm) {
            ctx->compareState = CompareState::Match;
            wchar_t buf[128] = {};
            std::swprintf(buf, 128, s.compareMatchFmt, r.name.c_str());
            SetWindowTextW(hRes, buf);
            InvalidateRect(hRes, nullptr, TRUE);
            return;
        }
    }

    ctx->compareState = CompareState::Mismatch;
    SetWindowTextW(hRes, s.compareNoMatch);
    InvalidateRect(hRes, nullptr, TRUE);
}

void StartHashComputation(PageContext* ctx) {
    ctx->StopHashWorker();

    const auto& s = GetStrings();
    HWND hProgress = GetDlgItem(ctx->hDlg, IDC_PROGRESS);
    HWND hStatus = GetDlgItem(ctx->hDlg, IDC_STATIC_STATUS);
    HWND hList = GetDlgItem(ctx->hDlg, IDC_LIST_HASHES);

    if (hList) ListView_DeleteAllItems(hList);
    if (hProgress) {
        SendMessageW(hProgress, PBM_SETRANGE32, 0, 1000);
        SendMessageW(hProgress, PBM_SETPOS, 0, 0);
        ShowWindow(hProgress, SW_SHOW);
    }
    if (hStatus) SetWindowTextW(hStatus, s.statusComputing);

    uint32_t mask = ctx->settings.algoMask;
    std::wstring path = ctx->filePath;
    HWND hDlg = ctx->hDlg;

    ctx->hashThread = std::thread([ctx, path, mask, hDlg]() {
        auto output = ComputeFileHashes(
            path,
            mask,
            &ctx->cancelHash,
            [ctx, hDlg](uint64_t done, uint64_t total) {
                if (ctx->cancelHash.load(std::memory_order_relaxed)) return;
                int permille = (total > 0)
                    ? static_cast<int>((done * 1000ULL) / total)
                    : 1000;
                if (IsWindow(hDlg)) {
                    PostMessageW(hDlg, WM_APP_HASH_PROGRESS, static_cast<WPARAM>(permille), 0);
                }
            });

        if (ctx->cancelHash.load(std::memory_order_relaxed)) return;

        {
            std::lock_guard<std::mutex> lock(ctx->resultMutex);
            ctx->latestOutput = std::move(output);
        }

        if (IsWindow(hDlg)) {
            PostMessageW(hDlg, WM_APP_HASH_DONE, 0, 0);
        }
    });
}

void StartFileComparison(PageContext* ctx, const std::wstring& otherPath) {
    ctx->StopCompareWorker();

    const auto& s = GetStrings();
    HWND hRes = GetDlgItem(ctx->hDlg, IDC_STATIC_COMPARE_RESULT);
    ctx->compareState = CompareState::Neutral;
    if (hRes) {
        SetWindowTextW(hRes, s.compareFileReading);
        InvalidateRect(hRes, nullptr, TRUE);
    }

    // Compare using SHA-256 (fast and cryptographically collision-resistant)
    std::wstring origPath = ctx->filePath;
    std::wstring existingSha256;
    {
        std::lock_guard<std::mutex> lock(ctx->resultMutex);
        for (const auto& r : ctx->latestOutput.results) {
            if (r.algo == HashAlgo::SHA256) {
                existingSha256 = r.hexLower;
                break;
            }
        }
    }

    HWND hDlg = ctx->hDlg;
    ctx->compareThread = std::thread([ctx, origPath, otherPath, existingSha256, hDlg]() {
        constexpr uint32_t kMask = static_cast<uint32_t>(HashAlgo::SHA256);
        std::wstring hashA = existingSha256;
        if (hashA.empty()) {
            auto outA = ComputeFileHashes(origPath, kMask, &ctx->cancelCompare, nullptr);
            if (ctx->cancelCompare.load(std::memory_order_relaxed)) return;
            if (!outA.success || outA.results.empty()) {
                ctx->compareFileValid = false;
                ctx->compareFileError = outA.errorMessage;
                if (IsWindow(hDlg)) PostMessageW(hDlg, WM_APP_COMPARE_DONE, 0, 0);
                return;
            }
            hashA = outA.results[0].hexLower;
        }

        auto outB = ComputeFileHashes(otherPath, kMask, &ctx->cancelCompare, nullptr);
        if (ctx->cancelCompare.load(std::memory_order_relaxed)) return;
        if (!outB.success || outB.results.empty()) {
            ctx->compareFileValid = false;
            ctx->compareFileError = outB.errorMessage;
            if (IsWindow(hDlg)) PostMessageW(hDlg, WM_APP_COMPARE_DONE, 0, 0);
            return;
        }

        ctx->compareFileValid = true;
        ctx->compareFileMatch = (hashA == outB.results[0].hexLower);
        if (IsWindow(hDlg)) {
            PostMessageW(hDlg, WM_APP_COMPARE_DONE, 0, 0);
        }
    });
}

std::wstring BuildAllHashesText(PageContext* ctx) {
    std::lock_guard<std::mutex> lock(ctx->resultMutex);
    std::wstring text;
    const wchar_t* fileName = PathFindFileNameW(ctx->filePath.c_str());
    text += L"File: ";
    text += fileName ? fileName : ctx->filePath;
    text += L"\r\n";
    for (const auto& r : ctx->latestOutput.results) {
        text += r.name;
        text += L": ";
        text += GetFormattedHash(r, ctx->settings.uppercase);
        text += L"\r\n";
    }
    return text;
}

void CopySelectedHash(PageContext* ctx, bool includeAlgoName) {
    HWND hList = GetDlgItem(ctx->hDlg, IDC_LIST_HASHES);
    if (!hList) return;
    int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    if (sel < 0) sel = 0;

    std::wstring toCopy;
    {
        std::lock_guard<std::mutex> lock(ctx->resultMutex);
        if (sel >= static_cast<int>(ctx->latestOutput.results.size())) return;
        const auto& r = ctx->latestOutput.results[static_cast<size_t>(sel)];
        if (includeAlgoName) {
            toCopy = r.name + L": " + GetFormattedHash(r, ctx->settings.uppercase);
        } else {
            toCopy = GetFormattedHash(r, ctx->settings.uppercase);
        }
    }

    if (CopyTextToClipboard(ctx->hDlg, toCopy)) {
        SetWindowTextW(GetDlgItem(ctx->hDlg, IDC_STATIC_STATUS), GetStrings().statusCopied);
    }
}

void SaveHashesToFile(PageContext* ctx) {
    wchar_t outPath[MAX_PATH] = {};
    const wchar_t* baseName = PathFindFileNameW(ctx->filePath.c_str());
    if (baseName) {
        std::swprintf(outPath, MAX_PATH, L"%s.hashes.txt", baseName);
    }

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = ctx->hDlg;
    ofn.lpstrFilter = L"Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = outPath;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrDefExt = L"txt";

    if (!GetSaveFileNameW(&ofn)) return;

    std::wstring wcontent = BuildAllHashesText(ctx);
    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wcontent.c_str(), static_cast<int>(wcontent.size()),
                                      nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) return;

    std::string utf8(static_cast<size_t>(utf8Len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wcontent.c_str(), static_cast<int>(wcontent.size()),
                        utf8.data(), utf8Len, nullptr, nullptr);

    HANDLE hFile = CreateFileW(outPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(hFile, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
        CloseHandle(hFile);
        SetWindowTextW(GetDlgItem(ctx->hDlg, IDC_STATIC_STATUS), GetStrings().statusSaved);
    }
}

// ---------------------------------------------------------------------------
// Settings Dialog
// ---------------------------------------------------------------------------
struct SettingsDlgParam {
    uint32_t algoMask;
};

struct AlgoCheckboxMap {
    int ctrlId;
    HashAlgo algo;
};

constexpr AlgoCheckboxMap kAlgoCheckboxes[] = {
    { IDC_CHK_CRC32,    HashAlgo::CRC32    },
    { IDC_CHK_ADLER32,  HashAlgo::Adler32  },
    { IDC_CHK_MD5,      HashAlgo::MD5      },
    { IDC_CHK_SHA1,     HashAlgo::SHA1     },
    { IDC_CHK_SHA256,   HashAlgo::SHA256   },
    { IDC_CHK_SHA384,   HashAlgo::SHA384   },
    { IDC_CHK_SHA512,   HashAlgo::SHA512   },
    { IDC_CHK_SHA3_256, HashAlgo::SHA3_256 },
    { IDC_CHK_SHA3_512, HashAlgo::SHA3_512 },
};

INT_PTR CALLBACK SettingsDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* param = reinterpret_cast<SettingsDlgParam*>(GetWindowLongPtrW(hDlg, GWLP_USERDATA));

    switch (msg) {
    case WM_INITDIALOG: {
        param = reinterpret_cast<SettingsDlgParam*>(lParam);
        SetWindowLongPtrW(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(param));

        const auto& s = GetStrings();
        SetWindowTextW(hDlg, s.settingsTitle);
        SetDlgItemTextW(hDlg, IDC_STATIC_SETTINGS_PROMPT, s.settingsPrompt);
        SetDlgItemTextW(hDlg, IDOK, s.btnOk);
        SetDlgItemTextW(hDlg, IDCANCEL, s.btnCancel);

        for (const auto& m : kAlgoCheckboxes) {
            BOOL checked = (param->algoMask & static_cast<uint32_t>(m.algo)) != 0;
            CheckDlgButton(hDlg, m.ctrlId, checked ? BST_CHECKED : BST_UNCHECKED);
        }
        return TRUE;
    }

    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK && param) {
            uint32_t newMask = 0;
            for (const auto& m : kAlgoCheckboxes) {
                if (IsDlgButtonChecked(hDlg, m.ctrlId) == BST_CHECKED) {
                    newMask |= static_cast<uint32_t>(m.algo);
                }
            }
            if (newMask == 0) {
                newMask = static_cast<uint32_t>(HashAlgo::SHA256);
            }
            param->algoMask = newMask;
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// Property Sheet Dialog Procedure
// ---------------------------------------------------------------------------
void ApplyLocalizedText(HWND hDlg) {
    const auto& s = GetStrings();
    SetDlgItemTextW(hDlg, IDC_BTN_COPY, s.btnCopy);
    SetDlgItemTextW(hDlg, IDC_BTN_COPY_ALL, s.btnCopyAll);
    SetDlgItemTextW(hDlg, IDC_BTN_SAVE, s.btnSave);
    SetDlgItemTextW(hDlg, IDC_BTN_SETTINGS, s.btnSettings);
    SetDlgItemTextW(hDlg, IDC_GRP_COMPARE, s.grpCompare);
    SetDlgItemTextW(hDlg, IDC_STATIC_COMPARE_LBL, s.lblPasteHash);
    SetDlgItemTextW(hDlg, IDC_CHK_UPPERCASE, s.chkUppercase);
    SetDlgItemTextW(hDlg, IDC_BTN_COMPARE_FILE, s.btnCompareFile);
    SetDlgItemTextW(hDlg, IDC_STATIC_COMPARE_RESULT, s.compareEmpty);
}

INT_PTR CALLBACK HashPropPageDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<PageContext*>(GetWindowLongPtrW(hDlg, GWLP_USERDATA));

    switch (msg) {
    case WM_INITDIALOG: {
        auto* psp = reinterpret_cast<PROPSHEETPAGEW*>(lParam);
        ctx = reinterpret_cast<PageContext*>(psp->lParam);
        ctx->hDlg = hDlg;
        SetWindowLongPtrW(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));

        ApplyLocalizedText(hDlg);

        CheckDlgButton(hDlg, IDC_CHK_UPPERCASE,
                       ctx->settings.uppercase ? BST_CHECKED : BST_UNCHECKED);

        HWND hList = GetDlgItem(hDlg, IDC_LIST_HASHES);
        if (hList) {
            ListView_SetExtendedListViewStyle(
                hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

            RECT rc{};
            GetClientRect(hList, &rc);
            int totalW = rc.right - rc.left;
            int col0W = 72;
            int col1W = (totalW > col0W + 24) ? (totalW - col0W - 4) : 220;

            const auto& s = GetStrings();
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;

            col.iSubItem = 0;
            col.cx = col0W;
            col.pszText = const_cast<LPWSTR>(s.colAlgo);
            ListView_InsertColumn(hList, 0, &col);

            col.iSubItem = 1;
            col.cx = col1W;
            col.pszText = const_cast<LPWSTR>(s.colValue);
            ListView_InsertColumn(hList, 1, &col);
        }

        StartHashComputation(ctx);
        return TRUE;
    }

    case WM_APP_HASH_PROGRESS: {
        HWND hProgress = GetDlgItem(hDlg, IDC_PROGRESS);
        if (hProgress) {
            SendMessageW(hProgress, PBM_SETPOS, wParam, 0);
        }
        return TRUE;
    }

    case WM_APP_HASH_DONE: {
        if (!ctx) return TRUE;
        const auto& s = GetStrings();
        HWND hProgress = GetDlgItem(hDlg, IDC_PROGRESS);
        HWND hStatus = GetDlgItem(hDlg, IDC_STATIC_STATUS);
        if (hProgress) {
            SendMessageW(hProgress, PBM_SETPOS, 1000, 0);
        }

        bool ok = false;
        double secs = 0.0;
        std::wstring err;
        {
            std::lock_guard<std::mutex> lock(ctx->resultMutex);
            ok = ctx->latestOutput.success;
            secs = ctx->latestOutput.elapsedSeconds;
            err = ctx->latestOutput.errorMessage;
        }

        if (ok) {
            PopulateListView(ctx);
            wchar_t buf[128] = {};
            std::swprintf(buf, 128, s.statusDoneFmt, secs);
            if (hStatus) SetWindowTextW(hStatus, buf);
            UpdateComparisonStatus(ctx);
        } else {
            if (hStatus) {
                std::wstring msgText = std::wstring(s.statusErrorPrefix) + err;
                SetWindowTextW(hStatus, msgText.c_str());
            }
        }
        return TRUE;
    }

    case WM_APP_COMPARE_DONE: {
        if (!ctx) return TRUE;
        const auto& s = GetStrings();
        HWND hRes = GetDlgItem(hDlg, IDC_STATIC_COMPARE_RESULT);
        if (!ctx->compareFileValid) {
            ctx->compareState = CompareState::Mismatch;
            std::wstring msgText = std::wstring(s.statusErrorPrefix) + ctx->compareFileError;
            if (hRes) SetWindowTextW(hRes, msgText.c_str());
        } else if (ctx->compareFileMatch) {
            ctx->compareState = CompareState::Match;
            if (hRes) SetWindowTextW(hRes, s.compareFileSame);
        } else {
            ctx->compareState = CompareState::Mismatch;
            if (hRes) SetWindowTextW(hRes, s.compareFileDiff);
        }
        if (hRes) InvalidateRect(hRes, nullptr, TRUE);
        return TRUE;
    }

    case WM_CTLCOLORSTATIC: {
        if (ctx && reinterpret_cast<HWND>(lParam) == GetDlgItem(hDlg, IDC_STATIC_COMPARE_RESULT)) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            if (ctx->compareState == CompareState::Match) {
                SetTextColor(hdc, RGB(0, 130, 0));
            } else if (ctx->compareState == CompareState::Mismatch) {
                SetTextColor(hdc, RGB(196, 0, 0));
            }
            SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_BTNFACE));
        }
        break;
    }

    case WM_COMMAND: {
        if (!ctx) break;
        const WORD id = LOWORD(wParam);
        const WORD code = HIWORD(wParam);

        if (id == IDC_EDIT_COMPARE && code == EN_CHANGE) {
            UpdateComparisonStatus(ctx);
            return TRUE;
        }
        if (id == IDC_CHK_UPPERCASE && code == BN_CLICKED) {
            ctx->settings.uppercase = (IsDlgButtonChecked(hDlg, IDC_CHK_UPPERCASE) == BST_CHECKED);
            SaveSettings(ctx->settings);
            PopulateListView(ctx);
            return TRUE;
        }
        if (id == IDC_BTN_COPY && code == BN_CLICKED) {
            CopySelectedHash(ctx, false);
            return TRUE;
        }
        if (id == IDC_BTN_COPY_ALL && code == BN_CLICKED) {
            if (CopyTextToClipboard(hDlg, BuildAllHashesText(ctx))) {
                SetWindowTextW(GetDlgItem(hDlg, IDC_STATIC_STATUS), GetStrings().statusCopiedAll);
            }
            return TRUE;
        }
        if (id == IDC_BTN_SAVE && code == BN_CLICKED) {
            SaveHashesToFile(ctx);
            return TRUE;
        }
        if (id == IDC_BTN_SETTINGS && code == BN_CLICKED) {
            SettingsDlgParam param{ ctx->settings.algoMask };
            if (DialogBoxParamW(ctx->hInstance, MAKEINTRESOURCEW(IDD_SETTINGS),
                                hDlg, SettingsDlgProc, reinterpret_cast<LPARAM>(&param)) == IDOK) {
                if (param.algoMask != ctx->settings.algoMask) {
                    ctx->settings.algoMask = param.algoMask;
                    SaveSettings(ctx->settings);
                    StartHashComputation(ctx);
                }
            }
            return TRUE;
        }
        if (id == IDC_BTN_COMPARE_FILE && code == BN_CLICKED) {
            wchar_t otherPath[MAX_PATH] = {};
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hDlg;
            ofn.lpstrFilter = L"All Files (*.*)\0*.*\0";
            ofn.lpstrFile = otherPath;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                StartFileComparison(ctx, otherPath);
            }
            return TRUE;
        }
        break;
    }

    case WM_NOTIFY: {
        if (!ctx) break;
        auto* hdr = reinterpret_cast<NMHDR*>(lParam);
        if (hdr->idFrom == IDC_LIST_HASHES) {
            if (hdr->code == NM_DBLCLK) {
                CopySelectedHash(ctx, false);
                return TRUE;
            }
            if (hdr->code == NM_RCLICK) {
                POINT pt{};
                GetCursorPos(&pt);
                const auto& s = GetStrings();
                HMENU hMenu = CreatePopupMenu();
                if (hMenu) {
                    AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_HASH, s.ctxCopyHash);
                    AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_LINE, s.ctxCopyLine);
                    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_ALL, s.ctxCopyAll);
                    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                             pt.x, pt.y, 0, hDlg, nullptr);
                    DestroyMenu(hMenu);
                    if (cmd == IDM_CTX_COPY_HASH) {
                        CopySelectedHash(ctx, false);
                    } else if (cmd == IDM_CTX_COPY_LINE) {
                        CopySelectedHash(ctx, true);
                    } else if (cmd == IDM_CTX_COPY_ALL) {
                        if (CopyTextToClipboard(hDlg, BuildAllHashesText(ctx))) {
                            SetWindowTextW(GetDlgItem(hDlg, IDC_STATIC_STATUS), s.statusCopiedAll);
                        }
                    }
                }
                return TRUE;
            }
        }
        break;
    }

    case WM_DESTROY: {
        if (ctx) {
            ctx->StopHashWorker();
            ctx->StopCompareWorker();
        }
        break;
    }
    }

    return FALSE;
}

UINT CALLBACK PropSheetPageCallback(HWND, UINT uMsg, LPPROPSHEETPAGEW ppsp) {
    if (uMsg == PSPCB_RELEASE) {
        auto* ctx = reinterpret_cast<PageContext*>(ppsp->lParam);
        delete ctx;
        ppsp->lParam = 0;
        g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
    }
    return 1;
}

} // namespace

HPROPSHEETPAGE CreateHashPropertyPage(HINSTANCE hInstance, const std::wstring& filePath) {
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);

    auto* ctx = new PageContext();
    ctx->hInstance = hInstance;
    ctx->filePath = filePath;
    ctx->settings = LoadSettings();

    const auto& s = GetStrings();

    PROPSHEETPAGEW psp{};
    psp.dwSize = sizeof(psp);
    psp.dwFlags = PSP_USEREFPARENT | PSP_USETITLE | PSP_USECALLBACK;
    psp.hInstance = hInstance;
    psp.pszTemplate = MAKEINTRESOURCEW(IDD_PROPPAGE);
    psp.pszTitle = s.tabTitle;
    psp.pfnDlgProc = HashPropPageDlgProc;
    psp.lParam = reinterpret_cast<LPARAM>(ctx);
    psp.pfnCallback = PropSheetPageCallback;
    psp.pcRefParent = nullptr;

    g_dllRefCount.fetch_add(1, std::memory_order_relaxed);
    HPROPSHEETPAGE hPage = CreatePropertySheetPageW(&psp);
    if (!hPage) {
        delete ctx;
        g_dllRefCount.fetch_sub(1, std::memory_order_acq_rel);
    }
    return hPage;
}

} // namespace hashpeek
