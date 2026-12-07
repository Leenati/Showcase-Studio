#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <sstream>
#include <vector>
namespace ss {
using Args = std::vector<std::wstring>;
enum class Codec { Hevc, H264, X264, FFV1, Hevc10 };
struct Config {
    int width = 3840, height = 2160, fps = 120, quality = 15, tail = 5;
    Codec codec = Codec::Hevc;
    bool hideHud = false, hideAudio = true, autoMerge = true, pbo = false, progress = true;
    int supersample = 0, nvencPreset = 6, bitrate = 0, motionSamples = 1, shutter = 100, music = 100,
        effects = 100;
    bool skipPreview = false;
    int samples() const {
        return shutter == 0 ? 1 : motionSamples;
    }
    int exposureSamples() const {
        return std::max(1, (samples() * shutter + 99) / 100);
    }
    int renderWidth() const {
        return (width * (supersample + 2) / 2 + 1) & ~1;
    }
    int renderHeight() const {
        return (height * (supersample + 2) / 2 + 1) & ~1;
    }
    void validate() const {
        if (width < 640 || width > 7680 || height < 360 || height > 4320 || width % 2 || height % 2 ||
            fps < 30 || fps > 240 || quality < 0 || quality > 35 || tail < 0 || tail > 10 || int(codec) < 0 ||
            int(codec) > 4 || supersample < 0 || supersample > 2 || nvencPreset < 1 || nvencPreset > 7 ||
            bitrate < 0 || bitrate > 500 ||
            (motionSamples != 1 && motionSamples != 2 && motionSamples != 4 && motionSamples != 8 &&
             motionSamples != 16) ||
            shutter < 0 || shutter > 100 || music < 0 || music > 100 || effects < 0 || effects > 100)
            throw std::runtime_error("Invalid render settings (dimensions must be even)");
    }
    size_t bytes() const {
        return size_t(width) * height * 4;
    }
};
inline Config preset(int p) {
    Config c;
    if (p == 0) {
        c.width = 1920;
        c.height = 1080;
        c.fps = 60;
        c.codec = Codec::H264;
        c.quality = 21;
    }
    if (p == 1) {
        c.fps = 60;
        c.codec = Codec::H264;
        c.quality = 17;
    }
    return c;
}
// Portable format for a user preset. Paths and keybindings remain global settings.
inline std::string serializePreset(const Config& c) {
    c.validate();
    std::ostringstream out;
    out << 2 << ' ' << c.width << ' ' << c.height << ' ' << c.fps << ' ' << c.quality << ' ' << c.tail << ' '
        << int(c.codec) << ' ' << int(c.hideHud) << ' ' << int(c.hideAudio) << ' ' << int(c.autoMerge) << ' '
        << int(c.pbo) << ' ' << int(c.progress) << ' ' << c.supersample << ' ' << c.nvencPreset << ' '
        << c.bitrate << ' ' << c.motionSamples << ' ' << c.shutter << ' ' << c.music << ' ' << c.effects
        << ' ' << int(c.skipPreview);
    return out.str();
}
inline Config deserializePreset(const std::string& value) {
    std::istringstream in(value);
    Config c;
    int version = 0, codec = 0, hud = 0, audio = 0, merge = 0, pbo = 0, progress = 0;
    if (!(in >> version >> c.width >> c.height >> c.fps >> c.quality >> c.tail >> codec >> hud >> audio >>
          merge >> pbo >> progress >> c.supersample >> c.nvencPreset) ||
        (version != 1 && version != 2))
        throw std::runtime_error("Invalid preset");
    if (version == 2) {
        int skip = 0;
        if (!(in >> c.bitrate >> c.motionSamples >> c.shutter >> c.music >> c.effects >> skip) || skip < 0 ||
            skip > 1)
            throw std::runtime_error("Invalid preset");
        c.skipPreview = skip != 0;
    }
    std::string extra;
    if (in >> extra)
        throw std::runtime_error("Invalid preset");
    for (int flag : {hud, audio, merge, pbo, progress})
        if (flag < 0 || flag > 1)
            throw std::runtime_error("Invalid preset flag");
    c.codec = Codec(codec);
    c.hideHud = hud;
    c.hideAudio = audio;
    c.autoMerge = merge;
    c.pbo = pbo;
    c.progress = progress;
    c.validate();
    return c;
}
inline std::wstring safeLevelName(std::wstring name) {
    for (auto& c : name)
        if (c < 32 || std::wstring(L"<>:\"/\\|?*").find(c) != std::wstring::npos)
            c = L'_';
    if (name.size() > 64) {
        name.resize(64);
        if (name.back() >= 0xD800 && name.back() <= 0xDBFF)
            name.pop_back();
    }
    while (!name.empty() && (name.back() == L'.' || name.back() == L' '))
        name.pop_back();
    if (name.empty())
        name = L"untitled";
    // Prefix prevents reserved device filenames on Windows.
    return L"level-" + name;
}
// Temporal accumulation in RGBA8 sample space; 16 samples fit in uint16_t.
class TemporalAccumulator {
    std::vector<uint16_t> sum;
    int count = 0;

public:
    void clear() {
        sum.clear();
        count = 0;
    }
    void add(const std::vector<unsigned char>& frame) {
        if (count >= 16)
            throw std::runtime_error("Too many temporal samples");
        if (count == 0) {
            sum.resize(frame.size());
            for (size_t i = 0; i < frame.size(); ++i)
                sum[i] = frame[i];
        } else {
            if (sum.size() != frame.size())
                throw std::runtime_error("Temporal sample size changed");
            for (size_t i = 0; i < frame.size(); ++i)
                sum[i] += frame[i];
        }
        ++count;
    }
    void finish(std::vector<unsigned char>& frame) {
        if (count == 0 || sum.size() != frame.size())
            throw std::runtime_error("Invalid temporal accumulation");
        for (size_t i = 0; i < frame.size(); ++i)
            frame[i] = static_cast<unsigned char>((sum[i] + count / 2) / count);
        count = 0;
    }
};
inline Args videoArgs(Config c, std::wstring out) {
    c.validate();
    Args a = {L"-hide_banner",
              L"-loglevel",
              L"info",
              L"-nostats",
              L"-nostdin",
              L"-n",
              L"-f",
              L"rawvideo",
              L"-pixel_format",
              L"rgba",
              L"-video_size",
              std::to_wstring(c.width) + L"x" + std::to_wstring(c.height),
              L"-framerate",
              std::to_wstring(c.fps),
              L"-i",
              L"pipe:0",
              L"-an"};
    if (c.codec == Codec::FFV1)
        a.insert(a.end(), {L"-vf", L"vflip,format=bgr0", L"-c:v", L"ffv1", L"-level", L"3"});
    else {
        a.insert(a.end(), {L"-vf",
                           c.codec == Codec::Hevc10
                               ? L"vflip,scale=out_color_matrix=bt709:out_range=tv,format=p010le"
                               : L"vflip,scale=out_color_matrix=bt709:out_range=tv,format=yuv420p",
                           L"-colorspace", L"bt709", L"-color_primaries", L"bt709", L"-color_trc", L"bt709",
                           L"-color_range", L"tv"});
        if (c.codec == Codec::X264) {
            a.insert(a.end(), {L"-c:v", L"libx264", L"-preset", L"fast"});
            if (c.bitrate == 0)
                a.insert(a.end(), {L"-crf", std::to_wstring(c.quality)});
        } else {
            a.insert(a.end(),
                     {L"-c:v",
                      (c.codec == Codec::Hevc || c.codec == Codec::Hevc10) ? L"hevc_nvenc" : L"h264_nvenc",
                      L"-preset", L"p" + std::to_wstring(c.nvencPreset), L"-tune", L"hq", L"-rc", L"vbr"});
            if (c.bitrate == 0)
                a.insert(a.end(), {L"-cq", std::to_wstring(c.quality), L"-b:v", L"0"});
        }
        if (c.bitrate > 0)
            a.insert(a.end(), {L"-b:v", std::to_wstring(c.bitrate) + L"M"});
    }
    if (c.codec == Codec::Hevc10)
        a.insert(a.end(), {L"-profile:v", L"main10"});
    a.push_back(std::move(out));
    return a;
}
// Exercise the real selected encoder, pixel format and output dimensions on one synthetic frame.
inline Args encoderCheckArgs(Config c) {
    auto video = videoArgs(c, L"unused");
    auto input = std::find(video.begin(), video.end(), L"pipe:0");
    if (input == video.end())
        throw std::runtime_error("Missing video input");
    Args args = {L"-hide_banner",
                 L"-loglevel",
                 L"info",
                 L"-nostats",
                 L"-nostdin",
                 L"-f",
                 L"lavfi",
                 L"-i",
                 L"color=c=black:s=" + std::to_wstring(c.width) + L"x" + std::to_wstring(c.height) + L":r=" +
                     std::to_wstring(c.fps)};
    args.insert(args.end(), input + 1, video.end() - 1);
    args.insert(args.end(), {L"-frames:v", L"1", L"-f", L"null", L"-"});
    return args;
}
// A paused video session keeps its encoder and sample index, but captures no frames.
inline bool captureTick(bool video, bool hasLayer, bool paused) {
    return video && hasLayer && !paused;
}
inline bool ignoreFocusPause(bool video, bool enabled, bool unfocused) {
    return video && enabled && unfocused;
}
// onExit is a scene-lifecycle event, not necessarily a level quit.
// A detached layer may return after pause/resume or a scene transition.
enum class LayerPresence { Running, Waiting, Gone };
inline LayerPresence layerPresence(bool alive, bool current, bool running, bool paused, bool transitioning,
                                   bool graceExpired) {
    if (!alive)
        return LayerPresence::Gone;
    if (transitioning)
        return LayerPresence::Waiting;
    if (current && running)
        return LayerPresence::Running;
    if (paused || !graceExpired)
        return LayerPresence::Waiting;
    return LayerPresence::Gone;
}
inline Args mergeArgs(std::wstring v, std::wstring a, std::wstring o, bool lossless, double offset = 0) {
    Args r = {L"-hide_banner", L"-loglevel", L"warning", L"-nostdin", L"-n", L"-i", std::move(v)};
    std::wstring filter = L"apad";
    if (offset > 0)
        filter = L"adelay=" + std::to_wstring(std::llround(offset * 1000.)) + L":all=1,apad";
    else if (offset < 0)
        filter = L"atrim=start=" + std::to_wstring(-offset) + L",asetpts=PTS-STARTPTS,apad";
    r.insert(r.end(), {L"-i", std::move(a), L"-map", L"0:v:0", L"-map", L"1:a:0", L"-c:v", L"copy", L"-af",
                       filter, L"-shortest", L"-c:a", lossless ? L"flac" : L"aac"});
    if (!lossless)
        r.insert(r.end(), {L"-b:a", L"320k", L"-movflags", L"+faststart"});
    r.push_back(std::move(o));
    return r;
}
// Conservative check: reject instead of stretching a mismatched audio pass.
inline bool matching(double video, double audio) {
    return video > 0 && audio > 0 && std::abs(video - audio) <= 0.25;
}
// MS CRT-compatible quoting; CreateProcess is called directly, never cmd.exe.
inline std::wstring quote(const std::wstring& s) {
    std::wstring r = L"\"";
    size_t n = 0;
    for (wchar_t c : s) {
        if (c == L'\\') {
            ++n;
            continue;
        }
        if (c == L'\"') {
            r.append(n * 2 + 1, L'\\');
            r += c;
        } else {
            r.append(n, L'\\');
            r += c;
        }
        n = 0;
    }
    r.append(n * 2, L'\\');
    r += L'\"';
    return r;
}
} // namespace ss
