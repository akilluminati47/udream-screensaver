// uDream Screensaver: shared includes and helpers.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_6.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using Microsoft::WRL::ComPtr;

double Now();                                   // seconds, QueryPerformanceCounter
void OpenLog(const std::wstring &path);
void CloseLog();
void Log(const wchar_t *fmt, ...);              // no-op unless a log is open
std::wstring Format(const wchar_t *fmt, ...);
