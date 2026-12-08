#pragma once
#include "Core.hpp"
#include <filesystem>
#include <memory>
namespace ss {
class Process {
    struct Impl;
    std::unique_ptr<Impl> p;

public:
    Process();
    ~Process();
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    void start(const std::wstring& exe, const Args& args, const std::filesystem::path& log, bool pipe);
    std::vector<unsigned char> acquire(size_t bytes);
    void push(std::vector<unsigned char>&& frame);
    bool finish(unsigned timeoutMs = 120000);
    std::string diagnostic() const;
    uint64_t framesWritten() const;
    bool resourcesReleased() const;
    void abort() noexcept;
    bool failed() const;
};
}  // namespace ss
