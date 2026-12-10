#pragma once

#include <string>
#include <vector>

namespace funshi::mcp::util {

struct ProcessResult {
    int exitCode = -1;
    std::string stdoutText;
    std::string stderrText;
    bool started = false;
};

ProcessResult runProcessCapture(const std::string& executable,
                                const std::vector<std::string>& args,
                                const std::string& stdinData,
                                int timeoutMs);

} // namespace funshi::mcp::util