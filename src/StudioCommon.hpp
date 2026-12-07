#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/cocos.hpp>
#if SHOWCASE_GEODE6
#include <asp/fs/std.hpp>
#endif
#include <fstream>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/fmod/fmod.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/UILayer.hpp>
#include <utility>
#include <Windows.h>
#include <psapi.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <filesystem>
#include <functional>
#include <string_view>
#include <vector>
#include "Core.hpp"

using namespace geode::prelude;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace ss {
// Keep the recorder's Windows filesystem implementation shared between SDKs.
inline fs::path saveDir() {
#if SHOWCASE_GEODE6
    auto path = Mod::get()->getSaveDir().toStdPath();
    if (path.isErr())
        throw std::runtime_error("Cannot convert Geode save directory to a Windows path");
    return std::move(path).unwrap();
#else
    return Mod::get()->getSaveDir();
#endif
}
inline bool openFolder(const fs::path& path) {
#if SHOWCASE_GEODE6
    return geode::utils::file::openFolder(asp::fs::Path::fromStdPath(path));
#else
    return geode::utils::file::openFolder(path);
#endif
}
inline void unfocus(geode::TextInput* input) {
#if SHOWCASE_GEODE6
    input->unfocus();
#else
    input->defocus();
#endif
}
struct MemorySample {
    uint64_t working = 0, privateBytes = 0;
    bool valid = false;
};
inline MemorySample memorySample() {
    PROCESS_MEMORY_COUNTERS_EX counters {};
    counters.cb = sizeof(counters);
    if (!K32GetProcessMemoryInfo(
            GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)
        ))
        return {};
    return {uint64_t(counters.WorkingSetSize), uint64_t(counters.PrivateUsage), true};
}
inline Config settings() {
    auto* m = Mod::get();
    int p = int(m->getSettingValue<int64_t>("preset"));
    auto c = preset(p);
    if (p == 3) {
        c.width = int(m->getSettingValue<int64_t>("width"));
        c.height = int(m->getSettingValue<int64_t>("height"));
        c.fps = int(m->getSettingValue<int64_t>("fps"));
        c.codec = Codec(m->getSettingValue<int64_t>("encoder"));
        c.quality = int(m->getSettingValue<int64_t>("quality"));
    }
    c.tail = int(m->getSettingValue<int64_t>("tail"));
    c.hideHud = m->getSettingValue<bool>("hide-hud");
    c.hideAudio = m->getSettingValue<bool>("hide-audio-graphics");
    c.autoMerge = m->getSettingValue<bool>("auto-merge");
    c.pbo = m->getSettingValue<bool>("pbo");
    c.progress = m->getSettingValue<bool>("show-progress");
    c.supersample = int(m->getSettingValue<int64_t>("supersample"));
    c.nvencPreset = int(m->getSettingValue<int64_t>("nvenc-preset"));
    c.bitrate = int(m->getSettingValue<int64_t>("bitrate-mbps"));
    c.motionSamples = 1 << std::clamp(int(m->getSettingValue<int64_t>("motion-samples")), 0, 4);
    c.shutter = int(m->getSettingValue<int64_t>("motion-shutter"));
    c.music = int(m->getSettingValue<int64_t>("music-volume"));
    c.effects = int(m->getSettingValue<int64_t>("effects-volume"));
    c.skipPreview = m->getSettingValue<bool>("skip-preview");
    c.validate();
    return c;
}
// Shared with the visit/render-texture hooks to distinguish the extra offscreen draw from normal gameplay.
inline bool offscreenVisit = false;
inline GLuint outerCaptureFbo = 0;
inline int outerCaptureW = 0, outerCaptureH = 0;
inline std::wstring exe() {
    return fs::u8path(Mod::get()->getSettingValue<std::string>("ffmpeg")).wstring();
}
}  // namespace ss
