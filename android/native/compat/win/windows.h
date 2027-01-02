#pragma once
// The few things of Windows that the map generator (src/routegen) asks for, so that its sources build for Android as they
// are: threads' priorities, where the program is, text written on a picture. Done in gen/win.cpp. Only the generator has
// this folder in its include path; on a PC the real windows.h is read.
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <iterator>
#include <string>
#include <thread>

using BYTE = std::uint8_t;
using WORD = std::uint16_t;
using DWORD = std::uint32_t;
using UINT = std::uint32_t;
using LONG = std::int32_t;
using BOOL = int;
using HRESULT = std::int32_t;
using HANDLE = void*;
using COLORREF = DWORD;
using ULONGLONG = std::uint64_t;
#define FALSE 0
#define TRUE 1
#define MAX_PATH 260
#define CP_UTF8 65001
#define CP_ACP 0
#define SUCCEEDED(h) ((h) >= 0)
#define FAILED(h) ((h) < 0)
#define S_OK 0
#define E_FAIL (-1)
#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(-1))
enum { THREAD_PRIORITY_BELOW_NORMAL = -1, THREAD_PRIORITY_LOWEST = -2, THREAD_PRIORITY_NORMAL = 0, COINIT_MULTITHREADED = 0, CLSCTX_INPROC_SERVER = 1 };
enum : DWORD { GENERIC_READ = 0x80000000u, GENERIC_WRITE = 0x40000000u, CREATE_ALWAYS = 2, FILE_FLAG_NO_BUFFERING = 0, FILE_FLAG_WRITE_THROUGH = 0, FILE_FLAG_DELETE_ON_CLOSE = 0,
               MEM_COMMIT = 1, MEM_RESERVE = 2, MEM_RELEASE = 4, PAGE_READWRITE = 4, MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_WRITE_THROUGH = 8, MOVEFILE_COPY_ALLOWED = 2 };

inline HANDLE GetCurrentThread() { return nullptr; }
DWORD GetCurrentThreadId();
BOOL SetThreadPriority(HANDLE, int priority);
inline void Sleep(DWORD ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline HRESULT CoInitializeEx(void*, DWORD) { return S_OK; }
inline void CoUninitialize() {}
DWORD GetLastError();
DWORD GetModuleFileNameW(void*, wchar_t* out, DWORD n); // where the app keeps its assets
inline DWORD GetEnvironmentVariableW(const wchar_t*, wchar_t*, DWORD) { return 0; }
BOOL MoveFileExW(const char* from, const char* to, DWORD flags);
int MultiByteToWideChar(UINT, DWORD, const char* s, int n, wchar_t* out, int room);
int WideCharToMultiByte(UINT, DWORD, const wchar_t* s, int n, char* out, int room, const char*, BOOL*);
DWORD GetCurrentProcessId();
void SetLastError(DWORD);
DWORD FormatMessageW(DWORD, const void*, DWORD code, DWORD, wchar_t* out, DWORD n, void*);
enum : DWORD { FORMAT_MESSAGE_FROM_SYSTEM = 1, FORMAT_MESSAGE_IGNORE_INSERTS = 2, PROCESS_QUERY_LIMITED_INFORMATION = 1, STILL_ACTIVE = 259 };
inline ULONGLONG GetTickCount64() { return static_cast<ULONGLONG>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
// (only this program works on its maps: another one is never found)
struct FILETIME { DWORD dwLowDateTime, dwHighDateTime; };
inline HANDLE GetCurrentProcess() { return reinterpret_cast<HANDLE>(1); }
inline HANDLE OpenProcess(DWORD, BOOL, DWORD) { return nullptr; }
inline BOOL GetExitCodeProcess(HANDLE, DWORD*) { return 0; }
BOOL GetProcessTimes(HANDLE, FILETIME* made, FILETIME*, FILETIME*, FILETIME*);

using HMODULE = void*;
enum : DWORD { LOAD_LIBRARY_SEARCH_SYSTEM32 = 0x800 };
inline HMODULE LoadLibraryExW(const wchar_t*, HANDLE, DWORD) { return nullptr; }
inline void* GetProcAddress(HMODULE, const char*) { return nullptr; }

// names of countries, and the capitals of a word
#define LOCALE_NAME_INVARIANT L""
#define LOCALE_NAME_USER_DEFAULT nullptr
enum : DWORD { LCMAP_UPPERCASE = 1, LCMAP_LINGUISTIC_CASING = 2, LOCALE_SENGLISHCOUNTRYNAME = 1, LOCALE_SISO3166CTRYNAME = 2, GEOCLASS_NATION = 16, GEO_ISO2 = 4 };
using GEOID = LONG;
using LCTYPE = DWORD;
int LCMapStringEx(const wchar_t* locale, DWORD, const wchar_t* s, int n, wchar_t* out, int room, void*, void*, int);
int GetLocaleInfoEx(const wchar_t* locale, LCTYPE, wchar_t* out, int n);
inline GEOID GetUserGeoID(DWORD) { return 1; }
int GetGeoInfoW(GEOID, DWORD, wchar_t* out, int n, WORD);
// (measuring how fast the disk writes: not here)
inline void* VirtualAlloc(void*, std::size_t, DWORD, DWORD) { return nullptr; }
inline BOOL VirtualFree(void*, std::size_t, DWORD) { return 1; }
inline HANDLE CreateFileW(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE) { return INVALID_HANDLE_VALUE; }
inline BOOL WriteFile(HANDLE, const void*, DWORD, DWORD*, void*) { return 0; }
inline BOOL CloseHandle(HANDLE) { return 1; }

// ---- text on a picture ----
struct WinObject;
struct WinPaper;
using HGDIOBJ = WinObject*;
using HFONT = WinObject*;
using HBITMAP = WinObject*;
using HDC = WinPaper*;
struct SIZE { LONG cx, cy; };
struct RECT { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
struct XFORM { float eM11, eM12, eM21, eM22, eDx, eDy; };
struct TEXTMETRICW { LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading; };
struct FIXED { WORD fract; short value; };
struct MAT2 { FIXED eM11, eM12, eM21, eM22; };
struct GLYPHMETRICS { UINT gmBlackBoxX, gmBlackBoxY; POINT gmptGlyphOrigin; short gmCellIncX, gmCellIncY; };
struct BITMAPINFOHEADER { DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression; DWORD biSizeImage; };
struct BITMAPINFO { BITMAPINFOHEADER bmiHeader; };
enum { LF_FACESIZE = 32, FW_NORMAL = 400, FW_SEMIBOLD = 600, FW_BOLD = 700, DEFAULT_CHARSET = 1, OUT_DEFAULT_PRECIS = 0, OUT_TT_PRECIS = 4, CLIP_DEFAULT_PRECIS = 0, ANTIALIASED_QUALITY = 4, DEFAULT_PITCH = 0, FF_DONTCARE = 0,
       BI_RGB = 0, DIB_RGB_COLORS = 0, TRANSPARENT = 1, GM_ADVANCED = 2, GGI_MARK_NONEXISTING_GLYPHS = 1, GGO_METRICS = 0, TA_LEFT = 0, TA_BASELINE = 24,
       DT_SINGLELINE = 32, DT_VCENTER = 4, DT_LEFT = 0, DT_END_ELLIPSIS = 0x8000, DT_NOPREFIX = 0x800 };
#define GDI_ERROR 0xFFFFFFFFu
constexpr COLORREF RGB(int r, int g, int b) { return static_cast<COLORREF>((r & 255) | (g & 255) << 8 | (b & 255) << 16); }
HDC CreateCompatibleDC(HDC);
void DeleteDC(HDC);
HFONT CreateFontW(int height, int, int, int, int weight, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, const wchar_t* face);
HBITMAP CreateDIBSection(HDC, const BITMAPINFO*, UINT, void** bits, HANDLE, DWORD);
HGDIOBJ SelectObject(HDC, HGDIOBJ);
BOOL DeleteObject(HGDIOBJ);
BOOL GetTextExtentPoint32W(HDC, const wchar_t*, int, SIZE*);
int GetTextFaceW(HDC, int, wchar_t*);
DWORD GetGlyphIndicesW(HDC, const wchar_t*, int, WORD*, DWORD);
BOOL GetTextMetricsW(HDC, TEXTMETRICW*);
DWORD GetGlyphOutlineW(HDC, UINT c, UINT, GLYPHMETRICS*, DWORD, void*, const MAT2*);
BOOL TextOutW(HDC, int x, int y, const wchar_t*, int);
int DrawTextW(HDC, const wchar_t*, int, RECT*, UINT);
COLORREF SetTextColor(HDC, COLORREF);
UINT SetTextAlign(HDC, UINT);
int SetGraphicsMode(HDC, int);
BOOL SetWorldTransform(HDC, const XFORM*);
inline int SetBkMode(HDC, int) { return 1; }
inline void GdiFlush() {}
