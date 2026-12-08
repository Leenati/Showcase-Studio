#pragma once
#include "../StudioCommon.hpp"
#include "../Wav.hpp"

namespace ss {
// Single producer (FMOD mixer) / single consumer (game thread), bounded nonblocking buffer.
class AudioTap {
    static constexpr size_t CAP = 1u << 20;
    std::vector<float> ring = std::vector<float>(CAP);
    std::atomic<uint64_t> head = 0, tail = 0;
    std::atomic<bool> enabled = false, bad = false;
    FMOD::ChannelGroup* master = nullptr;
    FMOD::DSP* dsp = nullptr;
    FMODAudioEngine* engine = nullptr;
    float music = 1, sfx = 1;
    bool volumeSet = false, wavOpen = false;
    Wav wav;
    static FMOD_RESULT F_CALLBACK
    capture(FMOD_DSP_STATE*, float* in, float* out, unsigned int length, int channels, int* outchannels) {
        // This DSP is a tap, not an effect: the player should hear the original mixer output.
        if (outchannels && out && in) {
            *outchannels = channels;
            if (in != out)
                std::memcpy(out, in, size_t(length) * channels * sizeof(float));
        }
        auto& a = instance();
        if (!a.enabled.load(std::memory_order_acquire))
            return FMOD_OK;
        if (channels != 2 || !in) {
            a.bad = true;
            return FMOD_OK;
        }
        size_t n = size_t(length) * 2;
        auto h = a.head.load(std::memory_order_relaxed), t = a.tail.load(std::memory_order_acquire);
        if (n > CAP - (h - t)) {
            a.bad = true;
            return FMOD_OK;
        }
        // Publish the new write position only after copying the PCM; the game thread may be draining it.
        size_t first = std::min(n, CAP - size_t(h % CAP));
        std::memcpy(a.ring.data() + h % CAP, in, first * sizeof(float));
        if (first < n)
            std::memcpy(a.ring.data(), in + first, (n - first) * sizeof(float));
        a.head.store(h + n, std::memory_order_release);
        return FMOD_OK;
    }

public:
    static AudioTap& instance() {
        static auto* a = new AudioTap;
        return *a;
    }
    void open(const fs::path& file, int musicPercent, int effectsPercent) {
        engine = FMODAudioEngine::sharedEngine();
        if (!engine || !engine->m_system)
            throw std::runtime_error("FMOD unavailable");
        auto* sys = engine->m_system;
        int hz = 0, channels = 0;
        FMOD_SPEAKERMODE mode = FMOD_SPEAKERMODE_DEFAULT;
        if (sys->getSoftwareFormat(&hz, &mode, &channels) != FMOD_OK || hz <= 0 || mode != FMOD_SPEAKERMODE_STEREO)
            throw std::runtime_error("FMOD mixer must use stereo output");
        if (sys->getMasterChannelGroup(&master) != FMOD_OK || !master)
            throw std::runtime_error("FMOD master unavailable");
        wav.open(file, hz);
        wavOpen = true;
        head = 0;
        tail = 0;
        bad = false;
        FMOD_DSP_DESCRIPTION desc {};
        desc.pluginsdkversion = FMOD_PLUGIN_SDK_VERSION;
        std::strcpy(desc.name, "Showcase PCM tap");
        desc.version = 1;
        desc.numinputbuffers = 1;
        desc.numoutputbuffers = 1;
        desc.read = &capture;
        if (sys->createDSP(&desc, &dsp) != FMOD_OK || !dsp)
            throw std::runtime_error("FMOD createDSP failed");
        if (master->addDSP(FMOD_CHANNELCONTROL_DSP_TAIL, dsp) != FMOD_OK)
            throw std::runtime_error("FMOD addDSP failed");
        music = engine->getBackgroundMusicVolume();
        sfx = engine->getEffectsVolume();
        volumeSet = true;
        engine->setBackgroundMusicVolume(float(musicPercent) / 100.f);
        engine->setEffectsVolume(float(effectsPercent) / 100.f);
        enabled = true;
    }
    // Disk writes happen here on the game thread, never inside FMOD's real-time callback.
    void drain() {
        if (bad)
            throw std::runtime_error("Audio overflow or unsupported channel layout");
        auto t = tail.load(std::memory_order_relaxed), h = head.load(std::memory_order_acquire);
        auto n = size_t(h - t);
        size_t first = std::min(n, CAP - size_t(t % CAP));
        if (first)
            wav.write(ring.data() + t % CAP, first);
        if (n > first)
            wav.write(ring.data(), n - first);
        tail.store(h, std::memory_order_release);
    }
    double close() {
        enabled = false;
        if (dsp) {
            if (master)
                master->removeDSP(dsp);
            dsp->release();
            dsp = nullptr;
        }
        master = nullptr;
        if (volumeSet && engine) {
            engine->setBackgroundMusicVolume(music);
            engine->setEffectsVolume(sfx);
        }
        volumeSet = false;
        engine = nullptr;
        if (!wavOpen)
            return 0;
        wavOpen = false;
        try {
            drain();
        } catch (...) {
            // Preserve the original capture error even if finalizing the partial WAV also fails.
            try {
                wav.close();
            } catch (...) {
            }
            throw;
        }
        wav.close();
        return wav.seconds();
    }
};
}  // namespace ss
