# Dependencias de FunshiEngineMCP.
#
# 1. Motor (FunshiEngineOpenGL): solo se compila su nucleo headless, el mismo
#    codigo que usan el editor y la CLI para resolver FUNSHI_HOME, la carpeta
#    FunshiEngine-DATA, los proyectos (.fnep, Memory/, src<Nombre>/), el
#    registro del ecosistema y los diagnosticos. No hace falta OpenGL, GLFW ni
#    ninguna otra dependencia de sistema.
# 2. FunshiEngineAssets: biblioteca headless de generacion y lectura de assets
#    (PNG, WAV, OBJ, terrenos). Trae nlohmann/json, miniz y stb_image.
#
# Con -DFUNSHI_ENGINE_SOURCE_DIR / -DFUNSHI_ASSETS_SOURCE_DIR se usan copias
# locales (por ejemplo los repos hermanos); si no, se descargan las versiones
# fijadas abajo.

include(FetchContent)

set(FUNSHI_MCP_MOTOR_TAG "v0.6.34" CACHE STRING "Tag de FunshiEngineOpenGL")
set(FUNSHI_MCP_MOTOR_VERSION "0.6.34" CACHE STRING
    "Version de motor que se anota en los .fnep que crea el MCP")
set(FUNSHI_MCP_ASSETS_COMMIT "dd7acdee12e45f9a2a7409c515f1c23df66bd0a0" CACHE STRING
    "Commit de FunshiEngineAssets (el mismo que fija la CLI)")

set(FUNSHI_ENGINE_SOURCE_DIR "" CACHE PATH
    "Raiz de un checkout local de FunshiEngineOpenGL (vacio: descargar)")
set(FUNSHI_ASSETS_SOURCE_DIR "" CACHE PATH
    "Raiz de un checkout local de FunshiEngineAssets (vacio: descargar)")

# --- Motor -------------------------------------------------------------------
if(FUNSHI_ENGINE_SOURCE_DIR)
    set(_funshi_motor_raiz "${FUNSHI_ENGINE_SOURCE_DIR}")
else()
    # La raiz del repo no tiene CMakeLists.txt (vive en FunshiEngineGL/), asi
    # que MakeAvailable solo descarga: no se configura el motor completo.
    FetchContent_Declare(funshi_motor
        GIT_REPOSITORY https://github.com/FunshiEngine/FunshiEngineOpenGL.git
        GIT_TAG ${FUNSHI_MCP_MOTOR_TAG}
        GIT_SHALLOW TRUE
        GIT_SUBMODULES "")
    FetchContent_MakeAvailable(funshi_motor)
    set(_funshi_motor_raiz "${funshi_motor_SOURCE_DIR}")
endif()

set(_funshi_motor_src "${_funshi_motor_raiz}/FunshiEngineGL/src")
set(_funshi_motor_ext "${_funshi_motor_raiz}/FunshiEngineGL/External")
if(NOT EXISTS "${_funshi_motor_src}/Configuracion/ProjectPaths.cpp")
    message(FATAL_ERROR "No se encontro el codigo del motor en ${_funshi_motor_raiz}")
endif()

set(_funshi_motor_fuentes
    ${_funshi_motor_src}/Configuracion/ProjectManager.cpp
    ${_funshi_motor_src}/Configuracion/Proyecto/ArchivoProyecto.cpp
    ${_funshi_motor_src}/Configuracion/Proyecto/ImportarProyecto.cpp
    ${_funshi_motor_src}/Configuracion/ProjectPaths.cpp
    ${_funshi_motor_src}/Configuracion/UbicacionMotor.cpp
    ${_funshi_motor_src}/Diagnosticos/RegistroDiagnosticos.cpp
    ${_funshi_motor_src}/ExcepcionesCPP/RuntimeException.cpp)
set(_funshi_tiene_registro_proyectos OFF)
if(EXISTS "${_funshi_motor_src}/Configuracion/Proyecto/RegistroProyectos.cpp")
    list(APPEND _funshi_motor_fuentes
        ${_funshi_motor_src}/Configuracion/Proyecto/RegistroProyectos.cpp)
    set(_funshi_tiene_registro_proyectos ON)
endif()

add_library(funshi_mcp_motor STATIC ${_funshi_motor_fuentes})
target_include_directories(funshi_mcp_motor PUBLIC ${_funshi_motor_src})
if(_funshi_tiene_registro_proyectos)
    target_compile_definitions(funshi_mcp_motor PUBLIC FUNSHI_MCP_TIENE_REGISTRO_PROYECTOS=1)
endif()
# nlohmann/json del motor: privado, el MCP usa el de FunshiEngineAssets (misma
# version 3.11.3) para no tener dos copias en la ruta de includes publica.
target_include_directories(funshi_mcp_motor PRIVATE ${_funshi_motor_ext})
target_compile_definitions(funshi_mcp_motor PRIVATE
    FUNSHI_VERSION_STR="${FUNSHI_MCP_MOTOR_VERSION}")
if(WIN32)
    target_link_libraries(funshi_mcp_motor PUBLIC dbghelp)
else()
    target_link_libraries(funshi_mcp_motor PUBLIC ${CMAKE_DL_LIBS})
endif()

# --- Assets ------------------------------------------------------------------
set(FUNSHI_ASSETS_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(FUNSHI_ASSETS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
if(FUNSHI_ASSETS_SOURCE_DIR)
    add_subdirectory(${FUNSHI_ASSETS_SOURCE_DIR} ${CMAKE_BINARY_DIR}/_assets EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(funshi_assets
        GIT_REPOSITORY https://github.com/FunshiEngine/FunshiEngineAssets.git
        GIT_TAG ${FUNSHI_MCP_ASSETS_COMMIT})
    FetchContent_MakeAvailable(funshi_assets)
endif()

# --- Monocypher ----------------------------------------------------------------
# Argon2id para guardar las claves de los usuarios y XChaCha20-Poly1305 para
# cifrar en disco el archivo de usuarios. Dos archivos C sin dependencias,
# licencia BSD-2-Clause o CC0-1.0 a eleccion. Fijado por commit (tag 4.0.3).
# --- FunshiEngineSceneSerialization ---------------------------------------------
# Lee y escribe las escenas guardadas (Memory/Binarios/Scene) en el mismo formato
# que el motor. Usa el nlohmann/json de FunshiEngineAssets.
set(FUNSHI_MCP_ESCENA_TAG "v0.0.01" CACHE STRING "Tag de FunshiEngineSceneSerialization")
set(FUNSHI_ESCENA_SOURCE_DIR "" CACHE PATH
    "Raiz de un checkout local de FunshiEngineSceneSerialization (vacio: descargar)")
if(FUNSHI_ASSETS_SOURCE_DIR)
    set(_funshi_assets_raiz "${FUNSHI_ASSETS_SOURCE_DIR}")
else()
    set(_funshi_assets_raiz "${funshi_assets_SOURCE_DIR}")
endif()
set(FUNSHI_ESCENA_TESTS OFF CACHE BOOL "" FORCE)
set(FUNSHI_ESCENA_NLOHMANN_INCLUDE "${_funshi_assets_raiz}/extern" CACHE PATH
    "nlohmann/json para FunshiEngineSceneSerialization")
if(FUNSHI_ESCENA_SOURCE_DIR)
    add_subdirectory(${FUNSHI_ESCENA_SOURCE_DIR} ${CMAKE_BINARY_DIR}/_escena EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(funshi_escena
        GIT_REPOSITORY https://github.com/FunshiEngine/FunshiEngineSceneSerialization.git
        GIT_TAG ${FUNSHI_MCP_ESCENA_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(funshi_escena)
endif()

set(FUNSHI_MCP_MONOCYPHER_COMMIT "ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f" CACHE STRING
    "Commit de Monocypher (tag 4.0.3)")
FetchContent_Declare(monocypher
    GIT_REPOSITORY https://github.com/LoupVaillant/Monocypher.git
    GIT_TAG ${FUNSHI_MCP_MONOCYPHER_COMMIT})
# La raiz del repo no tiene CMakeLists.txt: MakeAvailable solo descarga.
FetchContent_MakeAvailable(monocypher)
add_library(funshi_mcp_monocypher STATIC ${monocypher_SOURCE_DIR}/src/monocypher.c)
target_include_directories(funshi_mcp_monocypher PUBLIC ${monocypher_SOURCE_DIR}/src)
set_target_properties(funshi_mcp_monocypher PROPERTIES POSITION_INDEPENDENT_CODE ON)

# --- libcurl (opcional) ----------------------------------------------------------
# Solo para mandar correos por SMTP (invitaciones y recuperacion de clave). Sin
# libcurl el servidor funciona igual y puede mandar correos con un comando
# externo (FUNSHI_MCP_COMANDO_CORREO).
#   AUTO: usa la libcurl del sistema si esta; en Windows, si no esta, compila
#         una estatica con Schannel (el TLS del sistema, sin OpenSSL).
#   ON:   igual que AUTO pero falla si no se puede.
#   OFF:  sin libcurl.
set(FUNSHI_MCP_CORREO "AUTO" CACHE STRING "Correo por SMTP con libcurl: AUTO, ON u OFF")
set_property(CACHE FUNSHI_MCP_CORREO PROPERTY STRINGS AUTO ON OFF)
set(FUNSHI_MCP_CURL_TAG "curl-8_24_0" CACHE STRING "Tag de curl cuando se compila desde el codigo")

set(FUNSHI_MCP_CON_CURL OFF)
if(NOT FUNSHI_MCP_CORREO STREQUAL "OFF")
    find_package(CURL QUIET)
    if(CURL_FOUND)
        set(FUNSHI_MCP_CON_CURL ON)
        set(FUNSHI_MCP_CURL_TARGET CURL::libcurl)
        message(STATUS "FunshiMCP: correo SMTP con la libcurl del sistema (${CURL_VERSION_STRING})")
    elseif(WIN32)
        set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
        set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
        set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
        set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
        set(BUILD_LIBCURL_DOCS OFF CACHE BOOL "" FORCE)
        set(BUILD_MISC_DOCS OFF CACHE BOOL "" FORCE)
        set(ENABLE_CURL_MANUAL OFF CACHE BOOL "" FORCE)
        set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
        set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
        set(CURL_USE_LIBPSL OFF CACHE BOOL "" FORCE)
        set(CURL_USE_LIBSSH2 OFF CACHE BOOL "" FORCE)
        set(CURL_ZLIB OFF CACHE STRING "" FORCE)
        set(CURL_BROTLI OFF CACHE STRING "" FORCE)
        set(CURL_ZSTD OFF CACHE STRING "" FORCE)
        set(USE_NGHTTP2 OFF CACHE BOOL "" FORCE)
        set(USE_LIBIDN2 OFF CACHE BOOL "" FORCE)
        set(CURL_DISABLE_LDAP ON CACHE BOOL "" FORCE)
        foreach(_p DICT FILE FTP GOPHER IMAP MQTT POP3 RTSP SMB TELNET TFTP WEBSOCKETS)
            set(CURL_DISABLE_${_p} ON CACHE BOOL "" FORCE)
        endforeach()
        set(CURL_STATIC_CRT ON CACHE BOOL "" FORCE)
        FetchContent_Declare(funshi_curl
            GIT_REPOSITORY https://github.com/curl/curl.git
            GIT_TAG ${FUNSHI_MCP_CURL_TAG}
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(funshi_curl)
        set(FUNSHI_MCP_CON_CURL ON)
        set(FUNSHI_MCP_CURL_TARGET CURL::libcurl_static)
        if(NOT TARGET CURL::libcurl_static)
            set(FUNSHI_MCP_CURL_TARGET libcurl_static)
        endif()
        message(STATUS "FunshiMCP: correo SMTP con libcurl estatica (Schannel)")
    elseif(FUNSHI_MCP_CORREO STREQUAL "ON")
        message(FATAL_ERROR "FUNSHI_MCP_CORREO=ON pero no se encontro libcurl (instala libcurl4-openssl-dev)")
    else()
        message(STATUS "FunshiMCP: sin libcurl; el correo solo puede salir por FUNSHI_MCP_COMANDO_CORREO")
    endif()
endif()
