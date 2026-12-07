#pragma once
#include "Core.hpp"
#include <filesystem>
#include <memory>
namespace ss {
class Process {
 struct Impl;std::unique_ptr<Impl> p;
public:
 Process();~Process();
 Process(const Process&)=delete;Process& operator=(const Process&)=delete;
 void start(const std::wstring& exe,const Args& args,const std::filesystem::path& log,bool pipe);
 void push(std::vector<unsigned char>&& frame);
 bool finish(unsigned timeoutMs=30000);
 void abort() noexcept;
 bool failed()const;
};
}
