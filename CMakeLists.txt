cmake_minimum_required(VERSION 3.25)

project(OLang
    VERSION 0.1.0
    LANGUAGES CXX
)

# Emit compile_commands.json for clangd / IDE tooling (first-class with Ninja).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Enforce C++20 with standard flags (-std=c++20 rather than -std=gnu++20).
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Optional GPU executor toggle (CPU-only builds stay the default).
option(OLANG_ENABLE_CUDA "Build optional CUDA GPU executor" OFF)

if(OLANG_ENABLE_CUDA)
    message(FATAL_ERROR
        "OLANG_ENABLE_CUDA=ON is a stub right now. "
        "The CUDA GPU executor will be wired up in Stage 2 via "
        "enable_language(CUDA), find_package(CUDAToolkit REQUIRED), "
        "and CMAKE_CUDA_ARCHITECTURES."
    )
endif()

# Shared warning flags as an INTERFACE target so they apply only to our code
# (linked PRIVATE) and do not leak into third-party dependencies like GoogleTest.
add_library(olang_warnings INTERFACE)
target_compile_options(olang_warnings
    INTERFACE
        $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>
)

# Automatically discover runtime .cpp files under src/.
# CONFIGURE_DEPENDS asks Ninja to re-check this glob before building so new or
# deleted files trigger a CMake reconfigure automatically.
file(GLOB_RECURSE OLANG_RUNTIME_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
# Exclude the CLI entry point so main() is not linked into the library or tests.
list(REMOVE_ITEM OLANG_RUNTIME_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
)

if(NOT OLANG_RUNTIME_SOURCES)
    message(FATAL_ERROR "No runtime source files found under src/ (excluding src/main.cpp).")
endif()

# Core CPU runtime library (scheduler, lifecycle, replay; no GPU/tensor headers).
add_library(olang_runtime STATIC ${OLANG_RUNTIME_SOURCES})
target_include_directories(olang_runtime
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(olang_runtime PUBLIC cxx_std_20)
target_link_libraries(olang_runtime PRIVATE olang_warnings)

# CLI executable.
add_executable(olang_cli
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
)
target_link_libraries(olang_cli
    PRIVATE
        olang_runtime
        olang_warnings
)

# CTest + GoogleTest integration.
# include(CTest) defines the BUILD_TESTING option (default ON) and calls enable_testing().
include(CTest)

if(BUILD_TESTING)
    file(GLOB_RECURSE OLANG_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*_test.cpp"
    )

    if(OLANG_TEST_SOURCES)
        # Prefer a pre-installed system GoogleTest (offline & fast).
        # Otherwise download a pinned release via FetchContent.
        find_package(GTest QUIET)
        if(NOT GTest_FOUND)
            include(FetchContent)
            set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
            set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
            FetchContent_Declare(
                googletest
                GIT_REPOSITORY https://github.com/google/googletest.git
                GIT_TAG v1.15.2
            )
            FetchContent_MakeAvailable(googletest)
        endif()

        add_executable(olang_tests ${OLANG_TEST_SOURCES})
        target_link_libraries(olang_tests
            PRIVATE
                olang_runtime
                olang_warnings
                GTest::gtest_main
        )

        # Register each TEST(Suite, Case) individually with CTest.
        include(GoogleTest)
        gtest_discover_tests(olang_tests)
    endif()
endif()
