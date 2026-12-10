#include "transport/StdioTransport.h"

#include <iostream>
#include <string>

#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

namespace funshi::mcp::transport {

int runStdio(mcp::McpServer& server) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        std::string response = server.handleMessage(line);
        if (!response.empty()) {
            std::cout << response << "\n";
            std::cout.flush();
        }
    }
    return 0;
}

} // namespace funshi::mcp::transport