cmake_minimum_required(VERSION 3.16)
project(FunshiEngineMCP VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FUNSHI_MCP_BUILD_TESTS "Build tests" OFF)

set(SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)

set(FUNSHI_MCP_CORE_SOURCES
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

add_library(funshi_mcp_core STATIC ${FUNSHI_MCP_CORE_SOURCES})
target_include_directories(funshi_mcp_core PUBLIC ${SRC_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/extern)

if(MSVC)
    target_compile_options(funshi_mcp_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(funshi_mcp_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    target_link_libraries(funshi_mcp_core PUBLIC ws2_32)
endif()

add_executable(FunshiMCP ${SRC_DIR}/main.cpp)
target_link_libraries(FunshiMCP PRIVATE funshi_mcp_core)

if(FUNSHI_MCP_BUILD_TESTS)
    enable_testing()
    add_executable(funshi-mcp-tests tests/McpTests.cpp)
    target_link_libraries(funshi-mcp-tests PRIVATE funshi_mcp_core)
    add_test(NAME funshi-mcp-tests COMMAND funshi-mcp-tests)
endif()
