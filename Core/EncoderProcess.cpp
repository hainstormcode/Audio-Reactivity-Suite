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

#include <algorithm>
#include <cwchar>

struct EncoderProcess::Native
{
    ~Native() { if (written != nullptr) CloseHandle(written); }

    HANDLE process = nullptr;
    HANDLE input = nullptr;
    // Set when a write to `input` has ended (our end of the pipe is overlapped).
    HANDLE written = CreateEventW(nullptr, TRUE, FALSE, nullptr);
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

// The pipe to the program's standard input, made the way CreatePipe makes one
// (a named pipe with a single instance, which our end takes: nobody else can
// open it), except that our end is overlapped. A write the program is not
// taking can then be given up (EncoderProcess::write), which a write to
// CreatePipe's end cannot. Only the program's end can be inherited: ours must
// not reach any program, or this one would never see its input end.
bool createInputPipe(HANDLE& readEnd, HANDLE& writeEnd)
{
    static std::atomic<unsigned long> pipesMade { 0 };
    LARGE_INTEGER now {};
    QueryPerformanceCounter(&now);
    wchar_t name[96];
    std::swprintf(name, sizeof(name) / sizeof(name[0]), L"\\\\.\\pipe\\hainstorm-encoder-%08lx-%08lx-%016llx",
                  GetCurrentProcessId(), pipesMade.fetch_add(1), (unsigned long long)now.QuadPart);

    SECURITY_ATTRIBUTES inherit { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    // (FIRST_PIPE_INSTANCE: never a pipe another program made under this name.)
    readEnd = CreateNamedPipeW(name, PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
                               PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 1 << 20, 0, &inherit);
    if (readEnd == INVALID_HANDLE_VALUE) return false;
    writeEnd = CreateFileW(name, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (writeEnd == INVALID_HANDLE_VALUE)
    {
        CloseHandle(readEnd);
        return false;
    }
    return true;
}
}

EncoderProcess::EncoderProcess() : native(std::make_unique<Native>()) {}
EncoderProcess::~EncoderProcess() { kill(); }

bool EncoderProcess::start(const std::vector<std::string>& arguments, const std::string& logFile, Capture capture)
{
    kill();
    if (arguments.empty() || native->written == nullptr) return false;

    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!createInputPipe(readEnd, writeEnd)) return false;

    SECURITY_ATTRIBUTES inherit { sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
    HANDLE discard = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                 OPEN_EXISTING, 0, nullptr);
    HANDLE log = logFile.empty() ? INVALID_HANDLE_VALUE
                                 : CreateFileW(widen(logFile).c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                                               capture == Capture::output ? CREATE_NEW : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (capture == Capture::output && !logFile.empty() && log == INVALID_HANDLE_VALUE)
    {
        if (discard != INVALID_HANDLE_VALUE) CloseHandle(discard);
        CloseHandle(readEnd);
        CloseHandle(writeEnd);
        return false;
    }

    STARTUPINFOEXW startup {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = readEnd;
    const auto sink = discard != INVALID_HANDLE_VALUE ? discard : nullptr;
    const auto captured = log != INVALID_HANDLE_VALUE ? log : sink;
    startup.StartupInfo.hStdOutput = capture == Capture::output ? captured : sink;
    startup.StartupInfo.hStdError = capture == Capture::errors ? captured : sink;

    // The program inherits its three standard streams and nothing else:
    // without this list it would hold every inheritable handle that the host
    // and its other plug-ins have open (files, pipes, sockets) for as long as
    // it runs. (Each handle once: a list that names one twice is refused.)
    std::vector<HANDLE> inherited;
    for (HANDLE handle : { startup.StartupInfo.hStdInput, startup.StartupInfo.hStdOutput, startup.StartupInfo.hStdError })
        if (handle != nullptr && std::find(inherited.begin(), inherited.end(), handle) == inherited.end())
            inherited.push_back(handle);

    std::wstring commandLine;
    for (const auto& argument : arguments)
    {
        if (!commandLine.empty()) commandLine.push_back(L' ');
        commandLine += quoted(widen(argument));
    }
    // A path is the program itself; only a bare name is looked up.
    const auto program = widen(arguments.front());
    const bool isPath = program.find_first_of(L"\\/:") != std::wstring::npos;

    PROCESS_INFORMATION information {};
    BOOL started = FALSE;
    SIZE_T listSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &listSize);
    std::vector<unsigned char> listStorage(listSize);
    const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(listStorage.data());
    if (listSize > 0 && InitializeProcThreadAttributeList(list, 1, 0, &listSize))
    {
        if (UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(),
                                      inherited.size() * sizeof(HANDLE), nullptr, nullptr))
        {
            startup.lpAttributeList = list;
            started = CreateProcessW(isPath ? program.c_str() : nullptr, commandLine.data(), nullptr, nullptr, TRUE,
                                     CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                                     &startup.StartupInfo, &information);
        }
        DeleteProcThreadAttributeList(list);
    }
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
        const DWORD piece = (DWORD)(numBytes < (size_t)(1 << 20) ? numBytes : (size_t)(1 << 20));
        OVERLAPPED pending {};
        pending.hEvent = native->written;
        if (!WriteFile(native->input, bytes, piece, nullptr, &pending))
        {
            if (GetLastError() != ERROR_IO_PENDING) return false; // The program has gone.
            // The program is busy with what it has: wait for room, unless a
            // cancel comes first.
            while (WaitForSingleObject(native->written, 50) == WAIT_TIMEOUT)
                if (cancel.load())
                {
                    CancelIoEx(native->input, &pending);
                    break;
                }
        }
        // (Also waits for a write given up to have ended: `pending` is the
        // system's until then.)
        DWORD written = 0;
        if (!GetOverlappedResult(native->input, &pending, &written, TRUE) || written == 0)
            return false; // The program has gone, or the write was given up.
        bytes += written;
        numBytes -= written;
    }
    return true;
}

int EncoderProcess::finish(const std::atomic<bool>& cancel, const std::function<void()>& progress)
{
    if (native->process == nullptr) return -1;
    if (native->input != nullptr)
    {
        CloseHandle(native->input); // End of input: the program finishes the file.
        native->input = nullptr;
    }
    while (WaitForSingleObject(native->process, 50) == WAIT_TIMEOUT)
    {
        if (cancel.load())
        {
            kill();
            return -1;
        }
        if (progress) progress();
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

bool EncoderProcess::start(const std::vector<std::string>& arguments, const std::string& logFile, Capture capture)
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
    const int stream = capture == Capture::output ? STDOUT_FILENO : STDERR_FILENO;
    const int other = capture == Capture::output ? STDERR_FILENO : STDOUT_FILENO;
    posix_spawn_file_actions_addopen(&actions, other, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, stream, logFile.empty() ? "/dev/null" : logFile.c_str(),
                                     logFile.empty() ? O_WRONLY : O_WRONLY | O_CREAT | (capture == Capture::output ? O_EXCL : O_TRUNC), 0600);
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

int EncoderProcess::finish(const std::atomic<bool>& cancel, const std::function<void()>& progress)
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
        if (progress) progress();
        std::this_thread::sleep_for(std::chrono::milliseconds(progress ? 50 : 10));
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
