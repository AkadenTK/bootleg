#include "win/audio.h"

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <cstring>
#include <future>

#include "win/util.h"

namespace bootleg::win {
namespace {

// The render client's methods after IUnknown: GetBuffer (3), ReleaseBuffer (4).
using GetBufferFn = HRESULT(STDMETHODCALLTYPE*)(IAudioRenderClient*, UINT32, BYTE**);
using ReleaseBufferFn = HRESULT(STDMETHODCALLTYPE*)(IAudioRenderClient*, UINT32, DWORD);

void** g_vtable = nullptr;
GetBufferFn g_get = nullptr;
ReleaseBufferFn g_release = nullptr;
std::atomic<AudioTap*> g_tap{nullptr};
std::atomic<int> g_in_hook{0};
// The buffer each render client was last given (render clients are few; a small table is enough).
struct Pending {
    IAudioRenderClient* client;
    BYTE* data;
};
Pending g_pending[8] = {};
std::mutex g_pending_mu;

HRESULT STDMETHODCALLTYPE hook_get(IAudioRenderClient* self, UINT32 frames, BYTE** data) {
    ++g_in_hook;
    HRESULT hr = g_get(self, frames, data);
    if (SUCCEEDED(hr) && data) {
        std::lock_guard<std::mutex> lock(g_pending_mu);
        Pending* slot = nullptr;
        for (Pending& p : g_pending)
            if (p.client == self || (!slot && !p.client)) slot = &p;
        if (slot) *slot = {self, *data};
    }
    --g_in_hook;
    return hr;
}

HRESULT STDMETHODCALLTYPE hook_release(IAudioRenderClient* self, UINT32 frames, DWORD flags) {
    ++g_in_hook;
    BYTE* data = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_pending_mu);
        for (Pending& p : g_pending)
            if (p.client == self) data = p.data;
    }
    if (AudioTap* tap = g_tap.load(); tap && frames)
        tap->on_release(self, data, frames, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data);
    HRESULT hr = g_release(self, frames, flags);
    --g_in_hook;
    return hr;
}

bool patch(void** slot, void* value) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

// Opens a render stream of our own on the default device to reach the render client's methods, which every
// stream in the process shares, and the device's mix format, which the client's sound system mixes to.
bool install(AudioTap::Format& format, std::string& error) {
    auto job = [&]() -> bool {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return error = "COM", false;
        IMMDeviceEnumerator* en = nullptr;
        IMMDevice* dev = nullptr;
        IAudioClient* ac = nullptr;
        IAudioRenderClient* rc = nullptr;
        WAVEFORMATEX* wf = nullptr;
        bool ok = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                             __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) &&
            SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) &&
            SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&ac))) &&
            SUCCEEDED(ac->GetMixFormat(&wf)) &&
            SUCCEEDED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, wf, nullptr)) &&
            SUCCEEDED(ac->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&rc)));
        if (ok) {
            format.rate = wf->nSamplesPerSec;
            format.channels = wf->nChannels;
            format.bits = wf->wBitsPerSample;
            format.block_align = wf->nBlockAlign;
            format.is_float = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
                (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
                 reinterpret_cast<WAVEFORMATEXTENSIBLE*>(wf)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
            void** vt = *reinterpret_cast<void***>(rc);
            if (vt[3] != reinterpret_cast<void*>(&hook_get)) {
                g_vtable = vt;
                g_get = reinterpret_cast<GetBufferFn>(vt[3]);
                g_release = reinterpret_cast<ReleaseBufferFn>(vt[4]);
                ok = patch(&vt[3], reinterpret_cast<void*>(&hook_get)) &&
                    patch(&vt[4], reinterpret_cast<void*>(&hook_release));
            }
        } else {
            error = "no audio output device";
        }
        if (wf) CoTaskMemFree(wf);
        if (rc) rc->Release();
        if (ac) ac->Release();
        if (dev) dev->Release();
        if (en) en->Release();
        CoUninitialize();
        return ok;
    };
    // COM on a thread of our own, so the game thread's COM state is left alone.
    return std::async(std::launch::async, job).get();
}

} // namespace

bool AudioTap::start(const std::string& raw_path, std::string& error) {
    stop();
    if (!g_vtable && !install(format_, error)) return false;
    if (!format_.rate && !install(format_, error)) return false;
    file_ = CreateFileW(widen(raw_path).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file_ == INVALID_HANDLE_VALUE) return error = "can't write " + raw_path, false;
    {
        std::lock_guard<std::mutex> lock(mu_);
        blocks_.clear();
        pending_.clear();
        stopping_ = false;
    }
    samples_ = 0;
    client_ = nullptr;
    writer_ = std::thread([this] { writer_loop(); });
    running_ = true;
    g_tap = this;
    return true;
}

void AudioTap::stop() {
    if (!running_) return;
    g_tap = nullptr;
    while (g_in_hook.load()) Sleep(1);
    running_ = false;
    {
        std::lock_guard<std::mutex> lock(mu_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (writer_.joinable()) writer_.join();
    CloseHandle(file_);
    file_ = INVALID_HANDLE_VALUE;
}

void AudioTap::on_release(void* client, const BYTE* data, uint32_t frames, bool silent) {
    if (!client_) client_ = client;
    if (client != client_) return; // follow one stream: the client's mix
    std::vector<uint8_t> bytes(size_t(frames) * format_.block_align);
    if (!silent) std::memcpy(bytes.data(), data, bytes.size());
    std::lock_guard<std::mutex> lock(mu_);
    blocks_.push_back({now_us(), samples_.load(), frames});
    samples_ += frames;
    pending_.push_back(std::move(bytes));
    cv_.notify_all();
}

std::vector<AudioTap::Block> AudioTap::blocks() {
    std::lock_guard<std::mutex> lock(mu_);
    return blocks_;
}

void AudioTap::writer_loop() {
    for (;;) {
        std::vector<uint8_t> bytes;
        {
            std::unique_lock<std::mutex> lock(mu_);
            cv_.wait(lock, [&] { return !pending_.empty() || stopping_; });
            if (pending_.empty()) return;
            bytes = std::move(pending_.front());
            pending_.pop_front();
        }
        DWORD n;
        WriteFile(file_, bytes.data(), DWORD(bytes.size()), &n, nullptr);
    }
}

bool write_audio(const std::string& ffmpeg, const std::string& raw_path, const AudioTap::Format& f,
                 const std::vector<AudioTap::Block>& blocks, int64_t start_us, int64_t duration_us,
                 const std::string& out_path, std::string& error) {
    if (blocks.empty() || !f.rate) return error = "no audio captured", false;
    // Samples are handed over in blocks, each stamped when handed over. With the nominal rate, the sample handed
    // over at time t is about intercept + rate * t; the median over the blocks near the run takes out jitter.
    std::vector<double> intercepts;
    for (const AudioTap::Block& b : blocks)
        if (b.us >= start_us - 5000000 && b.us <= start_us + duration_us + 5000000)
            intercepts.push_back(double(b.first_sample) - double(b.us) * f.rate / 1e6);
    if (intercepts.empty()) return error = "no audio blocks during the run", false;
    std::nth_element(intercepts.begin(), intercepts.begin() + intercepts.size() / 2, intercepts.end());
    const double intercept = intercepts[intercepts.size() / 2];
    const int64_t first = std::max<int64_t>(0, int64_t(intercept + double(start_us) * f.rate / 1e6 + 0.5));
    const int64_t count = int64_t(double(duration_us) * f.rate / 1e6 + 0.5);

    const char* sample_format = f.is_float ? (f.bits == 64 ? "f64le" : "f32le")
                                           : (f.bits == 16       ? "s16le"
                                                  : f.bits == 24 ? "s24le"
                                                                 : "s32le");
    std::string cmd = "\"" + ffmpeg + "\" -hide_banner -nostdin -loglevel error -y -f " + sample_format + " -ar " +
        std::to_string(f.rate) + " -ac " + std::to_string(f.channels) + " -i \"" + raw_path +
        "\" -af atrim=start_sample=" + std::to_string(first) + ":end_sample=" + std::to_string(first + count) +
        ",asetpts=PTS-STARTPTS -c:a flac \"" + out_path + "\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::wstring w = widen(cmd);
    if (!CreateProcessW(nullptr, w.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return error = "can't start ffmpeg for the audio", false;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (code != 0) return error = "ffmpeg failed writing the audio", false;
    return true;
}

void uninstall_audio_hook() {
    if (!g_vtable) return;
    g_tap = nullptr;
    patch(&g_vtable[3], reinterpret_cast<void*>(g_get));
    patch(&g_vtable[4], reinterpret_cast<void*>(g_release));
    while (g_in_hook.load()) Sleep(1);
    g_vtable = nullptr;
    std::lock_guard<std::mutex> lock(g_pending_mu);
    for (Pending& p : g_pending) p = {};
}

} // namespace bootleg::win
