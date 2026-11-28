cmake_minimum_required(VERSION 3.21)

project(FreeCameraSFSE LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Dependencies (see README.md): CommonLibSF and the SFSE sources, by default in external/.
set(COMMONLIB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/commonlibsf" CACHE PATH "CommonLibSF checkout")
set(SFSE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/sfse" CACHE PATH "SFSE source checkout")

set(COMMONLIB_SHARED_SOURCES
    ${COMMONLIB_ROOT}/lib/commonlib-shared/src/REL/IDDB.cpp
    ${COMMONLIB_ROOT}/lib/commonlib-shared/src/REL/Offset2ID.cpp
    ${COMMONLIB_ROOT}/lib/commonlib-shared/src/REL/Utility.cpp
    ${COMMONLIB_ROOT}/lib/commonlib-shared/src/REL/Version.cpp
    ${COMMONLIB_ROOT}/lib/commonlib-shared/src/REX/FModule.cpp
    ${COMMONLIB_ROOT}/lib/commonlib-shared/src/REX/REX.cpp
    ${COMMONLIB_ROOT}/lib/commonlib-shared/src/REX/W32.cpp
)

set(COMMONLIB_RE_SOURCES
    ${COMMONLIB_ROOT}/src/RE/A/Array.cpp
    ${COMMONLIB_ROOT}/src/RE/B/BSLock.cpp
    ${COMMONLIB_ROOT}/src/RE/O/Object.cpp
    ${COMMONLIB_ROOT}/src/RE/T/TypeInfo.cpp
    ${COMMONLIB_ROOT}/src/RE/V/Variable.cpp
)

set(PLUGIN_SOURCES
    src/commonlib_rex_log.cpp
    src/free_camera.cpp
    src/logger.cpp
    src/plugin.cpp
)

add_library(FreeCameraSFSE SHARED
    ${PLUGIN_SOURCES}
    ${COMMONLIB_SHARED_SOURCES}
    ${COMMONLIB_RE_SOURCES}
)

target_include_directories(FreeCameraSFSE PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${SFSE_ROOT}"
    "${COMMONLIB_ROOT}/include"
    "${COMMONLIB_ROOT}/lib/commonlib-shared/include"
)

target_compile_definitions(FreeCameraSFSE PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

target_link_libraries(FreeCameraSFSE PRIVATE
    advapi32
    bcrypt
    d3d11
    d3dcompiler
    dbghelp
    dxgi
    ole32
    shell32
    user32
    version
    ws2_32
)

if(MSVC)
    target_compile_options(FreeCameraSFSE PRIVATE
        /bigobj
        /permissive-
        /FI"SFSE/Impl/PCH.h"
    )
    target_link_options(FreeCameraSFSE PRIVATE
        "/DEF:${CMAKE_CURRENT_SOURCE_DIR}/exports.def"
    )
endif()

set_target_properties(FreeCameraSFSE PROPERTIES
    OUTPUT_NAME "FreeCameraSFSE"
)
