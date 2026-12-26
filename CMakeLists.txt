cmake_minimum_required(VERSION 3.20)
project(HashPeek VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    # Static CRT so HashPeek.dll has zero external VC++ redistributable dependencies
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W4 /utf-8 /EHsc)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# Shared hashing engine static library
add_library(hash_engine STATIC
    src/hash_engine.cpp
    src/hash_engine.h
)
target_link_libraries(hash_engine PUBLIC bcrypt)

# Windows Explorer Shell Extension DLL
add_library(HashPeek SHARED
    src/shell_ext.cpp
    src/shell_ext.h
    src/prop_page.cpp
    src/prop_page.h
    src/settings.cpp
    src/settings.h
    src/resource.h
    src/HashPeek.rc
    src/HashPeek.def
)
target_link_libraries(HashPeek PRIVATE
    hash_engine
    comctl32
    comdlg32
    shell32
    shlwapi
    ole32
    uuid
    advapi32
    user32
    gdi32
)
set_target_properties(HashPeek PROPERTIES
    OUTPUT_NAME "HashPeek"
    PREFIX ""
)

# CLI & test runner executable
add_executable(HashPeekCLI
    src/cli_main.cpp
)
target_link_libraries(HashPeekCLI PRIVATE hash_engine)
