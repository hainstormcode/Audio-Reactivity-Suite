#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <functional>
#include <string>
#include <vector>

// A program that is fed data on its standard input: the bundled `ffmpeg`,
// which takes the export's raw video frames and writes the video file.
// (juce::ChildProcess cannot write to its child.) FFmpeg stays a separate
// program this way: nothing of it is linked into the plug-ins or the apps.
class EncoderProcess
{
public:
    EncoderProcess();
    ~EncoderProcess(); // Stops the program if it is still running.

    // Starts arguments[0] with the rest as its arguments (UTF-8; a bare name
    // is looked up on the PATH). Only the selected stream goes to logFile.
    // With an empty path both streams go to the null device.
    enum class Capture { errors, output };
    bool start(const std::vector<std::string>& arguments, const std::string& logFile, Capture capture = Capture::errors);
    // Writes all the bytes to the program's input. False when the program has
    // gone, or when `cancel` turns true while it is not taking the data.
    bool write(const void* data, size_t numBytes, const std::atomic<bool>& cancel);
    // Ends the input and waits for the program to exit. Its exit code, or -1
    // when it never started, was stopped by `cancel`, or crashed.
    // The optional progress callback runs on the waiting thread.
    int finish(const std::atomic<bool>& cancel, const std::function<void()>& progress = {});
    // Stops the program now.
    void kill();

private:
    struct Native;
    std::unique_ptr<Native> native;

    EncoderProcess(const EncoderProcess&) = delete;
    EncoderProcess& operator=(const EncoderProcess&) = delete;
};
