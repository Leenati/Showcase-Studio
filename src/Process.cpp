#include "Process.hpp"
#include <Windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace ss {
// Resolve relative paths against the game executable, never the current working directory.
static std::filesystem::path gameDirectory() {
    std::wstring buffer(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!n || n >= buffer.size())
        throw std::runtime_error("Cannot locate GeometryDash.exe");
    buffer.resize(n);
    return std::filesystem::path(buffer).parent_path();
}
static std::wstring resolveFFmpeg(const std::wstring& configured) {
    namespace fs = std::filesystem;
    auto requested = fs::path(configured.empty() || configured == L"auto" ? L"ffmpeg.exe" : configured);
    auto game = gameDirectory();
    auto local = requested.is_absolute() ? requested : game / requested;
    std::error_code ec;
    if (fs::is_regular_file(local, ec))
        return local.wstring();
    // Explicit directory paths should fail clearly rather than silently use another encoder.
    if (requested.has_parent_path() || requested.has_root_path())
        throw std::runtime_error("Configured FFmpeg executable not found; check mod settings");
    DWORD count = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (count) {
        std::wstring path(count, L'\0');
        DWORD length = GetEnvironmentVariableW(L"PATH", path.data(), count);
        if (length && length < count) {
            std::wstring found(32768, L'\0');
            DWORD n = SearchPathW(
                path.c_str(), requested.c_str(), nullptr, static_cast<DWORD>(found.size()), found.data(), nullptr
            );
            if (n && n < found.size()) {
                found.resize(n);
                return found;
            }
        }
    }
    throw std::runtime_error(
        "FFmpeg not found: put ffmpeg.exe beside GeometryDash.exe, add it to PATH, or "
        "set its full path in mod settings"
    );
}
struct Process::Impl {
    HANDLE proc = nullptr, input = nullptr;
    std::thread worker;
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<std::vector<unsigned char>> q;
    std::vector<std::vector<unsigned char>> freeFrames;
    bool closing = false;
    std::atomic<bool> bad = false;
    std::atomic<uint64_t> written = 0, frames = 0;
    std::atomic<DWORD> writeError = 0;
    std::string result;
};
Process::Process() : p(std::make_unique<Impl>()) {}
Process::~Process() {
    abort();
}
void Process::start(const std::wstring& exe, const Args& args, const std::filesystem::path& log, bool pipe) {
    abort();
    p = std::make_unique<Impl>();
    const auto executable = resolveFFmpeg(exe);
    if (pipe)
        p->freeFrames.reserve(3);
    std::wstring cmd = quote(executable);
    for (const auto& arg : args)
        cmd += L" " + quote(arg);

    // A modded game can own many inheritable handles. FFmpeg only needs its stdin and log.
    struct StartupAttributes {
        std::vector<unsigned char> storage;
        LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;

        StartupAttributes() {
            SIZE_T bytes = 0;
            InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
            if (!bytes)
                throw std::runtime_error("Cannot size process attributes");
            storage.resize(bytes);
            auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
            if (!InitializeProcThreadAttributeList(attributes, 1, 0, &bytes))
                throw std::runtime_error("Cannot initialize process attributes");
            list = attributes;
        }

        ~StartupAttributes() { DeleteProcThreadAttributeList(list); }
    } attributes;

    struct Handle {
        HANDLE value = nullptr;
        ~Handle() {
            if (value && value != INVALID_HANDLE_VALUE)
                CloseHandle(value);
        }
        HANDLE release() {
            auto result = value;
            value = nullptr;
            return result;
        }
    };

    {
        SECURITY_ATTRIBUTES sa {sizeof(sa), nullptr, TRUE};
        Handle readPipe, writePipe;
        if (pipe && !CreatePipe(&readPipe.value, &writePipe.value, &sa, 0))
            throw std::runtime_error("CreatePipe failed");
        if (pipe && !SetHandleInformation(writePipe.value, HANDLE_FLAG_INHERIT, 0))
            throw std::runtime_error("Pipe flags failed");

        Handle logFile {
            CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)
        };
        Handle nullInput;
        if (!pipe)
            nullInput.value = CreateFileW(
                L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr
            );
        if (logFile.value == INVALID_HANDLE_VALUE || (!pipe && nullInput.value == INVALID_HANDLE_VALUE))
            throw std::runtime_error("Cannot create encoder log or input");

        STARTUPINFOEXW si {};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = pipe ? readPipe.value : nullInput.value;
        si.StartupInfo.hStdOutput = logFile.value;
        si.StartupInfo.hStdError = logFile.value;
        si.lpAttributeList = attributes.list;
        HANDLE inherited[] = {si.StartupInfo.hStdInput, logFile.value};
        if (!UpdateProcThreadAttribute(
                attributes.list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr
            ))
            throw std::runtime_error("Cannot restrict encoder handle inheritance");

        PROCESS_INFORMATION pi {};
        if (!CreateProcessW(
                executable.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi
            ))
            throw std::runtime_error("Cannot launch FFmpeg; verify the executable and its dependencies");

        CloseHandle(pi.hThread);
        p->proc = pi.hProcess;
        p->input = writePipe.release();
    }
    if (pipe) {
        auto* s = p.get();
        try {
            s->worker = std::thread([s] {
                for (;;) {
                    std::vector<unsigned char> frame;
                    {
                        std::unique_lock lock(s->mutex);
                        s->cv.wait(lock, [&] { return s->closing || !s->q.empty(); });
                        if (s->q.empty())
                            break;
                        frame = std::move(s->q.front());
                        s->q.pop_front();
                        s->cv.notify_all();
                    }
                    size_t pos = 0;
                    while (pos < frame.size()) {
                        DWORD done = 0;
                        DWORD amount = DWORD(std::min<size_t>(1 << 20, frame.size() - pos));
                        if (!WriteFile(s->input, frame.data() + pos, amount, &done, nullptr) || !done) {
                            s->writeError = GetLastError();
                            s->bad = true;
                            CloseHandle(s->input);
                            s->input = nullptr;
                            s->cv.notify_all();
                            return;
                        }
                        pos += done;
                        s->written.fetch_add(done, std::memory_order_relaxed);
                    }
                    s->frames.fetch_add(1, std::memory_order_relaxed);
                    {
                        std::lock_guard lock(s->mutex);
                        if (s->freeFrames.size() < 3)
                            s->freeFrames.push_back(std::move(frame));
                    }
                }
                CloseHandle(s->input);
                s->input = nullptr;
            });
        } catch (...) {
            abort();
            throw;
        }
    }
}
// Recycle frame storage; allocating a full RGBA image every frame is expensive at 4K.
std::vector<unsigned char> Process::acquire(size_t bytes) {
    std::vector<unsigned char> frame;
    {
        std::lock_guard lock(p->mutex);
        if (!p->freeFrames.empty()) {
            frame = std::move(p->freeFrames.back());
            p->freeFrames.pop_back();
        }
    }
    frame.resize(bytes);
    return frame;
}
// Backpressure is intentional. A slow encoder should slow the capture, not drop frames or grow RAM forever.
void Process::push(std::vector<unsigned char>&& frame) {
    std::unique_lock lock(p->mutex);
    auto last = std::chrono::steady_clock::now();
    auto bytes = p->written.load();
    while (p->q.size() >= 3 && !p->bad && !p->closing && p->proc && WaitForSingleObject(p->proc, 0) == WAIT_TIMEOUT) {
        p->cv.wait_for(lock, std::chrono::milliseconds(250));
        auto current = p->written.load();
        if (current != bytes) {
            bytes = current;
            last = std::chrono::steady_clock::now();
        }
        if (std::chrono::steady_clock::now() - last >= std::chrono::seconds(120))
            throw std::runtime_error("FFmpeg made no input progress for 120 seconds; check disk and encoder log");
    }
    if (p->bad || p->closing || !p->proc || WaitForSingleObject(p->proc, 0) != WAIT_TIMEOUT)
        throw std::runtime_error("FFmpeg stopped: " + diagnostic());
    p->q.push_back(std::move(frame));
    p->cv.notify_all();
}
bool Process::finish(unsigned timeout) {
    if (!p->proc)
        return false;
    {
        std::lock_guard lock(p->mutex);
        p->closing = true;
        p->cv.notify_all();
    }
    // Worker closes stdin after draining. If the process is stuck, terminating unblocks WriteFile.
    auto last = std::chrono::steady_clock::now();
    auto bytes = p->written.load();
    bool timedOut = false;
    for (;;) {
        auto wait = WaitForSingleObject(p->proc, 250);
        if (wait == WAIT_OBJECT_0)
            break;
        auto current = p->written.load();
        if (current != bytes) {
            bytes = current;
            last = std::chrono::steady_clock::now();
        }
        if (wait == WAIT_FAILED || std::chrono::steady_clock::now() - last >= std::chrono::milliseconds(timeout)) {
            timedOut = true;
            TerminateProcess(p->proc, 1);
            p->bad = true;
            break;
        }
    }
    if (p->worker.joinable())
        p->worker.join();
    DWORD code = 1;
    GetExitCodeProcess(p->proc, &code);
    bool ok = !p->bad && code == 0;
    p->result =
        timedOut
            ? "FFmpeg finalization timed out"
            : ("FFmpeg exit code " + std::to_string(code) + ", pipe error " + std::to_string(p->writeError.load()));
    abort();
    return ok;
}
void Process::abort() noexcept {
    if (!p)
        return;
    {
        std::lock_guard lock(p->mutex);
        p->closing = true;
        p->q.clear();
        p->freeFrames.clear();
        p->cv.notify_all();
    }
    if (p->proc && WaitForSingleObject(p->proc, 0) != WAIT_OBJECT_0)
        TerminateProcess(p->proc, 1);
    // Stop the child before joining: the worker may still be blocked in WriteFile.
    if (p->worker.joinable())
        p->worker.join();
    {
        std::lock_guard lock(p->mutex);
        p->freeFrames.clear();
    }
    if (p->input) {
        CloseHandle(p->input);
        p->input = nullptr;
    }
    if (p->proc) {
        CloseHandle(p->proc);
        p->proc = nullptr;
    }
}
std::string Process::diagnostic() const {
    if (!p->result.empty())
        return p->result;
    DWORD code = 0;
    if (p->proc)
        GetExitCodeProcess(p->proc, &code);
    return "process exit code " + std::to_string(code) + ", pipe error " + std::to_string(p->writeError.load()) +
           ", frames written " + std::to_string(p->frames.load());
}
uint64_t Process::framesWritten() const {
    return p->frames.load();
}
bool Process::resourcesReleased() const {
    std::lock_guard lock(p->mutex);
    return !p->proc && !p->input && !p->worker.joinable() && p->q.empty() && p->freeFrames.empty();
}
bool Process::failed() const {
    return p->bad;
}
}  // namespace ss
