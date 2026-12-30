cmake_minimum_required(VERSION 3.21)
project(Speedometer CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "ViceHook plugins are x64 only")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed

set(VICEHOOK_SDK "" CACHE PATH "The ViceHook SDK folder, the one with inc, lib and compat in it")
set(KEROSENE_ADDON "" CACHE PATH "The folder with kerosene_addon.h in it")
if(NOT EXISTS "${VICEHOOK_SDK}/inc/main.h" OR NOT EXISTS "${KEROSENE_ADDON}/kerosene_addon.h")
  message(FATAL_ERROR "Say where they are: -DVICEHOOK_SDK=... -DKEROSENE_ADDON=...")
endif()

add_library(Speedometer SHARED src/plugin.cpp src/host.cpp src/pads.cpp src/config.cpp src/source.cpp src/dial.cpp src/craft.cpp src/canvas.cpp src/overlay.cpp src/gamemem.cpp src/panel.cpp src/page.cpp)
set_target_properties(Speedometer PROPERTIES OUTPUT_NAME vicespeedo SUFFIX ".asi")
target_include_directories(Speedometer PRIVATE src "${VICEHOOK_SDK}/inc" "${KEROSENE_ADDON}")
target_link_libraries(Speedometer PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib" d2d1 dwrite gdi32 user32 hid setupapi)

# Keeps the mod up to date
target_sources(Speedometer PRIVATE updater/updater.cpp updater/live.cpp updater/toast.cpp)
target_include_directories(Speedometer PRIVATE updater)
target_link_libraries(Speedometer PRIVATE bcrypt)

# The row in the game's pause menu (VISE 0.9.8 and newer): a file apart, not needed by the rest.
add_library(SpeedometerMenu SHARED pause/entry.cpp pause/abi.cpp)
target_include_directories(SpeedometerMenu SYSTEM PRIVATE "${VICEHOOK_SDK}/compat/vise")
set_target_properties(SpeedometerMenu PROPERTIES OUTPUT_NAME vicespeedomenu SUFFIX ".asi")

foreach(t Speedometer SpeedometerMenu)
  target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${t} PRIVATE /W4 /WX /utf-8 /MP)
endforeach()
