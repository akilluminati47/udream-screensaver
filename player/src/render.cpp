#include "render.h"
#include "build_info.h"   // UDREAM_TOOLS_DIR, written by build.ps1
#include "config.h"
#include <shlobj.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdlib>
#include <vector>

namespace {

bool Exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::string ReadSmallFile(const std::wstring &path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string s(64 * 1024, '\0');
    DWORD n = 0;
    ReadFile(h, s.data(), DWORD(s.size()), &n, nullptr);
    CloseHandle(h);
    s.resize(n);
    return s;
}

// Written whole or not at all: a temp file swapped in (the batch may read it at any moment).
bool WriteSmallFile(const std::wstring &path, const std::string &text) {
    CreateDirectoryW(DataDir().c_str(), nullptr);
    CreateDirectoryW((DataDir() + L"\\Render").c_str(), nullptr);
    const std::wstring tmp = path + L".new";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok = WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size();
    CloseHandle(h);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

void AppendUtf8(std::string &out, unsigned cp) {
    if (cp < 0x80) out += char(cp);
    else if (cp < 0x800) out += {char(0xC0 | cp >> 6), char(0x80 | (cp & 0x3F))};
    else if (cp < 0x10000) out += {char(0xE0 | cp >> 12), char(0x80 | (cp >> 6 & 0x3F)), char(0x80 | (cp & 0x3F))};
    else out += {char(0xF0 | cp >> 18), char(0x80 | (cp >> 12 & 0x3F)), char(0x80 | (cp >> 6 & 0x3F)), char(0x80 | (cp & 0x3F))};
}

// Flat JSON from sheephd.py (json.dumps, ASCII): "key": "text" or "key": number. Text comes back as UTF-8
// (json.dumps writes other characters as \uXXXX, an app's name in Japanese for one).
bool JsonValue(const std::string &j, const char *key, std::string &out) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = j.find(k);
    if (p == std::string::npos) return false;
    p = j.find(':', p + k.size());
    if (p == std::string::npos) return false;
    p = j.find_first_not_of(" \t\r\n", p + 1);
    if (p == std::string::npos) return false;
    out.clear();
    if (j[p] == '"') {
        for (size_t i = p + 1; i < j.size() && j[i] != '"'; i++) {
            if (j[i] != '\\' || i + 1 >= j.size()) { out += j[i]; continue; }
            const char e = j[++i];
            if (e == 'u' && i + 4 < j.size()) {
                unsigned cp = unsigned(strtoul(j.substr(i + 1, 4).c_str(), nullptr, 16));
                i += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < j.size() && j[i + 1] == '\\' && j[i + 2] == 'u') {
                    const unsigned lo = unsigned(strtoul(j.substr(i + 3, 4).c_str(), nullptr, 16));
                    if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                }
                AppendUtf8(out, cp);
            } else {
                out += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e;
            }
        }
        return true;
    }
    const size_t e = j.find_first_of(",}\r\n", p);
    out = j.substr(p, e - p);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return true;
}

std::wstring Wide(const std::string &s) {
    if (s.empty()) return {};
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}

std::wstring ToolsDir();

// The batch's process: alive, and Python from uDream's render folder (Windows reuses ids: an old one in
// status.json may belong to someone's own Python by now). Dev builds run the project's Python: any python.
bool ProcessAlive(DWORD pid) {
    if (!pid) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD code = 0;
    wchar_t name[MAX_PATH];
    DWORD size = MAX_PATH;
    bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE && QueryFullProcessImageNameW(h, 0, name, &size) &&
                 _wcslwr_s(name, MAX_PATH) == 0 && wcsstr(name, L"python");
    CloseHandle(h);
    if (alive && !*UDREAM_TOOLS_DIR) {
        std::wstring want = ToolsDir() + L"\\python\\python.exe";
        _wcslwr_s(want.data(), want.size() + 1);
        alive = want == name;
    }
    return alive;
}

// sheephd.py holds this mutex while a batch runs, for every user on the PC (another user's batch can't be opened:
// access denied still means it's there).
bool BatchLockHeld() {
    HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, L"Global\\uDreamRender");
    if (m) { CloseHandle(m); return true; }
    return GetLastError() == ERROR_ACCESS_DENIED;
}

std::wstring ToolsDir() {
    if (*UDREAM_TOOLS_DIR) return UDREAM_TOOLS_DIR;   // dev build: the project's tools
    PWSTR p = nullptr;
    std::wstring dir = L"C:\\Program Files";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &p))) dir = p;
    CoTaskMemFree(p);
    return dir + L"\\uDream Screensaver\\render";
}

std::wstring RenderFile(const wchar_t *name) { return DataDir() + L"\\Render\\" + name; }

// Finished dreams: gen=id=first=last.avi in Dreams, and their size together.
int CountDreams(unsigned long long &bytes) {
    bytes = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((DataDir() + L"\\Dreams\\*=*=*=*.avi").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int n = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        n++;
        bytes += (unsigned long long(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

bool OnPath(const wchar_t *exe) {
    wchar_t found[MAX_PATH];
    if (!SearchPathW(nullptr, exe, nullptr, MAX_PATH, found, nullptr)) return false;
    _wcslwr_s(found);
    return !wcsstr(found, L"\\windowsapps\\");   // the Store's "python.exe" only offers to install it
}

bool AnyMatch(const std::wstring &pattern) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return true;
}

// What the render needs that isn't there, as render-batch.cmd and sheephd.py look for it: uDream's own copies
// beside the render (the setup installs them), else installed ones. And OpenCL, from the GPU driver.
std::wstring Missing() {
    wchar_t local[MAX_PATH] = L"", sys[MAX_PATH] = L"";
    GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    GetSystemDirectoryW(sys, MAX_PATH);
    const std::wstring tools = ToolsDir();
    std::vector<const wchar_t *> miss;
    if (!Exists(tools + L"\\fractorium\\EmberAnimate.exe") &&
        !Exists(L"C:\\Program Files\\Fractorium\\emberanimate.exe") &&
        !Exists(L"C:\\Program Files (x86)\\Fractorium\\emberanimate.exe") && !OnPath(L"emberanimate.exe"))
        miss.push_back(L"Fractorium");
    if (!Exists(tools + L"\\python\\python.exe") && !Exists(L"C:\\Python314\\python.exe") && !OnPath(L"py.exe") &&
        !OnPath(L"python.exe"))
        miss.push_back(L"Python");
    if (!Exists(tools + L"\\ffmpeg.exe") && !OnPath(L"ffmpeg.exe") &&
        !AnyMatch(std::wstring(local) + L"\\Microsoft\\WinGet\\Packages\\Gyan.FFmpeg*"))
        miss.push_back(L"FFmpeg");
    if (!Exists(std::wstring(sys) + L"\\OpenCL.dll")) miss.push_back(L"a GPU driver with OpenCL");
    std::wstring s;
    for (size_t i = 0; i < miss.size(); i++)
        s += (i == 0 ? L"" : i + 1 == miss.size() ? L" and " : L", ") + std::wstring(miss[i]);
    return s;
}

const wchar_t *kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t *kRunValue = L"uDream render";

}  // namespace

std::wstring RenderLogPath() { return RenderFile(L"render.log"); }

RenderStatus ReadRenderStatus() {
    RenderStatus s;
    s.ready = Exists(ToolsDir() + L"\\sheephd.py") && Exists(ToolsDir() + L"\\render-batch.cmd");
    s.paused = Exists(RenderFile(L"PAUSE"));
    s.have = CountDreams(s.dreamBytes);
    ULARGE_INTEGER avail{};
    if (GetDiskFreeSpaceExW((DataDir() + L"\\").c_str(), &avail, nullptr, nullptr)) s.freeBytes = avail.QuadPart;
    const std::string g = ReadSmallFile(RenderFile(L"GOAL"));
    if (!g.empty() && isdigit((unsigned char)g[0])) s.goal = atoi(g.c_str());
    s.turbo = ReadSmallFile(RenderFile(L"QUALITY")).rfind("turbo", 0) == 0;
    const std::string gpu = ReadSmallFile(RenderFile(L"GPU"));
    if (!gpu.empty() && isdigit((unsigned char)gpu[0])) s.gpuChoice = atoi(gpu.c_str());
    const std::string j = ReadSmallFile(RenderFile(L"status.json"));
    if (j.empty()) {
        s.missing = Missing();
        return s;
    }
    std::string v;
    if (JsonValue(j, "pid", v)) s.pid = DWORD(atol(v.c_str()));
    s.running = BatchLockHeld() || ProcessAlive(s.pid);
    if (!s.running) s.missing = Missing();
    if (JsonValue(j, "state", v)) s.state = Wide(v);
    if (JsonValue(j, "clip", v)) s.clip = Wide(v);
    if (JsonValue(j, "kind", v)) s.kind = Wide(v);
    if (JsonValue(j, "reason", v)) s.reason = Wide(v);
    if (JsonValue(j, "frame", v)) s.frame = atoi(v.c_str());
    if (JsonValue(j, "frames", v)) s.frames = atoi(v.c_str());
    if (JsonValue(j, "failed", v)) s.failed = atoi(v.c_str());
    if (JsonValue(j, "flock", v)) s.flock = atoi(v.c_str());
    if (JsonValue(j, "eta_hours", v) && v != "null") s.etaHours = atof(v.c_str());
    if (JsonValue(j, "sec_per_frame", v) && v != "null") s.secPerFrame = atof(v.c_str());
    if (JsonValue(j, "gpu_auto", v) && v != "null") s.gpuAuto = atoi(v.c_str());
    if (JsonValue(j, "gpus", v)) {   // "name|name"
        for (size_t a = 0; a <= v.size();) {
            const size_t b = std::min(v.find('|', a), v.size());
            if (b > a) s.gpus.push_back(Wide(v.substr(a, b - a)));
            a = b + 1;
        }
    }
    return s;
}

bool StartRender(std::wstring &error) {
    const RenderStatus s = ReadRenderStatus();
    const std::wstring tools = ToolsDir();
    if (!s.ready) { error = L"The render tools aren't in " + tools; return false; }
    DeleteFileW(RenderFile(L"PAUSE").c_str());
    DeleteFileW(RenderFile(L"STOP").c_str());
    if (s.running) return true;
    wchar_t comspec[MAX_PATH] = L"cmd.exe";
    GetEnvironmentVariableW(L"ComSpec", comspec, MAX_PATH);
    std::wstring cmd = Format(L"\"%s\" /c \"\"%s\\render-batch.cmd\"\"", comspec, tools.c_str());
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
                        nullptr, tools.c_str(), &si, &pi)) {
        error = Format(L"Couldn't start the render (error %lu)", GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

void SetRenderPaused(bool paused) {
    if (!paused) DeleteFileW(RenderFile(L"PAUSE").c_str());
    else WriteSmallFile(RenderFile(L"PAUSE"), "");
}

void SetRenderGoal(int goal) { WriteSmallFile(RenderFile(L"GOAL"), std::to_string(goal < 0 ? 0 : goal)); }

void SetRenderQuality(bool turbo) { WriteSmallFile(RenderFile(L"QUALITY"), turbo ? "turbo" : "best"); }

void SetRenderGpu(int index) { WriteSmallFile(RenderFile(L"GPU"), index < 0 ? std::string("auto") : std::to_string(index)); }

void StopRender() {
    DeleteFileW(RenderFile(L"PAUSE").c_str());   // a paused batch has to wake up to see STOP
    WriteSmallFile(RenderFile(L"STOP"), "");
}

void KillRender(DWORD pid) {
    if (!ProcessAlive(pid)) return;
    std::vector<DWORD> kill{pid};   // the batch, then the jobs it started (EmberAnimate, ffmpeg) and theirs
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        std::vector<PROCESSENTRY32W> all;
        PROCESSENTRY32W pe{sizeof pe};
        for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) all.push_back(pe);
        CloseHandle(snap);
        for (size_t i = 0; i < kill.size(); i++)
            for (const auto &e : all)
                if (e.th32ParentProcessID == kill[i] && e.th32ProcessID != kill[i]) kill.push_back(e.th32ProcessID);
    }
    for (size_t i = kill.size(); i-- > 0;) {   // children first
        if (HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, kill[i])) {
            TerminateProcess(h, 1);
            CloseHandle(h);
        }
    }
    DeleteFileW(RenderFile(L"STOP").c_str());
}

bool AutoStartEnabled() {
    wchar_t buf[1024];
    DWORD size = sizeof buf;
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS;
}

void SetAutoStart(bool on) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    if (on) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring v = Format(L"\"%s\" /render", exe);
        RegSetValueExW(k, kRunValue, 0, REG_SZ, (const BYTE *)v.c_str(), DWORD((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, kRunValue);
    }
    RegCloseKey(k);
}
