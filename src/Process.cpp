#include "Process.hpp"
#include <Windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace ss {
struct Process::Impl {
 HANDLE proc=nullptr, input=nullptr;
 std::thread worker;std::mutex mutex;std::condition_variable cv;
 std::deque<std::vector<unsigned char>> q;bool closing=false;
 std::atomic<bool> bad=false;
};
Process::Process():p(std::make_unique<Impl>()){}
Process::~Process(){abort();}
void Process::start(const std::wstring& exe,const Args& args,const std::filesystem::path& log,bool pipe){
 abort();p=std::make_unique<Impl>();
 SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE rd=nullptr,wr=nullptr;
 if(pipe && !CreatePipe(&rd,&wr,&sa,0))throw std::runtime_error("CreatePipe failed");
 if(wr && !SetHandleInformation(wr,HANDLE_FLAG_INHERIT,0)){CloseHandle(rd);CloseHandle(wr);throw std::runtime_error("Pipe flags failed");}
 HANDLE lf=CreateFileW(log.c_str(),GENERIC_WRITE,FILE_SHARE_READ,&sa,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 HANDLE nul=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
 if(lf==INVALID_HANDLE_VALUE||nul==INVALID_HANDLE_VALUE){if(rd)CloseHandle(rd);if(wr)CloseHandle(wr);if(lf!=INVALID_HANDLE_VALUE)CloseHandle(lf);if(nul!=INVALID_HANDLE_VALUE)CloseHandle(nul);throw std::runtime_error("Cannot create encoder log");}
 STARTUPINFOW si{};si.cb=sizeof(si);si.dwFlags=STARTF_USESTDHANDLES;si.hStdInput=pipe?rd:nul;si.hStdOutput=lf;si.hStdError=lf;
 PROCESS_INFORMATION pi{};std::wstring cmd=quote(exe);for(auto& x:args)cmd+=L" "+quote(x);
 BOOL ok=CreateProcessW(nullptr,cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);
 if(rd)CloseHandle(rd);CloseHandle(lf);CloseHandle(nul);
 if(!ok){if(wr)CloseHandle(wr);throw std::runtime_error("Cannot launch FFmpeg; set absolute exe path in settings");}
 CloseHandle(pi.hThread);p->proc=pi.hProcess;p->input=wr;
 if(pipe){auto* s=p.get();s->worker=std::thread([s]{
  for(;;){std::vector<unsigned char> frame;{std::unique_lock lock(s->mutex);s->cv.wait(lock,[&]{return s->closing||!s->q.empty();});if(s->q.empty())break;frame=std::move(s->q.front());s->q.pop_front();s->cv.notify_all();}
   size_t pos=0;while(pos<frame.size()){DWORD done=0;DWORD amount=DWORD(std::min<size_t>(1<<20,frame.size()-pos));if(!WriteFile(s->input,frame.data()+pos,amount,&done,nullptr)||!done){s->bad=true;CloseHandle(s->input);s->input=nullptr;s->cv.notify_all();return;}pos+=done;}
  }CloseHandle(s->input);s->input=nullptr;
 });}
}
void Process::push(std::vector<unsigned char>&& frame){
 std::unique_lock lock(p->mutex);
 if(!p->cv.wait_for(lock,std::chrono::seconds(15),[&]{return p->bad||p->closing||p->q.size()<3;}))throw std::runtime_error("Encoder stalled");
 if(p->bad||p->closing||!p->proc||WaitForSingleObject(p->proc,0)==WAIT_OBJECT_0)throw std::runtime_error("Encoder stopped; inspect FFmpeg log");
 p->q.push_back(std::move(frame));p->cv.notify_all();
}
bool Process::finish(unsigned timeout){
 if(!p->proc)return false;
 {std::lock_guard lock(p->mutex);p->closing=true;p->cv.notify_all();}
 // Worker closes stdin after draining. If the process is stuck, terminating unblocks WriteFile.
 if(WaitForSingleObject(p->proc,timeout)!=WAIT_OBJECT_0){TerminateProcess(p->proc,1);p->bad=true;}
 if(p->worker.joinable())p->worker.join();
 DWORD code=1;GetExitCodeProcess(p->proc,&code);bool ok=!p->bad&&code==0;abort();return ok;
}
void Process::abort() noexcept{
 if(!p)return;
 {std::lock_guard lock(p->mutex);p->closing=true;p->q.clear();p->cv.notify_all();}
 if(p->proc&&WaitForSingleObject(p->proc,0)!=WAIT_OBJECT_0)TerminateProcess(p->proc,1);
 if(p->worker.joinable())p->worker.join();
 if(p->input){CloseHandle(p->input);p->input=nullptr;}if(p->proc){CloseHandle(p->proc);p->proc=nullptr;}
}
bool Process::failed()const{return p->bad;}
}
