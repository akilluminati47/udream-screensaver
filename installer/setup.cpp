// setup.cpp - the uDream Screensaver installer, updater and uninstaller (one small exe, one Windows prompt).
// Forked from uAndroid Webcam's setup: same window, pages and payload format.
//
//   uDream-Setup.exe                       install, or update in place over an installed copy
//   uninstall.exe /uninstall               remove it (Apps & features runs this)
//   ... /quiet                             no window: defaults (shortcuts, use as screen saver)
//   ... /preview=<page>                    show a page only: new, older, uptodate, newer, finished, remove, removed
//
// A screen saver lives in System32, so this runs as administrator (manifest) and installs for every user:
//   C:\Program Files\uDream Screensaver\uDream.exe   the settings window (Start menu, desktop)
//   C:\Windows\System32\uDream.scr                   the same program, as the screen saver Windows lists
//   C:\Program Files\uDream Screensaver\render\      the GPU render (sheephd.py, run by the settings window)
// Dreams, settings and the render's files live in one place every user shares, %ProgramData%\uDream:
// uDream.ini, Dreams\ (the HD renders) and Render\. The app writes them; updates keep them.
//
// The app's files are appended to this exe by build_release.py: one LZMS-compressed blob
// (Windows' own Compression API), then a 32-byte trailer:
//   u64 offset, u64 compressed size, u64 raw size, "UDRSETUP"
// The blob is "UDRPACK1", then per file: u32 name length, UTF-8 name ('/'), u64 size, bytes.
// Names under data/ go to %ProgramData%\uDream instead (the flock's genomes), and only where missing.

#include <windows.h>
#include <aclapi.h>
#include <commctrl.h>
#include <compressapi.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <gdiplus.h>

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <string>
#include <vector>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "cabinet.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

#ifndef APP_VERSION
#define APP_VERSION L"dev"
#endif

static const wchar_t* APP = L"uDream Screensaver";
static const wchar_t* EXE = L"uDream.exe";
static const wchar_t* SCR = L"uDream.scr";
static const wchar_t* SITE = L"https://udream-screensaver.pages.dev/";
static const wchar_t* UNINSTALL_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\uDreamScreensaver";
static const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* RUN_NAME = L"uDream render";
static const wchar_t* DESKTOP_KEY = L"Control Panel\\Desktop";

// ------------------------------------------------------------------ small helpers

static std::wstring Known(REFKNOWNFOLDERID id)
{
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p)))
        out = p;
    CoTaskMemFree(p);
    return out;
}

static std::wstring System32()
{
    wchar_t buf[MAX_PATH];
    UINT n = GetSystemDirectoryW(buf, MAX_PATH);     // 64-bit setup: the real System32
    return std::wstring(buf, n);
}

static std::wstring InstallDir() { return Known(FOLDERID_ProgramFiles) + L"\\" + APP; }
static std::wstring DataDir() { return Known(FOLDERID_ProgramData) + L"\\uDream"; }
static std::wstring ScrPath() { return System32() + L"\\" + SCR; }
static std::wstring DesktopLink() { return Known(FOLDERID_Desktop) + L"\\" + APP + L".lnk"; }
static std::wstring StartLink() { return Known(FOLDERID_CommonPrograms) + L"\\" + APP + L".lnk"; }

static bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static std::wstring Lower(std::wstring s)
{
    for (auto& c : s)
        c = (wchar_t)towlower(c);
    return s;
}

static std::wstring SelfPath()
{
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return std::wstring(buf, n);
}

static std::wstring Parent(const std::wstring& p)
{
    size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? p : p.substr(0, i);
}

static std::wstring FileName(const std::wstring& p) { return p.substr(p.find_last_of(L"\\/") + 1); }

// Every step and its result go to %TEMP%\uDream setup.log
static void Log(const wchar_t* fmt, ...)
{
    wchar_t msg[2048], line[2200], tmp[MAX_PATH];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(msg, _TRUNCATE, fmt, ap);
    va_end(ap);
    SYSTEMTIME t;
    GetLocalTime(&t);
    _snwprintf_s(line, _TRUNCATE, L"%04d-%02d-%02d %02d:%02d:%02d.%03d  %s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour,
                 t.wMinute, t.wSecond, t.wMilliseconds, msg);
    GetTempPathW(MAX_PATH, tmp);
    std::wstring path = std::wstring(tmp) + L"uDream setup.log";
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return;
    char utf8[6600];
    int n = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, (int)sizeof(utf8), nullptr, nullptr);
    DWORD wrote = 0;
    if (n > 1)
        WriteFile(f, utf8, (DWORD)(n - 1), &wrote, nullptr);
    CloseHandle(f);
}

static void MakeDirs(const std::wstring& dir)
{
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
}

// Deletes a folder and everything in it; files in use are left (they go at the next update).
static void DeleteTree(const std::wstring& dir)
{
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            std::wstring name = f.cFileName;
            if (name == L"." || name == L"..")
                continue;
            std::wstring path = dir + L"\\" + name;
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                DeleteTree(path);
            else
            {
                SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(path.c_str());
            }
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

// A file a running program holds can't be deleted, but it can be moved: into Temp, gone at the next restart.
static void DeleteOrMoveAway(const std::wstring& path)
{
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    if (DeleteFileW(path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND)
        return;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring to = std::wstring(tmp) + L"uDream-old-" + std::to_wstring(GetTickCount64()) + L"-" + FileName(path);
    if (MoveFileExW(path.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING))
        MoveFileExW(to.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
}

static std::wstring RegString(HKEY root, const wchar_t* key, const wchar_t* name)
{
    wchar_t buf[2048];
    DWORD size = sizeof(buf);
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
        return L"";
    return buf;
}

static void SetString(HKEY k, const wchar_t* name, const std::wstring& v)
{
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
}

static void SetDword(HKEY k, const wchar_t* name, DWORD v)
{
    RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
}

static LSTATUS DeleteRunValue(const wchar_t* name)
{
    HKEY k;
    LSTATUS s = RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &k);
    if (s == ERROR_SUCCESS)
    {
        s = RegDeleteValueW(k, name);
        RegCloseKey(k);
    }
    return s;
}

// ------------------------------------------------------------------ the screen saver choice

static std::wstring CurrentScreenSaver() { return RegString(HKEY_CURRENT_USER, DESKTOP_KEY, L"SCRNSAVE.EXE"); }

static bool IsCurrent(const wchar_t* scrName)
{
    std::wstring cur = Lower(CurrentScreenSaver());
    return !cur.empty() && FileName(cur) == Lower(scrName);
}

// SCRNSAVE.EXE takes the path as it is: no quotes (Windows would not find a quoted one).
static void UseAsScreenSaver(bool on)
{
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, DESKTOP_KEY, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS)
        return;
    if (on)
    {
        SetString(k, L"SCRNSAVE.EXE", ScrPath());
        SetString(k, L"ScreenSaveActive", L"1");
    }
    else
        RegDeleteValueW(k, L"SCRNSAVE.EXE");
    RegCloseKey(k);
    SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, on, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    Log(L"screen saver %s: %s", on ? L"set" : L"cleared", CurrentScreenSaver().c_str());
}

// ------------------------------------------------------------------ running copies

template <typename F> static void ForEachProcess(F&& visit)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
    {
        if (pe.th32ProcessID == GetCurrentProcessId())
            continue;
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE,
                               pe.th32ProcessID);
        if (!p)
            continue;
        wchar_t buf[MAX_PATH * 2];
        DWORD n = (DWORD)std::size(buf);
        if (QueryFullProcessImageNameW(p, 0, buf, &n))
            visit(p, std::wstring(buf, n));
        CloseHandle(p);
    }
    CloseHandle(snap);
}

// The settings window or a running screen saver: they keep nothing unsaved.
static void EndRunning()
{
    std::wstring dir = Lower(InstallDir()) + L"\\";
    ForEachProcess([&](HANDLE p, const std::wstring& path) {
        std::wstring l = Lower(path);
        if (l.rfind(dir, 0) == 0 || FileName(l) == Lower(SCR))
        {
            Log(L"ending %s", path.c_str());
            TerminateProcess(p, 0);
            WaitForSingleObject(p, 3000);
        }
    });
}

// The render (python sheephd.py, started by the settings window): asked to stop through Render\STOP, which
// it does within a second; ended, with the jobs it started, if it hasn't after a few. Its finished frames stay.
// True if it was running (an update starts it again after Finish).
static bool StopRender()
{
    std::wstring render = DataDir() + L"\\Render";
    HANDLE f = CreateFileW((render + L"\\status.json").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE |
                           FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    char buf[4096] = {};
    DWORD got = 0;
    ReadFile(f, buf, sizeof(buf) - 1, &got, nullptr);
    CloseHandle(f);
    const char* at = strstr(buf, "\"pid\":");
    DWORD pid = at ? (DWORD)atol(at + 6) : 0;
    HANDLE p = pid ? OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!p)
        return false;
    wchar_t name[MAX_PATH];
    DWORD n = MAX_PATH;
    const std::wstring ours = Lower(InstallDir()) + L"\\render\\";   // uDream's own Python, not someone's
    if (!QueryFullProcessImageNameW(p, 0, name, &n) || Lower(name).rfind(ours, 0) != 0 ||
        WaitForSingleObject(p, 0) == WAIT_OBJECT_0)
    {
        CloseHandle(p);   // not the render (an old pid used again), or it has ended
        return false;
    }
    HANDLE stop = CreateFileW((render + L"\\STOP").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (stop != INVALID_HANDLE_VALUE)
        CloseHandle(stop);
    DWORD wait = WaitForSingleObject(p, 6000);
    Log(L"render %lu: %s", pid, wait == WAIT_OBJECT_0 ? L"stopped" : L"ending it");
    if (wait != WAIT_OBJECT_0)
    {
        std::vector<DWORD> kill{pid};
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE)
        {
            std::vector<PROCESSENTRY32W> all;
            PROCESSENTRY32W pe{sizeof(pe)};
            for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
                all.push_back(pe);
            CloseHandle(snap);
            for (size_t i = 0; i < kill.size(); i++)
                for (const auto& e : all)
                    if (e.th32ParentProcessID == kill[i] && e.th32ProcessID != kill[i])
                        kill.push_back(e.th32ProcessID);
        }
        for (size_t i = kill.size(); i-- > 0;)
            if (HANDLE k = OpenProcess(PROCESS_TERMINATE, FALSE, kill[i]))
            {
                TerminateProcess(k, 1);
                CloseHandle(k);
            }
        DeleteFileW((render + L"\\STOP").c_str());
    }
    CloseHandle(p);
    return true;
}

// %ProgramData%\uDream: every user's screen saver, settings window and render write here, so Users may change
// what's inside (ProgramData itself only lets each one change what they made).
static void MakeDataDir()
{
    std::wstring data = DataDir();
    MakeDirs(data);
    PSID users = nullptr;
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_USERS, 0, 0, 0, 0, 0, 0, &users))
        return;
    EXPLICIT_ACCESSW ea{};
    ea.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE;
    ea.grfAccessMode = GRANT_ACCESS;
    ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    ea.Trustee.ptstrName = (LPWSTR)users;
    PACL old = nullptr, acl = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    DWORD r = GetNamedSecurityInfoW(data.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &old,
                                    nullptr, &sd);
    if (r == ERROR_SUCCESS)
        r = SetEntriesInAclW(1, &ea, old, &acl);
    if (r == ERROR_SUCCESS)
        r = SetNamedSecurityInfoW(data.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr);
    Log(L"data folder %s: Users may change -> %lu", data.c_str(), r);
    LocalFree(acl);
    LocalFree(sd);
    FreeSid(users);
}

// ------------------------------------------------------------------ the payload

struct Trailer { uint64_t offset, packed, raw; char magic[8]; };

static bool ReadPayload(std::vector<BYTE>& raw, std::wstring& err)
{
    HANDLE f = CreateFileW(SelfPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
    {
        err = L"cannot read the installer";
        return false;
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    Trailer t{};
    LARGE_INTEGER at;
    at.QuadPart = size.QuadPart - (LONGLONG)sizeof(t);
    DWORD got = 0;
    bool ok = size.QuadPart > (LONGLONG)sizeof(t) && SetFilePointerEx(f, at, nullptr, FILE_BEGIN) &&
              ReadFile(f, &t, sizeof(t), &got, nullptr) && got == sizeof(t) &&
              memcmp(t.magic, "UDRSETUP", 8) == 0 && t.offset + t.packed + sizeof(t) == (uint64_t)size.QuadPart;
    std::vector<BYTE> packed;
    if (ok)
    {
        packed.resize((size_t)t.packed);
        at.QuadPart = (LONGLONG)t.offset;
        ok = SetFilePointerEx(f, at, nullptr, FILE_BEGIN) &&
             ReadFile(f, packed.data(), (DWORD)packed.size(), &got, nullptr) && got == packed.size();
    }
    CloseHandle(f);
    if (!ok)
    {
        err = L"this copy has no app inside (damaged download?)";
        return false;
    }
    DECOMPRESSOR_HANDLE d = nullptr;
    raw.resize((size_t)t.raw);
    SIZE_T out = 0;
    ok = CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &d) &&
         Decompress(d, packed.data(), packed.size(), raw.data(), raw.size(), &out) && out == raw.size();
    if (d)
        CloseDecompressor(d);
    if (!ok || raw.size() < 8 || memcmp(raw.data(), "UDRPACK1", 8) != 0)
    {
        err = L"the app inside the installer is damaged";
        return false;
    }
    return true;
}

// The installer exe without its payload: what goes in as uninstall.exe.
static bool WriteUninstaller(const std::wstring& to)
{
    std::wstring self = SelfPath();
    HANDLE f = CreateFileW(self.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    Trailer t{};
    LARGE_INTEGER at;
    at.QuadPart = size.QuadPart - (LONGLONG)sizeof(t);
    DWORD got = 0;
    uint64_t stub = (uint64_t)size.QuadPart;
    if (SetFilePointerEx(f, at, nullptr, FILE_BEGIN) && ReadFile(f, &t, sizeof(t), &got, nullptr) &&
        got == sizeof(t) && memcmp(t.magic, "UDRSETUP", 8) == 0)
        stub = t.offset;
    std::vector<BYTE> bytes((size_t)stub);
    at.QuadPart = 0;
    bool ok = SetFilePointerEx(f, at, nullptr, FILE_BEGIN) &&
              ReadFile(f, bytes.data(), (DWORD)bytes.size(), &got, nullptr) && got == bytes.size();
    CloseHandle(f);
    if (!ok)
        return false;
    HANDLE o = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (o == INVALID_HANDLE_VALUE)
        return false;
    ok = WriteFile(o, bytes.data(), (DWORD)bytes.size(), &got, nullptr) && got == bytes.size();
    CloseHandle(o);
    return ok;
}

// ------------------------------------------------------------------ shortcuts and registry

// Both shortcuts open the settings window (uDream.exe /c).
static void Shortcut(const std::wstring& link, bool want, const wchar_t* args = L"/c",
                     const wchar_t* about = L"uDream Screensaver settings")
{
    if (!want)
    {
        DeleteFileW(link.c_str());
        return;
    }
    std::wstring dir = InstallDir(), exe = dir + L"\\" + EXE;
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl))))
        return;
    sl->SetPath(exe.c_str());
    sl->SetArguments(args);
    sl->SetWorkingDirectory(dir.c_str());
    sl->SetIconLocation(exe.c_str(), 0);
    sl->SetDescription(about);
    MakeDirs(Parent(link));
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf))))
    {
        pf->Save(link.c_str(), TRUE);
        pf->Release();
    }
    sl->Release();
}

static void RegisterUninstall(const std::wstring& dir, DWORD kb)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr))
        return;
    std::wstring un = L"\"" + dir + L"\\uninstall.exe\" /uninstall";
    SetString(k, L"DisplayName", APP);
    SetString(k, L"DisplayVersion", APP_VERSION);
    SetString(k, L"Publisher", L"akilluminati47");
    SetString(k, L"DisplayIcon", dir + L"\\" + EXE + L",0");
    SetString(k, L"InstallLocation", dir);
    SetString(k, L"UninstallString", un);
    SetString(k, L"QuietUninstallString", un + L" /quiet");
    SetString(k, L"URLInfoAbout", SITE);
    SetDword(k, L"NoModify", 1);
    SetDword(k, L"NoRepair", 1);
    SetDword(k, L"EstimatedSize", kb);
    RegCloseKey(k);
}

// ------------------------------------------------------------------ install / uninstall work

struct Progress
{
    std::atomic<int> percent{0};
    CRITICAL_SECTION lock;
    std::wstring text;
    HWND notify = nullptr;
    Progress() { InitializeCriticalSection(&lock); }
    void Say(const std::wstring& s, int pct = -1)
    {
        EnterCriticalSection(&lock);
        text = s;
        LeaveCriticalSection(&lock);
        if (pct >= 0)
            percent = pct;
        if (notify)
            PostMessageW(notify, WM_APP + 1, 0, 0);
    }
    std::wstring Text()
    {
        EnterCriticalSection(&lock);
        std::wstring s = text;
        LeaveCriticalSection(&lock);
        return s;
    }
};

static Progress g_progress;
static bool g_wasRendering = false;   // an update stopped the render: Finish starts it again

// Returns an empty string on success, else what went wrong.
static std::wstring DoInstall()
{
    std::wstring dir = InstallDir();
    Log(L"--- install %s to %s and %s", APP_VERSION, dir.c_str(), ScrPath().c_str());
    MakeDirs(dir);
    g_progress.Say(L"Closing uDream...", 2);
    g_wasRendering = StopRender();   // asked first, so the dream it's on keeps its frames; started again at Finish
    EndRunning();
    MakeDataDir();

    g_progress.Say(L"Unpacking...", 6);
    std::vector<BYTE> raw;
    std::wstring err;
    if (!ReadPayload(raw, err))
        return err;

    size_t at = 8, total = raw.size();
    while (at < total)
    {
        if (at + 4 > total)
            return L"the app inside the installer is damaged";
        uint32_t n;
        memcpy(&n, raw.data() + at, 4);
        at += 4;
        if (at + n + 8 > total)
            return L"the app inside the installer is damaged";
        int wn = MultiByteToWideChar(CP_UTF8, 0, (const char*)raw.data() + at, (int)n, nullptr, 0);
        std::wstring name(wn, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, (const char*)raw.data() + at, (int)n, name.data(), wn);
        at += n;
        uint64_t size;
        memcpy(&size, raw.data() + at, 8);
        at += 8;
        if (at + size > total || name.find(L"..") != std::wstring::npos || name.empty() || name[0] == L'/')
            return L"the app inside the installer is damaged";
        for (auto& c : name)
            if (c == L'/')
                c = L'\\';
        const bool data = name.rfind(L"data\\", 0) == 0;   // the flock's genomes: the user's, once there
        std::wstring path = data ? DataDir() + name.substr(4) : dir + L"\\" + name;
        if (data && Exists(path))
        {
            at += (size_t)size;
            continue;
        }
        MakeDirs(Parent(path));
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE)
            return L"could not write " + name + L" (in use?)";
        DWORD wrote = 0;
        BOOL ok = size == 0 || WriteFile(f, raw.data() + at, (DWORD)size, &wrote, nullptr);
        CloseHandle(f);
        if (!ok || wrote != size)
            return L"could not write " + name + L" (disk full?)";
        at += (size_t)size;
        g_progress.Say(L"Installing...", 8 + (int)(80.0 * at / total));
    }
    // the screen saver Windows lists: the same program, in System32
    g_progress.Say(L"Adding the screen saver...", 90);
    std::wstring scr = ScrPath();
    if (Exists(scr) && !DeleteFileW(scr.c_str()))
        DeleteOrMoveAway(scr);
    if (!CopyFileW((dir + L"\\" + EXE).c_str(), scr.c_str(), FALSE))
        return L"could not write " + scr + L" (" + std::to_wstring(GetLastError()) + L")";
    if (!WriteUninstaller(dir + L"\\uninstall.exe"))
        return L"could not write uninstall.exe";
    RegisterUninstall(dir, (DWORD)(total / 1024));
    Log(L"files written, Apps entry there: %d", (int)!RegString(HKEY_LOCAL_MACHINE, UNINSTALL_KEY,
                                                                L"DisplayVersion").empty());
    Shortcut(StartLink(), true);
    Shortcut(DesktopLink(), true);
    if (IsCurrent(SCR))
        UseAsScreenSaver(true);         // an update keeps it the screen saver
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, StartLink().c_str(), nullptr);
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW, DesktopLink().c_str(), nullptr);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    g_progress.Say(L"Done.", 100);
    return L"";
}

static bool g_removeData = false;
static std::wstring g_uninstallNote;

static void LogDelete(const wchar_t* what, const std::wstring& path)
{
    if (!Exists(path))
    {
        Log(L"%s: none", what);
        return;
    }
    BOOL ok = DeleteFileW(path.c_str());
    DWORD err = ok ? 0 : GetLastError();
    Log(L"%s: delete %s -> %s (%lu)", what, path.c_str(), ok ? L"ok" : L"FAILED", err);
}

static void RemoveEntries()
{
    LSTATUS s = RegDeleteTreeW(HKEY_LOCAL_MACHINE, UNINSTALL_KEY);
    Log(L"Apps entry: delete -> %ld", s);
    s = DeleteRunValue(RUN_NAME);
    Log(L"render at sign-in: delete -> %ld", s);
}

static std::wstring DoUninstall()
{
    std::wstring dir = InstallDir(), data = DataDir();
    Log(L"--- uninstall (setup %s) from %s, delete dreams and settings: %d", APP_VERSION, dir.c_str(), (int)g_removeData);
    g_progress.Say(L"Closing uDream...", 5);
    StopRender();
    EndRunning();
    DeleteTree(data + L"\\Render\\work");   // half-rendered frames, ~2 GB a dream: never worth keeping
    Log(L"render frames %s\\Render\\work: %s", data.c_str(), Exists(data + L"\\Render\\work") ? L"FILES LEFT" : L"removed");
    RemoveEntries();
    LogDelete(L"Desktop shortcut", DesktopLink());
    LogDelete(L"Start menu entry", StartLink());
    g_progress.Say(L"Removing the screen saver...", 30);
    if (IsCurrent(SCR))
        UseAsScreenSaver(false);
    DeleteOrMoveAway(ScrPath());
    Log(L"screen saver %s: %s", ScrPath().c_str(), Exists(ScrPath()) ? L"LEFT" : L"removed");

    g_progress.Say(L"Removing files...", 60);
    for (int i = 0; i < 6 && Exists(dir); i++)
    {
        if (i)
        {
            Sleep(500);
            EndRunning();
        }
        DeleteTree(dir);
    }
    bool left = Exists(dir);
    Log(L"app folder %s: %s", dir.c_str(), left ? L"FILES LEFT (in use)" : L"removed");
    if (left)
        g_uninstallNote = L"Some files were in use and stay in " + dir + L". Delete that folder later.";
    if (g_removeData)
    {
        g_progress.Say(L"Deleting dreams...", 80);
        DeleteTree(data);
        Log(L"dreams and settings %s: %s", data.c_str(), Exists(data) ? L"FILES LEFT" : L"removed");
    }
    else
        Log(L"dreams and settings kept in %s", data.c_str());
    g_progress.Say(L"Done.", 100);
    return L"";
}

// ------------------------------------------------------------------ the window

enum Page { Welcome, Working, Finished, Failed, AskRemove, Removed };
enum State { NotInstalled, Older, UpToDate, Newer, NoVersion };

static HINSTANCE g_inst;
static HWND g_wnd, g_icon, g_title, g_state, g_text, g_check[3], g_bar, g_status, g_ok, g_extra, g_cancel;
static HFONT g_font, g_big;
static UINT g_dpi = 96;
static Page g_page;
static State g_installed;
static std::wstring g_installedVersion;
static bool g_uninstall, g_update, g_busy;
static bool g_preview;          // /preview=<page>: shows a page, every button just closes
static Page g_first = Welcome;
static std::wstring g_error;
static ULONGLONG g_animStart;
static const int ID_EXTRA = 200, WIDTH = 540, HEIGHT = 430, ANIM_MS = 700;

static int S(int v) { return MulDiv(v, (int)g_dpi, 96); }

// -1, 0, 1 for dotted versions like 1.1 and 1.10.2
static int CompareVersions(const std::wstring& a, const std::wstring& b)
{
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size())
    {
        unsigned long x = 0, y = 0;
        for (; i < a.size() && a[i] != L'.'; i++)
            if (iswdigit(a[i]))
                x = x * 10 + (a[i] - L'0');
        for (; j < b.size() && b[j] != L'.'; j++)
            if (iswdigit(b[j]))
                y = y * 10 + (b[j] - L'0');
        i++;
        j++;
        if (x != y)
            return x < y ? -1 : 1;
    }
    return 0;
}

// What is installed now. An Apps entry whose folder is gone counts as not installed.
static void ReadInstalled()
{
    g_update = Exists(InstallDir() + L"\\" + EXE);
    g_installedVersion = g_update ? RegString(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"DisplayVersion") : L"";
    if (!g_update)
        g_installed = NotInstalled;
    else if (g_installedVersion.empty())
        g_installed = NoVersion;
    else
    {
        int c = CompareVersions(g_installedVersion, APP_VERSION);
        g_installed = c < 0 ? Older : c > 0 ? Newer : UpToDate;
    }
}

// The blue check (the icon's camera-blue parent, deeper): the circle sweeps round, then the tick draws (t 0..1; 1 = the still picture).
static void DrawCheck(HDC dc, int x, int y, int size, double t)
{
    using namespace Gdiplus;
    auto ease = [](double v) {
        v = v < 0 ? 0 : v > 1 ? 1 : v;
        return 1 - pow(1 - v, 3);
    };
    Bitmap bmp(size, size, PixelFormat32bppPARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    COLORREF bg = GetSysColor(COLOR_WINDOW);
    g.Clear(Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
    REAL w = size / 12.0f < 1.6f ? 1.6f : size / 12.0f;
    Pen pen(Color(255, 0x2B, 0x8F, 0xE0), w);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    double ring = ease(t / 0.6), tick = ease((t - 0.45) / 0.55);
    REAL m = w / 2 + 1;
    if (ring > 0)
        g.DrawArc(&pen, m, m, size - 2 * m, size - 2 * m, -90.0f, (REAL)(360 * ring));
    if (tick > 0)
    {
        PointF a(size * 0.29f, size * 0.52f), b(size * 0.44f, size * 0.67f), c(size * 0.72f, size * 0.36f);
        double l1 = hypot(b.X - a.X, b.Y - a.Y), l2 = hypot(c.X - b.X, c.Y - b.Y), d = tick * (l1 + l2);
        if (d <= l1)
        {
            REAL k = (REAL)(d / l1);
            g.DrawLine(&pen, a, PointF(a.X + (b.X - a.X) * k, a.Y + (b.Y - a.Y) * k));
        }
        else
        {
            REAL k = (REAL)((d - l1) / l2);
            PointF pts[3] = {a, b, PointF(b.X + (c.X - b.X) * k, b.Y + (c.Y - b.Y) * k)};
            g.DrawLines(&pen, pts, 3);
        }
    }
    Graphics out(dc);
    out.DrawImage(&bmp, x, y, size, size);
}

static HWND Make(const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id = 0)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_CLIPSIBLINGS | style, S(x), S(y), S(w), S(h), g_wnd,
                             (HMENU)(INT_PTR)id, g_inst, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}

static void Show(HWND c, bool on) { ShowWindow(c, on ? SW_SHOW : SW_HIDE); }
static void Place(HWND c, int x, int y, int w, int h) { MoveWindow(c, S(x), S(y), S(w), S(h), TRUE); }
static void SetCheck(HWND c, bool on) { SendMessageW(c, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }
static bool Checked(HWND c) { return SendMessageW(c, BM_GETCHECK, 0, 0) == BST_CHECKED; }

static void GoTo(Page p)
{
    g_page = p;
    bool upToDate = p == Welcome && g_installed == UpToDate;
    bool done = p == Finished || p == Removed;
    bool cancel = p == Welcome || p == AskRemove;
    for (HWND c : g_check)
        Show(c, false);
    Show(g_bar, p == Working);
    Show(g_status, p == Working);
    Show(g_state, p == Welcome);
    Show(g_icon, !done);            // the check takes the icon's place
    Show(g_extra, upToDate);
    Show(g_cancel, cancel);
    Show(g_ok, p != Working);
    Place(g_ok, cancel ? 320 : 424, HEIGHT - 48, 96, 30);
    SetWindowTextW(g_cancel, upToDate ? L"Close" : L"Cancel");
    std::wstring text, state, v = APP_VERSION;
    int top = 72, height = 200;
    switch (p)
    {
    case Welcome:
        SetWindowTextW(g_title, upToDate ? (L"uDream Screensaver " + v).c_str()
                                : g_update ? L"Update uDream Screensaver" : L"Install uDream Screensaver");
        switch (g_installed)
        {
        case NotInstalled:
            state = L"Not installed yet. This installs version " + v + L".";
            break;
        case Older:
            state = L"Version " + g_installedVersion + L" is installed. This updates it to " + v +
                    L" in place; dreams and settings stay.";
            break;
        case UpToDate:
            state = v + L" is installed and up to date.";
            break;
        case Newer:
            state = L"A newer version (" + g_installedVersion + L") is installed. This puts " + v + L" back.";
            break;
        case NoVersion:
            state = L"Installed. This updates it to " + v + L" in place; dreams and settings stay.";
            break;
        }
        SetWindowTextW(g_state, state.c_str());
        Place(g_state, upToDate ? 112 : 88, 70, upToDate ? 406 : 430, 36);
        text = L"uDream plays fractal dreams on every screen, and renders them in HD on your GPU.\n\n"
               L"1. Finish: Use as my screen saver.\n\n"
               L"2. Settings: Start > uDream Screensaver, or Screen Saver Settings > Settings.\n\n"
               L"Listed in Windows Settings > Apps; uninstall there. To update, run a newer setup: "
               L"dreams and settings stay.";
        SetWindowTextW(g_ok, upToDate ? L"Open" : g_installed == Older || g_installed == NoVersion ? L"Update"
                                                                                                : L"Install");
        top = 114;
        height = 256;
        break;
    case Working:
        text = g_uninstall ? L"Removing uDream Screensaver." : L"Installing uDream Screensaver.";
        height = 80;
        break;
    case Finished:
        SetWindowTextW(g_title, (g_installed == Older || g_installed == NoVersion
                                     ? L"uDream was updated to " + v
                                     : L"uDream " + v + L" is installed").c_str());
        text = L"Dreams: artwork by Scott Draves and the Electric Sheep.\n\nPick what to add, then Finish.";
        SetWindowTextW(g_check[0], L"Use as my screen saver");
        SetWindowTextW(g_check[1], L"Desktop shortcut");
        SetWindowTextW(g_check[2], L"Open uDream settings now");
        for (HWND c : g_check)
        {
            SetCheck(c, true);
            Show(c, true);
        }
        SetWindowTextW(g_ok, L"Finish");
        height = 62;
        break;
    case Failed:
        SetWindowTextW(g_title, g_uninstall ? L"Uninstall stopped" : L"Install stopped");
        text = g_error + L"\n\nClose Screen Saver Settings and uDream, then try again.";
        SetWindowTextW(g_ok, L"Close");
        break;
    case AskRemove:
        SetWindowTextW(g_title, L"Uninstall uDream Screensaver");
        text = L"Removes uDream, its shortcuts and the screen saver. Your dreams stay.";
        SetWindowTextW(g_check[0], L"Also delete my dreams and settings");
        SetCheck(g_check[0], false);
        Show(g_check[0], true);
        SetWindowTextW(g_ok, L"Uninstall");
        height = 62;
        break;
    case Removed:
        SetWindowTextW(g_title, L"uDream was removed");
        text = g_uninstallNote.empty() ? L"Thanks for dreaming with it." : g_uninstallNote;
        SetWindowTextW(g_ok, L"Close");
        break;
    }
    Place(g_text, 88, top, 430, height);
    SetWindowTextW(g_text, text.c_str());
    if (done)
    {
        g_animStart = GetTickCount64();
        SetTimer(g_wnd, 1, 15, nullptr);
    }
    InvalidateRect(g_wnd, nullptr, TRUE);
    SetFocus(g_ok);
}

static std::wstring RunJob()
{
    std::wstring err = g_uninstall ? DoUninstall() : DoInstall();
    Log(L"result: %s", err.empty() ? L"ok" : err.c_str());
    return err;
}

static DWORD WINAPI Worker(LPVOID)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring err = RunJob();
    CoUninitialize();
    g_error = err;
    PostMessageW(g_wnd, WM_APP + 2, err.empty() ? 1 : 0, 0);
    return 0;
}

static void Start()
{
    g_busy = true;
    GoTo(Working);
    HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    if (t)
        CloseHandle(t);
}

// The settings window, not as administrator: Explorer opens the Start menu shortcut (it runs uDream.exe /c).
static void OpenApp()
{
    std::wstring link = StartLink();
    ShellExecuteW(nullptr, nullptr, L"explorer.exe", (L"\"" + link + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
}

// The render an update stopped, started again the same way (Explorer opens a shortcut to uDream.exe /render),
// so it runs as the user, not as administrator.
static void RestartRender()
{
    std::wstring link = DataDir() + L"\\Render\\Start render.lnk";
    Shortcut(link, true, L"/render", L"Start the uDream render");
    ShellExecuteW(nullptr, nullptr, L"explorer.exe", (L"\"" + link + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
    Log(L"render started again");
}

static void Finish()
{
    Shortcut(DesktopLink(), Checked(g_check[1]));
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    if (Checked(g_check[0]))
        UseAsScreenSaver(true);
    if (g_wasRendering && !g_uninstall)
        RestartRender();
    if (Checked(g_check[2]))
        OpenApp();
}

static LRESULT CALLBACK WndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_COMMAND:
        if (g_preview)
        {
            if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL || LOWORD(wp) == ID_EXTRA)
                DestroyWindow(w);
            return 0;
        }
        if (LOWORD(wp) == IDOK)
        {
            if (g_page == Welcome && g_installed == UpToDate)
            {
                OpenApp();
                DestroyWindow(w);
            }
            else if (g_page == Welcome)
                Start();
            else if (g_page == AskRemove)
            {
                g_removeData = Checked(g_check[0]);
                Start();
            }
            else if (g_page == Finished)
            {
                Finish();
                DestroyWindow(w);
            }
            else if (g_page != Working)
                DestroyWindow(w);
        }
        else if (LOWORD(wp) == ID_EXTRA && g_page == Welcome && !g_busy)
            Start();        // Reinstall
        else if (LOWORD(wp) == IDCANCEL && !g_busy)
            DestroyWindow(w);
        return 0;
    case WM_APP + 1:
        SendMessageW(g_bar, PBM_SETPOS, g_progress.percent, 0);
        SetWindowTextW(g_status, g_progress.Text().c_str());
        return 0;
    case WM_APP + 2:
        g_busy = false;
        GoTo(wp ? (g_uninstall ? Removed : Finished) : Failed);
        return 0;
    case WM_TIMER:
    {
        RECT r{S(24), S(22), S(72), S(70)};
        InvalidateRect(w, &r, FALSE);
        if (GetTickCount64() - g_animStart > ANIM_MS + 50)
            KillTimer(w, 1);
        return 0;
    }
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        if (g_page == Finished || g_page == Removed)
            DrawCheck(dc, S(24), S(22), S(48), (double)(GetTickCount64() - g_animStart) / ANIM_MS);
        else if (g_page == Welcome && g_installed == UpToDate)
            DrawCheck(dc, S(88), S(70), S(18), 1.0);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp == g_state && g_installed == UpToDate)
            SetTextColor((HDC)wp, RGB(0x1F, 0x6F, 0xB8));
        SetBkColor((HDC)wp, GetSysColor(COLOR_WINDOW));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_CLOSE:
        if (g_busy)
            return 0;
        if (g_page == Finished && !g_preview)
            Finish();       // closing the last page keeps what is ticked
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static int RunWindow()
{
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    Gdiplus::GdiplusStartupInput gdi;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdi, nullptr);
    g_dpi = GetDpiForSystem();
    NONCLIENTMETRICSW ncm{sizeof(ncm)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, g_dpi);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    LOGFONTW big = ncm.lfMessageFont;
    big.lfHeight = -S(21);
    big.lfWeight = FW_SEMIBOLD;
    g_big = CreateFontIndirectW(&big);

    HICON icon = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(48), S(48), 0);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName = L"uDreamSetup";
    wc.hIcon = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetricsForDpi(SM_CXICON, g_dpi),
                                 GetSystemMetricsForDpi(SM_CYICON, g_dpi), 0);
    wc.hIconSm = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                   GetSystemMetricsForDpi(SM_CXSMICON, g_dpi),
                                   GetSystemMetricsForDpi(SM_CYSMICON, g_dpi), 0);
    RegisterClassExW(&wc);

    RECT r{0, 0, S(WIDTH), S(HEIGHT)};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, g_dpi);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    g_wnd = CreateWindowExW(0, wc.lpszClassName, g_uninstall ? L"uDream Screensaver - Uninstall" : L"uDream Screensaver Setup",
                            style, (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2,
                            ww, wh, nullptr, nullptr, g_inst, nullptr);

    g_icon = Make(L"STATIC", L"", SS_ICON | SS_REALSIZECONTROL | WS_VISIBLE, 24, 22, 48, 48);
    SendMessageW(g_icon, STM_SETICON, (WPARAM)icon, 0);
    g_title = Make(L"STATIC", L"", WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 88, 30, 430, 32);
    SendMessageW(g_title, WM_SETFONT, (WPARAM)g_big, TRUE);
    g_state = Make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 88, 70, 430, 36);
    g_text = Make(L"STATIC", L"", WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 88, 72, 430, 100);
    for (int i = 0; i < 3; i++)
        g_check[i] = Make(L"BUTTON", L"", BS_AUTOCHECKBOX | WS_TABSTOP, 88, 142 + i * 28, 380, 24, 100 + i);
    g_bar = Make(PROGRESS_CLASSW, L"", 0, 88, 160, 430, 16);
    SendMessageW(g_bar, PBM_SETRANGE32, 0, 100);
    g_status = Make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 88, 184, 430, 24);
    g_extra = Make(L"BUTTON", L"Reinstall", BS_PUSHBUTTON | WS_TABSTOP, 216, HEIGHT - 48, 96, 30, ID_EXTRA);
    g_ok = Make(L"BUTTON", L"", BS_DEFPUSHBUTTON | WS_TABSTOP | WS_VISIBLE, 320, HEIGHT - 48, 96, 30, IDOK);
    g_cancel = Make(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP | WS_VISIBLE, 424, HEIGHT - 48, 96, 30, IDCANCEL);
    g_progress.notify = g_wnd;

    GoTo(g_first);
    ShowWindow(g_wnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_wnd);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0))
    {
        if (!IsDialogMessageW(g_wnd, &m))
        {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    Gdiplus::GdiplusShutdown(gdiToken);
    return g_error.empty() ? 0 : 1;
}

// uninstall.exe lives in the folder it deletes: it runs a temporary copy of itself instead,
// which removes itself a moment after it exits.
static bool HandOffFromInstallDir(const std::wstring& args)
{
    std::wstring self = Lower(SelfPath()), dir = Lower(InstallDir()) + L"\\";
    if (self.rfind(dir, 0) != 0)
        return false;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring copy = std::wstring(tmp) + L"uDream uninstall.exe";
    if (!CopyFileW(SelfPath().c_str(), copy.c_str(), FALSE))
        return false;
    std::wstring cmd = L"\"" + copy + L"\" " + args + L" /temp";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, tmp, &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

static void DeleteSelfLater()
{
    std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 3 > nul & del /f /q \"" + SelfPath() + L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdline, int)
{
    g_inst = inst;
    std::wstring args = Lower(cmdline ? cmdline : L"");
    g_uninstall = args.find(L"/uninstall") != std::wstring::npos;
    bool quiet = args.find(L"/quiet") != std::wstring::npos;
    bool temp = args.find(L"/temp") != std::wstring::npos;
    if (g_uninstall && !temp && HandOffFromInstallDir(cmdline))
        return 0;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ReadInstalled();
    g_first = g_uninstall ? AskRemove : Welcome;
    size_t pv = args.find(L"/preview=");
    if (pv != std::wstring::npos)
    {
        std::wstring what = args.substr(pv + 9);
        what = what.substr(0, what.find_first_of(L" \t"));
        g_preview = true;
        quiet = temp = false;
        g_installedVersion = L"1.1";
        if (what == L"new")
            g_installed = NotInstalled, g_update = false;
        else if (what == L"older")
            g_installed = Older, g_update = true;
        else if (what == L"uptodate")
            g_installed = UpToDate, g_update = true;
        else if (what == L"newer")
            g_installed = Newer, g_update = true, g_installedVersion = L"9.9";
        else if (what == L"finished")
            g_first = Finished;
        else if (what == L"removed")
            g_first = Removed, g_uninstall = true;
        else if (what == L"remove")
            g_first = AskRemove, g_uninstall = true;
    }
    int code;
    if (quiet)
    {
        std::wstring err = RunJob();
        if (err.empty() && !g_uninstall)
            UseAsScreenSaver(true);
        code = err.empty() ? 0 : 1;
    }
    else
        code = RunWindow();
    CoUninitialize();
    if (temp)
        DeleteSelfLater();
    return code;
}
