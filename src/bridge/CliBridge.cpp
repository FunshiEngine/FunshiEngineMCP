#include "bridge/CliBridge.h"

#include "util/JsonUtil.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace funshi::mcp::bridge {

namespace {

std::string buildRequestJson(const std::string& commandName, const std::string& argsJsonObject) {
    std::string args = argsJsonObject.empty() ? "{}" : argsJsonObject;
    return "{\"command\":\"" + util::jsonEscape(commandName) + "\",\"args\":" + args + "}";
}

std::string buildJsonlLine(std::uint64_t id, const std::string& commandName, const std::string& argsJsonObject) {
    std::string args = argsJsonObject.empty() ? "{}" : argsJsonObject;
    // Asegurar una sola linea sin saltos para el protocolo JSONL.
    for (char& c : args) {
        if (c == '\r' || c == '\n') {
            c = ' ';
        }
    }
    return "{\"id\":" + std::to_string(id) + ",\"command\":\"" + util::jsonEscape(commandName) +
           "\",\"args\":" + args + "}\n";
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

struct CliBridge::PersistentSession {
#ifdef _WIN32
    HANDLE procHandle = nullptr;
    HANDLE stdinWrite = nullptr;
    HANDLE stdoutRead = nullptr;
#else
    pid_t pid = -1;
    int stdinFd = -1;
    FILE* stdoutFile = nullptr;
#endif
    bool alive = false;

    ~PersistentSession() {
#ifdef _WIN32
        if (stdinWrite) CloseHandle(stdinWrite);
        if (stdoutRead) CloseHandle(stdoutRead);
        if (procHandle) {
            WaitForSingleObject(procHandle, 1500);
            TerminateProcess(procHandle, 0);
            CloseHandle(procHandle);
        }
#else
        if (stdinFd >= 0) close(stdinFd);
        if (stdoutFile != nullptr) std::fclose(stdoutFile);
        if (pid > 0) {
            int status = 0;
            if (waitpid(pid, &status, WNOHANG) == 0) {
                kill(pid, SIGTERM);
                waitpid(pid, &status, 0);
            }
        }
#endif
    }
};

struct CliBridge::SharedState {
    std::mutex sessionMutex;
    std::unique_ptr<PersistentSession> session;
    std::uint64_t nextRequestId = 1;
};

CliBridge::CliBridge(config::McpConfig cfg)
    : cfg_(std::move(cfg)), state_(std::make_shared<SharedState>()) {}

CliBridge::~CliBridge() = default;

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

void CliBridge::closePersistentSessionLocked() const {
    if (!state_ || !state_->session) {
        return;
    }
    state_->session->alive = false;
    state_->session.reset();
}

bool CliBridge::ensurePersistentSessionLocked() const {
    if (state_->session && state_->session->alive) {
        return true;
    }
    closePersistentSessionLocked();

    const std::string cli = resolveCliExecutable();
    auto s = std::make_unique<PersistentSession>();

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE inRead = nullptr, inWrite = nullptr;
    HANDLE outRead = nullptr, outWrite = nullptr;
    if (!CreatePipe(&inRead, &inWrite, &sa, 0) || !CreatePipe(&outRead, &outWrite, &sa, 0)) {
        if (inRead) CloseHandle(inRead);
        if (inWrite) CloseHandle(inWrite);
        if (outRead) CloseHandle(outRead);
        if (outWrite) CloseHandle(outWrite);
        return false;
    }
    SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inRead;
    si.hStdOutput = outWrite;
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);

    PROCESS_INFORMATION pi{};
    std::string cmd = "\"" + cli + "\" --serve-jsonl";
    if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(inRead);
        CloseHandle(inWrite);
        CloseHandle(outRead);
        CloseHandle(outWrite);
        return false;
    }
    CloseHandle(inRead);
    CloseHandle(outWrite);
    CloseHandle(pi.hThread);
    s->procHandle = pi.hProcess;
    s->stdinWrite = inWrite;
    s->stdoutRead = outRead;
    s->alive = true;
#else
    int inPipe[2] = {-1, -1};
    int outPipe[2] = {-1, -1};
    if (pipe(inPipe) != 0) {
        return false;
    }
    if (pipe(outPipe) != 0) {
        close(inPipe[0]);
        close(inPipe[1]);
        return false;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(inPipe[0]);
        close(inPipe[1]);
        close(outPipe[0]);
        close(outPipe[1]);
        return false;
    }
    if (pid == 0) {
        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        const int devNull = open("/dev/null", O_WRONLY);
        if (devNull >= 0) {
            dup2(devNull, STDERR_FILENO);
            close(devNull);
        }
        close(inPipe[0]);
        close(inPipe[1]);
        close(outPipe[0]);
        close(outPipe[1]);
        execlp(cli.c_str(), cli.c_str(), "--serve-jsonl", static_cast<char*>(nullptr));
        _exit(127);
    }
    close(inPipe[0]);
    close(outPipe[1]);
    FILE* outFile = fdopen(outPipe[0], "r");
    if (!outFile) {
        close(inPipe[1]);
        close(outPipe[0]);
        kill(pid, SIGTERM);
        int st = 0;
        waitpid(pid, &st, 0);
        return false;
    }
    s->pid = pid;
    s->stdinFd = inPipe[1];
    s->stdoutFile = outFile;
    s->alive = true;
#endif
    state_->session = std::move(s);
    return true;
}

bool CliBridge::runPersistentLocked(const std::string& commandName,
                                    const std::string& argsJsonObject,
                                    BridgeResult& out) const {
    if (!ensurePersistentSessionLocked()) {
        return false;
    }
    const std::uint64_t reqId = state_->nextRequestId++;
    const std::string line = buildJsonlLine(reqId, commandName, argsJsonObject);
    auto& session = state_->session;

#ifdef _WIN32
    DWORD written = 0;
    if (!WriteFile(session->stdinWrite, line.data(), static_cast<DWORD>(line.size()), &written, nullptr) ||
        written != line.size()) {
        closePersistentSessionLocked();
        return false;
    }
    std::string respLine;
    char ch = 0;
    DWORD nRead = 0;
    while (ReadFile(session->stdoutRead, &ch, 1, &nRead, nullptr) && nRead == 1) {
        if (ch == '\n') {
            break;
        }
        if (ch != '\r') {
            respLine.push_back(ch);
        }
    }
    if (respLine.empty()) {
        closePersistentSessionLocked();
        return false;
    }
#else
    const char* ptr = line.data();
    std::size_t rem = line.size();
    while (rem > 0) {
        const ssize_t n = write(session->stdinFd, ptr, rem);
        if (n <= 0) {
            closePersistentSessionLocked();
            return false;
        }
        ptr += n;
        rem -= static_cast<std::size_t>(n);
    }
    std::string respLine;
    std::array<char, 4096> buf{};
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), session->stdoutFile) != nullptr) {
        respLine.append(buf.data());
        if (!respLine.empty() && respLine.back() == '\n') {
            respLine.pop_back();
            if (!respLine.empty() && respLine.back() == '\r') {
                respLine.pop_back();
            }
            break;
        }
    }
    if (respLine.empty()) {
        closePersistentSessionLocked();
        return false;
    }
#endif

    out.stdoutText = respLine;
    const auto parsed = nlohmann::json::parse(respLine, nullptr, false);
    if (!parsed.is_discarded() && parsed.is_object()) {
        out.ok = parsed.value("ok", false);
        out.exitCode = out.ok ? 0 : 1;
        if (!out.ok && parsed.contains("error") && parsed["error"].is_object()) {
            out.errorMessage = parsed["error"].value("message", respLine);
        }
    } else {
        out.ok = false;
        out.exitCode = 1;
        out.errorMessage = "Respuesta JSONL no valida de FunshiCLI: " + respLine;
    }
    return true;
}

BridgeResult CliBridge::runFallbackRequestFile(const std::string& commandName,
                                               const std::string& argsJsonObject) const {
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

BridgeResult CliBridge::runCommandJson(const std::string& commandName, const std::string& argsJsonObject) const {
    std::lock_guard<std::mutex> lock(state_->sessionMutex);
    BridgeResult r;
    if (runPersistentLocked(commandName, argsJsonObject, r)) {
        return r;
    }
    // Un reintento automatico si la sesion persistente se cerro de golpe.
    if (runPersistentLocked(commandName, argsJsonObject, r)) {
        return r;
    }
    return runFallbackRequestFile(commandName, argsJsonObject);
}

} // namespace funshi::mcp::bridge
