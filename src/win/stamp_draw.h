// Draws the stamp (spec, "The stamp") onto the back buffer: one line, white on a black box, 8 px from the
// top-left corner, text 14 px high at 1080 lines and scaled with the frame height. GDI renders the text into
// a bitmap, which is drawn as a textured quad last, after the game's own drawing.
#pragma once
#include <windows.h>
#include <d3d8.h>

#include <string>

namespace bootleg::win {

class StampRenderer {
public:
    ~StampRenderer() { release(); }

    bool init(IDirect3DDevice8* device, int frame_height, std::string& error);
    void release();
    bool ready() const { return texture_ != nullptr; }

    void draw(const std::string& text);

    // The box drawn last frame, in back buffer pixels: for checking that it stays clear of the dialog box.
    RECT last_box() const { return box_; }

private:
    IDirect3DDevice8* device_ = nullptr;
    IDirect3DTexture8* texture_ = nullptr;
    DWORD state_block_ = 0;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ old_bitmap_ = nullptr;
    HFONT font_ = nullptr;
    HGDIOBJ old_font_ = nullptr;
    uint32_t* bits_ = nullptr;
    int tex_w_ = 0, tex_h_ = 0;
    int pad_ = 2;
    RECT box_{};
};

} // namespace bootleg::win
