# HashPeek

**HashPeek** — лёгкое нативное расширение Проводника Windows (аналог **HashTab**), добавляющее вкладку **«Хэши файлов»** (**File Hashes**) прямо в окно **Свойства** любого файла.

> Lightweight native Windows Explorer shell extension (HashTab alternative) that adds a **File Hashes** tab directly into the Windows File Properties dialog.

## Возможности / Features

- **Прямо в Проводнике Windows** — правый клик по файлу → *Свойства* → вкладка **«Хэши файлов»** (*File Hashes*).
- **9 алгоритмов хэширования**:
  - `CRC32` (IEEE 802.3)
  - `Adler-32`
  - `MD5` (Windows CNG)
  - `SHA-1` (Windows CNG)
  - `SHA-256` (Windows CNG)
  - `SHA-384` (Windows CNG)
  - `SHA-512` (Windows CNG)
  - `SHA3-256` (FIPS 202 Keccak-f[1600])
  - `SHA3-512` (FIPS 202 Keccak-f[1600])
- **Асинхронное потоковое вычисление** — один проход по файлу в фоновом потоке с индикатором прогресса (интерфейс Проводника не зависает даже на многогигабайтных файлах).
- **Сравнение хэшей** — вставьте хэш в поле проверки (регистр, пробелы и дефисы игнорируются) и мгновенно увидите, с каким алгоритмом он совпадает.
- **Сравнение с другим файлом** — кнопка *«Сравнить файл...»* проверяет идентичность двух файлов по SHA-256.
- **Удобное копирование и экспорт** — двойной клик или контекстное меню для копирования хэша, копирование всех хэшей, сохранение в `.txt`, переключение `ЗАГЛАВНЫЕ / строчные`.
- **Выбор алгоритмов** — настройка нужных алгоритмов сохраняется в реестре (`HKCU\Software\HashPeek`).
- **Русский и английский интерфейс** — язык выбирается автоматически по языку Windows.
- **Без зависимостей и без прав администратора** — статическая линковка CRT (`/MT`), поддержка установки для текущего пользователя (`HKCU`).

## Установка / Installation

1. Скачайте последний релиз (`HashPeek-v1.0.0-win64.zip`) со страницы [Releases](../../releases) и распакуйте в постоянную папку (например, `C:\Program Files\HashPeek` или `%LOCALAPPDATA%\HashPeek`).
2. Запустите `install.bat` (или выполните вручную):
   ```cmd
   regsvr32 HashPeek.dll
   ```
   *(Если нет прав администратора, `HashPeek.dll` автоматически зарегистрируется для текущего пользователя в `HKCU`.)*
3. Нажмите правой кнопкой мыши на любой файл в Проводнике → **Свойства** → вкладка **Хэши файлов**.

### Удаление / Uninstall

Запустите `uninstall.bat` или выполните:
```cmd
regsvr32 /u HashPeek.dll
```

## Сборка из исходников / Build from Source

Требуется Windows 10/11 (x64), CMake 3.20+ и Visual Studio 2022+ (MSVC C++20).

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

После сборки в `build\Release\` появятся:
- `HashPeek.dll` — расширение Проводника Windows
- `HashPeekCLI.exe` — консольная утилита и встроенный тест NIST/RFC векторов:
  ```powershell
  .\build\Release\HashPeekCLI.exe --test
  .\build\Release\HashPeekCLI.exe path\to\file.bin
  ```

## Лицензия / License

[MIT](LICENSE)
