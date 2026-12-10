#include "transport/HttpSseTransport.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define SOCKET int
#define INVALID_SOCKET -1
#define SOCKET_ERROR -1
#define closesocket close
#endif

namespace funshi::mcp::transport {

namespace {

std::string toLowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool readHttpRequest(SOCKET client, std::string& outRaw, std::string& outMethod, std::string& outPath, std::string& outBody) {
    std::string data;
    std::array<char, 4096> buf{};
    bool headerDone = false;
    size_t contentLength = 0;
    while (true) {
        int n = recv(client, buf.data(), static_cast<int>(buf.size()), 0);
        if (n <= 0) {
            break;
        }
        data.append(buf.data(), static_cast<size_t>(n));
        if (!headerDone) {
            size_t pos = data.find("\r\n\r\n");
            if (pos != std::string::npos) {
                headerDone = true;
                std::string headers = data.substr(0, pos);
                std::istringstream iss(headers);
                std::string requestLine;
                std::getline(iss, requestLine);
                if (!requestLine.empty() && requestLine.back() == '\r') {
                    requestLine.pop_back();
                }
                {
                    std::istringstream rls(requestLine);
                    rls >> outMethod >> outPath;
                }
                std::string hline;
                while (std::getline(iss, hline)) {
                    if (!hline.empty() && hline.back() == '\r') {
                        hline.pop_back();
                    }
                    std::string low = toLowerStr(hline);
                    if (low.rfind("content-length:", 0) == 0) {
                        std::string val = hline.substr(15);
                        while (!val.empty() && (val[0] == ' ' || val[0] == '\t')) {
                            val.erase(val.begin());
                        }
                        try {
                            contentLength = static_cast<size_t>(std::stoul(val));
                        } catch (...) {
                            contentLength = 0;
                        }
                    }
                }
                size_t bodyStart = pos + 4;
                outBody = data.substr(bodyStart);
                if (outBody.size() >= contentLength) {
                    outBody = outBody.substr(0, contentLength);
                    outRaw = data;
                    return true;
                }
            }
        } else {
            if (data.size() >= contentLength + (data.find("\r\n\r\n") != std::string::npos ? (data.find("\r\n\r\n") + 4) : 0)) {
            }
        }
        if (headerDone) {
            size_t pos = data.find("\r\n\r\n");
            if (pos != std::string::npos) {
                size_t haveBody = data.size() - (pos + 4);
                if (haveBody >= contentLength) {
                    outBody = data.substr(pos + 4, contentLength);
                    outRaw = data;
                    return true;
                }
            }
        }
    }
    if (headerDone) {
        size_t pos = data.find("\r\n\r\n");
        if (pos != std::string::npos) {
            outBody = data.substr(pos + 4);
            outRaw = data;
            return true;
        }
    }
    return false;
}

void sendAll(SOCKET client, const std::string& s) {
    size_t sent = 0;
    while (sent < s.size()) {
#ifdef _WIN32
        int n = send(client, s.data() + sent, static_cast<int>(s.size() - sent), 0);
#else
        ssize_t n = send(client, s.data() + sent, s.size() - sent, 0);
#endif
        if (n <= 0) {
            break;
        }
        sent += static_cast<size_t>(n);
    }
}

void handleClient(SOCKET client, mcp::McpServer& server) {
    std::string raw;
    std::string method;
    std::string path;
    std::string body;
    if (!readHttpRequest(client, raw, method, path, body)) {
        closesocket(client);
        return;
    }

    if (method == "GET" && (path == "/sse" || path == "/events")) {
        std::string resp = "HTTP/1.1 200 OK\r\n"
                           "Content-Type: text/event-stream\r\n"
                           "Cache-Control: no-cache\r\n"
                           "Connection: keep-alive\r\n"
                           "Access-Control-Allow-Origin: *\r\n\r\n";
        sendAll(client, resp);
        sendAll(client, ": connected\n\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        closesocket(client);
        return;
    }

    if (method == "OPTIONS") {
        std::string resp = "HTTP/1.1 204 No Content\r\n"
                           "Access-Control-Allow-Origin: *\r\n"
                           "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                           "Access-Control-Allow-Headers: Content-Type\r\n\r\n";
        sendAll(client, resp);
        closesocket(client);
        return;
    }

    if (method == "POST") {
        std::string jsonResp = server.handleMessage(body);
        if (jsonResp.empty()) {
            jsonResp = "{}";
        }
        std::ostringstream oss;
        oss << "HTTP/1.1 200 OK\r\n"
            << "Content-Type: application/json\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Content-Length: " << jsonResp.size() << "\r\n"
            << "Connection: close\r\n\r\n"
            << jsonResp;
        sendAll(client, oss.str());
        closesocket(client);
        return;
    }

    std::string notFound = "{\"error\":\"not found\"}";
    std::ostringstream oss;
    oss << "HTTP/1.1 404 Not Found\r\n"
        << "Content-Type: application/json\r\n"
        << "Content-Length: " << notFound.size() << "\r\n"
        << "Connection: close\r\n\r\n"
        << notFound;
    sendAll(client, oss.str());
    closesocket(client);
}

} // namespace

int runHttpSse(mcp::McpServer& server, const std::string& host, int port) {
#ifdef _WIN32
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup fallido\n";
        return 1;
    }
#endif
    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        std::cerr << "No se pudo crear socket\n";
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }
    int opt = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (host == "0.0.0.0" || host.empty()) {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else {
        addr.sin_addr.s_addr = inet_addr(host.c_str());
        if (addr.sin_addr.s_addr == INADDR_NONE) {
            addr.sin_addr.s_addr = INADDR_ANY;
        }
    }

    if (bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "bind fallido en puerto " << port << "\n";
        closesocket(listenSock);
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }
    if (listen(listenSock, 16) == SOCKET_ERROR) {
        std::cerr << "listen fallido\n";
        closesocket(listenSock);
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }

    std::cerr << "FunshiEngineMCP HTTP escuchando en http://" << host << ":" << port << " (POST / o /mcp, GET /sse)\n";

    while (true) {
        sockaddr_in clientAddr{};
        socklen_t clientLen = sizeof(clientAddr);
        SOCKET clientSock = accept(listenSock, reinterpret_cast<sockaddr*>(&clientAddr), &clientLen);
        if (clientSock == INVALID_SOCKET) {
            continue;
        }
        std::thread([clientSock, &server]() {
            handleClient(clientSock, server);
        }).detach();
    }

    closesocket(listenSock);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}

} // namespace funshi::mcp::transport