#include "../Core/EncoderProcess.h"
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#if defined(_WIN32)
 #include <windows.h>
#endif

int main(int argc, char** argv)
{
    if (argc == 3 && std::string(argv[1]) == "--child")
    {
       #if defined(_WIN32)
        // If the launcher leaked the parent's unrelated event, signal it.
        SetEvent(reinterpret_cast<HANDLE>((std::uintptr_t)std::stoull(argv[2])));
       #endif
        std::cout << "encoder listing";
        std::cerr << "diagnostic";
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--wait")
    {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        return 0;
    }

    namespace fs = std::filesystem;
    const auto directory = fs::temp_directory_path() /
        ("encoder process " + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(directory)) return 1;
    struct Cleanup
    {
        fs::path directory;
        ~Cleanup() { std::error_code error; fs::remove_all(directory, error); }
    } cleanup { directory };

    std::uintptr_t unrelated = 0;
   #if defined(_WIN32)
    SECURITY_ATTRIBUTES inherit { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    const auto event = CreateEventW(&inherit, TRUE, FALSE, nullptr);
    if (event == nullptr) return 2;
    unrelated = reinterpret_cast<std::uintptr_t>(event);
   #endif
    const auto utf8 = [](const fs::path& path)
    {
        const auto bytes = path.u8string();
        return std::string(bytes.begin(), bytes.end());
    };
    const auto self = utf8(fs::absolute(argv[0]));
    const std::vector<std::string> args { self, "--child", std::to_string(unrelated) };
    std::atomic<bool> cancel { false };
    EncoderProcess process;
    for (const auto capture : { EncoderProcess::Capture::output, EncoderProcess::Capture::errors })
    {
        const bool output = capture == EncoderProcess::Capture::output;
        const auto file = directory / (output ? "listing.txt" : "errors.txt");
        if (!process.start(args, utf8(file), capture) || process.finish(cancel) != 0) return 3;
        std::ifstream stream(file);
        std::string line;
        if (!std::getline(stream, line) || line != (output ? "encoder listing" : "diagnostic")) return 4;
    }
    if (!process.start(args, {}) || process.finish(cancel) != 0) return 5;
   #if defined(_WIN32)
    const auto status = WaitForSingleObject(event, 0);
    CloseHandle(event);
    if (status != WAIT_TIMEOUT) return 6;
   #endif
    if (!process.start({ self, "--wait" }, {}) || process.finish(cancel, [&] { cancel.store(true); }) != -1) return 7;
    std::cout << "Encoder output, diagnostics, silent launch and cancellation passed\n";
}
