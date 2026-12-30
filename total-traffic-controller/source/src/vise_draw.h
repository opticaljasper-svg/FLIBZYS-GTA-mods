// What VISE hands a drawing function (its public header, sdk/include/vise.h, MIT License, Copyright (c) 2026 letilav0).
#pragma once
#include "vise_host.h"

namespace vise {

struct Draw {
    uint32_t size;
    void* context;
    float width, height;
    void(__cdecl* rect)(void*, float x, float y, float w, float h, float r, float g, float b, float a, float rounding);
    void(__cdecl* outline)(void*, float x, float y, float w, float h, float r, float g, float b, float a, float rounding, float thickness);
    void(__cdecl* line)(void*, float x1, float y1, float x2, float y2, float r, float g, float b, float a, float thickness);
    void(__cdecl* text)(void*, float x, float y, Text text, float scale, float r, float g, float b, float a, int32_t align);
    void(__cdecl* measure)(void*, Text text, float scale, float* w, float* h);
    // Only when size covers it (1.8):
    void(__cdecl* textPx)(void*, float x, float y, Text text, float px, int32_t weight, float r, float g, float b, float a, int32_t align);
};

}  // namespace vise
