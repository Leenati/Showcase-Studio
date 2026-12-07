#include "Core.hpp"
#include <iostream>
int main(int argc, char** argv) {
    using namespace ss;
    if (argc != 2)
        return 2;
    Args a;
    std::string mode = argv[1];
    if (mode == "merge")
        a = mergeArgs(L"video.mp4", L"test.wav", L"showcase.mp4", false);
    else if (mode == "merge-lossless")
        a = mergeArgs(L"video.mkv", L"test.wav", L"showcase.mkv", true);
    else {
        auto c = preset(mode == "4k" ? 2 : 0);
        c.codec = mode == "lossless" ? Codec::FFV1 : Codec::X264;
        c.quality = 23;
        a = videoArgs(c, mode == "lossless" ? L"video.mkv" : L"video.mp4");
    }
    for (auto& x : a)
        std::cout << std::string(x.begin(), x.end()) << '\n';
}
