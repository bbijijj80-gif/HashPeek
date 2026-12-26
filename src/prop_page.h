#pragma once

#include <windows.h>
#include <prsht.h>
#include <string>

namespace hashpeek {

// Creates a property sheet page handle for the given file path.
HPROPSHEETPAGE CreateHashPropertyPage(HINSTANCE hInstance, const std::wstring& filePath);

} // namespace hashpeek
