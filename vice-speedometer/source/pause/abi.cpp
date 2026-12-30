// No code: src/vise_host.h against VISE's own header, so a wrong slot doesn't compile.
#include <cstddef>
#include <type_traits>

#include <vise.h>

#include "../src/vise_host.h"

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
