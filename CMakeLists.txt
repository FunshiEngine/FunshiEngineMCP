cmake_minimum_required(VERSION 3.16)
project(FunshiEngineMCP VERSION 0.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FUNSHI_MCP_BUILD_TESTS "Build tests" OFF)

set(SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(FunshiMCP
    ${SRC_DIR}/main.cpp
    ${SRC_DIR}/config/McpConfig.cpp
    ${SRC_DIR}/util/JsonUtil.cpp
    ${SRC_DIR}/util/ProcessRunner.cpp
    ${SRC_DIR}/bridge/CliBridge.cpp
    ${SRC_DIR}/mcp/McpProtocol.cpp
    ${SRC_DIR}/mcp/McpServer.cpp
    ${SRC_DIR}/tools/ToolRegistry.cpp
    ${SRC_DIR}/tools/CliToolCatalog.cpp
    ${SRC_DIR}/transport/StdioTransport.cpp
    ${SRC_DIR}/transport/HttpSseTransport.cpp
)

target_include_directories(FunshiMCP PRIVATE ${SRC_DIR})

if(MSVC)
    target_compile_options(FunshiMCP PRIVATE /W4 /permissive-)
else()
    target_compile_options(FunshiMCP PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    target_link_libraries(FunshiMCP PRIVATE ws2_32)
endif()

if(FUNSHI_MCP_BUILD_TESTS)
    enable_testing()
endif()
