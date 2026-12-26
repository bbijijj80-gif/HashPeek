#include "settings.h"
#include "hash_engine.h"

#include <windows.h>

namespace hashpeek {

namespace {
constexpr const wchar_t* kRegPath = L"Software\\HashPeek";
} // namespace

Settings LoadSettings() {
    Settings s;
    s.algoMask = kDefaultAlgoMask;
    s.uppercase = false;

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPath, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD val = 0;
        DWORD size = sizeof(val);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, L"AlgoMask", nullptr, &type,
                             reinterpret_cast<LPBYTE>(&val), &size) == ERROR_SUCCESS &&
            type == REG_DWORD && (val & kAllAlgoMask) != 0) {
            s.algoMask = val & kAllAlgoMask;
        }
        size = sizeof(val);
        if (RegQueryValueExW(hKey, L"Uppercase", nullptr, &type,
                             reinterpret_cast<LPBYTE>(&val), &size) == ERROR_SUCCESS &&
            type == REG_DWORD) {
            s.uppercase = (val != 0);
        }
        RegCloseKey(hKey);
    }
    return s;
}

void SaveSettings(const Settings& settings) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegPath, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        DWORD mask = (settings.algoMask & kAllAlgoMask) ? (settings.algoMask & kAllAlgoMask) : kDefaultAlgoMask;
        DWORD upper = settings.uppercase ? 1u : 0u;
        RegSetValueExW(hKey, L"AlgoMask", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&mask), sizeof(mask));
        RegSetValueExW(hKey, L"Uppercase", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&upper), sizeof(upper));
        RegCloseKey(hKey);
    }
}

bool IsRussianUI() {
    LANGID lang = GetUserDefaultUILanguage();
    return PRIMARYLANGID(lang) == LANG_RUSSIAN;
}

const UiStrings& GetStrings() {
    static const UiStrings kRu = {
        L"Хэши файлов",
        L"Алгоритм",
        L"Значение хэша",
        L"Сравнение хэшей",
        L"Вставьте хэш для проверки:",
        L"Сравнить файл...",
        L"Копировать",
        L"Копировать все",
        L"Сохранить...",
        L"Настройки...",
        L"ЗАГЛАВНЫЕ",
        L"Вычисление хэшей...",
        L"Готово (%.2f с)",
        L"Ошибка: ",
        L"Хэш скопирован в буфер обмена",
        L"Все хэши скопированы в буфер обмена",
        L"Хэши сохранены в файл",
        L"Вставьте хэш выше или выберите файл для сравнения",
        L"✔ Совпадает с %s",
        L"✖ Совпадений не найдено",
        L"✔ Файлы идентичны!",
        L"✖ Файлы различаются",
        L"Сравнение файла...",
        L"Настройки HashPeek",
        L"Выберите алгоритмы хэширования:",
        L"ОК",
        L"Отмена",
        L"Копировать хэш",
        L"Копировать «Алгоритм: Хэш»",
        L"Копировать все хэши"
    };

    static const UiStrings kEn = {
        L"File Hashes",
        L"Algorithm",
        L"Hash Value",
        L"Hash Comparison",
        L"Paste a hash to compare:",
        L"Compare a file...",
        L"Copy",
        L"Copy All",
        L"Save...",
        L"Settings...",
        L"UPPERCASE",
        L"Computing hashes...",
        L"Done (%.2f s)",
        L"Error: ",
        L"Hash copied to clipboard",
        L"All hashes copied to clipboard",
        L"Hashes saved to file",
        L"Paste a hash above or pick a file to compare",
        L"✔ Matches %s",
        L"✖ No match found",
        L"✔ Files are identical!",
        L"✖ Files are different",
        L"Comparing file...",
        L"HashPeek Settings",
        L"Select hash algorithms to compute:",
        L"OK",
        L"Cancel",
        L"Copy hash",
        L"Copy \"Algorithm: Hash\"",
        L"Copy all hashes"
    };

    return IsRussianUI() ? kRu : kEn;
}

} // namespace hashpeek
