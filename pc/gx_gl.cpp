// The Wii's graphics calls (x360/include/gccore.h), drawn with OpenGL 3.3 through SDL. A sister of x360/gx_xenos.cpp: the
// same vertices, display lists cut into pieces of near triangles, and shadows; only what the GPU is told differs.
#include "../x360/xenos_video.h"
#include "pc.h"

#include <algorithm>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <vector>

#include <SDL.h>
#define GL_GLEXT_PROTOTYPES
#include <SDL_opengl.h>

#include "gl_functions.h"
#include "shaders.h"

namespace
{
    // Indices are 16 bits wide. A multiple of both 3 and 4.
    const u32 kMaxVertices = 60000;

    struct Vertex
    {
        f32 x, y, z;
        u32 colour;
        u32 normal;
        f32 u, v;
    };

    struct Texture
    {
        GLuint name;
        bool mipmaps;
    };

    struct Box { f32 low[3], high[3]; };

    // Triangles of a display list that lie together, as indices of one run of vertices.
    struct Piece
    {
        Box box;
        u32 vertices;// the first of its run
        u32 first, count;// indices
    };

    // What a display list's memory holds.
    struct List
    {
        u32 magic;
        u32 count;
        Piece* pieces;
        u32 pieceCount;
        Box box;
        GLuint array, buffers[2];// vertices, indices
    };
    // Smaller than this on its longest side, or of fewer triangles, a piece is not cut any further.
    const f32 kPieceSide = 100.0f;
    const u32 kPieceTriangles = 48;
    const u32 kListMagic = 0x474C5354;

    SDL_Window* sWindow = NULL;
    u32 sWidth = 1280, sHeight = 720;// of the picture, which is always 16:9
    int sWindowWidth = 1280, sWindowHeight = 720;
    int sAntialiasing = 2, sSamples = -1;
    GLuint sDrawnTo = 0, sColour = 0, sDepth = 0;
    u64 sWaited = 0, sNext60 = 0;
    bool sOpen = false, sDrawing = false, sInStep = false;
    float sClear[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    enum Shader { Plain, Picture, Twice, Mask, ShadePicture, ShadeTwice, Sun, ShaderCount };
    const char* const kPixel[ShaderCount] = {plain_frag, picture_frag, twice_frag, mask_frag, shade_picture_frag, shade_twice_frag, sun_frag};
    enum VertexShader { Game, Car, ShadeGame, ShadeCar, FromSun, VertexShaderCount };
    const char* const kVertex[VertexShaderCount] = {game_vert, car_vert, shade_game_vert, shade_car_vert, sun_vert};
    struct Program { GLuint name; GLint push; } sPrograms[ShaderCount * VertexShaderCount];

    // What the sun sees of the cars: 768x768 for all of them, and 512x512 round the player's at its right.
    const u32 kSunWidth = 1280, kSunHeight = 768, kWide = 768, kFine = 512;
    struct Caster { const void* list; f32 light[3][4]; Box box; };// the box as the wide picture has it
    struct
    {
        GLuint target, texture, depth;
        std::vector<Caster> casters;
        f32 light[3][4], fine[4];
        bool on, there, drawn;// wanted by the player; there is memory for it; this frame has it
        bool pending;
    } sSun;

    // The state that the game has set, and what has changed since the last draw.
    struct
    {
        bool depthTest, depthWrite, blend;
        u32 compare;
        Mtx44 projection;
        bool perspective;
        Mtx model;
        f32 view[4];
        bool fog;
        f32 fogStart, fogStop;
        f32 nearest, farthest;
        GXColor fogColour;
        u8 colourFrom;// GX_CC_*
        bool usesTexture, twice;
        bool lit, shaded;
        u8 lights;
        GXColor ambient;
        GXLightObj lamps[8];
        const Texture* texture;
    } sState;
    bool sStateChanged = true, sMatrixChanged = true, sViewportChanged = true, sTextureChanged = true;
    int sShaderNow = -1;
    f32 sClip[4][4], sView[4];// what the vertex shaders and the GPU have now, which the game may have moved on from
    GLuint sArray = 0, sLooseArray = 0, sLooseBuffer = 0;

    std::vector<Vertex> sVertices;
    Vertex sNext;
    u8 sPrimitive = 0;
    void* sList = NULL;
    std::vector<Vertex> sListVertices;
    bool sKeepOrder = false;

    // Drawn straight from the game, and still open for more of the same kind.
    struct { std::vector<Vertex> vertices; Box box; } sPending;

    XenosVideo::Load sLoad;
#if defined(PC_FAST)
    u64 sFast = 100;
    bool shown() { return sFast % 30u == 29u; }
#else
    bool shown() { return true; }
#endif

    int sMostSamples = 0;
    f32 sMostAnisotropy = 1.0f;

    void drawSun();
    void flushPending();

    // The picture's own size: the largest 16:9 that fits in the window.
    void fit()
    {
        SDL_GL_GetDrawableSize(sWindow, &sWindowWidth, &sWindowHeight);
        const int w = std::max(std::min(sWindowWidth, sWindowHeight * 16 / 9), 320), h = std::max(std::min(sWindowHeight, sWindowWidth * 9 / 16), 180);
        const int samples = std::min(sAntialiasing == 0 ? 0 : 1 << sAntialiasing, sMostSamples);
        if(static_cast<u32>(w) == sWidth && static_cast<u32>(h) == sHeight && samples == sSamples)
            return;
        sWidth = w;
        sHeight = h;
        sSamples = samples;
        if(!sDrawnTo)
        {
            gl::glGenFramebuffers(1, &sDrawnTo);
            gl::glGenRenderbuffers(1, &sColour);
            gl::glGenRenderbuffers(1, &sDepth);
        }
        gl::glBindRenderbuffer(GL_RENDERBUFFER, sColour);
        gl::glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
        gl::glBindRenderbuffer(GL_RENDERBUFFER, sDepth);
        gl::glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
        gl::glBindFramebuffer(GL_FRAMEBUFFER, sDrawnTo);
        gl::glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, sColour);
        gl::glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sDepth);
        if(gl::glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            SYS_Report("video: no picture of %dx%d with %d samples", w, h, samples);
        // The game places things by this size as it goes.
        sState.view[2] = static_cast<f32>(w);
        sState.view[3] = static_cast<f32>(h);
        sViewportChanged = true;
        SYS_Report("video: %dx%d in a window of %dx%d, %d samples", w, h, sWindowWidth, sWindowHeight, samples);
    }

    void startFrame()
    {
        if(!sOpen || sDrawing)
            return;
        fit();
        gl::glDepthMask(GL_TRUE);
        drawSun();
        gl::glBindFramebuffer(GL_FRAMEBUFFER, sDrawnTo);
        gl::glDisable(GL_SCISSOR_TEST);
        gl::glClearColor(sClear[0], sClear[1], sClear[2], 1.0f);
        gl::glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        ++sLoad.frames;
        sStateChanged = sMatrixChanged = sViewportChanged = sTextureChanged = true;
        sShaderNow = -1;
        sArray = 0;
        sDrawing = true;
    }

    void endFrame()
    {
        if(!sDrawing)
            return;
        flushPending();
#if defined(PC_FAST)
        sDrawing = false;
        if(++sFast % 30u)
            return;
#endif
        const int x = (sWindowWidth - static_cast<int>(sWidth)) / 2, y = (sWindowHeight - static_cast<int>(sHeight)) / 2;
        gl::glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        gl::glDisable(GL_SCISSOR_TEST);
        gl::glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        gl::glClear(GL_COLOR_BUFFER_BIT);
        gl::glBindFramebuffer(GL_READ_FRAMEBUFFER, sDrawnTo);
        gl::glBlitFramebuffer(0, 0, sWidth, sHeight, x, y, x + sWidth, y + sHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        pcSavePicture(sWindowWidth, sWindowHeight);
        const u64 before = gettime();
        SDL_GL_SwapWindow(sWindow);
#if defined(PC_FAST)
        return;
#endif
        // The game takes one step a frame, 60 a second, whatever the screen does. With a screen that does 60 itself, this
        // only holds back one that does not wait for it.
        u64 now = gettime();
        sNext60 += 16667;
        if(now > sNext60 + 50000)
            sNext60 = now;
        const u64 until = sNext60 - (sInStep ? 4000 : 0);
        while(now < until)
        {
            if(until - now > 2000)
                SDL_Delay(static_cast<Uint32>((until - now - 1000) / 1000));
            now = gettime();
        }
        sWaited += now - before;
        sDrawing = false;
    }

    GLuint compile(GLenum kind, const char* text)
    {
        const GLuint shader = gl::glCreateShader(kind);
        gl::glShaderSource(shader, 1, &text, NULL);
        gl::glCompileShader(shader);
        GLint good = 0;
        gl::glGetShaderiv(shader, GL_COMPILE_STATUS, &good);
        if(!good)
        {
            char why[1024] = "";
            gl::glGetShaderInfoLog(shader, sizeof(why), NULL, why);
            SYS_Report("video: a shader: %s", why);
        }
        return shader;
    }

    // Made when it is first needed.
    const Program& program(VertexShader vertex, Shader pixel)
    {
        Program& p = sPrograms[pixel * VertexShaderCount + vertex];
        if(p.name)
            return p;
        p.name = gl::glCreateProgram();
        const GLuint v = compile(GL_VERTEX_SHADER, kVertex[vertex]), f = compile(GL_FRAGMENT_SHADER, kPixel[pixel]);
        gl::glAttachShader(p.name, v);
        gl::glAttachShader(p.name, f);
        gl::glLinkProgram(p.name);
        gl::glDeleteShader(v);
        gl::glDeleteShader(f);
        GLint good = 0;
        gl::glGetProgramiv(p.name, GL_LINK_STATUS, &good);
        if(!good)
        {
            char why[1024] = "";
            gl::glGetProgramInfoLog(p.name, sizeof(why), NULL, why);
            SYS_Report("video: shaders %d and %d: %s", vertex, pixel, why);
        }
        gl::glUseProgram(p.name);
        p.push = gl::glGetUniformLocation(p.name, "push");
        const GLint picture = gl::glGetUniformLocation(p.name, "u_picture"), sun = gl::glGetUniformLocation(p.name, "u_sun");
        if(picture >= 0) gl::glUniform1i(picture, 0);
        if(sun >= 0) gl::glUniform1i(sun, 1);
        return p;
    }

    void layOut()
    {
        const GLsizei stride = sizeof(Vertex);
        for(GLuint i = 0; i < 4; ++i)
            gl::glEnableVertexAttribArray(i);
        gl::glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, x)));
        gl::glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, reinterpret_cast<const void*>(offsetof(Vertex, colour)));
        gl::glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, u)));
        gl::glVertexAttribPointer(3, 4, GL_BYTE, GL_TRUE, stride, reinterpret_cast<const void*>(offsetof(Vertex, normal)));
    }

    void useArray(GLuint array)
    {
        if(array != sArray)
            gl::glBindVertexArray(array);
        sArray = array;
    }

    void sendState()
    {
        static const GLenum kCompare[8] = {GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS};
        if(sState.depthTest) gl::glEnable(GL_DEPTH_TEST); else gl::glDisable(GL_DEPTH_TEST);
        gl::glDepthMask(sState.depthTest && sState.depthWrite ? GL_TRUE : GL_FALSE);
        gl::glDepthFunc(kCompare[sState.compare & 7u]);
        if(sState.blend)
        {
            gl::glEnable(GL_BLEND);
            gl::glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO);
        }
        else
            gl::glDisable(GL_BLEND);
        sStateChanged = false;
    }

    void sendViewport()
    {
        gl::glViewport(static_cast<GLint>(sState.view[0]), static_cast<GLint>(sHeight - sState.view[1] - sState.view[3]), static_cast<GLsizei>(sState.view[2]), static_cast<GLsizei>(sState.view[3]));
        memcpy(sView, sState.view, sizeof(sView));
        sViewportChanged = false;
    }

    // Everything that the vertex shaders take. The car's has more after what both have.
    void sendConstants(bool shaded)
    {
        f32 c[28][4];
        memset(c, 0, sizeof(c));
        Mtx44 all;
        for(int row = 0; row < 4; ++row)
            for(int col = 0; col < 4; ++col)
            {
                all[row][col] = col == 3 ? sState.projection[row][3] : 0.0f;
                for(int k = 0; k < 3; ++k)
                    all[row][col] += sState.projection[row][k] * sState.model[k][col];
            }
        for(int col = 0; col < 4; ++col)
        {
            // GX's depth runs from -w to 0, OpenGL's from -w to w, and each view has its own part of it.
            all[2][col] = 2.0f * ((all[2][col] + all[3][col]) * (sState.farthest - sState.nearest) + all[3][col] * sState.nearest) - all[3][col];
            for(int row = 0; row < 4; ++row)
                c[col][row] = sClip[row][col] = all[row][col];
        }
        if(sState.fog && sState.perspective && sState.fogStop > sState.fogStart)
        {
            c[4][0] = 1.0f / (sState.fogStop - sState.fogStart);
            c[4][1] = -sState.fogStart * c[4][0];
        }
        c[5][0] = sState.fogColour.r / 255.0f;
        c[5][1] = sState.fogColour.g / 255.0f;
        c[5][2] = sState.fogColour.b / 255.0f;
        int count = 6;
        if(sState.lit)
        {
            memcpy(c[6], sState.model, sizeof(Mtx));
            c[9][0] = sState.ambient.r / 255.0f;
            c[9][1] = sState.ambient.g / 255.0f;
            c[9][2] = sState.ambient.b / 255.0f;
            int lamp = 0;
            for(int i = 0; i < 8 && lamp < 6; ++i)
            {
                if(!(sState.lights & (1 << i)))
                    continue;
                const GXLightObj& light = sState.lamps[i];
                memcpy(c[10 + lamp], light.position, sizeof(light.position));
                c[16 + lamp][0] = light.colour.r / 255.0f;
                c[16 + lamp][1] = light.colour.g / 255.0f;
                c[16 + lamp][2] = light.colour.b / 255.0f;
                ++lamp;
            }
            for(; lamp < 6; ++lamp)
                c[10 + lamp][1] = 1.0e6f;// dark, but somewhere, so that its direction can be worked out
            count = 22;
        }
        if(shaded)
        {
            for(int row = 0; row < 3; ++row)
                for(int col = 0; col < 4; ++col)
                {
                    c[count + row][col] = col == 3 ? sSun.light[row][3] : 0.0f;
                    for(int k = 0; k < 3; ++k)
                        c[count + row][col] += sSun.light[row][k] * sState.model[k][col];
                }
            memcpy(c[count + 3], sSun.fine, sizeof(sSun.fine));
            count += 4;
        }
        gl::glUniform4fv(sPrograms[sShaderNow].push, count, &c[0][0]);
        sMatrixChanged = false;
    }

    int shaderFor(bool shaded, Shader& pixel, VertexShader& vertex)
    {
        const bool texture = sState.usesTexture && sState.texture;
        pixel = !texture ? Plain : sState.colourFrom == GX_CC_ZERO ? Mask : shaded ? sState.twice ? ShadeTwice : ShadePicture : sState.twice ? Twice : Picture;
        vertex = shaded ? sState.lit ? ShadeCar : ShadeGame : sState.lit ? Car : Game;
        return pixel * VertexShaderCount + vertex;
    }

    bool looksForShadows() { return sState.shaded && sSun.on && sState.usesTexture && sState.texture && sState.colourFrom != GX_CC_ZERO; }

    void useShader(bool shaded)
    {
        Shader pixel;
        VertexShader vertex;
        const int shader = shaderFor(shaded, pixel, vertex);
        if(shader != sShaderNow)
        {
            gl::glUseProgram(program(vertex, pixel).name);
            sShaderNow = shader;
            sMatrixChanged = true;
        }
        if(sMatrixChanged)
            sendConstants(shaded);
    }

    // Whether what comes now is drawn unlike what came last.
    bool changed()
    {
        Shader pixel;
        VertexShader vertex;
        return !sDrawing || sStateChanged || sViewportChanged || sMatrixChanged || (sState.usesTexture && sState.texture && sTextureChanged) ||
            shaderFor(looksForShadows(), pixel, vertex) != sShaderNow;
    }

    bool prepare(bool shaded)
    {
        flushPending();
        startFrame();
        if(!sDrawing)
            return false;
        if(sStateChanged)
            sendState();
        if(sViewportChanged)
            sendViewport();
        useShader(shaded);
        if(sState.usesTexture && sState.texture && sTextureChanged)
        {
            gl::glActiveTexture(GL_TEXTURE0);
            gl::glBindTexture(GL_TEXTURE_2D, sState.texture->name);
            sTextureChanged = false;
        }
        return true;
    }

    void emptyBox(Box& box)
    {
        for(int i = 0; i < 3; ++i)
        {
            box.low[i] = FLT_MAX;
            box.high[i] = -FLT_MAX;
        }
    }
    void grow(Box& box, const f32* low, const f32* high)
    {
        for(int i = 0; i < 3; ++i)
        {
            box.low[i] = std::min(box.low[i], low[i]);
            box.high[i] = std::max(box.high[i], high[i]);
        }
    }
    void grow(Box& box, const Vertex& v) { grow(box, &v.x, &v.x); }

    // The rows of the picture that a box can reach, and how near it comes to the camera; false if it is off the screen.
    bool onScreen(const Box& box, u32& top, u32& bottom, f32& nearest)
    {
        const f32 kLeast = 0.01f;
        f32 high = -FLT_MAX, low = FLT_MAX;
        u32 out = 0x3F;
        bool behind = false;
        nearest = FLT_MAX;
        for(int i = 0; i < 8; ++i)
        {
            const f32 x = i & 1 ? box.high[0] : box.low[0], y = i & 2 ? box.high[1] : box.low[1], z = i & 4 ? box.high[2] : box.low[2];
            f32 p[4];
            for(int row = 0; row < 4; ++row)
                p[row] = sClip[row][0] * x + sClip[row][1] * y + sClip[row][2] * z + sClip[row][3];
            // A little room at the edges, as samples lie beside a pixel's centre.
            const f32 w = p[3], room = fabsf(w) * 0.01f;
            out &= (p[0] < -w - room ? 1 : 0) | (p[0] > w + room ? 2 : 0) | (p[1] < -w - room ? 4 : 0) | (p[1] > w + room ? 8 : 0) |
                (p[2] < -w - room ? 16 : 0) | (p[2] > w + room ? 32 : 0);
            nearest = std::min(nearest, w);
            if(w > kLeast)
            {
                high = std::max(high, p[1] / w);
                low = std::min(low, p[1] / w);
            }
            else
                behind = true;
        }
        if(out)
            return false;
        top = 0;
        bottom = sHeight;
        if(!behind)
        {
            const f32 first = sView[1] + sView[3] * (0.5f - 0.5f * high) - 3.0f, last = sView[1] + sView[3] * (0.5f - 0.5f * low) + 3.0f;
            if(first >= sHeight || last <= 0.0f)
                return false;
            // Only what is certain; a number that is none leaves the whole picture.
            if(first > 0.0f)
                top = static_cast<u32>(first);
            if(last < sHeight)
                bottom = static_cast<u32>(last) + 1u;
            if(bottom <= top)
            {
                top = 0;
                bottom = sHeight;
            }
        }
        return true;
    }

    // A box, given what takes it there.
    void moveBox(const f32 m[3][4], const Box& from, Box& to)
    {
        for(int row = 0; row < 3; ++row)
        {
            f32 middle = m[row][3], reach = 0.0f;
            for(int k = 0; k < 3; ++k)
            {
                middle += m[row][k] * (from.low[k] + from.high[k]) * 0.5f;
                reach += fabsf(m[row][k]) * (from.high[k] - from.low[k]) * 0.5f;
            }
            to.low[row] = middle - reach;
            to.high[row] = middle + reach;
        }
    }

    // Whether any car's shadow can fall into this box. The numbers are those of shade_picture.frag, with some room.
    bool inShadow(const Box& box, f32 nearest, const f32 toSun[3][4])
    {
        if(nearest > 141.0f)// a shadow has faded away 140 units from the camera
            return false;
        Box there;
        moveBox(toSun, box, there);
        f32 low = FLT_MAX, high = -FLT_MAX;
        for(size_t i = 0; i < sSun.casters.size(); ++i)
        {
            const Box& car = sSun.casters[i].box;
            const f32 kRoom = 0.01f;// the shadow's soft edge
            if(there.low[0] > car.high[0] + kRoom || there.high[0] < car.low[0] - kRoom || there.low[1] > car.high[1] + kRoom || there.high[1] < car.low[1] - kRoom)
                continue;
            low = std::min(low, car.low[2]);
            high = std::max(high, car.high[2]);
        }
        // It ends 50 of 200 units below the car, and does not fall on what is nearer to the sun.
        return low <= high && there.high[2] > low - 0.02f && there.low[2] < high + 0.26f;
    }

    void flushPending()
    {
        std::vector<Vertex>& v = sPending.vertices;
        u32 top, bottom;
        f32 nearest;
        if(!v.empty() && sDrawing && shown() && onScreen(sPending.box, top, bottom, nearest))
        {
            useArray(sLooseArray);
            gl::glBindBuffer(GL_ARRAY_BUFFER, sLooseBuffer);
            gl::glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vertex), &v[0], GL_STREAM_DRAW);
            gl::glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(v.size()));
            ++sLoad.draws;
            sLoad.triangles += static_cast<u32>(v.size()) / 3u;
        }
        v.clear();
    }

    // Pieces that follow each other in memory go in one draw.
    struct Run
    {
        const List* list;
        u32 vertices, first, count;

        void draw()
        {
            if(!count)
                return;
            useArray(list->array);
            gl::glDrawElementsBaseVertex(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(static_cast<size_t>(first) * 2u), vertices);
            ++sLoad.draws;
            sLoad.triangles += count / 3u;
            count = 0;
        }
        void add(const Piece& piece)
        {
            if(count && (piece.vertices != vertices || piece.first != first + count))
                draw();
            if(!count)
            {
                vertices = piece.vertices;
                first = piece.first;
            }
            count += piece.count;
        }
    };

    void drawList(const List& list)
    {
        if(!shown())
            return;
        const bool looks = looksForShadows();
        if(!prepare(looks && sState.lit))
            return;
        f32 toSun[3][4];
        if(looks)
            for(int row = 0; row < 3; ++row)
                for(int col = 0; col < 4; ++col)
                {
                    toSun[row][col] = col == 3 ? sSun.light[row][3] : 0.0f;
                    for(int k = 0; k < 3; ++k)
                        toSun[row][col] += sSun.light[row][k] * sState.model[k][col];
                }
        u32 top, bottom;
        f32 nearest;
        sLoad.all += list.count / 3u;
        if(!onScreen(list.box, top, bottom, nearest))
            return;
        // First what no shadow falls on, then the rest.
        const bool any = looks && inShadow(list.box, nearest, toSun);
        for(int shaded = 0; shaded < (any ? 2 : 1); ++shaded)
        {
            Run run = {};
            run.list = &list;
            for(u32 i = 0; i < list.pieceCount; ++i)
            {
                const Piece& piece = list.pieces[i];
                if(!onScreen(piece.box, top, bottom, nearest) || (any && inShadow(piece.box, nearest, toSun)) != (shaded != 0))
                    continue;
                useShader(shaded != 0);
                if(shaded)
                    sLoad.shaded += piece.count / 3u;
                run.add(piece);
            }
            run.draw();
        }
    }

    // Cuts the triangles into pieces that lie together. order holds the number of each triangle, and stays in order within a piece.
    struct Cutter
    {
        const std::vector<Vertex>& in;
        std::vector<u32>& order;
        std::vector<u32>& ends;

        void cut(u32 first, u32 last)
        {
            Box box;
            emptyBox(box);
            for(u32 i = first; i < last; ++i)
                for(u32 k = 0; k < 3; ++k)
                    grow(box, in[order[i] * 3u + k]);
            int axis = 0;
            for(int i = 1; i < 3; ++i)
                if(box.high[i] - box.low[i] > box.high[axis] - box.low[axis])
                    axis = i;
            const u32 half = first + (last - first) / 2u;
            if(last - first > kPieceTriangles && box.high[axis] - box.low[axis] > kPieceSide)
            {
                const std::vector<Vertex>& from = in;
                const auto middle = [&from, axis](u32 t) { return (&from[t * 3u].x)[axis] + (&from[t * 3u + 1u].x)[axis] + (&from[t * 3u + 2u].x)[axis]; };
                std::nth_element(order.begin() + first, order.begin() + half, order.begin() + last, [&middle](u32 a, u32 b)
                {
                    const f32 x = middle(a), y = middle(b);
                    return x != y ? x < y : a < b;
                });
                cut(first, half);
                cut(half, last);
                return;
            }
            std::sort(order.begin() + first, order.begin() + last);
            ends.push_back(last);
        }
    };

    struct SameVertex { bool operator()(const Vertex& a, const Vertex& b) const { return !memcmp(&a, &b, sizeof(Vertex)); } };
    struct HashVertex
    {
        size_t operator()(const Vertex& v) const
        {
            const u32* const w = reinterpret_cast<const u32*>(&v);
            u32 h = 2166136261u;
            for(u32 i = 0; i < sizeof(Vertex) / 4u; ++i)
                h = (h ^ w[i]) * 16777619u ^ (h >> 15);
            return h;
        }
    };

    bool buildList(List& list, const std::vector<Vertex>& in, bool keepOrder)
    {
        const u32 triangles = static_cast<u32>(in.size() / 3u);
        std::vector<u32> order(triangles), ends;
        for(u32 i = 0; i < triangles; ++i)
            order[i] = i;
        if(keepOrder)
            for(u32 i = 0; i < triangles; i += kPieceTriangles)
                ends.push_back(std::min(i + kPieceTriangles, triangles));
        else
        {
            Cutter cutter = {in, order, ends};
            cutter.cut(0, triangles);
        }
        // Corners that are the same in all are kept once. A run of vertices ends where the next piece might not fit.
        std::vector<Vertex> out;
        std::vector<u16> indices;
        std::vector<Piece> pieces;
        std::vector<u32> starts;// the first vertex of each piece's run
        std::unordered_map<Vertex, u16, HashVertex, SameVertex> known;
        out.reserve(in.size() / 2u);
        indices.reserve(in.size() + 1u);
        u32 start = 0, first = 0;
        emptyBox(list.box);
        for(size_t p = 0; p < ends.size(); ++p)
            for(u32 from = first; from < ends[p]; first = from)
            {
                // A piece that can't be cut, of many triangles in one place, is told apart by number.
                const u32 to = std::min(ends[p], from + kMaxVertices / 3u);
                if(out.size() - start + (to - from) * 3u > kMaxVertices)
                {
                    start = static_cast<u32>(out.size());
                    known.clear();
                }
                Piece piece = {};
                emptyBox(piece.box);
                piece.first = static_cast<u32>(indices.size());
                piece.count = (to - from) * 3u;
                for(; from < to; ++from)
                    for(u32 k = 0; k < 3; ++k)
                    {
                        const Vertex& v = in[order[from] * 3u + k];
                        const std::pair<std::unordered_map<Vertex, u16, HashVertex, SameVertex>::iterator, bool> at =
                            known.insert(std::make_pair(v, static_cast<u16>(out.size() - start)));
                        if(at.second)
                            out.push_back(v);
                        indices.push_back(at.first->second);
                        grow(piece.box, v);
                    }
                grow(list.box, piece.box.low, piece.box.high);
                pieces.push_back(piece);
                starts.push_back(start);
            }
        list.pieces = static_cast<Piece*>(malloc(pieces.size() * sizeof(Piece)));
        if(!list.pieces)
            return false;
        gl::glGenVertexArrays(1, &list.array);
        gl::glGenBuffers(2, list.buffers);
        gl::glBindVertexArray(list.array);
        gl::glBindBuffer(GL_ARRAY_BUFFER, list.buffers[0]);
        gl::glBufferData(GL_ARRAY_BUFFER, out.size() * sizeof(Vertex), &out[0], GL_STATIC_DRAW);
        gl::glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, list.buffers[1]);
        gl::glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * 2u, &indices[0], GL_STATIC_DRAW);
        layOut();
        gl::glBindVertexArray(0);
        sArray = 0;
        list.count = static_cast<u32>(in.size());
        list.pieceCount = static_cast<u32>(pieces.size());
        for(size_t i = 0; i < pieces.size(); ++i)
        {
            pieces[i].vertices = starts[i];
            list.pieces[i] = pieces[i];
        }
        sLoad.listVertices += out.size();
        return true;
    }

    // A caster into one part of the picture: its square's left edge and side, and the scale and offset onto it.
    void drawCaster(const Caster& caster, u32 left, u32 side, f32 scale, f32 x, f32 y)
    {
        const List* const list = static_cast<const List*>(caster.list);
        f32 c[4][4] = {};
        for(int col = 0; col < 4; ++col)
        {
            const f32 one = col == 3 ? 1.0f : 0.0f;
            const f32 across = (caster.light[0][col] * scale + one * x) * side + one * left;
            const f32 down = (caster.light[1][col] * scale + one * y) * side;
            // Row 0 of a texture is at the bottom here, so the picture is drawn the way up that it is read.
            c[0][col] = across * 2.0f / kSunWidth - one;
            c[1][col] = down * 2.0f / kSunHeight - one;
            c[2][col] = caster.light[2][col];
        }
        gl::glUniform4fv(program(FromSun, Sun).push, 4, &c[0][0]);
        useArray(list->array);
        for(u32 i = 0; i < list->pieceCount; ++i)
        {
            const Piece& piece = list->pieces[i];
            gl::glDrawElementsBaseVertex(GL_TRIANGLES, piece.count, GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(static_cast<size_t>(piece.first) * 2u), piece.vertices);
        }
    }

    // Before the frame itself.
    void drawSun()
    {
        sSun.drawn = false;
        if(!sSun.pending)
            return;
        sSun.pending = false;
        gl::glBindFramebuffer(GL_FRAMEBUFFER, sSun.target);
        gl::glViewport(0, 0, kSunWidth, kSunHeight);
        gl::glDisable(GL_SCISSOR_TEST);
        gl::glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        gl::glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        gl::glEnable(GL_DEPTH_TEST);
        gl::glDepthFunc(GL_LESS);
        gl::glDisable(GL_BLEND);
        gl::glEnable(GL_SCISSOR_TEST);
        gl::glUseProgram(program(FromSun, Sun).name);
        sArray = 0;
        // An empty edge, as what lies outside takes its colour from there.
        gl::glScissor(4, 4, kWide - 8, kWide - 8);
        for(size_t i = 0; i < sSun.casters.size(); ++i)
            drawCaster(sSun.casters[i], 0, kWide, 1.0f, 0.0f, 0.0f);
        gl::glScissor(kWide + 4, 4, kFine - 8, kFine - 8);
        for(size_t i = 0; i < sSun.casters.size(); ++i)
        {
            const f32 x = sSun.casters[i].light[0][3] * sSun.fine[0] + sSun.fine[1], y = sSun.casters[i].light[1][3] * sSun.fine[0] + sSun.fine[2];
            if(x > -1.0f && x < 2.0f && y > -1.0f && y < 2.0f)
                drawCaster(sSun.casters[i], kWide, kFine, sSun.fine[0], sSun.fine[1], sSun.fine[2]);
        }
        gl::glDisable(GL_SCISSOR_TEST);
        gl::glActiveTexture(GL_TEXTURE1);
        gl::glBindTexture(GL_TEXTURE_2D, sSun.texture);
        sSun.drawn = true;
    }

    // Quads, fans and strips become triangles.
    void addTriangles(std::vector<Vertex>& out)
    {
        const std::vector<Vertex>& in = sVertices;
        switch(sPrimitive)
        {
        case GX_TRIANGLES:
            out.insert(out.end(), in.begin(), in.end() - in.size() % 3);
            break;
        case GX_QUADS:
            for(size_t i = 0; i + 3 < in.size(); i += 4)
            {
                const Vertex six[6] = {in[i], in[i + 1], in[i + 2], in[i], in[i + 2], in[i + 3]};
                out.insert(out.end(), six, six + 6);
            }
            break;
        case GX_TRIANGLEFAN:
            for(size_t i = 1; i + 1 < in.size(); ++i)
            {
                const Vertex three[3] = {in[0], in[i], in[i + 1]};
                out.insert(out.end(), three, three + 3);
            }
            break;
        case GX_TRIANGLESTRIP:
            for(size_t i = 0; i + 2 < in.size(); ++i)
                out.insert(out.end(), in.begin() + i, in.begin() + i + 3);
            break;
        }
    }
}

namespace XenosVideo
{
    int width() { return static_cast<int>(sWidth); }
    int height() { return static_cast<int>(sHeight); }
    int antialiasing() { return sAntialiasing; }
    void setAntialiasing(int level) { sAntialiasing = level < 0 ? 0 : level > 2 ? 2 : level; }

    bool realShadows() { return sSun.on && sSun.there; }
    void setRealShadows(bool on) { sSun.on = on; }

    void keepOrder(bool keep) { sKeepOrder = keep; }

    Load load()
    {
        const Load all = sLoad;
        sLoad = Load();
        return all;
    }

    void startShadows(const f32 light[3][4], const f32 fine[3])
    {
        sSun.casters.clear();
        sSun.pending = sOpen && !sDrawing && sSun.there;
        memcpy(sSun.light, light, sizeof(sSun.light));
        memcpy(sSun.fine, fine, 3 * sizeof(f32));
    }

    void castShadow(const void* data, const f32 light[3][4])
    {
        const List* const list = static_cast<const List*>(data);
        if(!sSun.pending || !list || list->magic != kListMagic)
            return;
        Caster caster;
        caster.list = list;
        memcpy(caster.light, light, sizeof(caster.light));
        moveBox(light, list->box, caster.box);
        sSun.casters.push_back(caster);
    }

    void shade()
    {
        startFrame();
        if(sSun.drawn)
            sState.shaded = true;
    }

    bool open()
    {
        if(sOpen)
            return true;
        sWindow = pcOpenWindow(sInStep);
        if(!sWindow || !gl::load())
            return false;
        SYS_Report("video: %s, OpenGL %s, %s", gl::glGetString(GL_RENDERER), gl::glGetString(GL_VERSION), sInStep ? "in step with the screen" : "by the clock");
        gl::glGetIntegerv(GL_MAX_SAMPLES, &sMostSamples);
        if(SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic") || SDL_GL_ExtensionSupported("GL_ARB_texture_filter_anisotropic"))
            gl::glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &sMostAnisotropy);
        gl::glGenVertexArrays(1, &sLooseArray);
        gl::glGenBuffers(1, &sLooseBuffer);
        gl::glBindVertexArray(sLooseArray);
        gl::glBindBuffer(GL_ARRAY_BUFFER, sLooseBuffer);
        layOut();
        gl::glGenTextures(1, &sSun.texture);
        gl::glBindTexture(GL_TEXTURE_2D, sSun.texture);
        gl::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kSunWidth, kSunHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl::glGenRenderbuffers(1, &sSun.depth);
        gl::glBindRenderbuffer(GL_RENDERBUFFER, sSun.depth);
        gl::glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, kSunWidth, kSunHeight);
        gl::glGenFramebuffers(1, &sSun.target);
        gl::glBindFramebuffer(GL_FRAMEBUFFER, sSun.target);
        gl::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sSun.texture, 0);
        gl::glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sSun.depth);
        sSun.there = gl::glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        sSun.on = true;
        guMtxIdentity(sState.model);
        sState.compare = GX_LEQUAL;
        sState.depthTest = sState.depthWrite = true;
        sState.view[2] = static_cast<f32>(sWidth);
        sState.view[3] = static_cast<f32>(sHeight);
        sOpen = true;
        fit();
        return true;
    }

    void show(u8 r, u8 g, u8 b)
    {
        sClear[0] = r / 255.0f;
        sClear[1] = g / 255.0f;
        sClear[2] = b / 255.0f;
        startFrame();
        endFrame();
    }

    u64 waited()
    {
        const u64 all = sWaited;
        sWaited = 0;
        return all;
    }

    u32 retraces() { return static_cast<u32>(gettime() * 60u / 1000000u); }
}

extern "C" {

/////////////////////////////////////////////////////////////////////////////
// Drawing

void GX_Begin(u8 primitive, u8, u16 count)
{
    sPrimitive = primitive;
    sVertices.clear();
    sVertices.reserve(count);
    sNext = Vertex();
}

void GX_Position3f32(f32 x, f32 y, f32 z)
{
    // A position starts a vertex; what belongs to it comes after.
    sNext.x = x; sNext.y = y; sNext.z = z;
    sVertices.push_back(sNext);
}
void GX_Color1u32(u32 rgba) { if(!sVertices.empty()) sVertices.back().colour = rgba; }
void GX_Normal3s8(s8 x, s8 y, s8 z)
{
    if(!sVertices.empty())
        sVertices.back().normal = static_cast<u8>(x) | static_cast<u32>(static_cast<u8>(y)) << 8 | static_cast<u32>(static_cast<u8>(z)) << 16;
}
void GX_TexCoord2f32(f32 u, f32 v) { if(!sVertices.empty()) { sVertices.back().u = u; sVertices.back().v = v; } }

void GX_End(void)
{
    if(sList)
    {
        addTriangles(sListVertices);
        return;
    }
    static std::vector<Vertex> out;
    out.clear();
    addTriangles(out);
    if(out.empty())
        return;
    const bool goesOn = !sPending.vertices.empty() && !changed();
    if(!goesOn && !prepare(looksForShadows()))
        return;
    if(!goesOn)
        emptyBox(sPending.box);
    for(size_t i = 0; i < out.size(); ++i)
        grow(sPending.box, out[i]);
    sPending.vertices.insert(sPending.vertices.end(), out.begin(), out.end());
}

void GX_BeginDispList(void* list, u32)
{
    sList = list;
    sListVertices.clear();
}

u32 GX_EndDispList(void)
{
    List* const list = static_cast<List*>(sList);
    sList = NULL;
    const u32 bytes = static_cast<u32>(sListVertices.size() * sizeof(Vertex));
    if(!bytes || !buildList(*list, sListVertices, sKeepOrder))
        return 0;
    list->magic = kListMagic;
    std::vector<Vertex>().swap(sListVertices);
    return bytes;
}

void GX_CallDispList(const void* data, u32)
{
    const List* const list = static_cast<const List*>(data);
    if(list && list->magic == kListMagic)
        drawList(*list);
}

void GX_FreeDispList(void* data)
{
    List* const list = static_cast<List*>(data);
    if(list && list->magic == kListMagic)
    {
        flushPending();
        gl::glDeleteVertexArrays(1, &list->array);
        gl::glDeleteBuffers(2, list->buffers);
        free(list->pieces);
        sArray = 0;
        gl::glBindVertexArray(0);
        list->magic = 0;
    }
    free(data);
}

/////////////////////////////////////////////////////////////////////////////
// State

void GX_ClearVtxDesc(void)
{
    // Every kind of drawing starts with this, and only the cars set their own light after it.
    if(sState.lit || sState.shaded)
        sMatrixChanged = true;
    sState.lit = sState.shaded = false;
}

void GX_LoadProjectionMtx(const Mtx44 m, u8 type)
{
    if(sState.perspective == (type == GX_PERSPECTIVE) && !memcmp(sState.projection, m, sizeof(Mtx44)))
        return;
    memcpy(sState.projection, m, sizeof(Mtx44));
    sState.perspective = type == GX_PERSPECTIVE;
    sMatrixChanged = true;
}

void GX_LoadPosMtxImm(const Mtx m, u32)
{
    if(!memcmp(sState.model, m, sizeof(Mtx)))
        return;
    memcpy(sState.model, m, sizeof(Mtx));
    sMatrixChanged = true;
}

void GX_SetViewport(f32 x, f32 y, f32 w, f32 h, f32 nearest, f32 farthest)
{
    if(sState.nearest != nearest || sState.farthest != farthest)
    {
        sState.nearest = nearest;
        sState.farthest = farthest;
        sMatrixChanged = true;
    }
    const f32 view[4] = {x, y, w, h};
    if(!memcmp(sState.view, view, sizeof(view)))
        return;
    memcpy(sState.view, view, sizeof(view));
    sViewportChanged = true;
}

void GX_SetZMode(u8 on, u8 compare, u8 write)
{
    if(sState.depthTest == (on != 0) && sState.depthWrite == (write != 0) && sState.compare == compare)
        return;
    sState.depthTest = on != 0;
    sState.depthWrite = write != 0;
    sState.compare = compare;
    sStateChanged = true;
}

void GX_SetBlendMode(u8 type, u8, u8, u8)
{
    if(sState.blend == (type == GX_BM_BLEND))
        return;
    sState.blend = type == GX_BM_BLEND;// always by the source's alpha in this game
    sStateChanged = true;
}

void GX_SetFog(u8 type, f32 start, f32 stop, f32, f32, GXColor colour)
{
    sState.fog = type != GX_FOG_NONE;
    sState.fogStart = start;
    sState.fogStop = stop;
    sState.fogColour = colour;
    sMatrixChanged = true;
}

void GX_SetTevOp(u8, u8 mode)
{
    sState.usesTexture = mode != GX_PASSCLR;
    sState.colourFrom = GX_CC_TEXC;
    sState.twice = false;
}

void GX_SetTevColorIn(u8, u8, u8 b, u8, u8)
{
    sState.usesTexture = true;
    sState.colourFrom = b;// the texture, or nothing: then only the vertices' colour counts
}

void GX_SetTevColorOp(u8, u8, u8, u8 scale, u8, u8) { sState.twice = scale == GX_CS_SCALE_2; }

void GX_SetChanCtrl(s32 channel, u8 on, u8, u8, u8 lights, u8, u8)
{
    if(channel == GX_ALPHA0)
        return;
    sState.lit = on != 0;
    sState.lights = lights;
    sMatrixChanged = true;
}

void GX_SetChanAmbColor(s32, GXColor colour) { sState.ambient = colour; sMatrixChanged = true; }

void GX_InitLightPos(GXLightObj* light, f32 x, f32 y, f32 z) { light->position[0] = x; light->position[1] = y; light->position[2] = z; }
void GX_InitLightColor(GXLightObj* light, GXColor colour) { light->colour = colour; }
void GX_LoadLightObj(const GXLightObj* light, u8 id)
{
    for(int i = 0; i < 8; ++i)
        if(id == (1 << i))
            sState.lamps[i] = *light;
    sMatrixChanged = true;
}

/////////////////////////////////////////////////////////////////////////////
// Textures

void GX_InitTexObj(GXTexObj* object, const void* texels, u16 w, u16 h, u8 format, u8 wrapS, u8 wrapT, u8 mipmaps)
{
    GX_FreeTexObj(object);
    u32 levels = 1;
    if(mipmaps)
        for(u32 side = std::max(w, h); side > 1u; side >>= 1)
            ++levels;
    flushPending();
    Texture* const made = new Texture();
    made->mipmaps = levels > 1u;
    const u32 bytes = format == GX_TF_I8 ? 1u : format == GX_TF_RGBA8 ? 4u : 2u;
    gl::glGenTextures(1, &made->name);
    gl::glActiveTexture(GL_TEXTURE0);
    gl::glBindTexture(GL_TEXTURE_2D, made->name);
    gl::glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const u8* from = static_cast<const u8*>(texels);
    std::vector<u8> rows;
    u32 lw = w, lh = h;
    const u32 blockW = format == GX_TF_I8 ? 8u : 4u;
    for(u32 level = 0; level < levels; ++level)
    {
        const u32 pitch = lw * bytes;
        rows.assign(static_cast<size_t>(pitch) * lh, 0);
        for(u32 by = 0; by < lh; by += 4u)
            for(u32 bx = 0; bx < lw; bx += blockW)
            {
                for(u32 y = 0; y < 4u; ++y)
                    for(u32 x = 0; x < blockW; ++x)
                    {
                        if(by + y >= lh || bx + x >= lw)
                            continue;
                        u8* const out = &rows[(by + y) * pitch + (bx + x) * bytes];
                        const u32 i = y * blockW + x;
                        if(bytes == 1u)
                            out[0] = from[i];
                        else if(bytes == 2u)
                        {
                            // The console's order of bytes.
                            const u16 v = static_cast<u16>(from[i * 2u] << 8 | from[i * 2u + 1u]);
                            memcpy(out, &v, 2);
                        }
                        else
                        {
                            out[0] = from[i * 2u + 1u];
                            out[1] = from[32u + i * 2u];
                            out[2] = from[33u + i * 2u];
                            out[3] = from[i * 2u];
                        }
                    }
                from += bytes == 4u ? 64u : 32u;
            }
        if(bytes == 1u)
            gl::glTexImage2D(GL_TEXTURE_2D, level, GL_R8, lw, lh, 0, GL_RED, GL_UNSIGNED_BYTE, &rows[0]);
        else if(bytes == 2u)
            gl::glTexImage2D(GL_TEXTURE_2D, level, GL_RGB8, lw, lh, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, &rows[0]);
        else
            gl::glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, lw, lh, 0, GL_RGBA, GL_UNSIGNED_BYTE, &rows[0]);
        lw = lw > 1u ? lw / 2u : 1u;
        lh = lh > 1u ? lh / 2u : 1u;
    }
    gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1u);
    gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, levels > 1u ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapS == GX_REPEAT ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapT == GX_REPEAT ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    // The road is seen at a flat angle. The Wii could not afford this.
    if(levels > 1u && sMostAnisotropy > 1.0f)
        gl::glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(sMostAnisotropy, 16.0f));
    sTextureChanged = true;
    object->xenos = made;
}

void GX_InitTexObjLOD(GXTexObj* object, u8 smaller, u8 larger, f32, f32, f32, u8, u8, u8)
{
    Texture* const texture = static_cast<Texture*>(object->xenos);
    if(!texture)
        return;
    gl::glActiveTexture(GL_TEXTURE0);
    gl::glBindTexture(GL_TEXTURE_2D, texture->name);
    if(!texture->mipmaps)
        gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smaller == GX_NEAR ? GL_NEAREST : GL_LINEAR);
    gl::glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, larger == GX_NEAR ? GL_NEAREST : GL_LINEAR);
    sTextureChanged = true;
}

void GX_LoadTexObj(const GXTexObj* object, u8)
{
    const Texture* const texture = object ? static_cast<const Texture*>(object->xenos) : NULL;
    if(texture != sState.texture)
        sTextureChanged = true;
    sState.texture = texture;
}

void GX_FreeTexObj(GXTexObj* object)
{
    Texture* const texture = static_cast<Texture*>(object->xenos);
    if(!texture)
        return;
    flushPending();
    gl::glDeleteTextures(1, &texture->name);
    if(sState.texture == texture)
        sState.texture = NULL;
    delete texture;
    object->xenos = NULL;
}

void VIDEO_WaitVSync(void)
{
#if defined(PC_FAST)
    ++sFast;
    return;
#endif
    const u32 now = sOpen ? XenosVideo::retraces() : 0;
    for(int ms = 0; ms < 20 && (!sOpen || XenosVideo::retraces() == now); ++ms)
        SDL_Delay(1);
}

#if defined(PC_FAST)
// For tests: time goes by the pictures drawn, as fast as they come, and only one in 30 is really drawn.
u64 gettime(void)
{
    static u64 calls = 0;
    return sFast * 16667u + std::min<u64>(++calls % 1000, 900);
}
#define gettime realTime
#endif
u64 gettime(void)
{
    static const u64 rate = SDL_GetPerformanceFrequency();
    const u64 t = SDL_GetPerformanceCounter();
    return t / rate * 1000000u + t % rate * 1000000u / rate;
}

/////////////////////////////////////////////////////////////////////////////
// Matrices, as libogc's

void guMtxIdentity(Mtx m) { guMtxScale(m, 1.0f, 1.0f, 1.0f); }

void guMtxScale(Mtx m, f32 x, f32 y, f32 z)
{
    memset(m, 0, sizeof(Mtx));
    m[0][0] = x; m[1][1] = y; m[2][2] = z;
}

void guMtxConcat(const Mtx a, const Mtx b, Mtx out)
{
    Mtx r;
    for(int row = 0; row < 3; ++row)
        for(int col = 0; col < 4; ++col)
            r[row][col] = a[row][0] * b[0][col] + a[row][1] * b[1][col] + a[row][2] * b[2][col] + (col == 3 ? a[row][3] : 0.0f);
    memcpy(out, r, sizeof(r));
}

void guMtxTransApply(const Mtx in, Mtx out, f32 x, f32 y, f32 z)
{
    if(in != out)
        memcpy(out, in, sizeof(Mtx));
    out[0][3] += x; out[1][3] += y; out[2][3] += z;
}

void guVecMultiply(const Mtx m, const guVector* in, guVector* out)
{
    const guVector v = *in;
    out->x = m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3];
    out->y = m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3];
    out->z = m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3];
}

// Only for test pictures that this version never shows.
void guLookAt(Mtx m, const guVector* camera, const guVector*, const guVector*)
{
    guMtxIdentity(m);
    m[0][3] = -camera->x; m[1][3] = -camera->y; m[2][3] = -camera->z;
}

void guPerspective(Mtx44 m, f32 fovy, f32 aspect, f32 n, f32 f)
{
    const f32 cot = 1.0f / tanf(fovy * 0.5f * 3.14159265f / 180.0f);
    memset(m, 0, sizeof(Mtx44));
    m[0][0] = cot / aspect;
    m[1][1] = cot;
    m[2][2] = -n / (f - n);
    m[2][3] = -(f * n) / (f - n);
    m[3][2] = -1.0f;
}

void guOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f)
{
    memset(m, 0, sizeof(Mtx44));
    m[0][0] = 2.0f / (r - l);
    m[0][3] = -(r + l) / (r - l);
    m[1][1] = 2.0f / (t - b);
    m[1][3] = -(t + b) / (t - b);
    m[2][2] = -1.0f / (f - n);
    m[2][3] = -f / (f - n);
    m[3][3] = 1.0f;
}

}
