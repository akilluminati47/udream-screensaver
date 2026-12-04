#include "screen.h"
#include <avrt.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include "vs.h"   // g_vs: compiled vertex shader (build.ps1)
#include "ps.h"   // g_ps: compiled pixel shader

namespace {

struct CBData {
    float P[20][4];   // per layer: uv map, origin + chroma offset, three YUV -> RGB rows
    float W[4];       // layer 1 over 0, layer 3 over 2, frame B over frame A
    float Has[4];
};

// Limited-range YUV -> RGB rows for BT.601 or BT.709 (what x264 and Electric Sheep's swscale assume).
void YuvRows(int matrix, float r[4], float g[4], float b[4]) {
    const double kr = matrix == 709 ? 0.2126 : 0.299, kb = matrix == 709 ? 0.0722 : 0.114, kg = 1 - kr - kb;
    const double ys = 255.0 / 219.0, cs = 255.0 / 224.0, yo = 16.0 / 255.0, co = 128.0 / 255.0;
    const double rv = 2 * (1 - kr), bu = 2 * (1 - kb), gu = -2 * (1 - kb) * kb / kg, gv = -2 * (1 - kr) * kr / kg;
    auto row = [&](float o[4], double cu, double cv) {
        o[0] = float(ys);
        o[1] = float(cu * cs);
        o[2] = float(cv * cs);
        o[3] = float(-ys * yo - (cu + cv) * cs * co);
    };
    row(r, 0, rv);
    row(g, gu, gv);
    row(b, bu, 0);
}

// Screen uv -> video uv for a vw x vh video. The video is fitted onto the view's area (this screen, or every
// screen in span layout) and the screen shows its own part of that area.
void MakeMap(UINT vw, UINT vh, const View &view, float uv[4], float o[4]) {
    Fit mode = view.fit;
    const bool rot = mode == Fit::Rotate && ((vw > vh) != (view.areaW > view.areaH));
    if (mode == Fit::Rotate) mode = Fit::Fill;
    const double ew = rot ? vh : vw, eh = rot ? vw : vh;
    const double arv = ew / eh, ars = view.areaW / view.areaH;
    const bool cover = mode == Fit::Fill;
    auto f = [&](double su, double sv, double &vu, double &vv) {
        const double u = view.u0 + su * view.du, v = view.v0 + sv * view.dv;
        double eu = u, ev = v;
        if ((arv > ars) == cover) eu = 0.5 + (u - 0.5) * (ars / arv);
        else ev = 0.5 + (v - 0.5) * (arv / ars);
        if (rot) { vu = ev; vv = 1 - eu; }   // turned 90 degrees clockwise
        else { vu = eu; vv = ev; }
    };
    double ou, ov, xu, xv, yu, yv;
    f(0, 0, ou, ov);
    f(1, 0, xu, xv);
    f(0, 1, yu, yv);
    uv[0] = float(xu - ou); uv[1] = float(xv - ov);
    uv[2] = float(yu - ou); uv[3] = float(yv - ov);
    o[0] = float(ou); o[1] = float(ov);
    o[2] = float(0.5 / vw);   // H.264 chroma sits on the left luma sample: sample a quarter chroma texel right
    o[3] = 0;
}

void SetLayer(CBData &c, int i, const Slot &s, int matrix, const View &view) {
    MakeMap(s.w, s.h, view, c.P[5 * i], c.P[5 * i + 1]);
    YuvRows(matrix, c.P[5 * i + 2], c.P[5 * i + 3], c.P[5 * i + 4]);
    c.Has[i] = 1;
}

}  // namespace

// ---------- SyncClock ----------

void SyncClock::Publish(double video, double at, double rate, double period) {
    std::lock_guard<std::mutex> l(m_);
    started_ = true;
    video_ = video;
    at_ = at;
    rate_ = rate;
    period_ = period;
}

bool SyncClock::Started() {
    std::lock_guard<std::mutex> l(m_);
    return started_;
}

// The leader's time now, carried forward from its last update. Each screen's image goes up one of its own
// refreshes after it is drawn, so a slower screen looks the difference ahead to show the same moment.
bool SyncClock::Read(double now, double myPeriod, double &video) {
    std::lock_guard<std::mutex> l(m_);
    if (!started_) return false;
    video = video_ + (std::clamp(now - at_, 0.0, 0.1) + (myPeriod - period_)) * rate_;
    return true;
}

// ---------- Screen ----------

Screen::Screen(const Config &cfg, const Library &lib, Director &dir, SyncClock &clock, int index, bool follow,
               const View &view)
    : cfg_(cfg), lib_(lib), dir_(dir), clock_(clock), index_(index), follow_(follow), view_(view) {}

Screen::~Screen() {
    Stop();
    if (trace_) fclose(trace_);
    if (waitable_) CloseHandle(waitable_);
}

bool Screen::Init(HWND h, IDXGIAdapter1 *adapter, IDXGIOutput *output, double refreshHz) {
    hwnd = h;
    output_ = output;
    refreshHz_ = refreshHz > 20 ? refreshHz : 60;
    period_ = 1.0 / refreshHz_;
    RECT rc;
    GetClientRect(hwnd, &rc);
    width_ = std::max<LONG>(2, rc.right - rc.left);
    height_ = std::max<LONG>(2, rc.bottom - rc.top);
    if (!view_.span) {   // the video covers just this screen
        view_.fit = height_ > width_ ? cfg_.portrait : cfg_.landscape;
        view_.areaW = width_;
        view_.areaH = height_;
        view_.u0 = view_.v0 = 0;
        view_.du = view_.dv = 1;
    }

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = D3D11CreateDevice(adapter, adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                   D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                   levels, 2, D3D11_SDK_VERSION, &dev_, nullptr, &ctx_);
    if (FAILED(hr)) { Log(L"screen %d: D3D11CreateDevice %08x", index_, hr); return false; }
    ComPtr<ID3D10Multithread> mt;
    if (SUCCEEDED(dev_.As(&mt))) mt->SetMultithreadProtected(TRUE);   // decoder, decode and render threads share it
    if (FAILED(MFCreateDXGIDeviceManager(&mgrToken_, &mgr_)) || FAILED(mgr_->ResetDevice(dev_.Get(), mgrToken_))) {
        Log(L"screen %d: no DXGI device manager", index_);
        return false;
    }

    ComPtr<IDXGIDevice> dx;
    ComPtr<IDXGIAdapter> ad;
    ComPtr<IDXGIFactory2> fac;
    dev_.As(&dx);
    dx->GetAdapter(&ad);
    ad->GetParent(IID_PPV_ARGS(&fac));
    DXGI_ADAPTER_DESC adesc{};
    ad->GetDesc(&adesc);

    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = width_;
    d.Height = height_;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 3;
    d.Scaling = DXGI_SCALING_STRETCH;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    d.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    ComPtr<IDXGISwapChain1> sc;
    hr = fac->CreateSwapChainForHwnd(dev_.Get(), hwnd, &d, nullptr, nullptr, &sc);
    if (FAILED(hr)) { Log(L"screen %d: swap chain %08x", index_, hr); return false; }
    fac->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    sc.As(&swap_);
    swap_->SetMaximumFrameLatency(1);
    waitable_ = swap_->GetFrameLatencyWaitableObject();
    ComPtr<ID3D11Texture2D> bb;
    swap_->GetBuffer(0, IID_PPV_ARGS(&bb));
    dev_->CreateRenderTargetView(bb.Get(), nullptr, &rtv_);

    dev_->CreateVertexShader(g_vs, sizeof g_vs, nullptr, &vs_);
    dev_->CreatePixelShader(g_ps, sizeof g_ps, nullptr, &ps_);
    D3D11_BUFFER_DESC cbd{sizeof(CBData), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    dev_->CreateBuffer(&cbd, nullptr, &cb_);
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    dev_->CreateSamplerState(&sd, &sampler_);
    if (!vs_ || !ps_ || !cb_ || !sampler_ || !rtv_) { Log(L"screen %d: shader setup failed", index_); return false; }

    pipe_.Init(dev_.Get(), 20);
    if (!cfg_.tracePath.empty()) {
        _wfopen_s(&trace_, Format(L"%s.screen%d.csv", cfg_.tracePath.c_str(), index_).c_str(), L"w");
        if (trace_) fwprintf(trace_, L"present,vsyncs,t,clipA,frameA,clipB,frameB,mix,fresh,queued,video,nextA,nextFrameA,blend\n");
    }
    Log(L"screen %d: %ux%u, %.3f Hz, %s", index_, width_, height_, refreshHz_, adesc.Description);
    std::lock_guard<std::mutex> l(statsLock_);
    stats_.played.push_back(Format(L"%ux%u @ %.3f Hz on %s", width_, height_, refreshHz_, adesc.Description));
    return true;
}

void Screen::Start() {
    stop_ = false;
    decodeThread_ = std::thread(&Screen::DecodeLoop, this);
    renderThread_ = std::thread(&Screen::RenderLoop, this);
}

void Screen::Stop() {
    stop_ = true;
    pipe_.Wake();
    if (decodeThread_.joinable()) decodeThread_.join();
    if (renderThread_.joinable()) renderThread_.join();
}

int Screen::FadeFrames(double fps) const {
    return std::max(0, int(std::lround(cfg_.fadeSeconds * fps)));
}

// Video frames per display refresh. Snaps to a whole number of refreshes per frame when within 0.5%,
// so 60 fps on 180 Hz shows every frame for exactly 3 refreshes.
double Screen::StepFor(double fps) const {
    const double r = refreshHz_ / (fps * cfg_.speed);
    const double k = std::round(r);
    if (k >= 1 && std::fabs(r - k) < 0.005 * r) return 1.0 / k;
    return 1.0 / r;
}

// A new image every this many refreshes: the even split of the refresh rate nearest the frame_rate setting
// (180 Hz: 180, 90, 60, 45, 36, 30; 120 asks for 90 there; a 60 Hz screen tops out at 60).
int Screen::RefreshesPerImage() const {
    int best = 1;
    double bestErr = 1e9;
    for (int r = 1; r <= 12; r++) {
        const double err = std::fabs(refreshHz_ / r - cfg_.frameRate);
        if (err < bestErr - 1e-6) { bestErr = err; best = r; }
    }
    return best;
}

// ---------- decode thread ----------

int Screen::CopyIn(ClipReader &r, const ComPtr<ID3D11Texture2D> &tex, UINT sub, const ComPtr<IMFMediaBuffer> &cpu) {
    const int s = pipe_.Acquire(r.w, r.h, stop_);
    if (s < 0) return -1;
    Slot &sl = pipe_.At(s);
    if (tex) {
        D3D11_BOX box{0, 0, 0, r.w, r.h, 1};
        ctx_->CopySubresourceRegion(sl.tex.Get(), 0, 0, 0, 0, tex.Get(), sub, &box);
        return s;
    }
    if (!cpu) return s;
    // Software-decoded NV12 in memory -> staging texture -> slot.
    D3D11_TEXTURE2D_DESC ud{};
    if (upload_) upload_->GetDesc(&ud);
    if (!upload_ || ud.Width != r.w || ud.Height != r.h) {
        upload_.Reset();
        ud = D3D11_TEXTURE2D_DESC{};
        ud.Width = r.w;
        ud.Height = r.h;
        ud.MipLevels = ud.ArraySize = 1;
        ud.Format = DXGI_FORMAT_NV12;
        ud.SampleDesc.Count = 1;
        ud.Usage = D3D11_USAGE_STAGING;
        ud.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev_->CreateTexture2D(&ud, nullptr, &upload_))) return s;
    }
    BYTE *src = nullptr;
    LONG pitch = 0;
    DWORD len = 0;
    ComPtr<IMF2DBuffer> b2;
    const bool two = SUCCEEDED(cpu.As(&b2)) && SUCCEEDED(b2->Lock2D(&src, &pitch));
    if (!two) {
        if (FAILED(cpu->Lock(&src, nullptr, &len))) return s;
        pitch = LONG(r.w);
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ctx_->Map(upload_.Get(), 0, D3D11_MAP_WRITE, 0, &m))) {
        BYTE *dst = (BYTE *)m.pData;
        for (UINT y = 0; y < r.h; y++) memcpy(dst + y * m.RowPitch, src + y * pitch, r.w);
        BYTE *duv = dst + size_t(m.RowPitch) * r.h;
        const BYTE *suv = src + size_t(pitch) * (r.planeH ? r.planeH : r.h);
        for (UINT y = 0; y < r.h / 2; y++) memcpy(duv + y * m.RowPitch, suv + y * pitch, r.w);
        ctx_->Unmap(upload_.Get(), 0);
        ctx_->CopyResource(sl.tex.Get(), upload_.Get());
    }
    if (two) b2->Unlock2D();
    else cpu->Unlock();
    return s;
}

void Screen::DecodeLoop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    ClipReader cur, nxt;
    Step sCur, sNext;
    bool haveNext = false, fading = false;
    Layer fadeB;              // latest frame of the incoming clip during a crossfade (we hold one reference)
    int fadeK = 0, fadeRead = 0;

    // Next step that opens; a clip that won't open is replaced in the same place (for every screen in span).
    auto openNext = [&](ClipReader &r, Step &s) -> bool {
        s = dir_.Next(index_);
        for (int tries = 0; tries < 64 && !stop_; tries++) {
            if (s.clip < 0) return false;
            const double t = Now();
            const bool ok = r.Open(lib_.clips[s.clip].path, mgr_.Get());
            Log(L"screen %d: open %s %.1f ms", index_, lib_.clips[s.clip].name.c_str(), 1000 * (Now() - t));
            if (ok) return true;
            s = dir_.Retry(index_, s.clip);
        }
        return false;
    };

    if (!openNext(cur, sCur)) {
        Log(L"screen %d: nothing to play", index_);
        CoUninitialize();
        return;
    }
    int fadeIn = FadeFrames(cur.fps);   // first clip fades in from black
    int join = 2;
    {
        std::lock_guard<std::mutex> l(statsLock_);
        stats_.played.push_back(lib_.clips[sCur.clip].name);
    }

    while (!stop_) {
        if (!haveNext) haveNext = openNext(nxt, sNext);

        ComPtr<IMFSample> keep;
        ComPtr<ID3D11Texture2D> tex;
        ComPtr<IMFMediaBuffer> cpu;
        UINT sub = 0;
        int idx = 0;
        const double t0 = Now();
        if (!cur.Read(keep, tex, sub, cpu, idx)) {
            if (cur.error) dir_.Bad(sCur.clip);
            if (!haveNext) {                                    // dead end: start over somewhere
                pipe_.Release(fadeB.slot);
                fadeB = Layer{};
                if (!openNext(cur, sCur)) break;
                fadeIn = FadeFrames(cur.fps);
                join = 2;
                fading = false;
                continue;
            }
            cur = std::move(nxt);
            nxt = ClipReader{};
            sCur = sNext;
            haveNext = false;
            pipe_.Release(fadeB.slot);
            fadeB = Layer{};
            if (fading) join = 0;                                // the fade already showed the start of this clip
            else if (sCur.join == Join::Seamless) join = 1;
            else { join = 2; fadeIn = FadeFrames(cur.fps); }     // couldn't overlap: fade in from black
            fading = false;
            std::lock_guard<std::mutex> l(statsLock_);
            if (stats_.played.size() < 60) stats_.played.push_back(lib_.clips[sCur.clip].name);
            continue;
        }

        Frame fr;
        fr.fps = cur.fps;
        fr.join = join;
        join = 0;
        fr.a = Layer{CopyIn(cur, tex, sub, cpu), sCur.clip, idx, cur.matrix};
        keep.Reset();
        if (fr.a.slot < 0) break;

        const int F = FadeFrames(cur.fps);
        const int remaining = cur.frames - 1 - idx;
        if (haveNext && sNext.join == Join::Fade && F > 0 && cur.frames > 0 && remaining < F) {
            // Crossfade into the next clip over this clip's last F frames. The incoming clip keeps its own pace
            // (a 30 fps clip under a 60 fps one shows each frame twice), so it doesn't speed up or slow down.
            if (!fading) {
                fr.join = 2;
                fading = true;
                fadeK = fadeRead = 0;
            }
            const int want = int(std::floor(fadeK * nxt.fps / cur.fps + 1e-6));
            bool stopping = false;
            while (fadeRead <= want) {
                ComPtr<IMFSample> kb;
                ComPtr<ID3D11Texture2D> tb;
                ComPtr<IMFMediaBuffer> cb;
                UINT sb = 0;
                int ib = 0;
                if (!nxt.Read(kb, tb, sb, cb, ib)) break;
                const int slot = CopyIn(nxt, tb, sb, cb);
                if (slot < 0) { stopping = true; break; }
                pipe_.Release(fadeB.slot);
                fadeB = Layer{slot, sNext.clip, ib, nxt.matrix};
                fadeRead++;
            }
            if (stopping) { pipe_.Release(fr.a.slot); break; }
            if (fadeB.slot >= 0) {
                pipe_.AddRef(fadeB.slot);
                fr.b = fadeB;
            }
            fr.mix = float(F - remaining) / float(F + 1);
            fadeK++;
        } else if (fadeIn > 0) {
            fr.b = fr.a;
            fr.a = Layer{};
            fr.mix = float(F - fadeIn + 1) / float(F + 1);
            fadeIn--;
        }
        pipe_.Push(fr);

        const double dt = Now() - t0;
        std::lock_guard<std::mutex> l(statsLock_);
        stats_.decoded++;
        stats_.decodeSecs += dt;
        stats_.decodeMax = std::max(stats_.decodeMax, dt);
    }
    pipe_.Release(fadeB.slot);
    CoUninitialize();
}

// ---------- render thread ----------

void Screen::ReleaseFrame(const Frame &f) {
    pipe_.Release(f.a.slot);
    pipe_.Release(f.b.slot);
}

// f: the video frame to show; next: the one after it, blended in by t (0..1) for in-between images.
void Screen::Draw(const Frame *f, const Frame *next, float t) {
    const float black[4] = {0, 0, 0, 1};
    ctx_->OMSetRenderTargets(1, rtv_.GetAddressOf(), nullptr);
    D3D11_VIEWPORT vp{0, 0, float(width_), float(height_), 0, 1};
    ctx_->RSSetViewports(1, &vp);
    ctx_->ClearRenderTargetView(rtv_.Get(), black);
    if (!f) return;

    CBData c{};
    ID3D11ShaderResourceView *srv[8] = {};
    auto layer = [&](int i, const Layer &l) {
        if (l.slot < 0) return;
        Slot &s = pipe_.At(l.slot);
        SetLayer(c, i, s, l.matrix, view_);
        srv[2 * i] = s.y.Get();
        srv[2 * i + 1] = s.uv.Get();
    };
    layer(0, f->a);
    layer(1, f->b);
    c.W[0] = f->mix;
    if (next && t > 0) {
        layer(2, next->a);
        layer(3, next->b);
        c.W[1] = next->mix;
        c.W[2] = t;
    }
    if (!c.Has[0] && !c.Has[1] && !c.Has[2] && !c.Has[3]) return;
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, &c, sizeof c);
        ctx_->Unmap(cb_.Get(), 0);
    }
    ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->IASetInputLayout(nullptr);
    ctx_->VSSetShader(vs_.Get(), nullptr, 0);
    ctx_->PSSetShader(ps_.Get(), nullptr, 0);
    ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    ctx_->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    ctx_->PSSetShaderResources(0, 8, srv);
    ctx_->Draw(3, 0);
    ID3D11ShaderResourceView *none[8] = {};
    ctx_->PSSetShaderResources(0, 8, none);   // the decode thread copies into these textures next
}

void Screen::RenderLoop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // Multimedia scheduler: video playback threads get their slice on time even on a busy machine.
    DWORD mmIndex = 0;
    HANDLE mm = AvSetMmThreadCharacteristicsW(L"Playback", &mmIndex);
    if (mm) AvSetMmThreadPriority(mm, AVRT_PRIORITY_HIGH);
    else SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    // Pace by this monitor's own vertical blank. The swap chain's pace follows the desktop compositor, which runs
    // at the fastest monitor's rate (180/s here even on the 60 Hz screen). After the wait we present with no extra
    // vsync wait; the frame goes up at this monitor's next refresh, one refresh later every time.
    const bool byVBlank = output_ != nullptr;
    int quickReturns = 0;
    auto tick = [&] {
        if (cfg_.turbo) return;
        if (byVBlank) {
            const double a = Now();
            const bool ok = SUCCEEDED(output_->WaitForVBlank());
            if (ok && Now() - a > 0.2 * period_) { quickReturns = 0; return; }
            if (ok && ++quickReturns < 3) return;   // a short wait now and then is normal (late in the frame)
        }
        // No usable vertical blank (monitor asleep, or the call fails): let the swap chain pace us instead.
        WaitForSingleObjectEx(waitable_, 250, TRUE);
    };
    const UINT syncInterval = (cfg_.turbo || byVBlank) ? 0 : 1;

    // A new image every R refreshes (frame_rate). In between nothing is drawn or presented, so the last image
    // stays up; only when the swap chain paces us is every refresh presented, to keep that pace going.
    const int R = cfg_.turbo ? 1 : RefreshesPerImage();
    const bool presentAll = !byVBlank && !cfg_.turbo;
    const double imageRate = refreshHz_ / R;
    Log(L"screen %d: %.2f images/s (a new one every %d refreshes)%s", index_, imageRate, R,
        follow_ ? L", following screen 0" : L"");

    // Show black until a few frames are ready; a follower also waits for the leader to start.
    const double t0 = Now();
    while (!stop_ && (pipe_.Queued() < 8 || (follow_ && !clock_.Started())) && Now() - t0 < 5) {
        tick();
        Draw(nullptr, nullptr, 0);
        swap_->Present(syncInterval, 0);
    }

    DXGI_FRAME_STATISTICS fs0{};
    const bool haveStats0 = SUCCEEDED(swap_->GetFrameStatistics(&fs0));
    Frame cur, nxt;
    bool have = false;
    double pos = 0;          // how far into cur, in its frames (0..1)
    double start = 0;        // video time (seconds, as rendered) where cur begins; the same on every screen
    double last = Now();
    int held = 0, pending = R;
    long long presents = 0;
    double videoSecs = 0;
    const double tPlay = Now();
    while (!stop_) {
        tick();
        const double t = Now();
        const int vs = cfg_.turbo ? 1 : std::max(1, int(std::lround((t - last) / period_)));
        if (vs > 1 && presents > 0) Log(L"screen %d: %d refreshes since the last wait (%.1f ms)", index_, vs, 1000 * (t - last));
        last = t;
        pending += vs;
        const bool newImage = pending >= R;
        if (!newImage && !presentAll) {
            std::lock_guard<std::mutex> l(statsLock_);
            stats_.vsyncs += vs;
            if (vs > 1) stats_.missed += vs - 1;
            continue;
        }

        bool fresh = false;
        long long late = 0, seamless = 0, fades = 0, shown = 0;
        double syncErr = -1;
        const int sinceImage = newImage ? pending : vs;   // refreshes the previous image stayed up
        if (newImage) {
            const int refreshes = pending;
            pending = 0;
            if (!have) {
                have = fresh = pipe_.Pop(cur);
                if (have) shown++;
            } else {
                held += refreshes;
                double target = 0;
                const bool following = follow_ && !cfg_.turbo && clock_.Read(t, period_, target);
                // After a stall (this thread missed refreshes) the leader carries on from the same frame rather
                // than jumping ahead to catch up with the wall clock; followers keep up with the leader.
                const double adv = cfg_.turbo ? 1.0 : std::min(refreshes, R) * StepFor(cur.fps);
                if (following) pos = std::max(pos, (target - start) * cur.fps);   // never backwards
                else pos += adv;
                while (pos >= 1.0 - 1e-9) {
                    Frame nx;
                    if (!pipe_.Pop(nx)) {          // decoder behind: hold this frame. The leader then shows the next
                        late++;                    // one an image later, never skipping ahead; a follower catches up.
                        pos = following ? 1.0 - 1e-6 : 1.0 - adv;
                        break;
                    }
                    {
                        std::lock_guard<std::mutex> l(statsLock_);
                        if (held) stats_.cadence[held]++;   // 0: passed over on purpose (fewer images than frames)
                    }
                    held = 0;
                    videoSecs += 1.0 / (cur.fps * cfg_.speed);
                    const double oldFps = cur.fps;
                    start += 1.0 / cur.fps;
                    ReleaseFrame(cur);
                    cur = nx;
                    pos = following ? (target - start) * cur.fps : (pos - 1.0) * cur.fps / oldFps;
                    fresh = true;
                    shown++;
                    if (cur.join == 1) seamless++;
                    else if (cur.join == 2) fades++;
                }
                if (following) syncErr = std::fabs(start + pos / cur.fps - target) * cur.fps;
            }
            if (have && !follow_)
                clock_.Publish(start + pos / cur.fps, t, cfg_.turbo ? 0 : StepFor(cur.fps) / cur.fps / period_, period_);
        }

        // In-between image: blend toward the next frame when images come faster than video frames.
        bool haveNext = false;
        float bt = 0;
        if (have && !cfg_.turbo && imageRate > 1.25 * cur.fps * cfg_.speed && pos > 1e-4) {
            haveNext = pipe_.Peek(nxt);
            if (haveNext) bt = float(std::min(pos, 1.0));
        }
        Draw(have ? &cur : nullptr, haveNext ? &nxt : nullptr, bt);
        if (fresh && have && bt == 0) {
            if (cfg_.verify) VerifyFrame(cur);
            if (!cfg_.shotsDir.empty()) {
                ComPtr<ID3D11Resource> bb;
                rtv_->GetResource(&bb);
                ComPtr<ID3D11Texture2D> bbt;
                bb.As(&bbt);
                if (cur.join != 0 && shotsTaken_ < 12) {
                    const Clip &c = lib_.clips[cur.b.slot >= 0 && cur.a.slot < 0 ? cur.b.clip : cur.a.clip];
                    const wchar_t *kind = cur.join == 1 ? L"seamless" : L"fade";
                    if (lastShot_) SaveShot(Format(L"%s\\s%d_%02d_%s_before.png", cfg_.shotsDir.c_str(), index_, shotsTaken_, kind), lastShot_.Get());
                    SaveShot(Format(L"%s\\s%d_%02d_%s_after_%d.png", cfg_.shotsDir.c_str(), index_, shotsTaken_, kind, c.id), bbt.Get());
                    shotsTaken_++;
                }
                if (!lastShot_) {
                    D3D11_TEXTURE2D_DESC d;
                    bbt->GetDesc(&d);
                    d.BindFlags = 0;
                    d.MiscFlags = 0;
                    dev_->CreateTexture2D(&d, nullptr, &lastShot_);
                }
                if (lastShot_) ctx_->CopyResource(lastShot_.Get(), bbt.Get());
                last = Now();   // saving PNGs stalls this thread: pause the video clock instead of skipping ahead
            }
        }
        Trace(have ? &cur : nullptr, haveNext ? &nxt : nullptr, bt, have ? start + pos / cur.fps : -1, sinceImage, fresh);

        const HRESULT hr = swap_->Present(syncInterval, 0);
        if (FAILED(hr)) {
            Log(L"screen %d: Present %08x", index_, hr);
            failed_ = true;
            break;
        }
        presents++;
        std::lock_guard<std::mutex> l(statsLock_);
        stats_.presents++;
        stats_.vsyncs += vs;
        if (presents > 1 && vs > 1) stats_.missed += vs - 1;
        stats_.late += late;
        stats_.frames += shown;
        stats_.seconds = Now() - tPlay;
        stats_.videoSeconds = videoSecs;
        stats_.seamless += seamless;
        stats_.fades += fades;
        if (bt > 0) stats_.blended++;
        if (syncErr >= 0) {
            stats_.syncErrSum += syncErr;
            stats_.syncErrMax = std::max(stats_.syncErrMax, syncErr);
            stats_.syncSamples++;
        }
    }

    DXGI_FRAME_STATISTICS fs1{};
    if (haveStats0 && SUCCEEDED(swap_->GetFrameStatistics(&fs1))) {
        std::lock_guard<std::mutex> l(statsLock_);
        stats_.played.push_back(Format(L"(DXGI: %u presents shown over %u refreshes)",
                                       fs1.PresentCount - fs0.PresentCount, fs1.SyncRefreshCount - fs0.SyncRefreshCount));
    }
    if (have) ReleaseFrame(cur);
    Frame f;
    while (pipe_.Pop(f)) ReleaseFrame(f);
    pipe_.Wake();
    if (mm) AvRevertMmThreadCharacteristics(mm);
    CoUninitialize();
}

// ---------- test hooks ----------

// Synthetic test clips carry a 16-block barcode along the top: (clip id % 64) << 10 | frame.
void Screen::VerifyFrame(const Frame &f) {
    if (f.a.slot < 0 || f.b.slot >= 0 || f.mix > 0) return;   // plain frames only
    if (height_ > width_ || view_.span) return;                // barcode is rotated, or only part of it shows
    const UINT y = UINT(32.0 * height_ / 1440.0);
    if (!rowStaging_) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = width_;
        d.Height = 1;
        d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_STAGING;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(dev_->CreateTexture2D(&d, nullptr, &rowStaging_))) return;
    }
    ComPtr<ID3D11Resource> bb;
    rtv_->GetResource(&bb);
    D3D11_BOX box{0, y, 0, width_, y + 1, 1};
    ctx_->CopySubresourceRegion(rowStaging_.Get(), 0, 0, 0, 0, bb.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx_->Map(rowStaging_.Get(), 0, D3D11_MAP_READ, 0, &m))) return;
    const BYTE *p = (const BYTE *)m.pData;
    int v = 0;
    for (int k = 0; k < 16; k++) {
        const UINT x = UINT((160.0 * k + 80) * width_ / 2560.0);
        const BYTE *px = p + size_t(x) * 4;
        if ((px[0] + px[1] + px[2]) / 3 > 128) v |= 1 << k;
    }
    ctx_->Unmap(rowStaging_.Get(), 0);
    const int want = ((lib_.clips[f.a.clip].id % 64) << 10) | (f.a.frame & 1023);
    std::lock_guard<std::mutex> l(statsLock_);
    stats_.verified++;
    if (v != want) {
        stats_.verifyBad++;
        if (stats_.verifyBad <= 30)
            Log(L"verify screen %d: clip %d frame %d shows clip-tag %d frame %d", index_, lib_.clips[f.a.clip].id,
                f.a.frame, v >> 10, v & 1023);
    }
}

void Screen::SaveShot(const std::wstring &path, ID3D11Texture2D *src) {
    D3D11_TEXTURE2D_DESC d;
    src->GetDesc(&d);
    if (!shotStaging_) {
        D3D11_TEXTURE2D_DESC s = d;
        s.BindFlags = 0;
        s.MiscFlags = 0;
        s.Usage = D3D11_USAGE_STAGING;
        s.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(dev_->CreateTexture2D(&s, nullptr, &shotStaging_))) return;
    }
    ctx_->CopyResource(shotStaging_.Get(), src);
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx_->Map(shotStaging_.Get(), 0, D3D11_MAP_READ, 0, &m))) return;
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICStream> st;
    ComPtr<IWICBitmapEncoder> e;
    ComPtr<IWICBitmapFrameEncode> fr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) &&
        SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e)) &&
        SUCCEEDED(e->Initialize(st.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) &&
        SUCCEEDED(fr->Initialize(nullptr))) {
        WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
        fr->SetSize(d.Width, d.Height);
        fr->SetPixelFormat(&pf);
        fr->WritePixels(d.Height, m.RowPitch, m.RowPitch * d.Height, (BYTE *)m.pData);
        fr->Commit();
        e->Commit();
    }
    ctx_->Unmap(shotStaging_.Get(), 0);
}

void Screen::Trace(const Frame *f, const Frame *next, float t, double vt, int vs, bool fresh) {
    if (!trace_) return;
    static thread_local long long n = 0;
    auto id = [&](const Layer &l) { return l.clip >= 0 ? lib_.clips[l.clip].id : -1; };
    fwprintf(trace_, L"%lld,%d,%.6f,%d,%d,%d,%d,%.4f,%d,%zu,%.6f,%d,%d,%.4f\n", n++, vs, Now(),
             f ? id(f->a) : -1, f ? f->a.frame : -1, f ? id(f->b) : -1, f ? f->b.frame : -1,
             f ? f->mix : 0.f, fresh ? 1 : 0, pipe_.Queued(), vt,
             next ? id(next->a) : -1, next ? next->a.frame : -1, t);
}

std::wstring Screen::Report() {
    std::lock_guard<std::mutex> l(statsLock_);
    const ScreenStats &s = stats_;
    std::wstring r = Format(L"screen %d: %s\n", index_, s.played.empty() ? L"" : s.played[0].c_str());
    r += Format(L"  presents %lld, refreshes %lld, missed %lld, frames shown %lld, late %lld\n",
                s.presents, s.vsyncs, s.missed, s.frames, s.late);
    r += Format(L"  %.2f s of video in %.2f s (speed %.4f), %.1f presents/s\n", s.videoSeconds, s.seconds,
                s.seconds > 0 ? s.videoSeconds / s.seconds : 0.0, s.seconds > 0 ? s.presents / s.seconds : 0.0);
    r += L"  refreshes per frame:";
    for (const auto &kv : s.cadence) r += Format(L" %d x%lld", kv.first, kv.second);
    r += Format(L"\n  joins: %lld seamless, %lld fades\n", s.seamless, s.fades);
    if (s.blended) r += Format(L"  in-between images: %lld\n", s.blended);
    if (s.syncSamples)
        r += Format(L"  sync to screen 0: %.3f frames average, %.3f worst\n", s.syncErrSum / s.syncSamples, s.syncErrMax);
    r += Format(L"  decode: %lld frames, %.2f ms average, %.2f ms worst\n", s.decoded,
                s.decoded ? 1000 * s.decodeSecs / s.decoded : 0.0, 1000 * s.decodeMax);
    if (cfg_.verify) r += Format(L"  verify: %lld frames checked, %lld wrong\n", s.verified, s.verifyBad);
    r += L"  played:";
    for (size_t i = 1; i < s.played.size(); i++) r += L" " + s.played[i];
    r += L"\n";
    return r;
}
