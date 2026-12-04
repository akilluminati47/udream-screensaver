// Can Media Foundation decode a sheep clip on the GPU? Prints decoder, format and speed.
// Usage: mfprobe.exe <clip> [adapter index]
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
using Microsoft::WRL::ComPtr;

static double now() {
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) / double(f.QuadPart);
}

static int Probe(int argc, wchar_t **argv);

int wmain(int argc, wchar_t **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) { wprintf(L"usage: mfprobe <clip> [adapter]\n"); return 1; }
    MFStartup(MF_VERSION);
    const int r = Probe(argc, argv);   // all COM objects are released before MFShutdown
    MFShutdown();
    return r;
}

static int Probe(int argc, wchar_t **argv) {
    int want = argc > 2 ? _wtoi(argv[2]) : 0;
    ComPtr<IDXGIFactory6> fac; CreateDXGIFactory1(IID_PPV_ARGS(&fac));
    ComPtr<IDXGIAdapter1> ad;
    for (UINT i = 0; fac->EnumAdapters1(i, &ad) == S_OK; i++) {
        DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d);
        wprintf(L"adapter %u: %s%s\n", i, d.Description, int(i) == want ? L"  <- using" : L"");
        ad.Reset();
    }
    fac->EnumAdapters1(want, &ad);
    ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx;
    HRESULT hr = D3D11CreateDevice(ad.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                   D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                   nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx);
    if (FAILED(hr)) { wprintf(L"D3D11CreateDevice failed %08x\n", hr); return 1; }
    ComPtr<ID3D10Multithread> mt; dev.As(&mt); mt->SetMultithreadProtected(TRUE);
    UINT token; ComPtr<IMFDXGIDeviceManager> mgr;
    MFCreateDXGIDeviceManager(&token, &mgr); mgr->ResetDevice(dev.Get(), token);

    ComPtr<IMFAttributes> at; MFCreateAttributes(&at, 4);
    at->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, mgr.Get());
    at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    at->SetUINT32(MF_SOURCE_READER_DISABLE_DXVA, FALSE);
    ComPtr<IMFSourceReader> rd;
    hr = MFCreateSourceReaderFromURL(argv[1], at.Get(), &rd);
    if (FAILED(hr)) { wprintf(L"open failed %08x\n", hr); return 1; }
    rd->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    rd->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

    ComPtr<IMFMediaType> native; rd->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &native);
    GUID sub{}; native->GetGUID(MF_MT_SUBTYPE, &sub);
    UINT32 w = 0, h = 0, fn = 0, fd = 0, mat = 0, range = 0;
    MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &w, &h);
    MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &fn, &fd);
    native->GetUINT32(MF_MT_YUV_MATRIX, &mat); native->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &range);
    wprintf(L"native: %.4hs %ux%u %u/%u fps, yuv matrix %u, range %u\n", (char *)&sub.Data1, w, h, fn, fd, mat, range);

    ComPtr<IMFMediaType> out; MFCreateMediaType(&out);
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    hr = rd->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, out.Get());
    if (FAILED(hr)) { wprintf(L"NV12 output refused %08x\n", hr); return 1; }

    ComPtr<IMFSourceReaderEx> rx;
    if (SUCCEEDED(rd.As(&rx))) {
        for (DWORD i = 0;; i++) {
            GUID cat; ComPtr<IMFTransform> t;
            if (FAILED(rx->GetTransformForStream(MF_SOURCE_READER_FIRST_VIDEO_STREAM, i, &cat, &t))) break;
            ComPtr<IMFAttributes> ta; wchar_t name[256] = L"?"; UINT32 hw = 0;
            if (SUCCEEDED(t->GetAttributes(&ta))) {
                ta->GetString(MFT_FRIENDLY_NAME_Attribute, name, 256, nullptr);
                ta->GetUINT32(MF_SA_D3D11_AWARE, &hw);
            }
            wprintf(L"transform %u: %s (d3d11 aware %u)\n", i, name, hw);
        }
    }

    int frames = 0, gpu = 0; LONGLONG first = -1, last = -1, prev = -1; int gaps = 0;
    double t0 = now();
    for (;;) {
        DWORD flags = 0; LONGLONG ts = 0; ComPtr<IMFSample> s;
        hr = rd->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &s);
        if (FAILED(hr)) { wprintf(L"ReadSample failed %08x\n", hr); break; }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!s) continue;
        ComPtr<IMFMediaBuffer> b; s->GetBufferByIndex(0, &b);
        ComPtr<IMFDXGIBuffer> db; if (SUCCEEDED(b.As(&db))) gpu++;
        if (first < 0) first = ts;
        if (prev >= 0 && fd && llabs((ts - prev) - 10000000LL * fd / fn) > 20000) gaps++;
        prev = last = ts; frames++;
    }
    double dt = now() - t0;
    wprintf(L"frames %d (%d on GPU), %.1f fps decode, first ts %.3f s, last %.3f s, timestamp gaps %d\n",
            frames, gpu, frames / dt, first / 1e7, last / 1e7, gaps);
    return 0;
}
