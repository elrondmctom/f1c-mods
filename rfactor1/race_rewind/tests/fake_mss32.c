/* Stand-in for the sound library in test_rewind.exe: a lock, and whether a stream has ended. */
#include <windows.h>
static CRITICAL_SECTION cs; static int depth;
__declspec(dllexport) void WINAPI AIL_lock(void) { EnterCriticalSection(&cs); ++depth; }
__declspec(dllexport) void WINAPI AIL_unlock(void) { --depth; LeaveCriticalSection(&cs); }
__declspec(dllexport) int WINAPI AIL_stream_status(const int *s) { return s[2] ? 2 : 4; }    /* done, playing */
__declspec(dllexport) int __cdecl lock_depth(void) { return depth; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) { (void)h; (void)r; if (why == DLL_PROCESS_ATTACH) InitializeCriticalSection(&cs); return TRUE; }
