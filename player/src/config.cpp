#include "config.h"
#include <shlobj.h>
#include <algorithm>
#include <cstdarg>
#include <cwctype>

// ---------- helpers shared by every file ----------

double Now() {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) / double(f.QuadPart);
}

static FILE *g_log;
static std::mutex g_logLock;

void OpenLog(const std::wstring &path) {
    std::lock_guard<std::mutex> l(g_logLock);
    if (!g_log) _wfopen_s(&g_log, path.c_str(), L"w, ccs=UTF-8");
}

void CloseLog() {
    std::lock_guard<std::mutex> l(g_logLock);
    if (g_log) fclose(g_log);
    g_log = nullptr;
}

void Log(const wchar_t *fmt, ...) {
    std::lock_guard<std::mutex> l(g_logLock);
    if (!g_log) return;
    static double t0 = Now();
    fwprintf(g_log, L"%9.3f ", Now() - t0);
    va_list a;
    va_start(a, fmt);
    vfwprintf(g_log, fmt, a);
    va_end(a);
    fputwc(L'\n', g_log);
    fflush(g_log);
}

std::wstring Format(const wchar_t *fmt, ...) {
    wchar_t buf[2048];
    va_list a;
    va_start(a, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, a);
    va_end(a);
    return buf;
}

// ---------- config ----------

static const wchar_t *kSection = L"uDream";
static const wchar_t *kDefaults =
    L"[uDream]\r\n"
    L"; uDream Screensaver. Settings window: Start > uDream Screensaver, or Screen Saver Settings > Settings\r\n"
    L"; Folders with dreams (Electric Sheep clips: gen=id=first=last.avi or .mp4), separated by ;\r\n"
    L"; A dream in more than one folder plays from the first.\r\n"
    L"folders=\r\n"
    L"; independent (own dream per screen, all change together) or span (one dream across all screens)\r\n"
    L"layout=independent\r\n"
    L"; Images per second: 30, 60, 90, 120 or 180. Above the video's rate, in-between frames are blended.\r\n"
    L"frame_rate=60\r\n"
    L"; Times each loop plays before moving on\r\n"
    L"loop_iterations=2\r\n"
    L"; Crossfade (seconds) when there's no seamless way to the next dream\r\n"
    L"fade_seconds=1\r\n"
    L"; Playback speed, 1 = as rendered\r\n"
    L"speed=1\r\n"
    L"; Wide screens: fill (crop to cover) or fit (bars)\r\n"
    L"landscape=fill\r\n"
    L"; Tall screens: rotate (turn 90 degrees, no crop), fill or fit\r\n"
    L"portrait=rotate\r\n"
    L"; Span layout: fill or fit\r\n"
    L"span=fill\r\n"
    L"; all or primary\r\n"
    L"screens=all\r\n"
    L"; Log file, empty for none\r\n"
    L"log=\r\n"
    L"; The render's goal (how many dreams to have) is in Render\\GOAL beside this file.\r\n";

static std::wstring ProgramData() {
    PWSTR p = nullptr;
    std::wstring dir = L"C:\\ProgramData";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &p))) dir = p;
    CoTaskMemFree(p);
    return dir;
}

std::wstring DataDir() { return ProgramData() + L"\\uDream"; }
std::wstring ConfigPath() { return DataDir() + L"\\uDream.ini"; }

// uDream's own renders first, then whatever Electric Sheep has downloaded.
static std::wstring DefaultFolders() {
    return DataDir() + L"\\Dreams;" + ProgramData() + L"\\ElectricSheep\\content\\mpeg";
}

static bool Exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// The commented default file. UTF-16 LE with BOM: GetPrivateProfileString reads it as Unicode.
static bool WriteDefaults(const std::wstring &path, DWORD how) {
    CreateDirectoryW(DataDir().c_str(), nullptr);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, how, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const WORD bom = 0xFEFF;
    DWORD n;
    const bool ok = WriteFile(h, &bom, 2, &n, nullptr) &&
                    WriteFile(h, kDefaults, DWORD(wcslen(kDefaults) * sizeof(wchar_t)), &n, nullptr);
    CloseHandle(h);
    return ok;
}

bool EnsureConfigFile() {
    const std::wstring path = ConfigPath();
    if (Exists(path) || !WriteDefaults(path, CREATE_NEW)) return false;
    WritePrivateProfileStringW(kSection, L"folders", DefaultFolders().c_str(), path.c_str());
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
    return true;
}

static std::wstring Get(const std::wstring &ini, const wchar_t *section, const wchar_t *key, const wchar_t *def) {
    wchar_t buf[4096];
    GetPrivateProfileStringW(section, key, def, buf, 4096, ini.c_str());
    return buf;
}

static Fit ParseFit(const std::wstring &s, Fit def) {
    if (_wcsicmp(s.c_str(), L"fill") == 0) return Fit::Fill;
    if (_wcsicmp(s.c_str(), L"fit") == 0) return Fit::Fit;
    if (_wcsicmp(s.c_str(), L"rotate") == 0) return Fit::Rotate;
    return def;
}

std::vector<std::wstring> SplitFolders(const std::wstring &text) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L';', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring f = text.substr(start, end - start);
        while (!f.empty() && iswspace(f.back())) f.pop_back();
        while (!f.empty() && iswspace(f.front())) f.erase(f.begin());
        if (!f.empty()) out.push_back(f);
        start = end + 1;
    }
    return out;
}

std::wstring FoldersText(const std::vector<std::wstring> &folders) {
    std::wstring s;
    for (const auto &f : folders) s += (s.empty() ? L"" : L";") + f;
    return s;
}

static int NearestRate(int v) {
    static const int rates[] = {30, 60, 90, 120, 180};
    int best = 60;
    for (int r : rates)
        if (std::abs(r - v) < std::abs(best - v)) best = r;
    return best;
}

void LoadConfig(Config &c) {
    const std::wstring ini = ConfigPath();
    const wchar_t *sec = kSection;
    c.folders = SplitFolders(Get(ini, sec, L"folders", DefaultFolders().c_str()));
    c.layout = _wcsicmp(Get(ini, sec, L"layout", L"independent").c_str(), L"span") == 0 ? Layout::Span : Layout::Independent;
    c.frameRate = NearestRate(_wtoi(Get(ini, sec, L"frame_rate", L"60").c_str()));
    c.loopIterations = std::clamp(_wtoi(Get(ini, sec, L"loop_iterations", L"2").c_str()), 1, 20);
    c.fadeSeconds = std::clamp(_wtof(Get(ini, sec, L"fade_seconds", L"1").c_str()), 0.0, 5.0);
    c.speed = _wtof(Get(ini, sec, L"speed", L"1").c_str());
    if (c.speed <= 0.05 || c.speed > 10) c.speed = 1;
    c.landscape = ParseFit(Get(ini, sec, L"landscape", L"fill"), Fit::Fill);
    if (c.landscape == Fit::Rotate) c.landscape = Fit::Fill;
    c.portrait = ParseFit(Get(ini, sec, L"portrait", L"rotate"), Fit::Rotate);
    c.span = ParseFit(Get(ini, sec, L"span", L"fill"), Fit::Fill);
    if (c.span == Fit::Rotate) c.span = Fit::Fill;
    c.primaryOnly = _wcsicmp(Get(ini, sec, L"screens", L"all").c_str(), L"primary") == 0;
    c.logPath = Get(ini, sec, L"log", L"");
}

static const wchar_t *FitName(Fit f) {
    return f == Fit::Fit ? L"fit" : f == Fit::Rotate ? L"rotate" : L"fill";
}

bool SaveConfig(const Config &c) {
    // Fill a fresh copy of the commented defaults, then swap it in: every setting keeps its comment, and a
    // failed save leaves the old file as it was.
    const std::wstring path = ConfigPath(), ini = path + L".new";
    bool ok = WriteDefaults(ini, CREATE_ALWAYS);
    auto put = [&](const wchar_t *k, const std::wstring &v) {
        ok &= WritePrivateProfileStringW(kSection, k, v.c_str(), ini.c_str()) != 0;
    };
    put(L"folders", FoldersText(c.folders));
    put(L"layout", c.layout == Layout::Span ? L"span" : L"independent");
    put(L"frame_rate", std::to_wstring(c.frameRate));
    put(L"loop_iterations", std::to_wstring(c.loopIterations));
    put(L"fade_seconds", Format(L"%g", c.fadeSeconds));
    put(L"speed", Format(L"%g", c.speed));
    put(L"landscape", FitName(c.landscape));
    put(L"portrait", FitName(c.portrait));
    put(L"span", FitName(c.span));
    put(L"screens", c.primaryOnly ? L"primary" : L"all");
    put(L"log", c.logPath);
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, ini.c_str());   // flush the profile cache
    if (ok) ok = MoveFileExW(ini.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok) DeleteFileW(ini.c_str());
    return ok;
}
