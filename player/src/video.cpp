#include "video.h"
#include <cmath>

// ---------- ClipReader ----------

bool ClipReader::Open(const std::wstring &path, IMFDXGIDeviceManager *mgr) {
    rd_.Reset();
    error = false;
    counter_ = 0;
    ComPtr<IMFAttributes> at;
    MFCreateAttributes(&at, 4);
    if (mgr) at->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, mgr);
    at->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), at.Get(), &rd_);
    if (FAILED(hr)) {
        Log(L"open failed %08x: %s", hr, path.c_str());
        rd_.Reset();
        return false;
    }
    rd_->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    rd_->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

    ComPtr<IMFMediaType> native;
    if (FAILED(rd_->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &native))) {
        Log(L"no video stream: %s", path.c_str());
        rd_.Reset();
        return false;
    }
    UINT32 num = 0, den = 0, m = 0;
    MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &num, &den);
    fps = (num && den) ? double(num) / den : 30.0;
    frameDur_ = (num && den) ? LONGLONG(10000000.0 * den / num + 0.5) : 333333;
    matrix = (SUCCEEDED(native->GetUINT32(MF_MT_YUV_MATRIX, &m)) && m == MFVideoTransferMatrix_BT709) ? 709 : 601;

    ComPtr<IMFMediaType> out;
    MFCreateMediaType(&out);
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    hr = rd_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, out.Get());
    if (FAILED(hr)) {
        Log(L"no NV12 output %08x: %s", hr, path.c_str());
        rd_.Reset();
        return false;
    }
    ReadType();

    PROPVARIANT v;
    PropVariantInit(&v);
    frames = 0;
    if (SUCCEEDED(rd_->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)) && frameDur_)
        frames = int(std::llround(double(v.uhVal.QuadPart) / double(frameDur_)));
    PropVariantClear(&v);
    return true;
}

void ClipReader::ReadType() {
    ComPtr<IMFMediaType> t;
    if (FAILED(rd_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &t))) return;
    UINT32 fw = 0, fh = 0;
    MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &fw, &fh);
    w = fw;
    h = fh;
    MFVideoArea area{};
    UINT32 size = 0;
    if (SUCCEEDED(t->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8 *)&area, sizeof area, &size)) && area.Area.cx > 0) {
        w = UINT(area.Area.cx);
        h = UINT(area.Area.cy);
    }
    planeH = fh;
    w &= ~1u;   // NV12 needs even sizes
    h &= ~1u;
}

bool ClipReader::Read(ComPtr<IMFSample> &keep, ComPtr<ID3D11Texture2D> &tex, UINT &sub,
                      ComPtr<IMFMediaBuffer> &cpu, int &index) {
    if (!rd_) return false;
    for (;;) {
        DWORD flags = 0;
        LONGLONG ts = 0;
        ComPtr<IMFSample> s;
        HRESULT hr = rd_->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &s);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
            Log(L"decode error %08x", hr);
            error = true;
            return false;
        }
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) ReadType();
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) return false;
        if (!s) continue;
        ComPtr<IMFMediaBuffer> b;
        if (FAILED(s->GetBufferByIndex(0, &b))) continue;
        tex.Reset();
        cpu.Reset();
        ComPtr<IMFDXGIBuffer> db;
        if (SUCCEEDED(b.As(&db))) {
            db->GetResource(IID_PPV_ARGS(&tex));
            db->GetSubresourceIndex(&sub);
        } else {
            cpu = b;
        }
        // Count frames instead of trusting timestamps: AVI has no presentation times, so B-frame clips come out
        // with shuffled timestamps (0, 2, 1, 4, 3...) even though the pictures are in display order.
        index = counter_++;
        keep = s;
        return true;
    }
}

// ---------- FramePipe ----------

void FramePipe::Init(ID3D11Device *dev, int slots) {
    dev_ = dev;
    slots_.assign(slots, Slot{});
    refs_.assign(slots, 0);
    free_.clear();
    for (int i = slots - 1; i >= 0; i--) free_.push_back(i);
}

bool FramePipe::Prepare(Slot &s, UINT w, UINT h) {
    if (s.tex && s.w == w && s.h == h) return true;
    s = Slot{};
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w;
    d.Height = h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_NV12;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(dev_->CreateTexture2D(&d, nullptr, &s.tex))) return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC v{};
    v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    v.Texture2D.MipLevels = 1;
    v.Format = DXGI_FORMAT_R8_UNORM;         // plane 0: Y
    if (FAILED(dev_->CreateShaderResourceView(s.tex.Get(), &v, &s.y))) return false;
    v.Format = DXGI_FORMAT_R8G8_UNORM;       // plane 1: UV
    if (FAILED(dev_->CreateShaderResourceView(s.tex.Get(), &v, &s.uv))) return false;
    s.w = w;
    s.h = h;
    return true;
}

int FramePipe::Acquire(UINT w, UINT h, const std::atomic<bool> &stop) {
    int i;
    {
        std::unique_lock<std::mutex> l(m_);
        cv_.wait(l, [&] { return stop.load() || !free_.empty(); });
        if (stop) return -1;
        i = free_.back();
        free_.pop_back();
        refs_[i] = 1;
    }
    if (!Prepare(slots_[i], w, h)) {
        Log(L"can't make a %ux%u NV12 texture", w, h);
        Release(i);
        return -1;
    }
    return i;
}

void FramePipe::AddRef(int slot) {
    if (slot < 0) return;
    std::lock_guard<std::mutex> l(m_);
    refs_[slot]++;
}

void FramePipe::Release(int slot) {
    if (slot < 0) return;
    {
        std::lock_guard<std::mutex> l(m_);
        if (refs_[slot] <= 0 || --refs_[slot] > 0) return;
        free_.push_back(slot);
    }
    cv_.notify_all();
}

void FramePipe::Push(const Frame &f) {
    std::lock_guard<std::mutex> l(m_);
    q_.push_back(f);
}

bool FramePipe::Pop(Frame &f) {
    std::lock_guard<std::mutex> l(m_);
    if (q_.empty()) return false;
    f = q_.front();
    q_.pop_front();
    return true;
}

bool FramePipe::Peek(Frame &f) {
    std::lock_guard<std::mutex> l(m_);
    if (q_.empty()) return false;
    f = q_.front();
    return true;
}

size_t FramePipe::Queued() {
    std::lock_guard<std::mutex> l(m_);
    return q_.size();
}
