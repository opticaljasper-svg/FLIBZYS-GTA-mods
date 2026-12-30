cmake_minimum_required(VERSION 3.21)
project(TotalTraffic CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "ViceHook plugins are x64 only")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed

set(VICEHOOK_SDK "" CACHE PATH "The ViceHook SDK folder, the one with inc, lib and compat in it")
set(KEROSENE_ADDON "" CACHE PATH "The folder with kerosene_addon.h in it")
if(NOT EXISTS "${VICEHOOK_SDK}/inc/main.h" OR NOT EXISTS "${KEROSENE_ADDON}/kerosene_addon.h")
  message(FATAL_ERROR "Say where they are: -DVICEHOOK_SDK=... -DKEROSENE_ADDON=...")
endif()

add_library(TotalTraffic SHARED src/groups.cpp src/plugin.cpp src/panel.cpp src/overlay.cpp src/canvas.cpp src/gamemem.cpp src/pads.cpp)
set_target_properties(TotalTraffic PROPERTIES OUTPUT_NAME totaltrafficcontroller SUFFIX ".asi")
target_link_libraries(TotalTraffic PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib" user32 gdi32 d2d1 dwrite hid setupapi)

# Keeps the mod up to date
target_sources(TotalTraffic PRIVATE updater/updater.cpp updater/live.cpp updater/toast.cpp)
target_include_directories(TotalTraffic PRIVATE updater)
target_link_libraries(TotalTraffic PRIVATE bcrypt)

# The row in the game's pause menu (VISE 0.9.8 and newer): a file apart, not needed by the rest.
add_library(TotalTrafficMenu SHARED pause/entry.cpp pause/abi.cpp)
target_include_directories(TotalTrafficMenu SYSTEM PRIVATE "${VICEHOOK_SDK}/compat/vise")
target_link_libraries(TotalTrafficMenu PRIVATE user32)
set_target_properties(TotalTrafficMenu PROPERTIES OUTPUT_NAME totaltrafficcontrollermenu SUFFIX ".asi")

# The same source against a pretend game, and the menu file against a pretend VISE.
add_executable(TotalTrafficTests tests/tests.cpp src/groups.cpp src/plugin.cpp src/panel.cpp src/overlay.cpp src/canvas.cpp src/gamemem.cpp src/pads.cpp)
target_compile_definitions(TotalTrafficTests PRIVATE VICEHOOK_BUILDING VT_TESTS)
target_link_libraries(TotalTrafficTests PRIVATE user32 gdi32 d2d1 dwrite hid setupapi)
add_executable(TotalTrafficMenuTests tests/menu.cpp)
target_link_libraries(TotalTrafficMenuTests PRIVATE user32)

foreach(t TotalTraffic TotalTrafficTests)
  target_include_directories(${t} PRIVATE src "${VICEHOOK_SDK}/inc" "${KEROSENE_ADDON}" updater)
endforeach()
foreach(t TotalTraffic TotalTrafficMenu TotalTrafficTests TotalTrafficMenuTests)
  target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${t} PRIVATE /W4 /WX /utf-8 /MP)
endforeach()

target_compile_options(TotalTrafficTests PRIVATE /EHs /EHc-)  # the pretend scriptWait ends a run with an exception

add_library(PretendMod SHARED tests/pretend.cpp)
target_include_directories(PretendMod PRIVATE src)
set_target_properties(PretendMod PROPERTIES OUTPUT_NAME totaltrafficcontroller SUFFIX ".asi" RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/Release/pretend" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/pretend-lib")
