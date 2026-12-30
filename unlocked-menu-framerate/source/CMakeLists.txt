cmake_minimum_required(VERSION 3.21)
project(MenuFramerate CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "ViceHook plugins are x64 only")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(VICEHOOK_SDK "" CACHE PATH "The ViceHook SDK folder, the one with inc and lib in it")
if(NOT EXISTS "${VICEHOOK_SDK}/inc/main.h")
  message(FATAL_ERROR "Say where the ViceHook SDK is: -DVICEHOOK_SDK=...")
endif()

add_library(MenuFramerate SHARED src/plugin.cpp src/cap.cpp)
set_target_properties(MenuFramerate PROPERTIES OUTPUT_NAME menuframerate SUFFIX ".asi")
target_include_directories(MenuFramerate PRIVATE src "${VICEHOOK_SDK}/inc")
target_link_libraries(MenuFramerate PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib")

# Keeps the mod up to date
target_sources(MenuFramerate PRIVATE updater/updater.cpp updater/live.cpp updater/toast.cpp)
target_include_directories(MenuFramerate PRIVATE updater)
target_link_libraries(MenuFramerate PRIVATE bcrypt)
target_compile_definitions(MenuFramerate PRIVATE TOAST_NO_NATIVES)  # it calls none of the game's functions

# The raising and putting back, against a pretend cap
add_executable(MenuFramerateTests tests/tests.cpp src/cap.cpp)
target_include_directories(MenuFramerateTests PRIVATE src)

foreach(t MenuFramerate MenuFramerateTests)
  target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${t} PRIVATE /W4 /WX /utf-8 /MP)
endforeach()
