// No code: src/vise_host.h and vise_draw.h against VISE's own header, so a wrong slot doesn't compile.
#include <cstddef>
#include <type_traits>

#include <vise.h>

#include "../src/vise_draw.h"

#define SAME_PLACE(ours, theirs) static_assert(offsetof(vise::Host, ours) == offsetof(vise_host_api_v1, theirs))
SAME_PLACE(size, size);
SAME_PLACE(major, abi_major);
SAME_PLACE(minor, abi_minor);
SAME_PLACE(context, ctx);
SAME_PLACE(log, log);
SAME_PLACE(others1, register_tick);
SAME_PLACE(register_hud, register_hud);
SAME_PLACE(unregister_hud, unregister_hud);
SAME_PLACE(register_pause_entry, register_pause_entry);
SAME_PLACE(unregister_pause_entry, unregister_pause_entry);
SAME_PLACE(set_pause_page_active, set_pause_page_active);
SAME_PLACE(return_to_pause_entry, return_to_pause_entry);
static_assert(sizeof(vise::Entry) == sizeof(vise_pause_entry_desc_v1) && offsetof(vise::Entry, label) == offsetof(vise_pause_entry_desc_v1, label));
static_assert(offsetof(vise::Entry, selected) == offsetof(vise_pause_entry_desc_v1, on_select) && offsetof(vise::Entry, user) == offsetof(vise_pause_entry_desc_v1, user));
static_assert(sizeof(vise::Command) == sizeof(vise_pause_command_v1) && sizeof(vise::Info) == sizeof(vise_plugin_info_v1));
static_assert(sizeof(vise::Handle) == sizeof(vise_handle_t) && sizeof(vise::Text) == sizeof(vise_str_view_t));
#define SAME_DRAW(ours, theirs) static_assert(offsetof(vise::Draw, ours) == offsetof(vise_draw_api_v1, theirs))
SAME_DRAW(size, size);
SAME_DRAW(context, ctx);
SAME_DRAW(width, viewport_width);
SAME_DRAW(height, viewport_height);
SAME_DRAW(rect, draw_rect);
SAME_DRAW(outline, draw_rect_outline);
SAME_DRAW(line, draw_line);
SAME_DRAW(text, draw_text);
SAME_DRAW(measure, measure_text);
SAME_DRAW(textPx, draw_text_px);
