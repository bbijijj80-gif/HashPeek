#include "hash_engine.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <cwctype>
#include <memory>

namespace hashpeek {

namespace {

// ---------------------------------------------------------------------------
// Hex formatting
// ---------------------------------------------------------------------------
std::wstring BytesToHex(const uint8_t* bytes, size_t len, bool upper) {
    static constexpr wchar_t kLower[] = L"0123456789abcdef";
    static constexpr wchar_t kUpper[] = L"0123456789ABCDEF";
    const wchar_t* lut = upper ? kUpper : kLower;
    std::wstring out;
    out.resize(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out[i * 2]     = lut[(bytes[i] >> 4) & 0x0F];
        out[i * 2 + 1] = lut[bytes[i] & 0x0F];
    }
    return out;
}

// ---------------------------------------------------------------------------
// Base interface for streaming hashers
// ---------------------------------------------------------------------------
class IHasher {
public:
    virtual ~IHasher() = default;
    virtual HashAlgo Algo() const = 0;
    virtual bool Init() = 0;
    virtual void Update(const uint8_t* data, size_t len) = 0;
    virtual std::vector<uint8_t> Finalize() = 0;
};

// ---------------------------------------------------------------------------
// CRC32 (IEEE 802.3)
// ---------------------------------------------------------------------------
class Crc32Hasher final : public IHasher {
public:
    HashAlgo Algo() const override { return HashAlgo::CRC32; }

    bool Init() override {
        crc_ = 0xFFFFFFFFu;
        return true;
    }

    void Update(const uint8_t* data, size_t len) override {
        const auto& table = Table();
        uint32_t c = crc_;
        for (size_t i = 0; i < len; ++i) {
            c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
        }
        crc_ = c;
    }

    std::vector<uint8_t> Finalize() override {
        uint32_t val = crc_ ^ 0xFFFFFFFFu;
        return {
            static_cast<uint8_t>((val >> 24) & 0xFFu),
            static_cast<uint8_t>((val >> 16) & 0xFFu),
            static_cast<uint8_t>((val >> 8)  & 0xFFu),
            static_cast<uint8_t>(val & 0xFFu)
        };
    }

private:
    static const std::array<uint32_t, 256>& Table() {
        static const std::array<uint32_t, 256> tbl = [] {
            std::array<uint32_t, 256> t{};
            for (uint32_t i = 0; i < 256; ++i) {
                uint32_t c = i;
                for (int k = 0; k < 8; ++k) {
                    c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                }
                t[i] = c;
            }
            return t;
        }();
        return tbl;
    }

    uint32_t crc_ = 0xFFFFFFFFu;
};

// ---------------------------------------------------------------------------
// Adler-32
// ---------------------------------------------------------------------------
class Adler32Hasher final : public IHasher {
public:
    HashAlgo Algo() const override { return HashAlgo::Adler32; }

    bool Init() override {
        a_ = 1;
        b_ = 0;
        return true;
    }

    void Update(const uint8_t* data, size_t len) override {
        static constexpr uint32_t kMod = 65521u;
        uint32_t a = a_;
        uint32_t b = b_;
        // Process in chunks of up to 5552 bytes before modulo to avoid uint32 overflow
        while (len > 0) {
            size_t chunk = (len > 5552) ? 5552 : len;
            len -= chunk;
            for (size_t i = 0; i < chunk; ++i) {
                a += data[i];
                b += a;
            }
            a %= kMod;
            b %= kMod;
            data += chunk;
        }
        a_ = a;
        b_ = b;
    }

    std::vector<uint8_t> Finalize() override {
        uint32_t val = (b_ << 16) | a_;
        return {
            static_cast<uint8_t>((val >> 24) & 0xFFu),
            static_cast<uint8_t>((val >> 16) & 0xFFu),
            static_cast<uint8_t>((val >> 8)  & 0xFFu),
            static_cast<uint8_t>(val & 0xFFu)
        };
    }

private:
    uint32_t a_ = 1;
    uint32_t b_ = 0;
};

// ---------------------------------------------------------------------------
// Windows CNG (bcrypt.dll) Hasher for MD5, SHA-1, SHA-256, SHA-384, SHA-512
// ---------------------------------------------------------------------------
class CngHasher final : public IHasher {
public:
    CngHasher(HashAlgo algo, LPCWSTR cngAlgoId)
        : algo_(algo), cngAlgoId_(cngAlgoId) {}

    ~CngHasher() override {
        Cleanup();
    }

    HashAlgo Algo() const override { return algo_; }

    bool Init() override {
        Cleanup();
        NTSTATUS st = BCryptOpenAlgorithmProvider(&hAlg_, cngAlgoId_, nullptr, 0);
        if (st < 0) return false;

        DWORD cbObj = 0;
        DWORD cbData = 0;
        st = BCryptGetProperty(hAlg_, BCRYPT_OBJECT_LENGTH,
                               reinterpret_cast<PUCHAR>(&cbObj), sizeof(cbObj), &cbData, 0);
        if (st < 0) { Cleanup(); return false; }

        st = BCryptGetProperty(hAlg_, BCRYPT_HASH_LENGTH,
                               reinterpret_cast<PUCHAR>(&cbHash_), sizeof(cbHash_), &cbData, 0);
        if (st < 0) { Cleanup(); return false; }

        hashObj_.resize(cbObj);
        st = BCryptCreateHash(hAlg_, &hHash_, hashObj_.data(), cbObj, nullptr, 0, 0);
        if (st < 0) { Cleanup(); return false; }

        return true;
    }

    void Update(const uint8_t* data, size_t len) override {
        if (!hHash_ || len == 0) return;
        BCryptHashData(hHash_, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0);
    }

    std::vector<uint8_t> Finalize() override {
        std::vector<uint8_t> digest(cbHash_, 0);
        if (hHash_) {
            BCryptFinishHash(hHash_, digest.data(), cbHash_, 0);
        }
        return digest;
    }

private:
    void Cleanup() {
        if (hHash_) {
            BCryptDestroyHash(hHash_);
            hHash_ = nullptr;
        }
        if (hAlg_) {
            BCryptCloseAlgorithmProvider(hAlg_, 0);
            hAlg_ = nullptr;
        }
    }

    HashAlgo algo_;
    LPCWSTR cngAlgoId_;
    BCRYPT_ALG_HANDLE hAlg_ = nullptr;
    BCRYPT_HASH_HANDLE hHash_ = nullptr;
    DWORD cbHash_ = 0;
    std::vector<uint8_t> hashObj_;
};

// ---------------------------------------------------------------------------
// SHA-3 (FIPS 202 Keccak-f[1600]) for SHA3-256 and SHA3-512
// ---------------------------------------------------------------------------
class Sha3Hasher final : public IHasher {
public:
    Sha3Hasher(HashAlgo algo, size_t rateBytes, size_t digestBytes)
        : algo_(algo), rateBytes_(rateBytes), digestBytes_(digestBytes) {}

    HashAlgo Algo() const override { return algo_; }

    bool Init() override {
        state_.fill(0);
        bufPos_ = 0;
        return true;
    }

    void Update(const uint8_t* data, size_t len) override {
        auto* stateBytes = reinterpret_cast<uint8_t*>(state_.data());
        while (len > 0) {
            size_t take = std::min(len, rateBytes_ - bufPos_);
            for (size_t i = 0; i < take; ++i) {
                stateBytes[bufPos_ + i] ^= data[i];
            }
            bufPos_ += take;
            data += take;
            len -= take;
            if (bufPos_ == rateBytes_) {
                KeccakF1600(state_);
                bufPos_ = 0;
            }
        }
    }

    std::vector<uint8_t> Finalize() override {
        auto* stateBytes = reinterpret_cast<uint8_t*>(state_.data());
        // FIPS 202 SHA-3 domain separation suffix 0x06 and pad10*1 final bit 0x80
        stateBytes[bufPos_] ^= 0x06u;
        stateBytes[rateBytes_ - 1] ^= 0x80u;
        KeccakF1600(state_);

        std::vector<uint8_t> digest(digestBytes_);
        std::memcpy(digest.data(), stateBytes, digestBytes_);
        return digest;
    }

private:
    static inline uint64_t RotL64(uint64_t x, unsigned int n) {
        return (x << n) | (x >> (64u - n));
    }

    static void KeccakF1600(std::array<uint64_t, 25>& st) {
        static constexpr uint64_t kRC[24] = {
            0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808aULL,
            0x8000000080008000ULL, 0x000000000000808bULL, 0x0000000080000001ULL,
            0x8000000080008081ULL, 0x8000000000008009ULL, 0x000000000000008aULL,
            0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000aULL,
            0x000000008000808bULL, 0x800000000000008bULL, 0x8000000000008089ULL,
            0x8000000000008003ULL, 0x8000000000008002ULL, 0x8000000000000080ULL,
            0x000000000000800aULL, 0x800000008000000aULL, 0x8000000080008081ULL,
            0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL
        };

        static constexpr unsigned int kRot[24] = {
             1,  3,  6, 10, 15, 21, 28, 36, 45, 55,  2, 14,
            27, 41, 56,  8, 25, 43, 62, 18, 39, 61, 20, 44
        };

        static constexpr unsigned int kPi[24] = {
            10,  7, 11, 17, 18,  3,  5, 16,  8, 21, 24,  4,
            15, 23, 19, 13, 12,  2, 20, 14, 22,  9,  6,  1
        };

        uint64_t bc[5];
        for (int round = 0; round < 24; ++round) {
            // Theta
            for (int i = 0; i < 5; ++i) {
                bc[i] = st[i] ^ st[i + 5] ^ st[i + 10] ^ st[i + 15] ^ st[i + 20];
            }
            for (int i = 0; i < 5; ++i) {
                uint64_t t = bc[(i + 4) % 5] ^ RotL64(bc[(i + 1) % 5], 1);
                for (int j = 0; j < 25; j += 5) {
                    st[j + i] ^= t;
                }
            }

            // Rho and Pi
            uint64_t t = st[1];
            for (int i = 0; i < 24; ++i) {
                unsigned int j = kPi[i];
                bc[0] = st[j];
                st[j] = RotL64(t, kRot[i]);
                t = bc[0];
            }

            // Chi
            for (int j = 0; j < 25; j += 5) {
                for (int i = 0; i < 5; ++i) {
                    bc[i] = st[j + i];
                }
                for (int i = 0; i < 5; ++i) {
                    st[j + i] ^= (~bc[(i + 1) % 5]) & bc[(i + 2) % 5];
                }
            }

            // Iota
            st[0] ^= kRC[round];
        }
    }

    HashAlgo algo_;
    size_t rateBytes_;
    size_t digestBytes_;
    std::array<uint64_t, 25> state_{};
    size_t bufPos_ = 0;
};

std::vector<std::unique_ptr<IHasher>> CreateHashers(uint32_t algoMask) {
    std::vector<std::unique_ptr<IHasher>> list;
    auto add = [&](HashAlgo a, std::unique_ptr<IHasher> h) {
        if ((algoMask & static_cast<uint32_t>(a)) != 0) {
            if (h->Init()) {
                list.push_back(std::move(h));
            }
        }
    };

    add(HashAlgo::CRC32,    std::make_unique<Crc32Hasher>());
    add(HashAlgo::Adler32,  std::make_unique<Adler32Hasher>());
    add(HashAlgo::MD5,      std::make_unique<CngHasher>(HashAlgo::MD5,    BCRYPT_MD5_ALGORITHM));
    add(HashAlgo::SHA1,     std::make_unique<CngHasher>(HashAlgo::SHA1,   BCRYPT_SHA1_ALGORITHM));
    add(HashAlgo::SHA256,   std::make_unique<CngHasher>(HashAlgo::SHA256, BCRYPT_SHA256_ALGORITHM));
    add(HashAlgo::SHA384,   std::make_unique<CngHasher>(HashAlgo::SHA384, BCRYPT_SHA384_ALGORITHM));
    add(HashAlgo::SHA512,   std::make_unique<CngHasher>(HashAlgo::SHA512, BCRYPT_SHA512_ALGORITHM));
    add(HashAlgo::SHA3_256, std::make_unique<Sha3Hasher>(HashAlgo::SHA3_256, 136, 32));
    add(HashAlgo::SHA3_512, std::make_unique<Sha3Hasher>(HashAlgo::SHA3_512,  72, 64));

    return list;
}

} // namespace

const std::vector<AlgoInfo>& GetAllAlgorithms() {
    static const std::vector<AlgoInfo> kAlgos = {
        { HashAlgo::CRC32,    L"CRC32",    4  },
        { HashAlgo::Adler32,  L"Adler-32", 4  },
        { HashAlgo::MD5,      L"MD5",      16 },
        { HashAlgo::SHA1,     L"SHA-1",    20 },
        { HashAlgo::SHA256,   L"SHA-256",  32 },
        { HashAlgo::SHA384,   L"SHA-384",  48 },
        { HashAlgo::SHA512,   L"SHA-512",  64 },
        { HashAlgo::SHA3_256, L"SHA3-256", 32 },
        { HashAlgo::SHA3_512, L"SHA3-512", 64 },
    };
    return kAlgos;
}

const wchar_t* GetAlgoName(HashAlgo algo) {
    for (const auto& info : GetAllAlgorithms()) {
        if (info.algo == algo) return info.name;
    }
    return L"Unknown";
}

std::vector<HashResult> ComputeBufferHashes(
    const uint8_t* data,
    size_t length,
    uint32_t algoMask) {
    auto hashers = CreateHashers(algoMask);
    if (length > 0 && data != nullptr) {
        for (auto& h : hashers) {
            h->Update(data, length);
        }
    }
    std::vector<HashResult> out;
    out.reserve(hashers.size());
    for (auto& h : hashers) {
        auto digest = h->Finalize();
        HashResult r;
        r.algo = h->Algo();
        r.name = GetAlgoName(r.algo);
        r.hexLower = BytesToHex(digest.data(), digest.size(), false);
        r.hexUpper = BytesToHex(digest.data(), digest.size(), true);
        out.push_back(std::move(r));
    }
    return out;
}

FileHashOutput ComputeFileHashes(
    const std::wstring& filePath,
    uint32_t algoMask,
    const std::atomic<bool>* cancelFlag,
    ProgressCallback onProgress) {
    FileHashOutput out;
    const auto t0 = std::chrono::steady_clock::now();

    HANDLE hFile = CreateFileW(
        filePath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);

    if (hFile == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        wchar_t buf[256] = {};
        FormatMessageW(
            FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, err, 0, buf, 256, nullptr);
        out.errorMessage = buf[0] ? std::wstring(buf) : L"Cannot open file.";
        return out;
    }

    LARGE_INTEGER liSize{};
    if (GetFileSizeEx(hFile, &liSize)) {
        out.fileSize = static_cast<uint64_t>(liSize.QuadPart);
    }

    auto hashers = CreateHashers(algoMask);
    constexpr DWORD kBufSize = 256 * 1024; // 256 KB streaming buffer
    std::vector<uint8_t> buffer(kBufSize);

    uint64_t totalRead = 0;
    auto lastNotify = t0;

    if (onProgress) {
        onProgress(0, out.fileSize);
    }

    for (;;) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            CloseHandle(hFile);
            out.cancelled = true;
            return out;
        }

        DWORD bytesRead = 0;
        if (!ReadFile(hFile, buffer.data(), kBufSize, &bytesRead, nullptr)) {
            DWORD err = GetLastError();
            CloseHandle(hFile);
            wchar_t buf[256] = {};
            FormatMessageW(
                FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                nullptr, err, 0, buf, 256, nullptr);
            out.errorMessage = buf[0] ? std::wstring(buf) : L"File read error.";
            return out;
        }

        if (bytesRead == 0) {
            break;
        }

        for (auto& h : hashers) {
            h->Update(buffer.data(), bytesRead);
        }

        totalRead += bytesRead;
        if (onProgress) {
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastNotify).count() >= 50) {
                onProgress(totalRead, out.fileSize);
                lastNotify = now;
            }
        }
    }

    CloseHandle(hFile);

    if (onProgress) {
        onProgress(out.fileSize, out.fileSize);
    }

    out.results.reserve(hashers.size());
    for (auto& h : hashers) {
        auto digest = h->Finalize();
        HashResult r;
        r.algo = h->Algo();
        r.name = GetAlgoName(r.algo);
        r.hexLower = BytesToHex(digest.data(), digest.size(), false);
        r.hexUpper = BytesToHex(digest.data(), digest.size(), true);
        out.results.push_back(std::move(r));
    }

    const auto t1 = std::chrono::steady_clock::now();
    out.elapsedSeconds = std::chrono::duration<double>(t1 - t0).count();
    out.success = true;
    return out;
}

std::wstring NormalizeHashInput(const std::wstring& input) {
    std::wstring out;
    out.reserve(input.size());
    for (wchar_t ch : input) {
        if (std::iswxdigit(ch)) {
            out.push_back(static_cast<wchar_t>(std::towlower(ch)));
        } else if (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' ||
                   ch == L'-' || ch == L':') {
            continue;
        } else {
            // Keep non-hex characters so invalid pasted text won't falsely match
            out.push_back(static_cast<wchar_t>(std::towlower(ch)));
        }
    }
    return out;
}

} // namespace hashpeek
