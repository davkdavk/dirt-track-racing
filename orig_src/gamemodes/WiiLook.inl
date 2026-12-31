// The look of the menus: the original's own backgrounds, letters, buttons and places, for the game that is running.
// Part of WiiFrontEnd.cpp. Without the pictures it is a plain dark screen.

        // What the screens are drawn in. Set by background(); ours during a race.
        u32 kWhite = 0xFFFFFFFF, kDim = 0xB9A58CFF, kOrange = 0xFF9A1EFF, kDark = 0x000000B0;
        u32 kRowBack = 0xFF8A0038, kButton = 0xC24A00E0, kRed = 0xFF5030FF;
        u32 kItem = 0xB9A58CFF, kItemLit = 0xFFFFFFFF, kLine = 0xFF9A1EFF;

        void look(int style)
        {
            setStyle(style);
            static const u32 kLooks[3][10] = {
                // white      dim         orange      dark        row         button      red         item        lit         line
                {0xFFFFFFFF, 0xB9A58CFF, 0xFF9A1EFF, 0x000000B0, 0xFF8A0038, 0xC24A00E0, 0xFF5030FF, 0xB9A58CFF, 0xFFFFFFFF, 0xFF9A1EFF},
                {0xF4F4F4FF, 0xA9ABC4FF, 0xFFC63CFF, 0x0000188C, 0xFFB40038, 0xE09A0058, 0xFF5030FF, 0x9A9A9AFF, 0xFFFFFFFF, 0xE09A10FF},
                {0x12284AFF, 0x4A6C9EFF, 0x2F6FD8FF, 0xFFFFFFB4, 0x3F72BE3C, 0x3F72BE58, 0xC02A14FF, 0x12284AFF, 0x3F7FE0FF, 0x12284AFF}};
            const u32* const c = kLooks[style];
            kWhite = c[0]; kDim = c[1]; kOrange = c[2]; kDark = c[3]; kRowBack = c[4]; kButton = c[5]; kRed = c[6];
            kItem = c[7]; kItemLit = c[8]; kLine = c[9];
        }

        // Which of the originals' looks this game has the pictures for.
        int lookOfGame()
        {
            const int game = WiiFiles::game();
            size_t size = 0;
            if(game == 0 && WiiFiles::find("data/shell/textures/tile_m_1.tex", size))
                return 1;
            if(game == 1 && WiiFiles::find("data/shell/textures/bg_mm_b_tl_m_1.tex", size))
                return 2;
            return 0;
        }

        // The tables and lists are placed on the whole screen. In the second game they go on the white part of it.
        void onTheWhite(bool on)
        {
            if(on && style() == 2)
                fit(22.4f, 0.93f, 50.2f, 0.83f);
            else
                fit(0.0f, 1.0f, 0.0f, 1.0f);
        }

        // The loading picture in its own shape. A wide screen gets the middle of it, and Leadfoot's, which is a badge on
        // black, all of it. What is drawn after this keeps its shape as well.
        void picture(u32 colour)
        {
            rect(0, 0, 640, 480, 0x000000FF);
            squeeze(320.0f);
            Image* const back = load(kPictures[WiiFiles::game()]);
            if(isWide() && WiiFiles::game() != 2)
                image(back, 320.0f - 427.0f, -80.0f, 854.0f, 640.0f, colour);
            else
                image(back, 0, 0, 640, 480, colour);
        }

        // area is the second game's name for the kind of screen: mm, qr, om, mp or hs. Each has its own cars.
        void background(const char* area = "mm")
        {
            unsqueeze();
            fit(0.0f, 1.0f, 0.0f, 1.0f);
            look(lookOfGame());
            if(style() == 0)
            {
                // The loading picture, dark enough to read on.
                picture(0x5A5A5AFF);
                rect(-120, 0, 880, 480, 0x0C0D18A0);
                return;
            }
            if(style() == 1)
            {
                rect(0, 0, 640, 480, 0x000000FF);
                image(load("shell/textures/tile_m_1.tex"), 0, 64, 640, 352);
                squeeze(640.0f);
                part(load("shell/textures/title_m_2.tex"), 512, 0, 128, 64, 0.0f, 0.0f, 1.0f, 0.5f);
                squeeze(320.0f);
                return;
            }
            // Tiles of 256. On a wide screen the outer ones keep their shape and the middle ones fill the rest.
            // The main menu has a silver edge and its own top, whose tiles start higher up.
            const bool first = std::string(area) == "mm";
            const std::string top = std::string("shell/textures/bg_mm_") + (first ? "s_" : "b_");
            const std::string own = std::string("shell/textures/bg_") + area + (first ? "_s_" : "_b_");
            const float left = isWide() ? 192.0f : 256.0f, right = isWide() ? 544.0f : 512.0f, up = 32.0f;
            Image* const side = load(own + "r_m_1.tex");
            rect(0, 0, 640, 480, 0xFFFFFFFF);
            image(load(top + "tl_m_1.tex"), 0, first ? -up : 0.0f, left, 256);
            image(load(top + "tm_m_1.tex"), left, first ? -up : 0.0f, right - left, 256);
            part(side, right, -up, 640 - right, 256, 0.002f, 0.0f, 0.498f, 1.0f);
            image(load(own + "bl_m_1.tex"), 0, 256 - up, left, 256);
            image(load(own + "bm_m_1.tex"), left, 256 - up, right - left, 256);
            part(side, right, 256 - up, 640 - right, 256, 0.502f, 0.0f, 0.998f, 1.0f);
            squeeze(320.0f);
            onTheWhite(true);
        }

        // ---- menus ----

        // The name of the screen, and something about it.
        void title(const std::string& name, const std::string& right)
        {
            if(style() == 0)
            {
                text(Big, kLeft, kTop, 26, name, kWhite);
                fitText(Big, kRight, kTop + 3, 20, kRight - kLeft - textWidth(Big, name, 26) - 20, right, kOrange, Right);
                return;
            }
            onTheWhite(false);
            if(style() == 1)
            {
                squeeze(0.0f);
                fitText(Big, 25, 30, 21, 300, name, 0xFFFFFFFF);
                squeeze(640.0f);
                fitText(Small, 500, 36, 13, 230, right, kWhite, Right);
            }
            else
            {
                squeeze(640.0f);
                fitText(Big, 626, 60, 20.5f, 380, name, 0x000000FF, Right);
                fitText(Small, 626, 86, 12, 380, right, kOrange, Right);
            }
            squeeze(320.0f);
            onTheWhite(true);
        }

        // One line of a menu, in the letters and the colours of the original's.
        void item(float x, float y, const std::string& value, bool lit, Align align, bool able = true, float room = 330.0f)
        {
            const float size = style() == 2 ? 15.5f : 21.0f;
            fitText(Big, x, y, size, room, value, !able ? (kItem & 0xFFFFFF00u) | 0x70 : lit ? kItemLit : kItem, align);
            if(lit && style() == 2)
            {
                // A mouse is not there to show which one it is.
                const float wide = std::min(textWidth(Big, value, size), room);
                rect(align == Right ? x - wide : align == Center ? x - wide / 2 : x, y + size + 4.0f, wide, 2, kItemLit);
            }
        }

        // The originals' little arrow buttons, 16 across. by is -1 or 1.
        void arrow(float x, float y, int by, bool lit)
        {
            const u32 colour = lit ? 0xFFFFFFFF : 0x9A9A9AFF;
            const float u = style() == 1 ? (by < 0 ? 0.016f : 0.266f) : by < 0 ? 0.0f : 0.121f;
            if(style() == 1)
                part(load("shell/textures/buttons_m_3.tex"), x, y, 16, 16, u, 0.016f, u + 0.25f, 0.266f, colour);
            else if(style() == 2)
                part(load("shell/textures/icons_message_m_1.tex"), x + 1, y, 13, 16, u, 0.0f, u + 0.051f, 0.063f, lit ? 0xFFFFFFFF : 0xFFFFFF90);
            else
                text(Big, x + 8, y + 1, 14, by < 0 ? "<" : ">", lit ? kOrange : kDim, Center);
        }

        // A thing that can be changed: what it is, and under it the value between two buttons.
        void setting(float x, float y, float wide, const std::string& name, const std::string& value, bool lit)
        {
            text(Small, x, y, 10.5f, name, lit ? kOrange : kDim);
            arrow(x, y + 17, -1, lit);
            fitText(Small, x + wide / 2, y + 19, 13, wide - 44, value, lit ? kOrange : kWhite, Center);
            arrow(x + wide - 16, y + 17, 1, lit);
        }

        // A thing to read: its name, and the value under it.
        void fact(float x, float y, const std::string& name, const std::string& value, Align align, bool lit = false)
        {
            if(value.empty())
                return;
            text(Small, x, y, 9.5f, name, kDim, align);
            fitText(Small, x, y + 14, 12, 215, value, lit ? kOrange : kWhite, align);
        }

        // The line down a screen, from the top of the picture to the bottom of it.
        void upright(float x)
        {
            if(style() == 2)
                rect(x, 100, 1.4f, 294, kLine);
            else
                rect(x, 64, 1.4f, 352, kLine);
        }

        void frame(float x, float y, float w, float h, u32 colour)
        {
            rect(x, y, w, 1.4f, colour);
            rect(x, y + h - 1.4f, w, 1.4f, colour);
            rect(x, y, 1.4f, h, colour);
            rect(x + w - 1.4f, y, 1.4f, h, colour);
        }

        // Choices along the bottom, under a table.
        void buttons(const std::vector<std::string>& options, int choice)
        {
            if(style() != 0)
            {
                onTheWhite(false);
                float wide = 0.0f;
                const float size = style() == 1 ? 21.0f : 15.5f, gap = 34.0f, y = style() == 1 ? 429.0f : 397.0f;
                for(size_t i = 0; i < options.size(); ++i)
                    wide += textWidth(Big, options[i], size) + (i ? gap : 0.0f);
                float x = style() == 1 ? 320.0f - wide / 2 : 596.0f - wide;
                for(size_t i = 0; i < options.size(); ++i)
                {
                    item(x, y, options[i], static_cast<int>(i) == choice, Left);
                    x += textWidth(Big, options[i], size) + gap;
                }
                onTheWhite(true);
                return;
            }
            const float gap = 12.0f, w = std::min((kRight - kLeft + gap) / options.size() - gap, 240.0f);
            float x = 320.0f - (options.size() * (w + gap) - gap) / 2;
            for(size_t i = 0; i < options.size(); ++i, x += w + gap)
            {
                rect(x, 418, w, 34, static_cast<int>(i) == choice ? kButton : kDark);
                fitText(Big, x + w / 2, 426, 18, w - 16, options[i], kWhite, Center);
            }
        }

        // Which buttons do what, at the edge of the picture.
        void hint(const std::string& value)
        {
            if(style() == 0)
            {
                rect(-120, 370, 880, 20, kDark);
                text(Small, 320, 374, 12, value, kDim, Center);
                return;
            }
            onTheWhite(false);
            if(style() == 1)
                fitText(Small, 320, 440, 10.5f, 600, value, 0x8A8CA8FF, Center);
            else
            {
                squeeze(640.0f);
                fitText(Small, 622, 454, 9.5f, 440, value, 0xC9DAF6FF, Right);
                squeeze(320.0f);
            }
            onTheWhite(true);
        }
