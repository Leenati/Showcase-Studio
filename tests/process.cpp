#include "Process.hpp"
#include <Windows.h>
#include <fcntl.h>
#include <io.h>
#include <array>
#include <iostream>

static void check(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
int main(int argc, char** argv) {
    if (argc > 1) {
        if (std::string(argv[1]) == "fail")
            return 7;
        _setmode(_fileno(stdin), _O_BINARY);
        std::array<char, 4096> buf {};
        uint64_t bytes = 0;
        while (std::cin.read(buf.data(), buf.size()) || std::cin.gcount())
            bytes += uint64_t(std::cin.gcount());
        return bytes == 12ull * 65536 ? 0 : 8;
    }
    try {
        std::wstring executable(32768, L'\0');
        auto n = GetModuleFileNameW(nullptr, executable.data(), DWORD(executable.size()));
        check(n > 0 && n < executable.size(), "locate test executable");
        executable.resize(n);
        ss::Process process;
        for (int cycle = 0; cycle < 5; ++cycle) {
            process.start(executable, {L"read"}, L"process-test.log", true);
            for (int i = 0; i < 12; ++i) {
                auto frame = process.acquire(65536);
                std::fill(frame.begin(), frame.end(), static_cast<unsigned char>(i));
                process.push(std::move(frame));
            }
            check(process.finish(10000), "child exit and byte count");
            check(process.framesWritten() == 12, "frame counter");
            check(process.resourcesReleased(), "finish cleanup");
        }
        process.start(executable, {L"fail"}, L"process-test.log", false);
        check(!process.finish(10000), "nonzero child exit");
        check(process.diagnostic().find("exit code 7") != std::string::npos, "exit diagnostic");
        check(process.resourcesReleased(), "failed child cleanup");
        process.start(executable, {L"read"}, L"process-test.log", true);
        process.abort();
        check(process.resourcesReleased(), "abort cleanup");
        process.abort();
        check(process.resourcesReleased(), "idempotent abort");
        std::cout << "Process lifecycle checks passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
