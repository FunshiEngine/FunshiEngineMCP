#include "util/ProcessRunner.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#endif

#include <array>
#include <cstdio>

namespace funshi::mcp::util {

namespace {

std::string readAllFromFile(FILE* f) {
    if (f == nullptr) {
        return "";
    }
    std::string out;
    std::array<char, 4096> buf{};
    while (true) {
        size_t n = fread(buf.data(), 1, buf.size(), f);
        if (n > 0) {
            out.append(buf.data(), n);
        }
        if (n < buf.size()) {
            break;
        }
    }
    return out;
}

} // namespace

ProcessResult runProcessCapture(const std::string& executable,
                                const std::vector<std::string>& args,
                                const std::string& stdinData,
                                int /*timeoutMs*/) {
    ProcessResult pr;
    (void)args;

#ifdef _WIN32
    std::string cmd = "\"" + executable + "\" --request";
    FILE* f = _popen(cmd.c_str(), "r+");
    if (f == nullptr) {
        pr.started = false;
        return pr;
    }
    pr.started = true;
    if (!stdinData.empty()) {
        fwrite(stdinData.data(), 1, stdinData.size(), f);
        fflush(f);
    }
    pr.stdoutText = readAllFromFile(f);
    int code = _pclose(f);
    pr.exitCode = code;
    return pr;
#else
    std::string cmd = "\"" + executable + "\" --request";
    FILE* f = popen(cmd.c_str(), "r+");
    if (f == nullptr) {
        pr.started = false;
        pr.stderrText = std::strerror(errno);
        return pr;
    }
    pr.started = true;
    if (!stdinData.empty()) {
        size_t written = fwrite(stdinData.data(), 1, stdinData.size(), f);
        (void)written;
        fflush(f);
    }
    pr.stdoutText = readAllFromFile(f);
    int status = pclose(f);
    if (status == -1) {
        pr.exitCode = -1;
        pr.stderrText = std::strerror(errno);
    } else if (WIFEXITED(status)) {
        pr.exitCode = WEXITSTATUS(status);
    } else {
        pr.exitCode = status;
    }
    return pr;
#endif
}

} // namespace funshi::mcp::util