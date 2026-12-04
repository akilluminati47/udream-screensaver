#include "settings.h"
#include "config.h"
#include "library.h"
#include "render.h"
#include "resource.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <cmath>

namespace {

const wchar_t *kTitle = L"uDream Screensaver";   // the dialog's caption (app.rc): finds an open one too

struct State {
    Config cfg;
    bool autoStart = false;
    DWORD startedAt = 0;      // GetTickCount when Start was pressed (shows "Starting" until the batch reports)
    DWORD stopAt = 0;         // ... when Stop was pressed (shows "Stopping"; ends the batch if it hangs on)
    bool settingGoal = false; // the goal box is being filled in by code, not typed in
    int have = -1;            // the render's dream count last tick: a new one rescans the folders
    DWORD foundAt = 0;        // GetTickCount of the last folder scan
};

void Fill(HWND d, int id, std::initializer_list<const wchar_t *> items, int sel) {
    for (const wchar_t *s : items) SendDlgItemMessageW(d, id, CB_ADDSTRING, 0, LPARAM(s));
    SendDlgItemMessageW(d, id, CB_SETCURSEL, sel, 0);
}

int Sel(HWND d, int id) { return int(SendDlgItemMessageW(d, id, CB_GETCURSEL, 0, 0)); }

std::wstring Text(HWND d, int id) {
    wchar_t buf[4096];
    GetDlgItemTextW(d, id, buf, 4096);
    std::wstring s = buf;
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    while (!s.empty() && iswspace(s.front())) s.erase(s.begin());
    return s;
}

bool PickFolder(HWND owner, const wchar_t *title, std::wstring &out) {
    ComPtr<IFileOpenDialog> fd;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fd)))) return false;
    DWORD opts = 0;
    fd->GetOptions(&opts);
    fd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    fd->SetTitle(title);
    if (FAILED(fd->Show(owner))) return false;
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(fd->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return false;
    out = path;
    CoTaskMemFree(path);
    return true;
}

void UpdateFound(HWND d) {
    Library lib;
    lib.Scan(SplitFolders(Text(d, IDC_FOLDERS)));
    const int n = int(lib.clips.size()), loops = int(lib.loopOf.size());
    const std::wstring found = n ? Format(L"%d dream%s found (%d loop%s)", n, n == 1 ? L"" : L"s", loops,
                                          loops == 1 ? L"" : L"s")
                                 : L"No dreams found there.";
    if (Text(d, IDC_FOUND) != found) SetDlgItemTextW(d, IDC_FOUND, found.c_str());   // no flicker when unchanged
}

// The rate the main screen will really show (an even split of its refresh).
void UpdateFpsNote(HWND d) {
    static const int rates[] = {30, 60, 90, 120, 180};
    const int want = rates[std::clamp(Sel(d, IDC_FPS), 0, 4)];
    DEVMODEW dm{};
    dm.dmSize = sizeof dm;
    double hz = 60;
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) hz = dm.dmDisplayFrequency;
    int best = 1;
    double err = 1e9;
    for (int r = 1; r <= 12; r++)
        if (std::fabs(hz / r - want) < err - 1e-6) { err = std::fabs(hz / r - want); best = r; }
    const double got = hz / best;
    SetDlgItemTextW(d, IDC_FPS_NOTE, std::fabs(got - want) > 1 ? Format(L"(%.0f here)", got).c_str() : L"");
}

std::wstring DreamName(const std::wstring &clip) {
    int gen = 0, id = 0, first = 0, last = 0;
    if (swscanf_s(clip.c_str(), L"%d=%d=%d=%d", &gen, &id, &first, &last) != 4) return clip;
    return first == last ? Format(L"dream %d", id) : Format(L"dream %d → %d", first, last);
}

std::wstring Hours(double h) {
    if (h < 1) return Format(L"%.0f min", h * 60);
    if (h < 48) return Format(L"%.0f h", h);
    return Format(L"%.1f days", h / 24);
}

void ShowGoal(HWND d, State &st, int goal) {
    st.settingGoal = true;
    if (goal >= 0) SetDlgItemInt(d, IDC_GOAL, UINT(goal), FALSE);
    else SetDlgItemTextW(d, IDC_GOAL, L"");
    st.settingGoal = false;
}

void UpdateRender(HWND d, State &st) {
    RenderStatus s = ReadRenderStatus();
    if (s.have != st.have) {   // a dream finished: the next tick rescans the folders
        st.have = s.have;
        st.foundAt = 0;
    }
    if (st.stopAt && s.running && GetTickCount() - st.stopAt > 8000) {   // Stop is normally done within a second
        KillRender(s.pid);
        s = ReadRenderStatus();
    }
    if (!s.running) st.stopAt = 0;
    const bool starting = !s.running && st.startedAt && GetTickCount() - st.startedAt < 30000;
    std::wstring status;
    if (!s.ready) status = L"The render tools are missing: install uDream again.";
    else if (s.running) {
        if (st.stopAt || s.state == L"stopping") status = L"Stopping...";
        else if (s.paused) status = s.state == L"paused" ? L"Paused." : L"Pausing...";
        else if (s.state == L"paused") status = L"Paused: " + (s.reason.empty() ? std::wstring(L"waiting") : s.reason);
        else if (s.state == L"encoding") status = L"Encoding " + DreamName(s.clip) + L"...";
        else if (!s.clip.empty())
            status = Format(L"Rendering %s: frame %d of %d", DreamName(s.clip).c_str(), s.frame, s.frames);
        else status = L"Starting...";
    } else if (starting) status = L"Starting...";
    else if (s.missing == L"a GPU driver with OpenCL") status = L"Rendering needs a GPU driver with OpenCL.";
    else if (!s.missing.empty()) status = L"Missing " + s.missing + L": install uDream again.";
    else if (s.state.empty()) status = L"Start renders dreams in HD on your GPU.";
    else if (s.goal >= 0 && s.have >= s.goal) status = L"Goal reached.";
    else if (s.state == L"stopped" && !s.reason.empty()) status = L"Stopped: " + s.reason + L".";
    else status = L"Stopped.";
    SetDlgItemTextW(d, IDC_STATUS, status.c_str());

    std::wstring detail = s.goal >= 0 ? Format(L"You have %d of %d dreams", s.have, s.goal)
                                      : Format(L"You have %d dream%s", s.have, s.have == 1 ? L"" : L"s");
    if (s.running && s.etaHours >= 0 && s.have < s.goal) detail += L", about " + Hours(s.etaHours) + L" left";
    if (s.running && s.secPerFrame > 0) detail += Format(L" (%.1f s a frame)", s.secPerFrame);
    if (s.failed) detail += Format(L", %d failed", s.failed);
    SetDlgItemTextW(d, IDC_DETAIL, detail.c_str());
    const int goal = std::max(1, s.goal >= 0 ? s.goal : s.have);
    SendDlgItemMessageW(d, IDC_PROGRESS, PBM_SETRANGE32, 0, goal);
    SendDlgItemMessageW(d, IDC_PROGRESS, PBM_SETPOS, std::min(s.have, goal), 0);

    // The goal box: the batch writes the first goal itself; show it unless it's being typed in.
    SendDlgItemMessageW(d, IDC_GOAL_SPIN, UDM_SETRANGE32, 0, s.flock > 0 ? s.flock : 9999);
    SetDlgItemTextW(d, IDC_GOAL_NOTE, s.flock > 0 ? Format(L"of %d dreams", s.flock).c_str() : L"dreams");
    BOOL ok = FALSE;
    const int shown = int(GetDlgItemInt(d, IDC_GOAL, &ok, FALSE));
    if (GetFocus() != GetDlgItem(d, IDC_GOAL) && s.goal >= 0 && (!ok || shown != s.goal)) ShowGoal(d, st, s.goal);

    EnableWindow(GetDlgItem(d, IDC_START), s.ready && s.missing.empty() && !s.running && !starting);
    EnableWindow(GetDlgItem(d, IDC_PAUSE), s.running && !st.stopAt);
    SetDlgItemTextW(d, IDC_PAUSE, s.paused ? L"Resume" : L"Pause");
    EnableWindow(GetDlgItem(d, IDC_STOP), s.running && !st.stopAt && s.state != L"stopping");
}

void Load(HWND d, State &st) {
    const Config &c = st.cfg;
    SetDlgItemTextW(d, IDC_FOLDERS, FoldersText(c.folders).c_str());
    Fill(d, IDC_SCREENS, {L"All screens", L"Primary only"}, c.primaryOnly ? 1 : 0);
    Fill(d, IDC_LAYOUT, {L"Independent", L"Span"}, c.layout == Layout::Span ? 1 : 0);
    Fill(d, IDC_LANDSCAPE, {L"Fill", L"Fit"}, c.landscape == Fit::Fit ? 1 : 0);
    Fill(d, IDC_PORTRAIT, {L"Turn 90°", L"Fill", L"Fit"}, c.portrait == Fit::Rotate ? 0 : c.portrait == Fit::Fill ? 1 : 2);
    Fill(d, IDC_SPAN, {L"Fill", L"Fit"}, c.span == Fit::Fit ? 1 : 0);
    const int rates[] = {30, 60, 90, 120, 180};
    int fi = 1;
    for (int i = 0; i < 5; i++)
        if (rates[i] == c.frameRate) fi = i;
    Fill(d, IDC_FPS, {L"30", L"60", L"90", L"120", L"180"}, fi);
    SetDlgItemTextW(d, IDC_SPEED, Format(L"%g", c.speed).c_str());
    SendDlgItemMessageW(d, IDC_LOOPS_SPIN, UDM_SETRANGE32, 1, 20);
    SendDlgItemMessageW(d, IDC_LOOPS_SPIN, UDM_SETPOS32, 0, c.loopIterations);
    SetDlgItemTextW(d, IDC_FADE, Format(L"%g", c.fadeSeconds).c_str());
    SetDlgItemTextW(d, IDC_LOG, c.logPath.c_str());
    ShowGoal(d, st, ReadRenderStatus().goal);
    CheckDlgButton(d, IDC_AUTOSTART, st.autoStart ? BST_CHECKED : BST_UNCHECKED);
}

// Controls -> config. False (and the bad box focused) if a number is out of range.
bool Collect(HWND d, Config &c) {
    c.folders = SplitFolders(Text(d, IDC_FOLDERS));
    c.primaryOnly = Sel(d, IDC_SCREENS) == 1;
    c.layout = Sel(d, IDC_LAYOUT) == 1 ? Layout::Span : Layout::Independent;
    c.landscape = Sel(d, IDC_LANDSCAPE) == 1 ? Fit::Fit : Fit::Fill;
    c.portrait = Sel(d, IDC_PORTRAIT) == 1 ? Fit::Fill : Sel(d, IDC_PORTRAIT) == 2 ? Fit::Fit : Fit::Rotate;
    c.span = Sel(d, IDC_SPAN) == 1 ? Fit::Fit : Fit::Fill;
    const int rates[] = {30, 60, 90, 120, 180};
    c.frameRate = rates[std::clamp(Sel(d, IDC_FPS), 0, 4)];
    auto number = [&](int id, double lo, double hi, double &out) {
        const std::wstring t = Text(d, id);
        wchar_t *end = nullptr;
        const double v = wcstod(t.c_str(), &end);
        if (t.empty() || *end || v < lo || v > hi) {
            MessageBoxW(d, Format(L"Use a number from %g to %g.", lo, hi).c_str(), kTitle, MB_ICONWARNING);
            SetFocus(GetDlgItem(d, id));
            SendDlgItemMessageW(d, id, EM_SETSEL, 0, -1);
            return false;
        }
        out = v;
        return true;
    };
    double loops = 2;
    if (!number(IDC_SPEED, 0.1, 10, c.speed) || !number(IDC_LOOPS, 1, 20, loops) ||
        !number(IDC_FADE, 0, 5, c.fadeSeconds))
        return false;
    c.loopIterations = int(loops);
    c.logPath = Text(d, IDC_LOG);
    return true;
}

INT_PTR CALLBACK Proc(HWND d, UINT m, WPARAM w, LPARAM l) {
    State *st = reinterpret_cast<State *>(GetWindowLongPtrW(d, DWLP_USER));
    // Controls talk before WM_INITDIALOG: the Goal's arrows write its number into it as they're made (EN_CHANGE).
    if (!st && m != WM_INITDIALOG) return FALSE;
    switch (m) {
    case WM_INITDIALOG:
        st = reinterpret_cast<State *>(l);
        SetWindowLongPtrW(d, DWLP_USER, LONG_PTR(st));
        for (int big = 0; big < 2; big++) {   // title bar and taskbar
            const int s = GetSystemMetrics(big ? SM_CXICON : SM_CXSMICON);
            SendMessageW(d, WM_SETICON, big ? ICON_BIG : ICON_SMALL,
                         LPARAM(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, s, s, 0)));
        }
        if (!GetParent(d))   // opened from the Start menu or desktop, not Screen Saver Settings
            SetWindowLongPtrW(d, GWL_STYLE, GetWindowLongPtrW(d, GWL_STYLE) | WS_MINIMIZEBOX);
        Load(d, *st);
        UpdateFound(d);
        UpdateFpsNote(d);
        UpdateRender(d, *st);
        st->foundAt = GetTickCount();
        SetTimer(d, 1, 1000, nullptr);
        SetFocus(GetDlgItem(d, IDC_PREVIEW));   // first thing to try: see it
        return FALSE;                           // keep that focus
    case WM_TIMER:
        UpdateRender(d, *st);
        // Keep the found line current while open (new renders, copied files), but not mid-typing in the folders.
        if (GetFocus() != GetDlgItem(d, IDC_FOLDERS) && GetTickCount() - st->foundAt >= 4500) {   // every 5th tick
            UpdateFound(d);
            st->foundAt = GetTickCount();
        }
        return TRUE;
    case WM_NOTIFY: {   // the Electric Sheep credit link
        const auto *n = reinterpret_cast<const NMLINK *>(l);
        if (n->hdr.idFrom == IDC_CREDIT && (n->hdr.code == NM_CLICK || n->hdr.code == NM_RETURN)) {
            ShellExecuteW(d, L"open", n->item.szUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND: {
        const int id = LOWORD(w), code = HIWORD(w);
        switch (id) {
        case IDC_ADD_FOLDER: {
            std::wstring f;
            if (PickFolder(d, L"Add a folder with dreams", f)) {
                std::wstring t = Text(d, IDC_FOLDERS);
                SetDlgItemTextW(d, IDC_FOLDERS, (t.empty() ? f : t + L";" + f).c_str());
                UpdateFound(d);
            }
            return TRUE;
        }
        case IDC_FOLDERS:
            if (code == EN_KILLFOCUS) UpdateFound(d);
            return TRUE;
        case IDC_FPS:
            if (code == CBN_SELCHANGE) UpdateFpsNote(d);
            return TRUE;
        case IDC_GOAL:   // typed or stepped: the batch reads it after each dream
            if (code == EN_CHANGE && !st->settingGoal) {
                BOOL ok = FALSE;
                const UINT g = GetDlgItemInt(d, IDC_GOAL, &ok, FALSE);
                if (ok) SetRenderGoal(int(g));
                UpdateRender(d, *st);
            }
            return TRUE;
        case IDC_START: {
            std::wstring err;
            if (StartRender(err)) st->startedAt = GetTickCount();
            else MessageBoxW(d, err.c_str(), kTitle, MB_ICONWARNING);
            UpdateRender(d, *st);
            return TRUE;
        }
        case IDC_PAUSE:
            SetRenderPaused(!ReadRenderStatus().paused);
            UpdateRender(d, *st);
            return TRUE;
        case IDC_STOP:
            StopRender();
            st->startedAt = 0;
            st->stopAt = GetTickCount();
            UpdateRender(d, *st);
            return TRUE;
        case IDC_OPEN_LOG:
            ShellExecuteW(d, L"open", L"notepad.exe", (L"\"" + RenderLogPath() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
            return TRUE;
        case IDC_PREVIEW: {   // saves, then runs the screensaver on every screen
            if (!Collect(d, st->cfg)) return TRUE;
            SaveConfig(st->cfg);
            wchar_t exe[MAX_PATH];
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            STARTUPINFOW si{sizeof si};
            PROCESS_INFORMATION pi{};
            std::wstring cmd = Format(L"\"%s\" /s", exe);
            if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
            return TRUE;
        }
        case IDOK: {
            if (!Collect(d, st->cfg)) return TRUE;
            if (!SaveConfig(st->cfg)) MessageBoxW(d, (L"Couldn't save " + ConfigPath()).c_str(), kTitle, MB_ICONWARNING);
            const bool a = IsDlgButtonChecked(d, IDC_AUTOSTART) == BST_CHECKED;
            if (a != st->autoStart) SetAutoStart(a);
            KillTimer(d, 1);
            EndDialog(d, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            KillTimer(d, 1);
            EndDialog(d, IDCANCEL);
            return TRUE;
        }
        break;
    }
    }
    return FALSE;
}

}  // namespace

void RunSettings(HINSTANCE inst, HWND parent) {
    if (!IsWindow(parent)) {   // already open: bring that one up
        if (HWND other = FindWindowW(L"#32770", kTitle)) {
            if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
            return;
        }
    }
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_UPDOWN_CLASS | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES | ICC_LINK_CLASS};
    InitCommonControlsEx(&icc);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    EnsureConfigFile();
    State st;
    LoadConfig(st.cfg);
    st.autoStart = AutoStartEnabled();
    DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_SETTINGS), IsWindow(parent) ? parent : nullptr, Proc, LPARAM(&st));
    CoUninitialize();
}
