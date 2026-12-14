cmake_minimum_required(VERSION 3.20)

project(Mineclone LANGUAGES C CXX)

set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GL_VERSION_MAJOR 4)
set(GL_VERSION_MINOR 3)

include(FetchContent)

file(
    GLOB_RECURSE GAME_SOURCES
    CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/*.c"
    "${CMAKE_SOURCE_DIR}/src/*.cpp"
)

add_executable(
    ${PROJECT_NAME}
    ${GAME_SOURCES}
)

# ============================================================
# Release optimizations
# ============================================================

include(CheckIPOSupported)

option(MINECLONE_FAST_MATH "Enable unsafe floating-point optimizations" OFF)

# IPO enables link-time optimization (LTO).
check_ipo_supported(
    RESULT IPO_SUPPORTED
    OUTPUT IPO_ERROR
    LANGUAGES C CXX
)

if(IPO_SUPPORTED)
    set_property(
        TARGET ${PROJECT_NAME}
        PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE
    )
    message(STATUS "Release LTO: enabled")
else()
    message(WARNING "Release LTO unavailable: ${IPO_ERROR}")
endif()

# Explicit optimization flags for GCC and Clang.
target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<AND:$<CONFIG:Release>,$<COMPILE_LANG_AND_ID:C,GNU,Clang>>:-O3>
    $<$<AND:$<CONFIG:Release>,$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>>:-O3>
)

# Native builds: optimize for the machine compiling the code.
if(NOT EMSCRIPTEN AND NOT MINGW)
    target_compile_options(${PROJECT_NAME} PRIVATE
        $<$<AND:$<CONFIG:Release>,$<COMPILE_LANG_AND_ID:C,GNU,Clang>>:-march=native>
        $<$<AND:$<CONFIG:Release>,$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>>:-march=native>
    )
endif()

# Optional unsafe floating-point transformations.
if(MINECLONE_FAST_MATH)
    target_compile_options(${PROJECT_NAME} PRIVATE
        $<$<AND:$<CONFIG:Release>,$<COMPILE_LANG_AND_ID:C,GNU,Clang>>:-ffast-math>
        $<$<AND:$<CONFIG:Release>,$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>>:-ffast-math>
    )
endif()

# Emscripten-specific release linker optimizations.
if(EMSCRIPTEN)
    target_link_options(${PROJECT_NAME} PRIVATE
        $<$<CONFIG:Release>:-O3>
        $<$<CONFIG:Release>:-sASSERTIONS=0>
    )
endif()


target_compile_definitions(
    ${PROJECT_NAME}
    PRIVATE
        BUILD_TYPE_DEBUG=0
        BUILD_TYPE_RELWITHDEBINFO=1
        BUILD_TYPE_RELEASE=2
        BUILD_TYPE_MINSIZEREL=3
        PROJECT_NAME="${PROJECT_NAME}"
        SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

if (EXISTS "${CMAKE_SOURCE_DIR}/.developer.txt")
    target_compile_definitions(
        ${PROJECT_NAME}
        PRIVATE
            DEVELOPER_BUILD=1
            MC_JAR_DIR="${CMAKE_SOURCE_DIR}"
    )
else()
    target_compile_definitions(
        ${PROJECT_NAME}
        PRIVATE
            DEVELOPER_BUILD=0
            MC_JAR_DIR="."
    )
endif()

target_compile_definitions(
    ${PROJECT_NAME}
    PRIVATE
        BUILD_TYPE=$<IF:$<CONFIG:Debug>,0,$<IF:$<CONFIG:RelWithDebInfo>,1,$<IF:$<CONFIG:Release>,2,$<IF:$<CONFIG:MinSizeRel>,3,-1>>>>
        BUILD_TYPE_STR="$<CONFIG>"
)

find_package(SDL3 CONFIG REQUIRED COMPONENTS SDL3-static)
find_package(glm CONFIG REQUIRED)
find_package(minizip-ng CONFIG REQUIRED)
find_package(Stb REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(qjs CONFIG REQUIRED)

FetchContent_Declare(
    glad
    GIT_REPOSITORY https://github.com/Dav1dde/glad.git
    GIT_TAG        658f48e72aee3c6582e80b05ac0f8787a64fe6bb #v2.0.6
    GIT_PROGRESS   TRUE
    SOURCE_SUBDIR  cmake
)
FetchContent_Declare(
    cmakerc
    GIT_REPOSITORY https://github.com/vector-of-bool/cmrc.git
    GIT_TAG        2.0.1
    GIT_SHALLOW    TRUE
)

set(FASTNOISE2_TOOLS OFF CACHE BOOL "" FORCE)
set(FASTNOISE2_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    FastNoise2
    GIT_REPOSITORY https://github.com/Auburn/FastNoise2.git
    GIT_TAG        v0.10.0-alpha # Or use 'main' for the latest commits
)
FetchContent_MakeAvailable(glad cmakerc FastNoise2)

file(
    GLOB_RECURSE GAME_ASSETS
    CONFIGURE_DEPENDS
    RELATIVE "${CMAKE_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/assets/*"
)

cmrc_add_resource_library(
    game_assets
    NAMESPACE assets
    WHENCE "${CMAKE_SOURCE_DIR}"
    ${GAME_ASSETS}
)

glad_add_library(
    glad_gl_core
    STATIC
    REPRODUCIBLE
    LOADER
    API gl:core=${GL_VERSION_MAJOR}.${GL_VERSION_MINOR}
)

target_link_libraries(
    ${PROJECT_NAME}
    PRIVATE
        SDL3::SDL3-static
        glad_gl_core
        game_assets
        glm::glm
        MINIZIP::minizip-ng
        nlohmann_json::nlohmann_json
        FastNoise
        qjs
)


target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_SOURCE_DIR}/src/"
    ${Stb_INCLUDE_DIRS}
)

if(NOT EMSCRIPTEN)
    find_package(OpenGL REQUIRED)

    target_link_libraries(
        ${PROJECT_NAME}
        PRIVATE
            OpenGL::GL
    )
endif()

if(WIN32)
    target_link_options(MyGame PRIVATE
        -static-libgcc
        -static-libstdc++
    )

    set_target_properties(
        ${PROJECT_NAME}
        PROPERTIES
            WIN32_EXECUTABLE TRUE
    )
endif()

if(EMSCRIPTEN)
    set_target_properties(
        ${PROJECT_NAME}
        PROPERTIES
            SUFFIX ".html"
    )

    target_compile_options(
        ${PROJECT_NAME}
        PRIVATE
            "-fexceptions"
    )

    target_link_options(
        ${PROJECT_NAME}
        PRIVATE
            "-sUSE_WEBGL2=1"
            "-sALLOW_MEMORY_GROWTH=1"
            "-sWASM=1"
            "-fexceptions"
            "-sASSERTIONS=1"
            "--shell-file"
            "${CMAKE_SOURCE_DIR}/.web/shell.html"
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        GL_VERSION_MAJOR=3
        GL_VERSION_MINOR=0
    )
else()
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        GL_VERSION_MAJOR=${GL_VERSION_MAJOR}
        GL_VERSION_MINOR=${GL_VERSION_MINOR}
        DO_GL_DEBUG=1
    )
endif()
