#include "hash_engine.h"

#include <windows.h>

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

struct TestVector {
    const char* input;
    hashpeek::HashAlgo algo;
    const wchar_t* expectedHex;
};

int RunSelfTests() {
    const std::vector<TestVector> vectors = {
        // Empty string ""
        { "",    hashpeek::HashAlgo::CRC32,    L"00000000" },
        { "",    hashpeek::HashAlgo::Adler32,  L"00000001" },
        { "",    hashpeek::HashAlgo::MD5,      L"d41d8cd98f00b204e9800998ecf8427e" },
        { "",    hashpeek::HashAlgo::SHA1,     L"da39a3ee5e6b4b0d3255bfef95601890afd80709" },
        { "",    hashpeek::HashAlgo::SHA256,   L"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" },
        { "",    hashpeek::HashAlgo::SHA384,   L"38b060a751ac96384cd9327eb1b1e36a21fdb71114be07434c0cc7bf63f6e1da274edebfe76f65fbd51ad2f14898b95b" },
        { "",    hashpeek::HashAlgo::SHA512,   L"cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e" },
        { "",    hashpeek::HashAlgo::SHA3_256, L"a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a" },
        { "",    hashpeek::HashAlgo::SHA3_512, L"a69f73cca23a9ac5c8b567dc185a756e97c982164fe25859e0d1dcc1475c80a615b2123af1f5f94c11e3e9402c3ac558f500199d95b6d3e301758586281dcd26" },

        // Standard "abc" vector
        { "abc", hashpeek::HashAlgo::CRC32,    L"352441c2" },
        { "abc", hashpeek::HashAlgo::Adler32,  L"024d0127" },
        { "abc", hashpeek::HashAlgo::MD5,      L"900150983cd24fb0d6963f7d28e17f72" },
        { "abc", hashpeek::HashAlgo::SHA1,     L"a9993e364706816aba3e25717850c26c9cd0d89d" },
        { "abc", hashpeek::HashAlgo::SHA256,   L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" },
        { "abc", hashpeek::HashAlgo::SHA384,   L"cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7" },
        { "abc", hashpeek::HashAlgo::SHA512,   L"ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f" },
        { "abc", hashpeek::HashAlgo::SHA3_256, L"3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532" },
        { "abc", hashpeek::HashAlgo::SHA3_512, L"b751850b1a57168a5693cd924b6b096e08f621827444f70d884f5d0240d2712e10e116e9192af3c91a7ec57647e3934057340b4cf408d5a56592f8274eec53f0" },

        // CRC32 standard check string "123456789" -> cbf43926
        { "123456789", hashpeek::HashAlgo::CRC32,   L"cbf43926" },
        { "123456789", hashpeek::HashAlgo::Adler32, L"091e01de" },
    };

    int failed = 0;
    for (const auto& tv : vectors) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(tv.input);
        auto res = hashpeek::ComputeBufferHashes(bytes, std::strlen(tv.input), static_cast<uint32_t>(tv.algo));
        if (res.size() != 1 || res[0].hexLower != tv.expectedHex) {
            ++failed;
            std::wcerr << L"[FAIL] " << hashpeek::GetAlgoName(tv.algo)
                       << L" input=\"" << tv.input << L"\"\n"
                       << L"  expected: " << tv.expectedHex << L"\n"
                       << L"  got:      " << (res.empty() ? L"<none>" : res[0].hexLower) << L"\n";
        }
    }

    if (failed == 0) {
        std::wcout << L"[OK] All " << vectors.size() << L" NIST/RFC test vectors passed.\n";
        return 0;
    }
    return 1;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc < 2) {
        std::wcout << L"HashPeekCLI v1.0.0\n"
                   << L"Usage:\n"
                   << L"  HashPeekCLI.exe --test          Run built-in hash algorithm self-tests\n"
                   << L"  HashPeekCLI.exe <file> [--upper] Compute all hashes for a file\n";
        return 0;
    }

    if (wcscmp(argv[1], L"--test") == 0) {
        return RunSelfTests();
    }

    bool upper = (argc >= 3 && wcscmp(argv[2], L"--upper") == 0);
    auto out = hashpeek::ComputeFileHashes(argv[1], hashpeek::kAllAlgoMask);
    if (!out.success) {
        std::wcerr << L"Error: " << out.errorMessage << L"\n";
        return 1;
    }

    std::wcout << L"File: " << argv[1] << L" (" << out.fileSize << L" bytes, "
               << out.elapsedSeconds << L" s)\n";
    for (const auto& r : out.results) {
        std::wcout << r.name << L": " << (upper ? r.hexUpper : r.hexLower) << L"\n";
    }
    return 0;
}
