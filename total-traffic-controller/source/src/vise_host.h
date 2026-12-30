// The part of VISE's plugin interface (1.5 and newer) that a row in the game's pause menu needs. Written from its public
// header, sdk/include/vise.h of github.com/letilav0/VISE (MIT License, Copyright (c) 2026 letilav0).
#pragma once
#include <cstddef>
#include <cstdint>

namespace vise {

struct Text {
    const char* data;
    size_t size;
};
struct Handle {
    uint32_t id, generation;
};
struct Command {  // of the pause menu, while a page of ours is open
    uint32_t size, kind;
    uint64_t event;
    void *router, *what;
};
using Selected = int32_t(__cdecl*)(void* user, Handle entry);
using Commanded = int32_t(__cdecl*)(void* user, Handle entry, const Command* command);
using Drawn = void(__cdecl*)(void* user, const void* draw);
struct Entry {
    uint32_t size, flags;  // flags 0: in the VISE Plugins list
    Text label;
    Selected selected;
    Commanded commanded;
    void* user;
};
static_assert(sizeof(Entry) == 48);

struct Host {
    uint32_t size;
    uint16_t major, minor;
    void* context;
    void(__cdecl* log)(void* context, int level, Text message);
    void* others1[16];  // register_tick to script_wait
    int(__cdecl* register_hud)(void* context, Drawn draw, void* user, Handle* out);
    int(__cdecl* unregister_hud)(void* context, Handle hud);
    void* others2[2];  // register_key, unregister_key
    int(__cdecl* register_pause_entry)(void* context, const Entry* entry, Handle* out);
    int(__cdecl* unregister_pause_entry)(void* context, Handle entry);
    int(__cdecl* set_pause_page_active)(void* context, Handle entry, int32_t active);
    int(__cdecl* return_to_pause_entry)(void* context, Handle entry);
};
static_assert(offsetof(Host, register_hud) == 152 && sizeof(Host) == 216);  // pause/abi.cpp compares all of it with VISE's own header

struct Info {
    uint32_t size;
    uint16_t major, minor;
    Text name, version, author;
};
static_assert(sizeof(Info) == 56);

}  // namespace vise
