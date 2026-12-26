#pragma once

#include <cstdint>

namespace hashpeek {

struct Settings {
    uint32_t algoMask = 0;
    bool uppercase = false;
};

Settings LoadSettings();
void SaveSettings(const Settings& settings);

bool IsRussianUI();

struct UiStrings {
    const wchar_t* tabTitle;
    const wchar_t* colAlgo;
    const wchar_t* colValue;
    const wchar_t* grpCompare;
    const wchar_t* lblPasteHash;
    const wchar_t* btnCompareFile;
    const wchar_t* btnCopy;
    const wchar_t* btnCopyAll;
    const wchar_t* btnSave;
    const wchar_t* btnSettings;
    const wchar_t* chkUppercase;
    const wchar_t* statusComputing;
    const wchar_t* statusDoneFmt;
    const wchar_t* statusErrorPrefix;
    const wchar_t* statusCopied;
    const wchar_t* statusCopiedAll;
    const wchar_t* statusSaved;
    const wchar_t* compareEmpty;
    const wchar_t* compareMatchFmt;
    const wchar_t* compareNoMatch;
    const wchar_t* compareFileSame;
    const wchar_t* compareFileDiff;
    const wchar_t* compareFileReading;
    const wchar_t* settingsTitle;
    const wchar_t* settingsPrompt;
    const wchar_t* btnOk;
    const wchar_t* btnCancel;
    const wchar_t* ctxCopyHash;
    const wchar_t* ctxCopyLine;
    const wchar_t* ctxCopyAll;
};

const UiStrings& GetStrings();

} // namespace hashpeek
