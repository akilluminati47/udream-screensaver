#pragma once
#include "common.h"

enum class Fit { Fill, Fit, Rotate };
enum class Layout { Independent, Span };

struct Config {
    std::vector<std::wstring> folders;
    Layout layout = Layout::Independent;   // own sheep per screen (changing together), or one video across all
    int frameRate = 60;                    // images drawn per second: 30, 60, 90, 120 or 180
    int loopIterations = 2;
    double fadeSeconds = 1.0;
    double speed = 1.0;
    Fit landscape = Fit::Fill;     // screens wider than tall
    Fit portrait = Fit::Rotate;    // screens taller than wide
    Fit span = Fit::Fill;          // the whole desktop in span layout
    bool primaryOnly = false;
    std::wstring logPath;          // empty = no log

    // Test options (command line only)
    bool windowed = false, noActivate = false, turbo = false, verify = false;
    int winW = 960, winH = 540;
    int testScreens = 1;           // /w2: a second test window on the second monitor
    double benchSeconds = 0;
    std::wstring tracePath, shotsDir, reportPath;
    unsigned seed = 0;
    bool seedSet = false;
    int startSheep = 0;            // begin the walk at this loop
};

// One uDream place, %ProgramData%\uDream: uDream.ini, Dreams\ (the HD renders) and Render\ (the render's own files).
std::wstring DataDir();
std::wstring ConfigPath();          // DataDir()\uDream.ini
bool EnsureConfigFile();            // writes the defaults if missing; true if it wrote them
void LoadConfig(Config &c);
bool SaveConfig(const Config &c);   // settings window
std::wstring FoldersText(const std::vector<std::wstring> &folders);
std::vector<std::wstring> SplitFolders(const std::wstring &text);
