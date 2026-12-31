// 2D drawing for the menus and the race display: images, rectangles, text.
// Everything is placed on a 640 x 480 screen, whatever the TV mode.
#ifndef WIIUI_H
#define WIIUI_H

#include <gccore.h>
#include <string>

namespace WiiUI
{
    struct Image;

    enum LoadMode
    {
        Plain,      // as stored; uses the file's alpha if it has any
        BlackKey,   // black is transparent
        Mask        // brightness becomes opacity, drawn in the colour given
    };

    enum Font { Big, Small };
    enum Align { Left, Center, Right };

    // Path under sd:/dirttrack/wii_data/data. Reads .tex, .tga and .bmp. Kept until freeImages().
    // NULL if the file is missing, which every draw call accepts.
    Image* load(const std::string& path, LoadMode mode = Plain);
    void freeImages();
    int width(const Image* image);
    int height(const Image* image);

    // Colours are 0xRRGGBBAA.
    void begin();
    // Everything is laid out for a 4:3 screen. On a wide one, what is drawn after this keeps its shape: x values are
    // brought in towards the given one. unsqueeze() for what should fill the screen.
    void squeeze(float about);
    void unsqueeze();
    bool isWide();
    void image(const Image* image, float x, float y, float w, float h, u32 colour = 0xFFFFFFFF);
    // Part of an image; u and v run from 0 to 1.
    void part(const Image* image, float x, float y, float w, float h, float u0, float v0, float u1, float v1, u32 colour = 0xFFFFFFFF);
    // Any four corners, clockwise from the top left, as x,y pairs and u,v pairs.
    void quad(const Image* image, const float xy[8], const float uv[8], u32 colour = 0xFFFFFFFF);
    void rect(float x, float y, float w, float h, u32 colour);
    // Any four corners in one colour.
    void blot(const float xy[8], u32 colour);
    // Many triangles at once, for what has been put on the screen already: x, y, u, v for each corner.
    void triangles(const Image* image, const float* xyuv, const u32* colours, int corners);
    // The same for a solid thing: x, y, depth, u, v for each corner. Near is 1, far is 0. What is behind stays hidden.
    void solid(const Image* image, const float* xyzuv, const u32* colours, int corners);
    // The look of the original menus: 0 is ours, 1 and 2 are Dirt Track Racing's and Dirt Track Racing 2's, which is
    // their own letters, and words with a capital in front. 0 again after begin().
    void setStyle(int style);
    int style();
    // Moves and sizes what follows: a place p goes to at + p * size. fit(0, 1, 0, 1) for none, as after begin().
    void fit(float atX, float sizeX, float atY, float sizeY);
    // Leans the text that follows, by this part of its height. 0 is upright.
    void lean(float part);
    // size is the height of a capital letter. y is the top of it.
    float textWidth(Font font, const std::string& text, float size);
    void text(Font font, float x, float y, float size, const std::string& text, u32 colour = 0xFFFFFFFF, Align align = Left);
}

#endif
