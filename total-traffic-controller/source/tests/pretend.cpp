// Stands in for totaltrafficcontroller.asi in the menu's test: only what the menu asks.
static int g_going, g_opened, g_cancelled;
extern "C" {
__declspec(dllexport) int __cdecl vice_traffic_pause_open() { return g_opened++, 1; }
__declspec(dllexport) int __cdecl vice_traffic_pause_frame() { return g_going; }
__declspec(dllexport) int __cdecl vice_traffic_pause_cancel() { return g_cancelled++, 1; }
__declspec(dllexport) int __cdecl vice_traffic_pause_pad() { return 0; }
__declspec(dllexport) void __cdecl pretend(int going) { g_going = going; }
__declspec(dllexport) int __cdecl opened() { return g_opened; }
__declspec(dllexport) int __cdecl cancelled() { return g_cancelled; }
}
