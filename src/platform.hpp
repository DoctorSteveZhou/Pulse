#pragma once
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include "data.hpp"

namespace pulse {
template<size_t N, class... Args>
int format(wchar_t (&dst)[N], const wchar_t* fmt, Args... args) {
    int n = _snwprintf_s(dst, N, _TRUNCATE, fmt, args...);
    dst[N-1] = 0;
    return n;
}
template<size_t N>
void copyText(wchar_t (&dst)[N], const wchar_t* s) {
    lstrcpynW(dst, s ? s : L"", int(N));
}
inline double monotime() {
    LARGE_INTEGER v{}, f{};
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&v);
    return double(v.QuadPart) / double(f.QuadPart);
}
template<class T> void release(T*& p) { if (p) p->Release(); p = nullptr; }
} // namespace pulse
