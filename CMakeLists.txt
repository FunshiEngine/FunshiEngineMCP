cmake_minimum_required(VERSION 3.16)
project(FunshiEngineMCP VERSION 1.2.03 LANGUAGES C CXX)

# C++17 como el resto del ecosistema (motor, CLI y Assets).
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8)
    # Runtime estatico: FunshiMCP.exe corre sin instalar el redistribuible de
    # Visual C++ (el zip de release lleva un solo ejecutable).
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(FUNSHI_MCP_BUILD_TESTS "Compilar las pruebas" ON)

# Dependencias del ecosistema: el codigo headless del motor (proyectos,
# rutas, registro de herramientas, diagnosticos) y la biblioteca de assets.
include(cmake/Dependencias.cmake)

set(SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_library(funshi_mcp_core STATIC
    ${SRC_DIR}/protocolo/Protocolo.cpp
    ${SRC_DIR}/protocolo/Esquema.cpp
    ${SRC_DIR}/protocolo/Servidor.cpp
    ${SRC_DIR}/transporte/Stdio.cpp
    ${SRC_DIR}/transporte/Http.cpp
    ${SRC_DIR}/transporte/OAuth.cpp
    ${SRC_DIR}/auth/Cuentas.cpp
    ${SRC_DIR}/auth/Limites.cpp
    ${SRC_DIR}/auth/Correo.cpp
    ${SRC_DIR}/herramientas/Catalogo.cpp
    ${SRC_DIR}/herramientas/Comun.cpp
    ${SRC_DIR}/herramientas/Proyectos.cpp
    ${SRC_DIR}/herramientas/Archivos.cpp
    ${SRC_DIR}/herramientas/Diagnosticos.cpp
    ${SRC_DIR}/herramientas/Assets.cpp
    ${SRC_DIR}/herramientas/Escenas.cpp
    ${SRC_DIR}/herramientas/EscenasGestion.cpp
    ${SRC_DIR}/herramientas/Guardado.cpp
    ${SRC_DIR}/recursos/Recursos.cpp
    ${SRC_DIR}/recursos/Prompts.cpp
    ${SRC_DIR}/util/Texto.cpp
    ${SRC_DIR}/util/Rutas.cpp
    ${SRC_DIR}/util/Sockets.cpp
    ${SRC_DIR}/util/Cripto.cpp
    ${SRC_DIR}/util/Entorno.cpp
    ${SRC_DIR}/util/Argon2.cpp
    ${SRC_DIR}/util/Cifrado.cpp
)
target_include_directories(funshi_mcp_core PUBLIC ${SRC_DIR})
target_compile_definitions(funshi_mcp_core PUBLIC
    FUNSHI_MCP_VERSION="1.2.03")
target_link_libraries(funshi_mcp_core PUBLIC
    funshi_mcp_motor
    funshi_assets
    funshi::escena
    funshi_mcp_monocypher)
if(FUNSHI_MCP_CON_CURL)
    target_link_libraries(funshi_mcp_core PRIVATE ${FUNSHI_MCP_CURL_TARGET})
    target_compile_definitions(funshi_mcp_core PRIVATE FUNSHI_MCP_CON_CURL)
endif()
if(WIN32)
    target_link_libraries(funshi_mcp_core PUBLIC ws2_32 bcrypt crypt32)
    target_compile_definitions(funshi_mcp_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(funshi_mcp_core PUBLIC Threads::Threads)
endif()

if(MSVC)
    target_compile_options(funshi_mcp_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(funshi_mcp_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(FunshiMCP ${SRC_DIR}/main.cpp)
target_link_libraries(FunshiMCP PRIVATE funshi_mcp_core)

if(FUNSHI_MCP_BUILD_TESTS)
    enable_testing()

    # Pruebas en proceso: protocolo, validacion de esquemas, rutas, herramientas,
    # recursos y el transporte HTTP contra un puerto efimero.
    add_executable(funshi-mcp-tests
        tests/Pruebas.cpp
        tests/PruebasProtocolo.cpp
        tests/PruebasHerramientas.cpp
        tests/PruebasEscena.cpp
        tests/PruebasHttp.cpp
        tests/PruebasOAuth.cpp
        tests/PruebasCuentas.cpp)
    target_link_libraries(funshi-mcp-tests PRIVATE funshi_mcp_core)
    add_test(NAME funshi-mcp-tests COMMAND funshi-mcp-tests)

    # Prueba de punta a punta: lanza el binario FunshiMCP por stdio, como lo
    # haria un cliente MCP, con una carpeta de datos temporal.
    add_executable(funshi-mcp-e2e tests/PruebasE2E.cpp)
    target_link_libraries(funshi-mcp-e2e PRIVATE funshi_assets)
    add_test(NAME funshi-mcp-e2e COMMAND funshi-mcp-e2e $<TARGET_FILE:FunshiMCP>)
endif()
