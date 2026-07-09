cmake_minimum_required(VERSION 3.16)
project(crshock_player CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)

add_executable(crshock_player src/main.cpp src/fmv.cpp src/level.cpp src/game.cpp src/sprite.cpp)
target_compile_options(crshock_player PRIVATE -Wall -Wextra)
target_link_libraries(crshock_player PRIVATE PkgConfig::SDL3)
