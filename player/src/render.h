// Starting, pausing and watching the GPU render (sheephd.py batch) from the screensaver's settings.
// The render tools: the project's tools\ in dev builds, else <Program Files>\uDream Screensaver\render.
// Their files: DataDir()\Render (status.json, PAUSE, STOP, GOAL, render.log); the dreams: DataDir()\Dreams.
#pragma once
#include "common.h"

struct RenderStatus {
    bool ready = false;          // the render tools are there
    bool running = false;        // the batch process is alive
    bool paused = false;         // Render\PAUSE exists
    std::wstring missing;        // not running: what the render needs that isn't installed ("Fractorium and FFmpeg")
    DWORD pid = 0;
    std::wstring state;          // from status.json: rendering, encoding, paused, stopping, stopped, done; empty = never ran
    std::wstring clip, kind, reason;
    int frame = 0, frames = 0, failed = 0;
    int have = 0;                // dreams in Dreams\ now
    int goal = -1;               // Render\GOAL; -1 = not set yet (the first run sets all loops and the edges between them)
    int flock = 0;               // dreams there are to render, once a batch has run
    double etaHours = -1, secPerFrame = 0;
};

std::wstring RenderLogPath();
RenderStatus ReadRenderStatus();
bool StartRender(std::wstring &error);
void SetRenderPaused(bool paused);
void SetRenderGoal(int goal);
void StopRender();                      // the batch ends its job and exits within a second
void KillRender(DWORD pid);             // if it didn't: the batch and the jobs it started
bool AutoStartEnabled();
void SetAutoStart(bool on);             // HKCU Run: uDream.scr /render at sign-in
