#include "bridge/CliBridge.h"

#include "util/JsonUtil.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace funshi::mcp::bridge {

namespace {

std::string buildRequestJson(const std::string& commandName, const std::string& argsJsonObject) {
    std::string args = argsJsonObject.empty() ? "{}" : argsJsonObject;
    std::string out = "{\"command\":\"" + util::jsonEscape(commandName) + "\",\"args\":" + args + "}";
    return out;
}

std::string makeTempRequestPath() {
#ifdef _WIN32
    char tmpDir[MAX_PATH];
    if (GetTempPathA(MAX_PATH, tmpDir) == 0) {
        return "funshi_mcp_req.json";
    }
    char tmpFile[MAX_PATH];
    if (GetTempFileNameA(tmpDir, "fmc", 0, tmpFile) == 0) {
        return "funshi_mcp_req.json";
    }
    return std::string(tmpFile);
#else
    char tmpl[] = "/tmp/funshimcp_req_XXXXXX";
    int fd = mkstemp(tmpl);
    if (fd >= 0) {
        close(fd);
        return std::string(tmpl);
    }
    return "/tmp/funshimcp_req.json";
#endif
}

} // namespace

CliBridge::CliBridge(config::McpConfig cfg) : cfg_(std::move(cfg)) {}

std::string CliBridge::resolveCliExecutable() const {
    if (!cfg_.cliPath.empty()) {
        return cfg_.cliPath;
    }
#ifdef _WIN32
    return "FunshiCLI.exe";
#else
    return "FunshiCLI";
#endif
}

BridgeResult CliBridge::runCommandJson(const std::string& commandName, const std::string& argsJsonObject) const {
    BridgeResult r;
    const std::string cli = resolveCliExecutable();
    const std::string reqJson = buildRequestJson(commandName, argsJsonObject);
    const std::string tmpPath = makeTempRequestPath();

    {
        std::ofstream ofs(tmpPath, std::ios::binary);
        if (!ofs) {
            r.ok = false;
            r.errorMessage = "No se pudo crear archivo temporal para la solicitud.";
            return r;
        }
        ofs << reqJson;
    }

    std::string cmdline = "\"" + cli + "\" --request-file \"" + tmpPath + "\"";
#ifdef _WIN32
    cmdline += " 2>nul";
#else
    cmdline += " 2>/dev/null";
#endif

    FILE* pipe = nullptr;
#ifdef _WIN32
    pipe = _popen(cmdline.c_str(), "r");
#else
    pipe = popen(cmdline.c_str(), "r");
#endif
    if (pipe == nullptr) {
        std::remove(tmpPath.c_str());
        r.ok = false;
        r.errorMessage = "No se pudo iniciar el proceso FunshiCLI.";
        return r;
    }

    std::array<char, 4096> buf{};
    while (true) {
        size_t n = std::fread(buf.data(), 1, buf.size(), pipe);
        if (n > 0) {
            r.stdoutText.append(buf.data(), n);
        }
        if (n < buf.size()) {
            break;
        }
    }

#ifdef _WIN32
    int closeRes = _pclose(pipe);
#else
    int status = pclose(pipe);
    int closeRes = -1;
    if (status != -1) {
#ifdef WEXITSTATUS
        if (WIFEXITED(status)) {
            closeRes = WEXITSTATUS(status);
        } else {
            closeRes = status;
        }
#else
        closeRes = status;
#endif
    }
#endif
    std::remove(tmpPath.c_str());

    r.exitCode = closeRes;
    r.ok = (closeRes == 0);
    if (!r.ok && r.errorMessage.empty()) {
        r.errorMessage = "FunshiCLI finalizo con codigo no cero. Salida: " + r.stdoutText;
    }
    return r;
}

} // namespace funshi::mcp::bridge