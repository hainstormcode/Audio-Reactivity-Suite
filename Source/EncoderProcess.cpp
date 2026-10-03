#include "EncoderProcess.h"

#include <chrono>
#include <thread>

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

struct EncoderProcess::Native
{
    HANDLE process = nullptr;
    HANDLE input = nullptr;
};

namespace
{
std::wstring widen(const std::string& utf8)
{
    if (utf8.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    std::wstring wide((size_t)length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), wide.data(), length);
    return wide;
}

// One argument as CreateProcess's command line wants it (the rules of
// CommandLineToArgvW: backslashes only count before a quote).
std::wstring quoted(const std::wstring& argument)
{
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
        return argument;
    std::wstring result = L"\"";
    for (size_t i = 0;; ++i)
    {
        size_t backslashes = 0;
        while (i < argument.size() && argument[i] == L'\\') { ++i; ++backslashes; }
        if (i == argument.size())
        {
            result.append(backslashes * 2, L'\\');
            break;
        }
        if (argument[i] == L'"')
            result.append(backslashes * 2 + 1, L'\\');
        else
            result.append(backslashes, L'\\');
        result.push_back(argument[i]);
    }
    result.push_back(L'"');
    return result;
}
}

EncoderProcess::EncoderProcess() : native(std::make_unique<Native>()) {}
EncoderProcess::~EncoderProcess() { kill(); }

bool EncoderProcess::start(const std::vector<std::string>& arguments, const std::string& logFile)
{
    kill();
    if (arguments.empty()) return false;

    SECURITY_ATTRIBUTES inherit { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &inherit, 1 << 20)) return false;
    // Our end must not reach the program, or it would never see its input end.
    SetHandleInformation(writeEnd, HANDLE_FLAG_INHERIT, 0);

    HANDLE discard = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                 OPEN_EXISTING, 0, nullptr);
    HANDLE log = CreateFileW(widen(logFile).c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOW startup {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = readEnd;
    startup.hStdOutput = discard != INVALID_HANDLE_VALUE ? discard : nullptr;
    startup.hStdError = log != INVALID_HANDLE_VALUE ? log : startup.hStdOutput;

    std::wstring commandLine;
    for (const auto& argument : arguments)
    {
        if (!commandLine.empty()) commandLine.push_back(L' ');
        commandLine += quoted(widen(argument));
    }

    PROCESS_INFORMATION information {};
    const BOOL started = CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &information);
    CloseHandle(readEnd);
    if (discard != INVALID_HANDLE_VALUE) CloseHandle(discard);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!started)
    {
        CloseHandle(writeEnd);
        return false;
    }
    CloseHandle(information.hThread);
    native->process = information.hProcess;
    native->input = writeEnd;
    return true;
}

bool EncoderProcess::write(const void* data, size_t numBytes, const std::atomic<bool>& cancel)
{
    if (native->input == nullptr) return false;
    const auto* bytes = static_cast<const char*>(data);
    while (numBytes > 0)
    {
        if (cancel.load()) return false;
        // In pieces, so that a cancel is noticed between them.
        const DWORD piece = (DWORD)(numBytes < (size_t)(1 << 20) ? numBytes : (size_t)(1 << 20));
        DWORD written = 0;
        if (!WriteFile(native->input, bytes, piece, &written, nullptr) || written == 0)
            return false; // The program has gone.
        bytes += written;
        numBytes -= written;
    }
    return true;
}

int EncoderProcess::finish(const std::atomic<bool>& cancel)
{
    if (native->process == nullptr) return -1;
    if (native->input != nullptr)
    {
        CloseHandle(native->input); // End of input: the program finishes the file.
        native->input = nullptr;
    }
    while (WaitForSingleObject(native->process, 50) == WAIT_TIMEOUT)
        if (cancel.load())
        {
            kill();
            return -1;
        }
    DWORD exitCode = 1;
    const BOOL known = GetExitCodeProcess(native->process, &exitCode);
    CloseHandle(native->process);
    native->process = nullptr;
    return known ? (int)exitCode : -1;
}

void EncoderProcess::kill()
{
    if (native->input != nullptr)
    {
        CloseHandle(native->input);
        native->input = nullptr;
    }
    if (native->process != nullptr)
    {
        TerminateProcess(native->process, 1);
        WaitForSingleObject(native->process, 5000);
        CloseHandle(native->process);
        native->process = nullptr;
    }
}

#else // macOS (and other POSIX systems)

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

struct EncoderProcess::Native
{
    pid_t process = -1;
    int input = -1;
};

EncoderProcess::EncoderProcess() : native(std::make_unique<Native>()) {}
EncoderProcess::~EncoderProcess() { kill(); }

bool EncoderProcess::start(const std::vector<std::string>& arguments, const std::string& logFile)
{
    kill();
    if (arguments.empty()) return false;

    int ends[2];
    if (pipe(ends) != 0) return false;
    // Never inherited by other programs the host may start meanwhile.
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[0], STDIN_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, logFile.empty() ? "/dev/null" : logFile.c_str(),
                                     O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
   #if defined(__APPLE__)
    // The program gets its three standard streams and nothing else the host
    // has open.
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
   #endif

    std::vector<char*> argv;
    for (const auto& argument : arguments)
        argv.push_back(const_cast<char*>(argument.c_str()));
    argv.push_back(nullptr);

    pid_t process = -1;
    const int failed = posix_spawnp(&process, argv[0], &actions, &attributes, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    close(ends[0]);
    if (failed != 0)
    {
        close(ends[1]);
        return false;
    }

    // Writes wait in poll(), where a cancel is noticed; a program that has
    // gone gives an error instead of the SIGPIPE that would end the host.
    fcntl(ends[1], F_SETFL, fcntl(ends[1], F_GETFL) | O_NONBLOCK);
   #if defined(F_SETNOSIGPIPE)
    fcntl(ends[1], F_SETNOSIGPIPE, 1);
   #else
    signal(SIGPIPE, SIG_IGN);
   #endif
    native->process = process;
    native->input = ends[1];
    return true;
}

bool EncoderProcess::write(const void* data, size_t numBytes, const std::atomic<bool>& cancel)
{
    if (native->input < 0) return false;
    const auto* bytes = static_cast<const char*>(data);
    while (numBytes > 0)
    {
        const auto written = ::write(native->input, bytes, numBytes);
        if (written > 0)
        {
            bytes += written;
            numBytes -= (size_t)written;
            continue;
        }
        if (written < 0 && errno == EINTR) continue;
        if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
        {
            // The program is busy with what it has: wait for room.
            if (cancel.load()) return false;
            pollfd waiting { native->input, POLLOUT, 0 };
            poll(&waiting, 1, 100);
            continue;
        }
        return false; // The program has gone (EPIPE).
    }
    return true;
}

int EncoderProcess::finish(const std::atomic<bool>& cancel)
{
    if (native->process < 0) return -1;
    if (native->input >= 0)
    {
        close(native->input); // End of input: the program finishes the file.
        native->input = -1;
    }
    for (;;)
    {
        int status = 0;
        const auto result = waitpid(native->process, &status, WNOHANG);
        if (result == native->process)
        {
            native->process = -1;
            return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        }
        if (result < 0 && errno != EINTR)
        {
            native->process = -1; // Reaped elsewhere: its exit code is lost.
            return -1;
        }
        if (cancel.load())
        {
            kill();
            return -1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void EncoderProcess::kill()
{
    if (native->input >= 0)
    {
        close(native->input);
        native->input = -1;
    }
    if (native->process >= 0)
    {
        ::kill(native->process, SIGKILL);
        int status = 0;
        while (waitpid(native->process, &status, 0) < 0 && errno == EINTR) {}
        native->process = -1;
    }
}

#endif
