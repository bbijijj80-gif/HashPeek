#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace hashpeek {

enum class HashAlgo : uint32_t {
    CRC32    = 1u << 0,
    Adler32  = 1u << 1,
    MD5      = 1u << 2,
    SHA1     = 1u << 3,
    SHA256   = 1u << 4,
    SHA384   = 1u << 5,
    SHA512   = 1u << 6,
    SHA3_256 = 1u << 7,
    SHA3_512 = 1u << 8,
};

constexpr uint32_t kDefaultAlgoMask =
    static_cast<uint32_t>(HashAlgo::CRC32) |
    static_cast<uint32_t>(HashAlgo::MD5) |
    static_cast<uint32_t>(HashAlgo::SHA1) |
    static_cast<uint32_t>(HashAlgo::SHA256) |
    static_cast<uint32_t>(HashAlgo::SHA512) |
    static_cast<uint32_t>(HashAlgo::SHA3_256);

constexpr uint32_t kAllAlgoMask =
    static_cast<uint32_t>(HashAlgo::CRC32) |
    static_cast<uint32_t>(HashAlgo::Adler32) |
    static_cast<uint32_t>(HashAlgo::MD5) |
    static_cast<uint32_t>(HashAlgo::SHA1) |
    static_cast<uint32_t>(HashAlgo::SHA256) |
    static_cast<uint32_t>(HashAlgo::SHA384) |
    static_cast<uint32_t>(HashAlgo::SHA512) |
    static_cast<uint32_t>(HashAlgo::SHA3_256) |
    static_cast<uint32_t>(HashAlgo::SHA3_512);

struct AlgoInfo {
    HashAlgo algo;
    const wchar_t* name;
    size_t digestBytes;
};

const std::vector<AlgoInfo>& GetAllAlgorithms();
const wchar_t* GetAlgoName(HashAlgo algo);

struct HashResult {
    HashAlgo algo;
    std::wstring name;
    std::wstring hexLower;
    std::wstring hexUpper;
};

struct FileHashOutput {
    bool success = false;
    bool cancelled = false;
    uint64_t fileSize = 0;
    double elapsedSeconds = 0.0;
    std::wstring errorMessage;
    std::vector<HashResult> results;
};

using ProgressCallback = std::function<void(uint64_t bytesProcessed, uint64_t totalBytes)>;

// Computes all algorithms specified in algoMask in a single streaming pass over the file.
FileHashOutput ComputeFileHashes(
    const std::wstring& filePath,
    uint32_t algoMask,
    const std::atomic<bool>* cancelFlag = nullptr,
    ProgressCallback onProgress = nullptr);

// Computes all algorithms specified in algoMask over an in-memory buffer (used for self-tests).
std::vector<HashResult> ComputeBufferHashes(
    const uint8_t* data,
    size_t length,
    uint32_t algoMask);

// Normalizes a user-pasted hash string (strips whitespace, hyphens, colons; converts to lowercase).
std::wstring NormalizeHashInput(const std::wstring& input);

} // namespace hashpeek
