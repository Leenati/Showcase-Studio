#pragma once
#include "../render/RenderTarget.hpp"
#include "../audio/AudioTap.hpp"

namespace ss {
enum class State { Idle, ArmVideo, ArmAudio, Video, Audio };
struct Pass {
    fs::path dir, video, audio;
    std::string fingerprint;
    int id = 0;
    double videoSec = 0;
    bool complete = false, lossless = false, audioComplete = false;
    int tail = 5;
    double audioSec = 0;
    std::wstring name = L"level-untitled";
};
class Session {
    State state = State::Idle;
    Config c;
    Target target;
    Process encoder;
    Pass pass;
    PlayLayer* active = nullptr;
    geode::WeakRef<PlayLayer> activeRef;
    unsigned transitionDepth = 0;
    bool layerWaiting = false;
    Clock::time_point detachedSince {};
    bool wasVisible = true, hidden = false, ending = false, readyFrame = false;
    uint64_t frames = 0, endFrame = 0;
    int sampleIndex = 0;
    bool shaderSafe = false, nativeSeen = false, continueUnfocused = true, encoderStarted = false;
    std::string nativeError;
    Clock::time_point endTime, started, lastStatus, lastDiskCheck;
    CCLabelBMFont* status = nullptr;
    uint64_t lastFrames = 0;
    MemorySample memoryBefore {}, memoryPeak {}, memoryAfter {};
    uint64_t gpuPeak = 0;
    void sampleResources() {
        auto sample = memorySample();
        if (sample.valid) {
            memoryPeak.valid = true;
            memoryPeak.working = std::max(memoryPeak.working, sample.working);
            memoryPeak.privateBytes = std::max(memoryPeak.privateBytes, sample.privateBytes);
        }
        gpuPeak = std::max(gpuPeak, target.allocatedGpuBytes());
    }
    void clearStatus() {
        if (status) {
            status->removeFromParent();
            status->release();
            status = nullptr;
        }
    }
    void checkDisk() {
        if (!video() || pass.dir.empty())
            return;
        auto now = Clock::now();
        if (now - lastDiskCheck < std::chrono::seconds(2))
            return;
        lastDiskCheck = now;
        sampleResources();
        std::error_code ec;
        auto space = fs::space(pass.dir, ec);
        if (!ec && space.available < 256ull * 1024 * 1024)
            throw std::runtime_error("Output disk has less than 256 MiB free; recording stopped to preserve the file");
    }
    void report() {
        checkDisk();
        if (!c.progress || !active || layerWaiting)
            return;
        auto now = Clock::now();
        if (now - lastStatus < std::chrono::milliseconds(500))
            return;
        double elapsed = std::chrono::duration<double>(now - started).count();
        double rate = double(frames - lastFrames) / std::chrono::duration<double>(now - lastStatus).count();
        lastFrames = frames;
        lastStatus = now;
        auto* director = CCDirector::sharedDirector();
        auto* scene = director->getRunningScene();
        if (!scene)
            return;
        if (!status) {
            status = CCLabelBMFont::create("", "bigFont.fnt");
            status->retain();
            status->setScale(.36f);
            status->setAnchorPoint({0, 1});
            auto size = director->getWinSize();
            status->setPosition({5, size.height - 5});
            scene->addChild(status, 10000);
        }
        std::ostringstream line;
        line << std::fixed << std::setprecision(1);
        line << (video() ? (shaderSafe              ? "NATIVE"
                            : target.asynchronous() ? "PBO"
                                                    : "COMPAT")
                         : "AUDIO")
             << " | " << std::clamp(active->getCurrentPercent(), 0.f, 100.f) << "% | " << elapsed << "s";
        if (video())
            line << " | " << rate << " FPS | " << frames << " frames" << (c.samples() > 1 ? " | MB" : "");
        status->setString(line.str().c_str());
    }
    std::wstring nameFor(PlayLayer* layer) {
        try {
            if (layer && layer->m_level)
                return safeLevelName(fs::u8path(layer->m_level->m_levelName.c_str()).wstring());
        } catch (...) {
        }
        return L"level-untitled";
    }
    fs::path outputRoot() {
        auto root = saveDir() / "captures";
        auto custom = Mod::get()->getSettingValue<std::string>("output-dir");
        if (!custom.empty()) {
            auto requested = fs::u8path(custom);
            root = requested.is_absolute() ? requested : saveDir() / requested;
        }
        return root;
    }
    fs::path makeDir(PlayLayer* layer) {
        auto root = outputRoot();
        fs::create_directories(root);
        auto stamp =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
                .count();
        for (int i = 0; i < 1000; ++i) {
            auto dir = root / (nameFor(layer) + L"-" + std::to_wstring(stamp) + L"-" + std::to_wstring(i));
            if (fs::create_directory(dir))
                return dir;
        }
        throw std::runtime_error("Cannot create capture directory");
    }
    void fail(const std::exception& e) {
        log::error("Showcase: {}", e.what());
        stop(false, e.what(), true);
    }
    void captureReport(const std::string& reason, bool completed, uint64_t sent) {
        if (pass.dir.empty())
            return;
        try {
            std::ofstream out(pass.dir / "capture-report.txt", std::ios::app);
            std::error_code sizeError, spaceError;
            auto size = fs::file_size(pass.video, sizeError);
            auto free = fs::space(pass.dir, spaceError);
            out << "Status: " << (completed ? "complete" : "incomplete") << "\nReason: " << reason
                << "\nEncoder: " << int(c.codec) << "\nOutput: " << c.width << "x" << c.height << " @ " << c.fps
                << " fps\nFrames captured: " << frames << "\nFrames submitted to FFmpeg stdin: " << sent
                << "\nEncoder diagnostic: " << (encoderStarted ? encoder.diagnostic() : "Recording encoder not started")
                << "\nCapture mode: " << (shaderSafe ? "Native" : "Offscreen")
                << "\nWall seconds: " << std::chrono::duration<double>(Clock::now() - started).count() << "\n";
            if (!sizeError)
                out << "Video file bytes: " << size << "\n";
            if (!spaceError)
                out << "Available disk bytes: " << free.available << "\n";
            auto memoryLine = [&](const char* label, MemorySample m) {
                if (m.valid)
                    out << "GD memory " << label << ": working set " << m.working << " bytes, private "
                        << m.privateBytes << " bytes\n";
            };
            memoryLine("before", memoryBefore);
            memoryLine("sampled peak", memoryPeak);
            memoryLine("after cleanup", memoryAfter);
            out << "Estimated capture-owned GPU allocation peak bytes: " << gpuPeak << "\n";
            out << "Estimated capture-owned GPU allocation after cleanup bytes: " << target.allocatedGpuBytes() << "\n";
            out << "Encoder resources released: " << (encoder.resourcesReleased() ? "yes" : "no") << "\n";
            out << "\n";
        } catch (const std::exception& e) {
            log::warn("Showcase: report: {}", e.what());
        }
    }
    int levelId(PlayLayer* p) { return p->m_level ? p->m_level->m_levelID.value() : 0; }
    std::string fingerprint(PlayLayer* p) {
        if (!p->m_level)
            return {};
        auto* l = p->m_level;
        return std::to_string(levelId(p)) + ":" + std::to_string(l->m_levelRev) + ":" +
               std::to_string(std::hash<std::string_view> {
               }(std::string_view(l->m_levelString.c_str(), l->m_levelString.size())));
    }

public:
    static Session& get() {
        static auto* s = new Session;
        return *s;
    }
    bool video() const { return state == State::Video; }
    bool audio() const { return state == State::Audio; }
    bool armed() const { return state == State::ArmVideo || state == State::ArmAudio; }
    bool recording() const { return video() || audio(); }
    bool owns(PlayLayer* layer) const { return recording() && active == layer; }
    bool tickingVideo() const {
        auto layer = activeRef.lock();
        return !transitionDepth && !layerWaiting &&
               captureTick(video(), layer.data() != nullptr, layer.data() && layer->m_isPaused);
    }
    void startTransition(PlayLayer* layer) {
        if (owns(layer)) {
            ++transitionDepth;
            readyFrame = false;
        }
    }
    void endTransition(PlayLayer* layer) {
        if (owns(layer) && transitionDepth) {
            --transitionDepth;
            checkLifecycle();
        }
    }
    void layerExit(PlayLayer* layer) {
        if (!owns(layer))
            return;
        layerWaiting = true;
        readyFrame = false;
        detachedSince = {};
        clearStatus();
        log::info("Showcase: active layer exited scene; waiting for return or confirmed departure");
    }
    // Pausing can detach the PlayLayer without actually quitting the level. Give it a chance to return.
    void checkLifecycle() {
        if (!recording())
            return;
        auto layer = activeRef.lock();
        auto now = Clock::now();
        bool alive = layer.data() != nullptr;
        bool current = alive && PlayLayer::get() == layer.data();
        bool running = alive && layer->isRunning();
        bool paused = alive && layer->m_isPaused;
        if (paused || transitionDepth || current && running)
            detachedSince = {};
        else if (detachedSince == Clock::time_point {})
            detachedSince = now;
        auto presence = layerPresence(
            alive, current, running, paused, transitionDepth != 0,
            detachedSince != Clock::time_point {} && now - detachedSince >= std::chrono::seconds(2)
        );
        if (presence == LayerPresence::Gone) {
            stop(false, "Level exited (confirmed)");
            return;
        }
        bool wasWaiting = layerWaiting;
        layerWaiting = presence == LayerPresence::Waiting;
        if (layerWaiting) {
            readyFrame = false;
            if (!wasWaiting)
                clearStatus();
        } else if (wasWaiting) {
            lastStatus = now;
            lastFrames = frames;
            log::info("Showcase: active layer returned; capture resumed");
        }
    }
    void quitLayer(PlayLayer* layer) {
        if (owns(layer) || (armed() && PlayLayer::get() == layer))
            stop(false, "Level quit");
    }
    bool suppressFocusPause(bool unfocused) const { return ignoreFocusPause(video(), continueUnfocused, unfocused); }
    // Advance the simulation by a fixed fraction of a video frame, independent of render speed.
    float dt(float orig) const { return tickingVideo() ? 1.f / float(c.fps * c.samples()) : orig; }
    void openOutputFolder() {
        try {
            auto dir = outputRoot();
            fs::create_directories(dir);
            if (!openFolder(dir))
                throw std::runtime_error("Could not open output folder");
        } catch (const std::exception& e) {
            FLAlertLayer::create("Showcase Studio", e.what(), "OK")->show();
        }
    }
    void requestStop() {
        if (!recording() && !armed())
            return;
        stop(false, "Stop capture keybind");
        geode::Notification::create("Capture stopped. Existing files retained.", geode::NotificationIcon::Info, 3.f)
            ->show();
    }
    bool skipPreview(GJBaseGameLayer* layer) const {
        return tickingVideo() && !shaderSafe && c.skipPreview && active == layer && !offscreenVisit;
    }
    bool nativeVisit(GJBaseGameLayer* layer) const {
        return tickingVideo() && shaderSafe && readyFrame && !nativeSeen && active == layer && !offscreenVisit;
    }
    bool hideNativeHud() const { return c.hideHud; }
    void captureNative(GLint source, const GLint* viewport, GLint sourceSamples) {
        nativeSeen = true;
        try {
            int next = sampleIndex + 1;
            bool last = next == c.samples();
            if (next > c.samples() - c.exposureSamples())
                target.nativeFrame(source, viewport, sourceSamples, encoder, last);
        } catch (const std::exception& e) {
            nativeError = e.what();
        }
    }
    void arm(bool a) {
        if (recording())
            stop(false);
        state = a ? State::ArmAudio : State::ArmVideo;
        log::info("Showcase: {} recording ready; restart the level", a ? "audio" : "video");
    }
    void begin(PlayLayer* layer) {
        if (recording()) {
            if (owns(layer))
                stop(false, "Level reset during capture");
            return;
        }
        if (!armed())
            return;
        auto a = state == State::ArmAudio;
        state = a ? State::Audio : State::Video;
        active = layer;
        activeRef = layer;
        transitionDepth = 0;
        layerWaiting = false;
        detachedSince = {};
        ending = readyFrame = false;
        frames = lastFrames = 0;
        sampleIndex = 0;
        nativeSeen = false;
        nativeError.clear();
        encoderStarted = false;
        if (!a)
            pass = {};
        started = lastStatus = Clock::now();
        lastDiskCheck = started - std::chrono::seconds(3);
        memoryBefore = memorySample();
        memoryPeak = memoryBefore;
        memoryAfter = {};
        gpuPeak = 0;
        try {
            c = settings();
            shaderSafe = Mod::get()->getSettingValue<bool>("shader-safe");
            continueUnfocused = Mod::get()->getSettingValue<bool>("continue-unfocused");
            int id = levelId(layer);
            if (!a) {
                pass = {};
                pass.dir = makeDir(layer);
                pass.name = nameFor(layer);
                pass.id = id;
                pass.fingerprint = fingerprint(layer);
                pass.tail = c.tail;
                pass.lossless = c.codec == Codec::FFV1;
                pass.video = pass.dir / (pass.lossless ? "video.mkv" : "video.mp4");
                checkDisk();
                if (Mod::get()->getSettingValue<bool>("encoder-preflight")) {
                    Process probe;
                    probe.start(exe(), encoderCheckArgs(c), pass.dir / "encoder-check.log", false);
                    if (!probe.finish(15000))
                        throw std::runtime_error(
                            "Encoder preflight failed: " + probe.diagnostic() + "; see encoder-check.log"
                        );
                }
                target.open(c, shaderSafe);
                log::info(
                    "Showcase: {} capture path, {}x{} output", shaderSafe ? "native shader-safe" : "offscreen", c.width,
                    c.height
                );
                encoder.start(exe(), videoArgs(c, pass.video.wstring()), pass.dir / "video.log", true);
                encoderStarted = true;
                sampleResources();
            } else {
                if (!pass.complete || pass.fingerprint != fingerprint(layer) || pass.id != id || pass.tail != c.tail) {
                    pass = {};
                    pass.dir = makeDir(layer);
                    pass.name = nameFor(layer);
                    pass.id = id;
                    pass.fingerprint = fingerprint(layer);
                    pass.tail = c.tail;
                }
                pass.audio = pass.dir / "audio.wav";
                for (int i = 1; fs::exists(pass.audio); ++i) {
                    if (i > 999)
                        throw std::runtime_error("Too many audio retries");
                    pass.audio = pass.dir / ("audio-" + std::to_string(i) + ".wav");
                }
                pass.audioComplete = false;
                AudioTap::instance().open(pass.audio, c.music, c.effects);
            }
            log::info("Showcase: capture started, level {}", id);
        } catch (const std::exception& e) {
            fail(e);
        }
    }
    // Start only after the game's reset, so the first frame belongs to the new attempt.
    void afterReset(PlayLayer* layer) {
        if (audio() && active == layer && c.hideAudio) {
            wasVisible = layer->isVisible();
            hidden = true;
            layer->setVisible(false);
        }
    }
    void complete(PlayLayer* layer) {
        if (recording() && active == layer && !ending) {
            ending = true;
            endFrame = frames + uint64_t(c.tail) * c.fps;
            endTime = Clock::now() + std::chrono::seconds(c.tail);
        }
    }
    void afterUpdate(bool videoTick) {
        if (video())
            readyFrame = videoTick && tickingVideo();
        if (audio() && !layerWaiting && !transitionDepth) {
            try {
                AudioTap::instance().drain();
                if (ending && Clock::now() >= endTime)
                    stop(true);
                else
                    report();
            } catch (const std::exception& e) {
                fail(e);
            }
        }
    }
    // Capture after drawing, not during update: game state and the rendered image must agree.
    void afterDraw() {
        checkLifecycle();
        if (!video() || !readyFrame)
            return;
        if (!tickingVideo()) {
            readyFrame = false;
            return;
        }
        readyFrame = false;
        if (!active || PlayLayer::get() != active)
            return;
        try {
            if (shaderSafe) {
                if (!nativeError.empty())
                    throw std::runtime_error(nativeError);
                if (!nativeSeen)
                    throw std::runtime_error("Native game-layer visit not observed");
                nativeSeen = false;
            }
            ++sampleIndex;
            bool last = sampleIndex == c.samples();
            if (!shaderSafe && sampleIndex > c.samples() - c.exposureSamples())
                target.frame(active, c.hideHud, encoder, last);
            if (last) {
                sampleIndex = 0;
                ++frames;
                if (ending && frames >= endFrame) {
                    stop(true);
                    return;
                }
            }
            report();
        } catch (const std::exception& e) {
            fail(e);
        }
    }
    // A matching level alone is not enough; the two passes must also agree on timing.
    std::string mergeLast(bool manual) {
        if (recording())
            return "Finish the current capture first.";
        try {
            if (!pass.complete || !pass.audioComplete || !fs::is_regular_file(pass.video) ||
                !fs::is_regular_file(pass.audio))
                return "No completed matching video and audio pair in this session.";
            if (!manual && !matching(pass.videoSec, pass.audioSec))
                return "Duration mismatch. Use Merge last to manually align the tracks.";
            double offset = manual ? double(Mod::get()->getSettingValue<int64_t>("audio-offset-ms")) / 1000. : 0.;
            auto ext = pass.lossless ? L".mkv" : L".mp4";
            auto name = pass.name;
            if (manual) {
                auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::system_clock::now().time_since_epoch()
                )
                                 .count();
                name += L"-manual-" + std::to_wstring(stamp);
            }
            auto out = pass.dir / (name + ext);
            Process mux;
            mux.start(
                exe(), mergeArgs(pass.video.wstring(), pass.audio.wstring(), out.wstring(), pass.lossless, offset),
                pass.dir / "merge.log", false
            );
            if (!mux.finish())
                return "FFmpeg merge failed. Source files retained; inspect merge.log.";
            log::info("Showcase: merged successfully");
            return {};
        } catch (const std::exception& e) {
            return e.what();
        }
    }
    void showHistory() {
        std::string info;
        auto* m = Mod::get();
        for (int i = 0; i < 5; ++i) {
            auto item = m->getSavedValue<std::string>("history-" + std::to_string(i), "");
            if (!item.empty())
                info += item + "\n";
        }
        if (info.empty())
            info = "No completed video captures yet.";
        FLAlertLayer::create("Recent captures", info.c_str(), "OK")->show();
    }
    void recordHistory() {
        auto* m = Mod::get();
        std::ostringstream line;
        line << std::fixed << std::setprecision(1);
        auto name = pass.name;
        std::string ascii;
        for (wchar_t ch : name)
            ascii += ch >= 32 && ch < 127 ? char(ch) : '?';
        auto elapsed = std::chrono::duration<double>(Clock::now() - started).count();
        line << ascii << " | " << c.width << "x" << c.height << " " << c.fps << "fps | "
             << double(frames) / std::max(.001, elapsed) << " render fps";
        auto item = line.str();
        for (int i = 4; i > 0; --i)
            m->setSavedValue<std::string>(
                "history-" + std::to_string(i), m->getSavedValue<std::string>("history-" + std::to_string(i - 1), "")
            );
        m->setSavedValue<std::string>("history-0", item);
        auto result = m->saveData();
        if (result.isErr())
            log::warn("Showcase: history save failed");
        log::info("Showcase: benchmark {}", item);
    }
    void stop(bool completed, std::string reason = "", bool notify = false) {
        auto old = state;
        auto layer = activeRef.lock();
        state = State::Idle;
        readyFrame = false;
        transitionDepth = 0;
        layerWaiting = false;
        detachedSince = {};
        clearStatus();
        if (hidden && layer.data())
            layer->setVisible(wasVisible);
        hidden = false;
        active = nullptr;
        activeRef.swap(nullptr);
        if (old == State::Video) {
            if (reason.empty())
                reason = completed ? "Level completed" : "Capture cancelled";
            bool ok = false;
            auto captured = frames;
            sampleResources();
            try {
                if (encoderStarted && !encoder.failed())
                    target.flush(encoder);
                else
                    frames -= std::min<uint64_t>(frames, target.pendingFrames());
            } catch (const std::exception& e) {
                reason += "; flushing frames: " + std::string(e.what());
                completed = false;
                notify = true;
                log::error("Showcase: flushing frames: {}", e.what());
            }
            target.close();
            try {
                if (encoderStarted) {
                    ok = encoder.finish();
                    if (!ok) {
                        reason += "; " + encoder.diagnostic();
                        notify = true;
                    }
                } else
                    encoder.abort();
            } catch (const std::exception& e) {
                reason += "; " + std::string(e.what());
                encoder.abort();
                notify = true;
            }
            auto sent = encoderStarted ? encoder.framesWritten() : 0;
            pass.complete = ok && completed && frames > 0 && sent == frames;
            pass.videoSec = double(sent) / c.fps;
            if (completed && !pass.complete) {
                reason += "; capture was incomplete";
                notify = true;
            }
            log::info(
                "Showcase: {} frames captured, {} sent, {} seconds, complete={}, reason={}", captured, sent,
                pass.videoSec, pass.complete, reason
            );
            memoryAfter = memorySample();
            captureReport(reason, pass.complete, sent);
            if (notify) {
                geode::Notification::create(
                    "Capture failed. See capture-report.txt", geode::NotificationIcon::Error, 6.f
                )
                    ->show();
            } else if (pass.complete) {
                geode::Notification::create("Video saved successfully", geode::NotificationIcon::Success, 3.f)->show();
            }
            if (pass.complete) {
                try {
                    recordHistory();
                } catch (const std::exception& e) {
                    log::warn("Showcase: history: {}", e.what());
                }
                if (Mod::get()->getSettingValue<bool>("auto-arm-audio")) {
                    state = State::ArmAudio;
                    log::info("Showcase: audio recording ready; restart the same macro at normal speed");
                }
            }
        }
        if (old == State::Audio) {
            try {
                double sec = AudioTap::instance().close();
                pass.audioSec = sec;
                pass.audioComplete = completed && sec > 0;
                log::info("Showcase: audio {} seconds, complete={}", sec, completed);
                if (completed && pass.complete && c.autoMerge) {
                    auto error = mergeLast(false);
                    if (!error.empty())
                        log::warn("Showcase: {}", error);
                }
            } catch (const std::exception& e) {
                pass.audioComplete = false;
                log::error("Showcase: audio/merge: {}", e.what());
            }
        }
    }
};
}  // namespace ss
