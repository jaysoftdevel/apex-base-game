#include "app/run.hpp"

#ifdef _WIN32
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#endif

#ifdef _WIN32
extern "C" {
__declspec(dllexport) std::uint32_t NvOptimusEnablement=1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance=1;
}
#endif

#ifdef _WIN32
int wmain(int argc,wchar_t** argv) {
    std::vector<std::string> utf8;
    utf8.reserve(static_cast<std::size_t>(argc));
    for (int i=0;i<argc;++i) {
        const auto bytes=std::filesystem::path(argv[i]).u8string();
        utf8.emplace_back(reinterpret_cast<const char*>(bytes.data()),bytes.size());
    }
    std::vector<char*> arguments;
    arguments.reserve(utf8.size()+1);
    for (auto& value:utf8)
        arguments.push_back(value.data());
    arguments.push_back(nullptr);
    return relay::app::runApexRelay(argc,arguments.data());
}
#else
int main(int argc,char** argv) {
    return relay::app::runApexRelay(argc,argv);
}
#endif
