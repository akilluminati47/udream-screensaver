// One monitor (or the preview box): its own D3D11 device, decoder, swap chain and two threads.
#pragma once
#include "common.h"
#include "config.h"
#include "library.h"
#include "video.h"
#include <map>

struct ScreenStats {
    long long presents = 0, vsyncs = 0, missed = 0, frames = 0, late = 0, blended = 0;
    double seconds = 0, videoSeconds = 0;   // wall time playing vs video time shown (should match)
    long long seamless = 0, fades = 0, decoded = 0, verified = 0, verifyBad = 0;
    double decodeSecs = 0, decodeMax = 0;
    double syncErrSum = 0, syncErrMax = 0;  // followers: |shown - leader| in video frames
    long long syncSamples = 0;
    std::map<int, long long> cadence;       // vsyncs a frame stayed on screen -> count (0 = skipped)
    std::vector<std::wstring> played;       // clips in order (first 60)
};

// Video time shared by the screens. The leader (screen 0) publishes the moment it shows; the others show the
// same moment, so a spanned picture lines up and independent screens switch together.
class SyncClock {
public:
    void Publish(double video, double at, double rate, double period);
    bool Read(double now, double myPeriod, double &video);   // false until the leader has started
    bool Started();
private:
    std::mutex m_;
    bool started_ = false;
    double video_ = 0, at_ = 0, rate_ = 1, period_ = 0;
};

// The part of the picture a screen shows.
struct View {
    bool span = false;
    Fit fit = Fit::Fill;
    double areaW = 0, areaH = 0;                 // what the video covers: this screen, or every screen (span)
    double u0 = 0, v0 = 0, du = 1, dv = 1;       // this screen inside that area, 0..1
};

class Screen {
public:
    Screen(const Config &cfg, const Library &lib, Director &dir, SyncClock &clock, int index, bool follow,
           const View &view);
    ~Screen();
    // output: the monitor's DXGI output, used to wait for its own vertical blank (null: use the swap chain's pace)
    bool Init(HWND hwnd, IDXGIAdapter1 *adapter, IDXGIOutput *output, double refreshHz);
    void Start();
    void Stop();
    bool Failed() const { return failed_; }
    std::wstring Report();
    HWND hwnd = nullptr;

private:
    void DecodeLoop();
    void RenderLoop();
    int CopyIn(ClipReader &r, const ComPtr<ID3D11Texture2D> &tex, UINT sub, const ComPtr<IMFMediaBuffer> &cpu);
    int FadeFrames(double fps) const;
    double StepFor(double fps) const;
    int RefreshesPerImage() const;
    void Draw(const Frame *f, const Frame *next, float t);
    void ReleaseFrame(const Frame &f);
    void VerifyFrame(const Frame &f);
    void SaveShot(const std::wstring &path, ID3D11Texture2D *src);
    void Trace(const Frame *f, const Frame *next, float t, double vt, int vs, bool fresh);

    const Config &cfg_;
    const Library &lib_;
    Director &dir_;
    SyncClock &clock_;
    int index_;
    bool follow_;                              // take the time from the leader's clock
    View view_;
    double refreshHz_ = 60, period_ = 1.0 / 60;
    UINT width_ = 0, height_ = 0;

    ComPtr<ID3D11Device> dev_;
    ComPtr<ID3D11DeviceContext> ctx_;
    ComPtr<IMFDXGIDeviceManager> mgr_;
    UINT mgrToken_ = 0;
    ComPtr<IDXGIOutput> output_;
    ComPtr<IDXGISwapChain2> swap_;
    HANDLE waitable_ = nullptr;
    ComPtr<ID3D11RenderTargetView> rtv_;
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11Buffer> cb_;
    ComPtr<ID3D11SamplerState> sampler_;
    ComPtr<ID3D11Texture2D> upload_;          // software-decode fallback
    ComPtr<ID3D11Texture2D> rowStaging_, lastShot_, shotStaging_;

    FramePipe pipe_;
    std::thread decodeThread_, renderThread_;
    std::atomic<bool> stop_{false}, failed_{false};
    std::mutex statsLock_;
    ScreenStats stats_;
    FILE *trace_ = nullptr;
    int shotsTaken_ = 0;
};
