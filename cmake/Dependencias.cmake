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

set(FUNSHI_MCP_MOTOR_TAG "v0.6.3" CACHE STRING "Tag de FunshiEngineOpenGL")
set(FUNSHI_MCP_MOTOR_VERSION "0.6.3" CACHE STRING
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

add_library(funshi_mcp_motor STATIC
    ${_funshi_motor_src}/Configuracion/ProjectManager.cpp
    ${_funshi_motor_src}/Configuracion/Proyecto/ArchivoProyecto.cpp
    ${_funshi_motor_src}/Configuracion/Proyecto/ImportarProyecto.cpp
    ${_funshi_motor_src}/Configuracion/ProjectPaths.cpp
    ${_funshi_motor_src}/Configuracion/UbicacionMotor.cpp
    ${_funshi_motor_src}/Diagnosticos/RegistroDiagnosticos.cpp
    ${_funshi_motor_src}/ExcepcionesCPP/RuntimeException.cpp)
target_include_directories(funshi_mcp_motor PUBLIC ${_funshi_motor_src})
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
