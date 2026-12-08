#pragma once
#include <fstream>
#include <filesystem>
#include <cstdint>
#include <stdexcept>
namespace ss {
// IEEE float stereo WAV. The mixer is copied unchanged; no clipping or device loopback.
class Wav {
    std::ofstream f;
    uint32_t size = 0;
    int rate = 0;
    void tag(const char* x) { f.write(x, 4); }
    void u16(uint16_t x) {
        char b[2] = {char(x), char(x >> 8)};
        f.write(b, 2);
    }
    void u32(uint32_t x) {
        char b[4] = {char(x), char(x >> 8), char(x >> 16), char(x >> 24)};
        f.write(b, 4);
    }

public:
    void open(const std::filesystem::path& p, int hz) {
        if (f.is_open())
            throw std::runtime_error("WAV already open");
        rate = hz;
        size = 0;
        f.open(p, std::ios::binary | std::ios::trunc);
        if (!f)
            throw std::runtime_error("Cannot open WAV");
        tag("RIFF");
        u32(0);
        tag("WAVE");
        tag("fmt ");
        u32(16);
        u16(3);
        u16(2);
        u32(hz);
        u32(hz * 8);
        u16(8);
        u16(32);
        tag("data");
        u32(0);
        f.flush();
        if (!f) {
            f.close();
            throw std::runtime_error("Cannot write WAV header");
        }
    }
    void write(const float* x, size_t n) {
        if (n > (0xffffff00u - size) / 4)
            throw std::runtime_error("WAV size limit");
        f.write(reinterpret_cast<const char*>(x), n * 4);
        if (!f)
            throw std::runtime_error("WAV write error");
        size += uint32_t(n * 4);
    }
    void close() {
        if (!f.is_open())
            return;
        f.seekp(4);
        u32(36 + size);
        f.seekp(40);
        u32(size);
        f.close();
        if (!f)
            throw std::runtime_error("Cannot finalize WAV file");
    }
    double seconds() const { return rate ? double(size) / 8 / rate : 0; }
    ~Wav() {
        // Explicit close reports errors; destruction must not throw during cleanup.
        try {
            close();
        } catch (...) {
        }
    }
};
}  // namespace ss
