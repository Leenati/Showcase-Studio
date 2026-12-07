#include "Core.hpp"
#include "Wav.hpp"
#include <iostream>
#include <fstream>
#include <array>
void check(bool v, const char* s) {
    if (!v)
        throw std::runtime_error(s);
}
int main() {
    using namespace ss;
    auto c = preset(2);
    check(c.width == 3840 && c.height == 2160 && c.fps == 120, "preset");
    check(c.bytes() == 33177600, "frame bytes");
    auto a = videoArgs(c, L"a b.mp4");
    check(std::find(a.begin(), a.end(), L"hevc_nvenc") != a.end(), "nvenc");
    check(a.back() == L"a b.mp4", "literal path");
    auto b = mergeArgs(L"v.mp4", L"a.wav", L"o.mp4", false);
    check(std::find(b.begin(), b.end(), L"copy") != b.end(), "stream copy");
    check(matching(15, 15.2) && !matching(15, 15.3), "sync guard");
    check(quote(L"a b") == L"\"a b\"", "quotes");
    check(quote(L"C:\\a\\") == L"\"C:\\a\\\\\"", "trailing slash");
    bool invalid = false;
    c.width = 641;
    try {
        c.validate();
    } catch (...) {
        invalid = true;
    }
    check(invalid, "reject odd widths");
    c = preset(2);
    c.pbo = true;
    c.progress = false;
    c.supersample = 1;
    c.nvencPreset = 4;
    c.codec = Codec::Hevc10;
    check(c.renderWidth() == 5760 && c.renderHeight() == 3240, "SSAA 1.5x");
    auto restored = deserializePreset(serializePreset(c));
    check(
        restored.width == 3840 && restored.pbo && !restored.progress && restored.supersample == 1 &&
            restored.nvencPreset == 4 && restored.codec == Codec::Hevc10,
        "preset roundtrip"
    );
    a = videoArgs(restored, L"10bit.mp4");
    check(
        std::find(a.begin(), a.end(), L"main10") != a.end() && std::find(a.begin(), a.end(), L"p4") != a.end(),
        "10bit and NVENC preset"
    );
    check(std::find(a.begin(), a.end(), L"3840x2160") != a.end(), "SSAA output size");
    c.width = 642;
    c.height = 362;
    check(c.renderWidth() == 964 && c.renderHeight() == 544, "round even");
    bool malformed = false;
    try {
        deserializePreset("1 0");
    } catch (...) {
        malformed = true;
    }
    check(malformed, "malformed preset");
    check(safeLevelName(L"CON") == L"level-CON" && safeLevelName(L"a/b: .") == L"level-a_b_", "safe output name");
    c = preset(2);
    c.motionSamples = 8;
    c.shutter = 50;
    c.music = 85;
    c.effects = 30;
    c.bitrate = 100;
    c.skipPreview = true;
    check(c.samples() == 8 && c.exposureSamples() == 4, "motion exposure");
    auto v4 = deserializePreset(serializePreset(c));
    check(
        v4.motionSamples == 8 && v4.shutter == 50 && v4.music == 85 && v4.effects == 30 && v4.bitrate == 100 &&
            v4.skipPreview,
        "v4 preset"
    );
    auto legacy = deserializePreset("1 3840 2160 120 15 5 0 0 1 1 0 1 0 6");
    check(legacy.motionSamples == 1 && legacy.music == 100 && legacy.bitrate == 0, "legacy preset compatibility");
    a = videoArgs(c, L"test.mp4");
    check(
        std::find(a.begin(), a.end(), L"100M") != a.end() && std::find(a.begin(), a.end(), L"-cq") == a.end(),
        "bitrate mode"
    );
    TemporalAccumulator acc;
    std::vector<unsigned char> t = {0, 10, 200, 255}, u = {100, 20, 100, 255};
    acc.add(t);
    acc.add(u);
    acc.finish(u);
    check(u == std::vector<unsigned char>({50, 15, 150, 255}), "temporal mean");
    c.shutter = 0;
    check(c.samples() == 1, "zero shutter");
    Wav w;
    w.open("test.wav", 48000);
    std::vector<float> s(96000, 0.125f);
    w.write(s.data(), s.size());
    w.close();
    check(w.seconds() == 1.0, "wav duration");
    check(std::filesystem::file_size("test.wav") == 384044, "wav size");
    std::ifstream f("test.wav", std::ios::binary);
    char hdr[44];
    f.read(hdr, 44);
    check(std::string(hdr, 4) == "RIFF" && std::string(hdr + 8, 4) == "WAVE" && hdr[20] == 3, "wav header");
    for (int i = 0; i < 5; ++i) {
        auto config = preset(0);
        config.codec = Codec(i);
        auto probe = encoderCheckArgs(config);
        auto normal = videoArgs(config, L"test.mkv");
        auto codec = std::find(normal.begin(), normal.end(), L"-c:v");
        check(
            codec != normal.end() && std::find(probe.begin(), probe.end(), *(codec + 1)) != probe.end(),
            "probe uses selected codec"
        );
        check(
            probe.back() == L"-" &&
                std::find(probe.begin(), probe.end(), L"color=c=black:s=1920x1080:r=60") != probe.end(),
            "probe dimensions and null output"
        );
        check(std::find(probe.begin(), probe.end(), L"-frames:v") != probe.end(), "single frame probe");
    }
    check(
        captureTick(true, true, false) && !captureTick(true, true, true) && !captureTick(false, true, false) &&
            !captureTick(true, false, false),
        "paused video tick policy"
    );
    check(
        ignoreFocusPause(true, true, true) && !ignoreFocusPause(true, false, true) &&
            !ignoreFocusPause(false, true, true) && !ignoreFocusPause(true, true, false),
        "focus pause policy"
    );
    using P = LayerPresence;
    check(layerPresence(true, true, true, false, false, false) == P::Running, "active layer");
    check(layerPresence(true, true, true, true, true, false) == P::Waiting, "pause transition");
    check(layerPresence(true, false, false, true, false, true) == P::Waiting, "paused detached layer never expires");
    check(layerPresence(true, false, false, false, false, false) == P::Waiting, "resume grace period");
    check(layerPresence(true, true, true, false, false, true) == P::Running, "same layer returns after pause");
    check(layerPresence(true, false, false, false, false, true) == P::Gone, "confirmed scene departure");
    check(layerPresence(false, false, false, true, true, false) == P::Gone, "destroyed layer cannot resume");
    std::cout << "All core checks passed\n";
}
