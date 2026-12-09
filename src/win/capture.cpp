#include "win/capture.h"

#include <algorithm>

#include "win/encoder.h"
#include "win/util.h"

namespace bootleg::win {

bool Capture::begin(IDirect3DDevice8* device, std::string& error) {
    release();
    IDirect3DSurface8* back = nullptr;
    if (FAILED(device->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back))) return error = "no back buffer", false;
    D3DSURFACE_DESC desc;
    back->GetDesc(&desc);
    back->Release();
    if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8)
        return error = "back buffer format " + std::to_string(int(desc.Format)) + " is not 32-bit", false;
    if (desc.MultiSampleType != D3DMULTISAMPLE_NONE) return error = "back buffer is multisampled", false;

    width_ = int(desc.Width);
    height_ = int(desc.Height);
    for (auto& rt : ring_) {
        if (FAILED(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, FALSE, &rt))) {
            release();
            return error = "can't create the capture ring", false;
        }
    }
    if (FAILED(device->CreateImageSurface(desc.Width, desc.Height, desc.Format, &system_))) {
        release();
        return error = "can't create the readback surface", false;
    }
    device_ = device;
    return true;
}

void Capture::release() {
    for (auto& rt : ring_) {
        if (rt) rt->Release();
        rt = nullptr;
    }
    if (system_) system_->Release();
    system_ = nullptr;
    device_ = nullptr;
    pending_.clear();
}

bool Capture::download(Encoder& encoder, const Pending& p) {
    bool ok = false;
    const int64_t t0 = now_us();
    if (p.copied && SUCCEEDED(device_->CopyRects(ring_[p.frame % kRing], nullptr, 0, system_, nullptr))) {
        const int64_t t1 = now_us();
        stats_.download_us += t1 - t0;
        D3DLOCKED_RECT lr;
        if (SUCCEEDED(system_->LockRect(&lr, nullptr, D3DLOCK_READONLY))) {
            stats_.lock_us += now_us() - t1;
            encoder.submit(static_cast<const uint8_t*>(lr.pBits), lr.Pitch, p.present_us);
            system_->UnlockRect();
            ok = true;
        }
        stats_.submit_us += now_us() - t1;
    }
    if (!ok) {
        encoder.submit(nullptr, 0, p.present_us); // keep one video frame per presented frame
        ++stats_.failures;
    }
    ++stats_.frames;
    return ok;
}

void Capture::grab(Encoder& encoder, int64_t frame, int64_t present_us) {
    const int64_t t0 = now_us();
    // The ring is full when collect() hasn't run since the last few presents: download the oldest now.
    while (int(pending_.size()) >= kRing) {
        if (!download(encoder, pending_.front())) failed_.push_back(pending_.front().frame);
        pending_.pop_front();
    }
    bool copied = false;
    IDirect3DSurface8* back = nullptr;
    if (SUCCEEDED(device_->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back))) {
        copied = SUCCEEDED(device_->CopyRects(back, nullptr, 0, ring_[frame % kRing], nullptr));
        back->Release();
    }
    pending_.push_back({frame, present_us, copied});
    account(now_us() - t0);
    stats_.copy_us += now_us() - t0;
}

void Capture::collect(Encoder& encoder) {
    if (pending_.empty()) return;
    const int64_t t0 = now_us();
    while (!pending_.empty()) {
        if (!download(encoder, pending_.front())) failed_.push_back(pending_.front().frame);
        pending_.pop_front();
    }
    account(now_us() - t0);
}

void Capture::account(int64_t spent) {
    stats_.total_us += spent;
    stats_.max_us = std::max(stats_.max_us, spent);
}

std::vector<int64_t> Capture::take_failed() {
    std::vector<int64_t> out;
    out.swap(failed_);
    return out;
}

void Capture::drain(Encoder& encoder) { collect(encoder); }

} // namespace bootleg::win
