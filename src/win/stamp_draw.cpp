#include "win/stamp_draw.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bootleg::win {
namespace {

constexpr int kMargin = 8;

struct Vertex {
    float x, y, z, rhw;
    float u, v;
};
constexpr DWORD kFvf = D3DFVF_XYZRHW | D3DFVF_TEX1;

} // namespace

bool StampRenderer::init(IDirect3DDevice8* device, int frame_height, std::string& error) {
    release();
    device_ = device;
    const int text_px = std::max(8, int(std::lround(14.0 * frame_height / 1080.0)));
    pad_ = std::max(1, int(std::lround(2.0 * frame_height / 1080.0)));
    tex_w_ = 2048;
    tex_h_ = 16;
    while (tex_h_ < text_px * 2 + 2 * pad_) tex_h_ *= 2;

    dc_ = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = tex_w_;
    bi.bmiHeader.biHeight = -tex_h_; // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    bitmap_ = CreateDIBSection(dc_, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bits_ = static_cast<uint32_t*>(bits);
    font_ = CreateFontW(-text_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                        CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Courier New");
    if (!dc_ || !bitmap_ || !font_) return release(), error = "can't create the stamp bitmap", false;
    old_bitmap_ = SelectObject(dc_, bitmap_);
    old_font_ = SelectObject(dc_, font_);
    SetTextColor(dc_, RGB(255, 255, 255));
    SetBkColor(dc_, RGB(0, 0, 0));
    SetBkMode(dc_, OPAQUE);

    if (FAILED(device->CreateTexture(UINT(tex_w_), UINT(tex_h_), 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture_)))
        return release(), error = "can't create the stamp texture", false;
    if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &state_block_))) {
        state_block_ = 0;
        return release(), error = "can't create a state block", false;
    }
    return true;
}

void StampRenderer::release() {
    if (state_block_ && device_) device_->DeleteStateBlock(state_block_);
    state_block_ = 0;
    if (texture_) texture_->Release();
    texture_ = nullptr;
    if (dc_) {
        if (old_font_) SelectObject(dc_, old_font_);
        if (old_bitmap_) SelectObject(dc_, old_bitmap_);
        DeleteDC(dc_);
    }
    if (font_) DeleteObject(font_);
    if (bitmap_) DeleteObject(bitmap_);
    dc_ = nullptr;
    font_ = nullptr;
    bitmap_ = nullptr;
    old_font_ = old_bitmap_ = nullptr;
    bits_ = nullptr;
    device_ = nullptr;
}

void StampRenderer::draw(const std::string& text) {
    if (!texture_) return;

    // Text into the bitmap.
    SIZE size{};
    GetTextExtentPoint32A(dc_, text.c_str(), int(text.size()), &size);
    const int w = std::min(tex_w_, int(size.cx) + 2 * pad_);
    const int h = std::min(tex_h_, int(size.cy) + 2 * pad_);
    RECT all{0, 0, w, h};
    FillRect(dc_, &all, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    TextOutA(dc_, pad_, pad_, text.c_str(), int(text.size()));
    GdiFlush();

    // Bitmap into the texture, opaque.
    D3DLOCKED_RECT lr;
    if (FAILED(texture_->LockRect(0, &lr, nullptr, 0))) return;
    for (int y = 0; y < h; ++y) {
        uint32_t* dst = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(lr.pBits) + y * lr.Pitch);
        const uint32_t* src = bits_ + size_t(y) * tex_w_;
        for (int x = 0; x < w; ++x) dst[x] = src[x] | 0xFF000000u;
    }
    texture_->UnlockRect(0);

    // The quad, on the back buffer, with every state put back afterwards.
    IDirect3DSurface8* back = nullptr;
    IDirect3DSurface8* old_rt = nullptr;
    IDirect3DSurface8* old_depth = nullptr;
    if (FAILED(device_->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &back))) return;
    device_->GetRenderTarget(&old_rt);
    device_->GetDepthStencilSurface(&old_depth);
    device_->CaptureStateBlock(state_block_);

    D3DSURFACE_DESC desc;
    back->GetDesc(&desc);
    device_->SetRenderTarget(back, nullptr);
    D3DVIEWPORT8 vp{0, 0, desc.Width, desc.Height, 0.0f, 1.0f};
    device_->SetViewport(&vp);
    device_->SetVertexShader(kFvf);
    device_->SetPixelShader(0);
    device_->SetTexture(0, texture_);
    device_->SetTexture(1, nullptr);
    device_->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    device_->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    device_->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    device_->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    device_->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    device_->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    device_->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    device_->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
    device_->SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    device_->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    device_->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    device_->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    device_->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    device_->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    device_->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device_->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device_->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device_->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device_->SetRenderState(D3DRS_LIGHTING, FALSE);
    device_->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device_->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device_->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device_->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);

    // Pixel centres sit at .5 in Direct3D 8: shift by half a pixel so texels map 1:1.
    const float x0 = kMargin - 0.5f, y0 = kMargin - 0.5f, x1 = x0 + w, y1 = y0 + h;
    const float u1 = float(w) / tex_w_, v1 = float(h) / tex_h_;
    const Vertex quad[4] = {
        {x0, y0, 0, 1, 0, 0}, {x1, y0, 0, 1, u1, 0}, {x0, y1, 0, 1, 0, v1}, {x1, y1, 0, 1, u1, v1}};
    if (SUCCEEDED(device_->BeginScene())) {
        device_->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex));
        device_->EndScene();
    }
    box_ = RECT{kMargin, kMargin, kMargin + w, kMargin + h};

    device_->ApplyStateBlock(state_block_);
    device_->SetRenderTarget(old_rt, old_depth);
    if (old_rt) old_rt->Release();
    if (old_depth) old_depth->Release();
    back->Release();
}

} // namespace bootleg::win
