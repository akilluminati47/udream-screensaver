// Decoding clips on the GPU (Media Foundation) and handing frames to the renderer.
#pragma once
#include "common.h"

// One clip opened for GPU decoding. Frames come out as NV12 textures owned by the decoder.
class ClipReader {
public:
    bool Open(const std::wstring &path, IMFDXGIDeviceManager *mgr);
    void Close() { rd_.Reset(); }
    bool IsOpen() const { return rd_ != nullptr; }
    // Next frame. keep holds the decoder's surface until the caller has copied it.
    // Software-decoded frames come back in cpu/cpuPitch instead of tex. Returns false at the end or on error.
    bool Read(ComPtr<IMFSample> &keep, ComPtr<ID3D11Texture2D> &tex, UINT &sub,
              ComPtr<IMFMediaBuffer> &cpu, int &index);
    UINT w = 0, h = 0;          // picture size
    UINT planeH = 0;            // buffer height (UV plane offset for software-decoded frames)
    double fps = 0;
    int frames = 0;             // from the duration
    int matrix = 601;           // 601 or 709
    bool error = false;
private:
    void ReadType();
    ComPtr<IMFSourceReader> rd_;
    LONGLONG frameDur_ = 0;
    int counter_ = 0;
};

// A texture the renderer can sample: NV12 with Y and UV views.
struct Slot {
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> y, uv;
    UINT w = 0, h = 0;
};

struct Layer {
    int slot = -1;              // -1 = black
    int clip = -1, frame = -1;
    int matrix = 601;
};

// What the renderer shows for one video frame: layer a, or a mix of a and b during a fade.
struct Frame {
    Layer a, b;
    float mix = 0;              // weight of b
    double fps = 60;
    int join = 0;               // 0 = same clip, 1 = seamless into a new clip, 2 = fade starts
};

// Decode thread -> render thread. Slots are the bounded resource: the decoder waits for a free one.
class FramePipe {
public:
    void Init(ID3D11Device *dev, int slots);
    int Acquire(UINT w, UINT h, const std::atomic<bool> &stop);   // -1 when stopping; the caller holds one reference
    void AddRef(int slot);                                        // one decoded frame shown in several queued frames
    void Release(int slot);
    void Push(const Frame &f);
    bool Pop(Frame &f);
    bool Peek(Frame &f);        // the next frame, left in the queue (its slots stay held by the queue)
    size_t Queued();
    Slot &At(int i) { return slots_[i]; }
    void Wake() { cv_.notify_all(); }
private:
    bool Prepare(Slot &s, UINT w, UINT h);
    ComPtr<ID3D11Device> dev_;
    std::vector<Slot> slots_;
    std::vector<int> free_, refs_;
    std::deque<Frame> q_;
    std::mutex m_;
    std::condition_variable cv_;
};
