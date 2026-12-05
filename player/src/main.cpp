// uDream Screensaver (Sheep HD before 1.2): plays the Electric Sheep flock.
//   /s           run on every screen (or the primary, per the INI)
//   /p <hwnd>    preview in the Screen Saver Settings box
//   /c, nothing  settings window (%ProgramData%\uDream\uDream.ini), with the render controls
//   /render      start the render if it isn't running (Start with Windows)
// Test options (after /w or /s): /w [WxH] or /w2 [WxH] (a window on each of two monitors) /noactivate
//   /folders a;b /bench sec /turbo /verify /trace file /shots dir /log file /report file /seed n /iters n
//   /fade sec /speed x /layout span|independent /fps n
#include "common.h"
#include "config.h"
#include "library.h"
#include "render.h"
#include "screen.h"
#include "settings.h"
#include <shellapi.h>
#include <algorithm>
#include <cwctype>

namespace {

enum class Mode { Configure, Saver, Preview, Windowed, Render };
Mode g_mode = Mode::Configure;
double g_start = 0;
POINT g_mouse0{LONG_MIN, LONG_MIN};
const wchar_t *kBlank = L"uDreamBlank";   // window property: a plain black window (no Screen), maybe with g_note
std::wstring g_note, g_noteSmall;          // no dreams yet: what to do, shown on the black

// A black window without a Screen: a screen left out (Primary only, or its Screen failed), or no dreams yet.
void PaintBlank(HWND h, HDC dc) {
    RECT rc;
    GetClientRect(h, &rc);
    FillRect(dc, &rc, HBRUSH(GetStockObject(BLACK_BRUSH)));
    if (!g_note.empty()) {
        const int hgt = rc.bottom - rc.top;
        const bool tiny = hgt < 300;   // Screen Saver Settings' preview box
        SetBkMode(dc, TRANSPARENT);
        auto line = [&](const std::wstring &t, int size, COLORREF c, int y) {
            HFONT f = CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            HGDIOBJ old = SelectObject(dc, f);
            SetTextColor(dc, c);
            RECT r{rc.left + size, y, rc.right - size, y + size * 3};
            DrawTextW(dc, t.c_str(), -1, &r, DT_CENTER | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
            SelectObject(dc, old);
            DeleteObject(f);
        };
        const int big = std::max(10, hgt / (tiny ? 9 : 22));
        line(g_note, big, RGB(0xD8, 0xDC, 0xE0), hgt / 2 - big * (tiny ? 1 : 2));
        if (!tiny) line(g_noteSmall, big / 2, RGB(0x8A, 0x92, 0x9A), hgt / 2);
    }
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const bool saver = g_mode == Mode::Saver;
    const double age = Now() - g_start;
    switch (m) {
    case WM_PAINT:
        if (GetPropW(h, kBlank)) {
            PAINTSTRUCT ps;
            PaintBlank(h, BeginPaint(h, &ps));
            EndPaint(h, &ps);
            return 0;
        }
        break;
    case WM_PRINTCLIENT:   // PrintWindow: how the tests see it
        if (GetPropW(h, kBlank)) { PaintBlank(h, HDC(w)); return 0; }
        break;
    case WM_SETCURSOR:
        if (saver) { SetCursor(nullptr); return TRUE; }
        break;
    case WM_MOUSEMOVE:
        if (saver && g_mouse0.x != LONG_MIN) {
            POINT p;
            GetCursorPos(&p);
            if (age > 0.5 && std::abs(p.x - g_mouse0.x) + std::abs(p.y - g_mouse0.y) > 12) PostQuitMessage(0);
        }
        break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_LBUTTONDOWN: case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: case WM_XBUTTONDOWN: case WM_MOUSEWHEEL:
        if (saver && age > 0.3) PostQuitMessage(0);
        break;
    case WM_ACTIVATEAPP:
        if (saver && !w && age > 0.5) PostQuitMessage(0);
        break;
    case WM_SYSCOMMAND:
        if (saver && (w & 0xFFF0) == SC_SCREENSAVE) return 0;
        break;
    case WM_CLOSE:
        PostQuitMessage(0);
        return 0;
    case WM_DESTROY:
        if (g_mode == Mode::Preview) PostQuitMessage(0);
        break;
    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

struct Monitor {
    HMONITOR h;
    RECT rc;
    bool primary;
    std::wstring device;
};

BOOL CALLBACK AddMonitor(HMONITOR h, HDC, LPRECT, LPARAM p) {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(h, &mi);
    ((std::vector<Monitor> *)p)->push_back({h, mi.rcMonitor, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0, mi.szDevice});
    return TRUE;
}

// Exact refresh (e.g. 179.95 Hz) from the DXGI mode list, matched to the current mode.
double RefreshOf(IDXGIOutput *out, const std::wstring &device) {
    DEVMODEW dm{};
    dm.dmSize = sizeof dm;
    double hz = 60;
    if (EnumDisplaySettingsW(device.c_str(), ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) hz = dm.dmDisplayFrequency;
    if (!out) return hz;
    UINT n = 0;
    out->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &n, nullptr);
    std::vector<DXGI_MODE_DESC> modes(n);
    if (!n || FAILED(out->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &n, modes.data()))) return hz;
    double best = hz, bestErr = 1.0;
    for (const auto &md : modes) {
        const bool size = (md.Width == dm.dmPelsWidth && md.Height == dm.dmPelsHeight) ||
                          (md.Width == dm.dmPelsHeight && md.Height == dm.dmPelsWidth);
        if (!size || !md.RefreshRate.Denominator) continue;
        const double r = double(md.RefreshRate.Numerator) / md.RefreshRate.Denominator;
        if (std::fabs(r - hz) < bestErr) { bestErr = std::fabs(r - hz); best = r; }
    }
    return best;
}

ComPtr<IDXGIAdapter1> AdapterFor(HMONITOR mon, const std::wstring &device, double &hz, ComPtr<IDXGIOutput> &out) {
    ComPtr<IDXGIFactory1> f;
    CreateDXGIFactory1(IID_PPV_ARGS(&f));
    ComPtr<IDXGIAdapter1> a;
    for (UINT i = 0; f && f->EnumAdapters1(i, &a) == S_OK; i++, a.Reset()) {
        ComPtr<IDXGIOutput> o;
        for (UINT j = 0; a->EnumOutputs(j, &o) == S_OK; j++, o.Reset()) {
            DXGI_OUTPUT_DESC od;
            if (SUCCEEDED(o->GetDesc(&od)) && od.Monitor == mon) {
                hz = RefreshOf(o.Get(), device);
                out = o;
                return a;
            }
        }
    }
    hz = RefreshOf(nullptr, device);
    return nullptr;   // default adapter
}

std::wstring Lower(std::wstring s) {
    for (auto &c : s) c = wchar_t(towlower(c));
    return s;
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    Config cfg;
    LoadConfig(cfg);
    HWND parent = nullptr;
    for (int i = 1; i < argc; i++) {
        std::wstring a = Lower(argv[i]);
        while (!a.empty() && (a[0] == L'/' || a[0] == L'-')) a.erase(0, 1);
        auto next = [&]() -> std::wstring { return i + 1 < argc ? argv[++i] : L""; };
        if (a == L"s") g_mode = Mode::Saver;
        else if (a == L"render") g_mode = Mode::Render;
        else if (!a.empty() && a[0] == L'p' && a != L"portrait") {
            g_mode = Mode::Preview;
            std::wstring v = a.size() > 2 ? a.substr(2) : next();
            parent = HWND(intptr_t(_wtoi64(v.c_str())));
        } else if (!a.empty() && a[0] == L'c') {   // /c, /c:HWND (Screen Saver Settings), /c HWND
            g_mode = Mode::Configure;
            std::wstring v = a.size() > 2 ? a.substr(2) : (i + 1 < argc && iswdigit(argv[i + 1][0]) ? next() : L"");
            parent = HWND(intptr_t(_wtoi64(v.c_str())));
        } else if (a == L"w" || a == L"w2") {
            g_mode = Mode::Windowed;
            cfg.windowed = true;
            cfg.testScreens = a == L"w2" ? 2 : 1;
            if (i + 1 < argc && iswdigit(argv[i + 1][0])) swscanf_s(argv[++i], L"%dx%d", &cfg.winW, &cfg.winH);
        } else if (a == L"noactivate") cfg.noActivate = true;
        else if (a == L"folders") cfg.folders = SplitFolders(next());
        else if (a == L"bench") cfg.benchSeconds = _wtof(next().c_str());
        else if (a == L"turbo") cfg.turbo = true;
        else if (a == L"verify") cfg.verify = true;
        else if (a == L"trace") cfg.tracePath = next();
        else if (a == L"shots") cfg.shotsDir = next();
        else if (a == L"log") cfg.logPath = next();
        else if (a == L"report") cfg.reportPath = next();
        else if (a == L"seed") { cfg.seed = unsigned(_wtoi(next().c_str())); cfg.seedSet = true; }
        else if (a == L"iters") cfg.loopIterations = std::max(1, _wtoi(next().c_str()));
        else if (a == L"start") cfg.startSheep = _wtoi(next().c_str());
        else if (a == L"fade") cfg.fadeSeconds = _wtof(next().c_str());
        else if (a == L"speed") cfg.speed = _wtof(next().c_str());
        else if (a == L"layout") cfg.layout = Lower(next()) == L"span" ? Layout::Span : Layout::Independent;
        else if (a == L"fps") cfg.frameRate = std::clamp(_wtoi(next().c_str()), 1, 1000);
    }
    LocalFree(argv);

    if (g_mode == Mode::Configure) {
        RunSettings(inst, parent);
        return 0;
    }
    if (g_mode == Mode::Render) {   // sign-in (Start with Windows): start the render if it isn't running
        std::wstring err;
        StartRender(err);
        return 0;
    }
    if (g_mode == Mode::Preview && !IsWindow(parent)) return 0;
    if (!cfg.logPath.empty()) OpenLog(cfg.logPath);
    Log(L"uDream starting, mode %d, layout %s, %d images/s asked", int(g_mode),
        cfg.layout == Layout::Span ? L"span" : L"independent", cfg.frameRate);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    MFStartup(MF_VERSION);
    Library lib;
    lib.Scan(cfg.folders);
    if (lib.clips.empty()) {   // a new install: say what to do instead of a black screen
        const RenderStatus rs = ReadRenderStatus();
        g_note = L"No dreams yet";
        g_noteSmall = rs.running && rs.frames > 0
                          ? Format(L"The first one is rendering: frame %d of %d.", rs.frame, rs.frames)
                          : L"Open uDream Screensaver and press Start to render them.";
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hbrBackground = HBRUSH(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"uDream";
    wc.hCursor = g_mode == Mode::Saver ? nullptr : LoadCursor(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    std::vector<Monitor> mons;
    EnumDisplayMonitors(nullptr, nullptr, AddMonitor, LPARAM(&mons));
    std::stable_sort(mons.begin(), mons.end(), [](const Monitor &a, const Monitor &b) { return a.primary > b.primary; });

    // Windows first (the primary first: it leads the shared clock), then one Screen per window.
    struct Win {
        HWND w;
        HMONITOR mon;
        std::wstring device;
    };
    std::vector<Win> wins;
    std::vector<HWND> blanks;   // black windows with no Screen
    if (g_mode == Mode::Saver) {
        for (const auto &m : mons) {
            HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"uDream", WS_POPUP,
                                     m.rc.left, m.rc.top, m.rc.right - m.rc.left, m.rc.bottom - m.rc.top,
                                     nullptr, nullptr, inst, nullptr);
            if (!w) continue;
            if (cfg.primaryOnly && !m.primary) {   // Primary only: the others go black, not left showing the desktop
                SetPropW(w, kBlank, HANDLE(1));
                blanks.push_back(w);
            } else {
                wins.push_back({w, m.h, m.device});
            }
        }
        ShowCursor(FALSE);
    } else if (g_mode == Mode::Preview) {
        RECT rc;
        GetClientRect(parent, &rc);
        HWND w = CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD, 0, 0, rc.right, rc.bottom, parent, nullptr, inst, nullptr);
        HMONITOR mon = MonitorFromWindow(parent, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(mon, &mi);
        if (w) wins.push_back({w, mon, mi.szDevice});
    } else {   // windowed test: one window, or /w2 one on each of the first two monitors
        for (int k = 0; k < cfg.testScreens && k < int(mons.size()); k++) {
            const Monitor &m = mons[k];
            RECT r{0, 0, cfg.winW, cfg.winH};
            const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
            AdjustWindowRectEx(&r, style, FALSE, 0);
            const int ww = r.right - r.left, wh = r.bottom - r.top;
            MONITORINFO mi{sizeof mi};
            GetMonitorInfoW(m.h, &mi);
            const RECT work = mi.rcWork;
            const int x = cfg.noActivate ? work.right - ww - 8 : work.left + (work.right - work.left - ww) / 2;
            const int y = cfg.noActivate ? work.bottom - wh - 8 : work.top + (work.bottom - work.top - wh) / 2;
            HWND w = CreateWindowExW(cfg.noActivate ? WS_EX_NOACTIVATE : 0, wc.lpszClassName,
                                     Format(L"uDream (test %d)", k).c_str(), style, x, y, ww, wh, nullptr, nullptr, inst, nullptr);
            if (w) wins.push_back({w, m.h, m.device});
        }
    }

    // Span: the video covers the bounding box of every window, and each shows its own part of it.
    std::vector<View> views(wins.size());
    if (cfg.layout == Layout::Span && wins.size() > 1) {
        std::vector<RECT> rcs;
        RECT u{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
        for (const auto &w : wins) {
            RECT c;
            GetClientRect(w.w, &c);
            MapWindowPoints(w.w, nullptr, (POINT *)&c, 2);
            rcs.push_back(c);
            u = {std::min(u.left, c.left), std::min(u.top, c.top), std::max(u.right, c.right), std::max(u.bottom, c.bottom)};
        }
        const double uw = double(u.right - u.left), uh = double(u.bottom - u.top);
        for (size_t k = 0; k < wins.size(); k++) {
            View &v = views[k];
            v.span = true;
            v.fit = cfg.span;
            v.areaW = uw;
            v.areaH = uh;
            v.u0 = (rcs[k].left - u.left) / uw;
            v.v0 = (rcs[k].top - u.top) / uh;
            v.du = (rcs[k].right - rcs[k].left) / uw;
            v.dv = (rcs[k].bottom - rcs[k].top) / uh;
            Log(L"span: window %zu is %.3f,%.3f +%.3fx%.3f of %.0fx%.0f", k, v.u0, v.v0, v.du, v.dv, uw, uh);
        }
    }

    const unsigned seed = cfg.seedSet ? cfg.seed : unsigned(GetTickCount64() ^ (GetCurrentProcessId() << 16));
    Director director(lib, cfg, int(wins.size()), seed);
    SyncClock clock;
    std::vector<std::unique_ptr<Screen>> screens;
    for (size_t k = 0; k < wins.size(); k++) {
        if (!g_note.empty()) {   // no dreams: the note instead of a Screen
            SetPropW(wins[k].w, kBlank, HANDLE(1));
            blanks.push_back(wins[k].w);
            continue;
        }
        double hz = 60;
        ComPtr<IDXGIOutput> out;
        ComPtr<IDXGIAdapter1> ad = AdapterFor(wins[k].mon, wins[k].device, hz, out);
        auto s = std::make_unique<Screen>(cfg, lib, director, clock, int(k), k > 0, views[k]);
        if (s->Init(wins[k].w, ad.Get(), out.Get(), hz)) {
            screens.push_back(std::move(s));
        } else if (g_mode == Mode::Saver) {   // still cover that screen
            SetPropW(wins[k].w, kBlank, HANDLE(1));
            blanks.push_back(wins[k].w);
        } else {
            DestroyWindow(wins[k].w);
        }
    }

    for (auto &s : screens) {
        ShowWindow(s->hwnd, g_mode == Mode::Windowed && cfg.noActivate ? SW_SHOWNOACTIVATE : SW_SHOW);
        UpdateWindow(s->hwnd);
    }
    for (HWND b : blanks) {
        ShowWindow(b, g_mode == Mode::Windowed && cfg.noActivate ? SW_SHOWNOACTIVATE : SW_SHOW);
        UpdateWindow(b);
    }
    g_start = Now();
    GetCursorPos(&g_mouse0);
    for (auto &s : screens) s->Start();

    // Screensaver: also watch input system-wide. Our window may not have keyboard focus (Windows only hands it
    // over when it starts the screensaver itself), so keys can miss the window messages above.
    DWORD lastInput = 0;
    bool armed = false;
    SetTimer(nullptr, 0, 100, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_TIMER && !msg.hwnd) {
            bool failed = std::any_of(screens.begin(), screens.end(), [](const auto &s) { return s->Failed(); });
            if (failed || (cfg.benchSeconds > 0 && Now() - g_start >= cfg.benchSeconds) || (screens.empty() && blanks.empty()))
                PostQuitMessage(0);
            if (g_mode == Mode::Saver) {
                LASTINPUTINFO li{sizeof li};
                GetLastInputInfo(&li);
                if (!armed && Now() - g_start > 0.5) { armed = true; lastInput = li.dwTime; }
                else if (armed && li.dwTime != lastInput) {
                    POINT p;
                    GetCursorPos(&p);
                    const long moved = std::abs(p.x - g_mouse0.x) + std::abs(p.y - g_mouse0.y);
                    if (moved == 0 || moved > 12) PostQuitMessage(0);   // a key or button, or a real move
                    else lastInput = li.dwTime;                         // a nudge of the desk: ignore
                }
            }
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    for (auto &s : screens) s->Stop();
    std::wstring report;
    for (auto &s : screens) report += s->Report();
    Log(L"report:\n%s", report.c_str());
    if (!cfg.reportPath.empty()) {
        FILE *f = nullptr;
        if (_wfopen_s(&f, cfg.reportPath.c_str(), L"w, ccs=UTF-8") == 0 && f) {
            fputws(report.c_str(), f);
            fclose(f);
        }
    }
    for (auto &s : screens)
        if (IsWindow(s->hwnd)) DestroyWindow(s->hwnd);
    screens.clear();
    for (HWND b : blanks)
        if (IsWindow(b)) DestroyWindow(b);
    MFShutdown();
    CoUninitialize();
    CloseLog();
    return 0;
}
