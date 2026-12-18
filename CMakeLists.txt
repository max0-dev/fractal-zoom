cmake_minimum_required(VERSION 3.25)
project(fractal_zoom LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- Dependencies (provided by vcpkg in manifest mode, see vcpkg.json) ------
find_package(glfw3 CONFIG REQUIRED)
find_package(glad CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(mpfr REQUIRED IMPORTED_TARGET mpfr)
find_package(Threads REQUIRED)

add_executable(fractal_zoom
    src/main.cpp
)

target_link_libraries(fractal_zoom PRIVATE
    glfw glad::glad imgui::imgui PkgConfig::mpfr Threads::Threads)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(fractal_zoom PRIVATE -Wall -Wextra -Wpedantic)
    # Release: optimise for the machine we build on (the reference orbit and
    # BLA table builder are CPU hot loops).
    target_compile_options(fractal_zoom PRIVATE $<$<CONFIG:Release>:-O3 -march=native>)
endif()
