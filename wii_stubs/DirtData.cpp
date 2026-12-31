#include "DirtData.h"
#include "WiiFiles.h"

#include <algorithm>
#include <ctype.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace DirtData
{
    namespace
    {
        Source* sSource = NULL;
        std::vector<Track> sTracks;
        std::vector<Car> sCars;
        std::vector<Skin> sSkins;
        std::string sMadePath;
        Bytes sMade;

        const int kMostCars = 16;

        std::string lower(std::string s)
        {
            for(size_t i = 0; i < s.size(); ++i)
                s[i] = static_cast<char>(tolower(static_cast<unsigned char>(s[i])));
            return s;
        }

        std::string trim(const std::string& s)
        {
            size_t a = 0, b = s.size();
            while(a < b && isspace(static_cast<unsigned char>(s[a]))) ++a;
            while(b > a && isspace(static_cast<unsigned char>(s[b - 1]))) --b;
            return s.substr(a, b - a);
        }

        bool load(const std::string& path, Bytes& out)
        {
            size_t size = 0;
            if(!sSource || !sSource->find(path, size))
                return false;
            out.resize(size);
            return size == 0 || sSource->read(path, &out[0], size);
        }

        // Some .str files have every byte turned over with 0xED, some do not.
        bool loadText(const std::string& path, std::string& out)
        {
            Bytes bytes;
            if(!load(path, bytes))
                return false;
            size_t high = 0;
            for(size_t i = 0; i < bytes.size(); ++i)
                high += bytes[i] > 127;
            const unsigned char turn = high > bytes.size() / 2 ? 0xED : 0;
            out.resize(bytes.size());
            for(size_t i = 0; i < bytes.size(); ++i)
                out[i] = static_cast<char>(bytes[i] ^ turn);
            return true;
        }

        void put(Bytes& out, const std::string& text) { out.assign(text.begin(), text.end()); }

        // As the .str reader wants them.
        void putTurned(Bytes& out, const std::string& text)
        {
            out.resize(text.size());
            for(size_t i = 0; i < text.size(); ++i)
                out[i] = static_cast<unsigned char>(text[i]) ^ 0xED;
        }

        void add32(Bytes& out, unsigned int v)
        {
            for(int i = 0; i < 4; ++i)
                out.push_back(static_cast<unsigned char>(v >> (8 * i)));
        }

        void addFloat(Bytes& out, float f)
        {
            unsigned int v;
            memcpy(&v, &f, 4);
            add32(out, v);
        }

        unsigned int get32(const Bytes& in, size_t at)
        {
            return in[at] | (in[at + 1] << 8) | (in[at + 2] << 16) | (static_cast<unsigned int>(in[at + 3]) << 24);
        }

        float getFloat(const Bytes& in, size_t at)
        {
            const unsigned int v = get32(in, at);
            float f;
            memcpy(&f, &v, 4);
            return f;
        }

        std::string printed(const char* form, ...) __attribute__((format(printf, 1, 2)));
        std::string printed(const char* form, ...)
        {
            char text[1024];
            va_list list;
            va_start(list, form);
            vsnprintf(text, sizeof(text), form, list);
            va_end(list);
            return text;
        }

        std::vector<std::string> split(const std::string& path)
        {
            std::vector<std::string> out(1);
            for(size_t i = 0; i < path.size(); ++i)
                if(path[i] == '/')
                    out.push_back(std::string());
                else
                    out.back() += path[i];
            return out;
        }

        bool ends(const std::string& s, const char* end)
        {
            const size_t n = strlen(end);
            return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
        }

        const Track* trackIn(const std::string& folder)
        {
            for(size_t i = 0; i < sTracks.size(); ++i)
                if(sTracks[i].folder == folder)
                    return &sTracks[i];
            return NULL;
        }

        std::string joined(const std::vector<std::string>& names)
        {
            std::string out = "{";
            for(size_t i = 0; i < names.size(); ++i)
                out += (i ? "," : "") + names[i];
            return out + "}";
        }

        // powerslide.str: the tracks, the cars, and who drives them. Here every paint job is a driver.
        void makeMain(Bytes& out)
        {
            std::vector<std::string> tracks, cars, skins;
            for(size_t i = 0; i < sTracks.size(); ++i) tracks.push_back(sTracks[i].folder);
            for(size_t i = 0; i < sCars.size(); ++i) cars.push_back(sCars[i].folder);
            for(size_t i = 0; i < sSkins.size(); ++i) skins.push_back(sSkins[i].folder);
            std::string text = "num laps = 8\navailable tracks = " + joined(tracks) + "\navailable cars = " + joined(cars) +
                "\navailable characters = " + joined(skins) + "\n\n[drive options]\n\noversteer = 0.600000\n\n";
            for(size_t i = 0; i < sTracks.size(); ++i)
            {
                const Track& t = sTracks[i];
                Settings s;
                settings("data/tracks/" + t.folder + "/track.str", s);
                text += "[" + t.folder + " parameters]\n\nenglish = " + t.title + "\nbase directory = data\\\\tracks\\\\" + t.folder +
                    "\\\\\nde2 filename = " + t.model + "\ndata subdirectory = default\\\\\nsky colour = " +
                    s.get("", "sky colour", "{128,128,128}") + "\nfog start = " + s.get("", "fog start", "1000000") + "\nfog stop = " +
                    s.get("", "fog stop", "1000001") + "\nnum laps = 8\nexclusion file = exclude.txt\nfinish camera pos = " +
                    s.get("victory lap info", "finish camera pos", "{0,50,0}") + "\ntimetrial lap colour = {255,255,255}\n\n";
            }
            for(size_t i = 0; i < sCars.size(); ++i)
            {
                const Car& c = sCars[i];
                Settings s;
                settings("data/cars/" + c.folder + "/car.str", s);
                text += "[" + c.folder + " parameters]\n\nbase directory = data\\\\cars\\\\" + c.folder + "\\\\\nde2 filename = " +
                    lower(s.get("", "de2 filename", "car.de2")) + "\nshadow filename = " + lower(s.get("", "shadow filename", "shadow.de2")) +
                    "\ntexture name = texture\nnames = {" + c.title + "}\n\n";
            }
            for(size_t i = 0; i < sSkins.size(); ++i)
                text += "[" + sSkins[i].folder + " parameters]\n\ncar = " + sSkins[i].car + "\n\n";
            putTurned(out, text);
        }

        // The first game has no records of its own, only what its drivers should manage.
        void makeRecords(Bytes& out)
        {
            std::string text;
            for(size_t i = 0; i < sTracks.size(); ++i)
            {
                std::vector<std::string> names, times, zeros;
                const float best = sTracks[i].lapSeconds > 0.0f ? sTracks[i].lapSeconds : 30.0f;
                for(size_t k = 0; k < 10; ++k)
                {
                    names.push_back(sSkins[(i * 7 + k * 11) % sSkins.size()].folder);
                    times.push_back(printed("%.3f", best * (1.0f + 0.012f * k)));
                    zeros.push_back("0");
                }
                text += "[" + sTracks[i].folder + " parameters]\n\nnames = " + joined(names) + "\nlap times = " + joined(times) +
                    "\ncharacters = " + joined(names) + "\n4th dimension coefficient = " + joined(zeros) + "\n\n";
            }
            putTurned(out, text);
        }

        // Powerslide has rolling resistance; grip along the wheel; across, together, and two more. Dirt Track Racing has
        // rolling resistance, and grip when it slides and when it does not, as real numbers.
        void makeTerrain(const Bytes& in, Bytes& out)
        {
            std::string text;
            std::vector<std::string> lines(1);
            for(size_t i = 0; i < in.size(); ++i)
                if(in[i] == '\n')
                    lines.push_back(std::string());
                else if(in[i] != '\r')
                    lines.back() += static_cast<char>(in[i]);
            int lists = 0, grips = 0;
            for(size_t i = 0; i < lines.size() && grips < 16; ++i)
            {
                std::string line = trim(lines[i]);
                // One track has its first line switched off, and so uses the usual order.
                if(line.compare(0, 2, "#0") == 0)
                    line = line.substr(1);
                if(line.empty() || line[0] == '#')
                    continue;
                if(lists < 4)
                {
                    // The second game has 14 kinds of ground instead of 16.
                    std::vector<int> v;
                    const char* at = line.c_str();
                    char* next;
                    for(long n = strtol(at, &next, 10); next != at; n = strtol(at, &next, 10))
                        v.push_back(static_cast<int>(n)), at = next;
                    for(int n = static_cast<int>(v.size()); n < 16; ++n)
                        v.push_back(lists == 0 ? n : 0);
                    for(int n = 0; n < 16; ++n)
                        text += printed(n ? " %d" : "%d", v[n]);
                    text += "\n";
                    ++lists;
                    continue;
                }
                float roll = 0.05f, across = 0.3f, still = 0.3f;
                if(sscanf(line.c_str(), "%f,%f,%f", &roll, &across, &still) != 3)
                    break;
                // As the original keeps them: how it holds a wheel back, the grip sideways, that along the wheel, and one
                // over the other.
                if(still > across)
                    still = across;
                text += printed("%f;%f;%f,%f,1.0,1.0\n", roll * 0.01f, across, still, still > 0.0f ? across / still : 1.0f);
                ++grips;
            }
            for(; grips < 16; ++grips)
                text += "0.0005;0.3;0.3,1.0,1.0,1.0\n";
            put(out, text);
        }

        struct Point { float at[3], way[3], wide; };

        void aim(std::vector<Point>& p)
        {
            for(size_t i = 0; i < p.size(); ++i)
            {
                const Point& next = p[(i + 1) % p.size()];
                float length = 0.0f;
                for(int k = 0; k < 3; ++k)
                    p[i].way[k] = next.at[k] - p[i].at[k], length += p[i].way[k] * p[i].way[k];
                length = sqrtf(length);
                for(int k = 0; k < 3 && length > 0.0f; ++k)
                    p[i].way[k] /= length;
            }
        }

        // The middle of the track: x, height, z and how wide.
        bool readMiddle(const std::string& folder, std::vector<Point>& out)
        {
            const Track* t = trackIn(folder);
            std::string text;
            if(!t || !loadText("data/tracks/" + folder + "/" + t->model.substr(0, t->model.find('.')) + ".lt", text))
                return false;
            const char* at = text.c_str();
            char* next;
            std::vector<float> v;
            for(float f = strtof(at, &next); next != at; f = strtof(at, &next))
                v.push_back(f), at = next;
            const size_t count = v.empty() ? 0 : static_cast<size_t>(v[0]);
            for(size_t i = 0; i < count && 2 + i * 4 + 4 <= v.size(); ++i)
            {
                Point p;
                memset(&p, 0, sizeof(p));
                for(int k = 0; k < 3; ++k)
                    p.at[k] = v[2 + i * 4 + k];
                p.wide = v[2 + i * 4 + 3];
                out.push_back(p);
            }
            aim(out);
            return out.size() > 2;
        }

        // The line that the computer's cars take.
        bool readLine(const std::string& folder, std::vector<Point>& out)
        {
            Bytes in;
            if(!load("data/tracks/" + folder + "/ai/chareasy/rec", in) || in.size() < 8)
                return false;
            // The second game writes the number of points below zero, and has a speed with each.
            const int written = static_cast<int>(get32(in, 0));
            size_t count = static_cast<size_t>(abs(written)), each = written < 0 ? 32 : 28, start = 4;
            // Leadfoot has the kind of line, 2, before the number of points.
            if(written == 2)
                count = get32(in, 4), each = 32, start = 8;
            for(size_t i = 0; i < count && start + (i + 1) * each <= in.size(); ++i)
            {
                Point p;
                for(int k = 0; k < 3; ++k)
                {
                    p.at[k] = getFloat(in, start + i * each + k * 4);
                    p.way[k] = getFloat(in, start + i * each + 12 + k * 4);
                }
                p.wide = written < 0 ? getFloat(in, start + i * each + 28) : 1.0f;
                out.push_back(p);
            }
            return out.size() > 2;
        }

        bool makeLapTrack(const std::string& folder, Bytes& out)
        {
            std::vector<Point> p;
            if(!readMiddle(folder, p) && !readLine(folder, p))
                return false;
            out.clear();
            add32(out, 1);
            for(int i = 0; i < 8; ++i)
                out.push_back("LLTINFO"[i]);
            for(int i = 0; i < 3; ++i)
                add32(out, 0);
            add32(out, static_cast<unsigned int>(p.size()));
            const size_t quarter = std::max<size_t>(1, p.size() / 4);
            for(size_t i = 0; i < p.size(); ++i)
            {
                add32(out, i % quarter == 0 && i / quarter < 4 ? 1 : 0);// passed in turn, so that nobody cuts across
                for(int k = 0; k < 3; ++k)
                    addFloat(out, p[i].at[k]);
                addFloat(out, 1.0f);
                add32(out, static_cast<unsigned int>((i + 1) % p.size()));
                add32(out, static_cast<unsigned int>((i + p.size() - 1) % p.size()));
                for(int k = 0; k < 3; ++k)
                    addFloat(out, p[i].way[k]);
            }
            return true;
        }

        bool makeLine(const std::string& folder, Bytes& out)
        {
            std::vector<Point> p;
            if(!readLine(folder, p) && !readMiddle(folder, p))
                return false;
            out.clear();
            add32(out, 12345);
            add32(out, 2);
            const float rest[7] = {100.0f, 1.0f, 1.0f, 0.6112f, 6.5e-7f, 0.00108f, 0.0005f};
            for(int i = 0; i < 7; ++i)
                addFloat(out, rest[i]);
            add32(out, 1);
            add32(out, static_cast<unsigned int>(p.size()));
            for(size_t i = 0; i < p.size(); ++i)
            {
                for(int k = 0; k < 3; ++k) addFloat(out, p[i].at[k]);
                for(int k = 0; k < 3; ++k) addFloat(out, p[i].way[k]);
                addFloat(out, p[i].wide);
                addFloat(out, 1.0f);
                addFloat(out, 1.0f);
            }
            add32(out, 0);
            return true;
        }

        bool makeCarSettings(const std::string& folder, Bytes& out)
        {
            std::string text;
            if(!loadText("data/cars/" + folder + "/data/default/params.str", text))
                return false;
            Settings s, all;
            s.parse(text);
            settings("data/global_cars/params.str", all);
            std::string made;
            std::string line;
            for(size_t i = 0; i <= text.size(); ++i)
            {
                if(i < text.size() && text[i] != '\n')
                {
                    line += text[i];
                    continue;
                }
                const std::string key = trim(line.substr(0, line.find('=')));
                if(key != "rev ratio" && key != "acceleration factor" && key.compare(0, 1, ";") != 0)
                    made += trim(line) + "\n";
                line.clear();
            }
            // Turns of the engine for one of the shaft, and last the gear that is always there.
            std::vector<float> gears = s.numbers("", "rev ratio");
            if(gears.size() < 5)
                gears = all.numbers("", "rev ratio");
            const float usual[5] = {2.5f, 1.49f, 1.136f, 1.0f, 4.1f};
            for(size_t i = 0; i < 5; ++i)
                if(i >= gears.size())
                    gears.push_back(usual[i]);
            made += printed("rev ratio = {%f,%f,%f,%f}\nfinal ratio = %f\n", gears[0], gears[1], gears[2], gears[3], gears[4]);
            made += printed("acceleration factor = %f\n", s.number("", "acceleration factor", 200.0f));
            if(s.get("", "max travel fl") != "")
                made += "max travel = " + s.get("", "max travel fl") + "\n";
            putTurned(out, made);
            return true;
        }

        bool makeAllCarSettings(Bytes& out)
        {
            std::string text;
            if(!loadText("data/global_cars/params.str", text))
                return false;
            Settings s;
            s.parse(text);
            text += printed("\nmax travel = %f\nfront brake = %f\nback brake = %f\nfront wheel drive = %f\nwheel velocity sub = 2.8\n",
                s.number("", "max travel fl", 1.0f), s.number("", "brake front left", 0.8f), s.number("", "brake back left", 0.8f),
                s.number("", "arcade front wheel drive", 0.18f));
            // What only the cars' own files have, for one that has not.
            if(s.get("", "tyre width") == "")
                text += "tyre width = {0.6, 0.6}\n";
            if(s.get("", "wheel inertia") == "")
                text += "wheel inertia = 4.1\n";
            if(s.get("", "brake strength") == "")
                text += "brake strength = 1.0\n";
            // The later two have one for each end.
            if(s.get("", "wheel align slope") == "")
            {
                const float sim = std::min(s.number("", "simulation level", 1.0f) * 1.25f, 1.0f);
                text += printed("wheel align slope = %f\n", s.number("", "simulation wheel align slope", 0.09f) * sim +
                    s.number("", "arcade wheel align slope", 0.35f) * (1.0f - sim));
            }
            if(s.get("", "centre of gravity") == "")
                text += "centre of gravity = {0.0, 0.0, 0.85}\n";
            putTurned(out, text);
            return true;
        }

        // A paint job is a .tga picture; the game wants its own kind, with 16 bits a dot.
        bool makePaint(const std::string& skin, Bytes& out)
        {
            Bytes in;
            const std::string folder = "data/skins/" + skin + "/textures/";
            bool large = false;
#if !defined(__wii__)
            large = load(folder + "512texture.tga", in);
#endif
            if(!large && !load(folder + "texture.tga", in) && !load(folder + "256texture.tga", in))
            {
                std::vector<std::string> any;
                sSource->list(folder, any);
                size_t i = 0;
                while(i < any.size() && !ends(any[i], ".tga")) ++i;
                if(i == any.size() || !load(any[i], in))
                    return false;
            }
            if(in.size() < 18 || in[2] != 2 || (in[16] != 24 && in[16] != 32))
                return false;
            const unsigned int width = in[12] | (in[13] << 8), height = in[14] | (in[15] << 8), each = in[16] / 8;
            const size_t start = 18 + in[0];
            if(width == 0 || height == 0 || in.size() < start + static_cast<size_t>(width) * height * each)
                return false;
            const bool fromTop = (in[17] & 0x20) != 0;
            out.clear();
            out.reserve(32 + width * height * 2);
            const unsigned int head[8] = {2, 0x41000000u, 3, 0, 1, width, height, 16};
            for(int i = 0; i < 8; ++i)
                add32(out, head[i]);
            for(unsigned int y = 0; y < height; ++y)
            {
                const unsigned char* p = &in[start + static_cast<size_t>(fromTop ? y : height - 1 - y) * width * each];
                for(unsigned int x = 0; x < width; ++x, p += each)
                {
                    const unsigned int v = ((p[2] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[0] >> 3);
                    out.push_back(static_cast<unsigned char>(v));
                    out.push_back(static_cast<unsigned char>(v >> 8));
                }
            }
            return true;
        }

        // The second game puts the cars on the track itself. Two by two behind the line, as at a rolling start.
        bool makeGridPlace(const std::string& folder, int place, Bytes& out)
        {
            std::vector<Point> p, middle;
            if(!readLine(folder, p) || !load("data/tracks/" + folder + "/record/car0.phy", out) || out.size() < 192)
                return false;
            float back = 40.0f + 26.0f * static_cast<float>(place / 2);
            size_t i = 0;
            float at[3], way[3];
            for(;;)
            {
                const size_t before = (i + p.size() - 1) % p.size();
                float d[3], length = 0.0f;
                for(int k = 0; k < 3; ++k)
                    d[k] = p[before].at[k] - p[i].at[k], length += d[k] * d[k];
                length = sqrtf(length);
                if(back <= length || length <= 0.0f)
                {
                    const float part = length > 0.0f ? back / length : 0.0f;
                    for(int k = 0; k < 3; ++k)
                        at[k] = p[i].at[k] + d[k] * part, way[k] = length > 0.0f ? -d[k] / length : p[i].way[k];
                    break;
                }
                back -= length;
                i = before;
            }
            const float flat = sqrtf(way[0] * way[0] + way[2] * way[2]);
            const float ahead[2] = {way[0] / flat, way[2] / flat};
            const float side = place % 2 ? 7.0f : -7.0f;
            at[0] += ahead[1] * side;
            at[2] -= ahead[0] * side;
            at[1] += 1.5f;
            const float turn[12] = {ahead[1], 0.0f, -ahead[0], 0.0f, 1.0f, 0.0f, ahead[0], 0.0f, ahead[1], at[0], at[1], at[2]};
            Bytes head;
            for(int k = 0; k < 12; ++k)
                addFloat(head, turn[k]);
            std::fill(out.begin() + 4, out.end(), 0);
            std::copy(head.begin(), head.end(), out.begin() + 4);
            for(int wheel = 0; wheel < 4; ++wheel)
            {
                Bytes half;
                addFloat(half, 0.5f);
                const size_t to = 4 + 24 * 4 + 12 + wheel * 20;
                if(to + 4 <= out.size())
                    std::copy(half.begin(), half.end(), out.begin() + to);
            }
            return true;
        }
    }


    void Settings::parse(const std::string& text)
    {
        std::string section, line;
        for(size_t i = 0; i <= text.size(); ++i)
        {
            if(i < text.size() && text[i] != '\n')
            {
                line += text[i];
                continue;
            }
            const std::string t = trim(line);
            line.clear();
            if(t.empty() || t[0] == ';' || t[0] == '#')
                continue;
            if(t[0] == '[')
                section = lower(t.substr(1, t.find(']') - 1));
            else
            {
                const size_t is = t.find('=');
                if(is != std::string::npos)
                    mSections[section][lower(trim(t.substr(0, is)))] = trim(t.substr(is + 1));
            }
        }
    }

    std::string Settings::get(const std::string& section, const std::string& key, const std::string& otherwise) const
    {
        const std::map<std::string, std::map<std::string, std::string> >::const_iterator s = mSections.find(lower(section));
        if(s == mSections.end())
            return otherwise;
        const std::map<std::string, std::string>::const_iterator v = s->second.find(lower(key));
        return v == s->second.end() ? otherwise : v->second;
    }

    float Settings::number(const std::string& section, const std::string& key, float otherwise) const
    {
        const std::string v = get(section, key);
        return v.empty() ? otherwise : static_cast<float>(atof(v.c_str()));
    }

    std::vector<float> Settings::numbers(const std::string& section, const std::string& key) const
    {
        std::vector<float> out;
        const std::string v = get(section, key);
        const char* at = v.c_str();
        while(*at)
        {
            char* next;
            const float f = strtof(at, &next);
            if(next != at)
                out.push_back(f), at = next;
            else
                ++at;
        }
        return out;
    }

    Parts shopParts(const std::string& skin, int shop)
    {
        Parts p;
        Settings s;
        if(!settings("data/skins/" + skin + "/skin.str", s))
            return p;
        const std::string in = printed("shop car %d", shop);
        p.engine = static_cast<int>(s.number(in, "engine level", 0.0f));
        p.performance = static_cast<int>(s.number(in, "performance level", 0.0f));
        p.exhaust = static_cast<int>(s.number(in, "exhaust level", 0.0f));
        p.carburetor = static_cast<int>(s.number(in, "carburetor level", 0.0f));
        p.gearbox = static_cast<int>(s.number(in, "gearbox level", 0.0f));
        p.brakes = static_cast<int>(s.number(in, "brakes level", 0.0f));
        p.suspension = static_cast<int>(s.number(in, "suspension level", 0.0f));
        p.tyres = static_cast<int>(s.number(in, "tire width level", 0.0f));
        p.engineCondition = s.number(in, "engine condition", 1.0f);
        p.gearboxCondition = s.number(in, "gearbox condition", 1.0f);
        p.chassisCondition = s.number(in, "chassis condition", 1.0f);
        return p;
    }

    namespace { float sWetness = 0.5f; }
    void setWetness(float wetness) { sWetness = std::min(std::max(wetness, 0.0f), 1.0f); }
    float wetness() { return sWetness; }

    Effect effectOf(const std::string& car, const Parts& parts)
    {
        Effect e = {1.0f, 1.0f, 1.0f, 1.0f};
        Settings s;
        if(!settings("data/cars/" + car + "/car.str", s))
            return e;
        const auto part = [&s](const std::string& name, int step)
        {
            const std::vector<float> all = s.numbers("upgrades", name + " factors");
            return step <= 0 || all.empty() ? 1.0f : all[std::min<size_t>(step, all.size()) - 1];
        };
        const std::string of = printed(" %d", parts.engine);
        e.power = part("engine", parts.engine) * part("performance" + of, parts.performance) * part("cylinder heads" + of, parts.performance) *
            part("weight reduction" + of, parts.weight) * part("exhaust", parts.exhaust) * part("carburetor", parts.carburetor) * part("gearbox", parts.gearbox);
        // A worn engine or gearbox gives less. How much is a guess.
        e.power *= (0.75f + 0.25f * parts.engineCondition) * (0.85f + 0.15f * parts.gearboxCondition);
        e.width = part("tire width", parts.tyres);
        e.brakes = part("brake", parts.brakes);
        // Soft tyres hold better, and a tyre does best with much air on a dry track and little on a wet one.
        const std::vector<float> kinds = s.numbers("", "tyre compounds effect");
        if(!kinds.empty())
            e.grip = kinds[std::min<size_t>(std::max(parts.compound, 0), kinds.size() - 1)];
        const float air = (std::min(std::max(parts.pressure, 4), 20) - 4) / 16.0f;
        if(WiiFiles::game() == 1)
            e.grip *= 1.005f - 0.01f * fabsf(air - sWetness);
        else
            e.grip *= 1.025f - 0.05f * fabsf(1.0f - sWetness - air);
        return e;
    }

    namespace
    {
        Parts sPlayerParts;
        bool sHasPlayerParts = false;
    }
    void setPlayerParts(const Parts* parts)
    {
        sHasPlayerParts = parts != NULL;
        if(parts)
            sPlayerParts = *parts;
    }
    const Parts* playerParts() { return sHasPlayerParts ? &sPlayerParts : NULL; }

    bool settings(const std::string& path, Settings& out)
    {
        std::string text;
        if(!loadText(path, text))
            return false;
        out.parse(text);
        return true;
    }

    namespace
    {
        struct Lanes { std::vector<float> angle, reach[2], grip[2]; float at[2], start, turnBack; } sLanes;
    }

    void useTrack(const std::string& folder)
    {
        sLanes = Lanes();
        sLanes.turnBack = 1.0f;
        Settings s;
        if(!settings("data/tracks/" + folder + "/track.str", s))
            return;
        sLanes.turnBack = s.number("AI lap times", "race wheel align", 1.0f);
        const std::vector<float> at = s.numbers("Grip", "Pos");
        sLanes.at[0] = at.size() > 1 ? at[0] : 0.0f;
        sLanes.at[1] = at.size() > 1 ? at[1] : 0.0f;
        sLanes.start = s.number("Grip", "Start Angle", 0.0f);
        sLanes.angle = s.numbers("Grip", "Angle");
        const char* const names[2] = {"Inner ", "Outer "};
        for(int i = 0; i < 2; ++i)
        {
            sLanes.reach[i] = s.numbers("Grip", std::string(names[i]) + "Radius");
            sLanes.grip[i] = s.numbers("Grip", std::string(names[i]) + "Grip");
            if(sLanes.reach[i].size() < sLanes.angle.size() || sLanes.grip[i].size() < sLanes.angle.size())
                sLanes.angle.clear();
        }
    }

    float turnBack() { return sLanes.turnBack; }

    bool middleOf(const std::string& folder, std::vector<MiddlePoint>& out)
    {
        std::vector<Point> p;
        if(!readMiddle(folder, p))
            return false;
        out.resize(p.size());
        for(size_t i = 0; i < p.size(); ++i)
        {
            for(int k = 0; k < 3; ++k)
                out[i].v[k] = p[i].at[k];
            out[i].v[3] = p[i].wide;
        }
        return true;
    }

    void filesIn(const std::string& start, std::vector<std::string>& paths)
    {
        if(sSource)
            sSource->list(start, paths);
    }

    float laneGrip(float x, float z)
    {
        const size_t n = sLanes.angle.size();
        if(n < 2)
            return 1.0f;
        x -= sLanes.at[0];
        z -= sLanes.at[1];
        float a = atan2f(z, x) * 0.159155f + sLanes.start + 0.5f;
        a -= floorf(a);
        size_t next = 1;
        while(next < n && a >= sLanes.angle[next])
            ++next;
        const size_t here = next - 1;
        const float end = next < n ? sLanes.angle[next] : 1.0f, part = (a - sLanes.angle[here]) / std::max(end - sLanes.angle[here], 0.0001f);
        next %= n;
        float reach[2], grip[2];
        for(int i = 0; i < 2; ++i)
        {
            reach[i] = sLanes.reach[i][here] * (1.0f - part) + sLanes.reach[i][next] * part;
            grip[i] = sLanes.grip[i][here] * (1.0f - part) + sLanes.grip[i][next] * part;
        }
        const float out = std::min(std::max((sqrtf(x * x + z * z) - reach[0]) / std::max(reach[1] - reach[0], 0.0001f), 0.0f), 1.0f);
        return grip[0] * (1.0f - out) + grip[1] * out;
    }

    const std::vector<Track>& tracks() { return sTracks; }
    const std::vector<Car>& cars() { return sCars; }
    const std::vector<Skin>& skins() { return sSkins; }

    std::string anyTrack() { return sTracks.empty() ? "" : sTracks[0].folder; }
    std::string anyCar() { return sCars.empty() ? "" : sCars[0].folder; }
    std::string anySkin() { return sSkins.empty() ? "" : sSkins[0].folder; }

    bool open(Source& source)
    {
        sSource = &source;
        sTracks.clear();
        sCars.clear();
        sSkins.clear();
        sMadePath.clear();
        std::vector<std::string> paths;
        source.list("data/tracks/", paths);
        for(size_t i = 0; i < paths.size(); ++i)
        {
            const std::vector<std::string> part = split(paths[i]);
            if(part.size() != 4 || part[3] != "track.str")
                continue;
            Settings s;
            settings(paths[i], s);
            Track t;
            t.folder = part[2];
            t.model = lower(s.get("", "de2 filename"));
            t.title = s.get("display names", "english", t.folder);
            t.lapSeconds = s.number("AI lap times", "best mean", s.number("AI lap times", "best sim mean", 0.0f));
            size_t size = 0;
            // Some are only named: their tracks were never put in.
            if(t.model.empty() || !source.find("data/tracks/" + t.folder + "/" + t.model, size))
                continue;
            // The second game has some of its tracks twice.
            bool twice = false;
            for(size_t k = 0; k < sTracks.size(); ++k)
                twice = twice || sTracks[k].model == t.model;
            if(!twice)
                sTracks.push_back(t);
        }
        paths.clear();
        source.list("data/cars/", paths);
        for(size_t i = 0; i < paths.size(); ++i)
        {
            const std::vector<std::string> part = split(paths[i]);
            size_t size = 0;
            if(part.size() != 4 || part[3] != "car.str" || !source.find("data/cars/" + part[2] + "/car.de2", size))
                continue;
            Settings s;
            settings(paths[i], s);
            const Car c = {part[2], s.get("display names", "english", part[2]), s.get("", "class")};
            sCars.push_back(c);
        }
        paths.clear();
        source.list("data/skins/", paths);
        for(size_t i = 0; i < paths.size(); ++i)
        {
            const std::vector<std::string> part = split(paths[i]);
            if(part.size() != 4 || part[3] != "skin.str")
                continue;
            Settings s;
            settings(paths[i], s);
            const Skin k = {part[2], s.get("display names", "english", part[2]), lower(s.get("", "car"))};
            for(size_t c = 0; c < sCars.size(); ++c)
                if(sCars[c].folder == k.car)
                {
                    sSkins.push_back(k);
                    break;
                }
        }
        struct ByTitle { bool operator()(const Track& a, const Track& b) const { return a.title < b.title; } };
        std::sort(sTracks.begin(), sTracks.end(), ByTitle());
        return !sTracks.empty() && !sSkins.empty();
    }

    bool make(const std::string& asked, const Bytes*& bytes)
    {
        const std::string path = lower(asked);
        bytes = &sMade;
        if(!sSource)
            return false;
        if(path == sMadePath)
            return true;
        const std::vector<std::string> part = split(path);
        const std::string& file = part.back();
        bool ok = false, ours = true;
        if(path == "powerslide.str")
        {
            makeMain(sMade);
            ok = true;
        }
        else if(path == "data/misc/racecrud.str")
        {
            // When the race may start, in seconds.
            putTurned(sMade, "[on-grid parameters]\n\nrace start = 6.2\nready left start = 0.2\nready left length = 4.0\n"
                "set left start = 4.2\nset left length = 2.0\ngo left start = 6.2\ngo left length = 1.5\n");
            ok = true;
        }
        else if(path == "data/gamestructure/hiscores.str")
        {
            makeRecords(sMade);
            ok = true;
        }
        else if(part.size() >= 4 && part[1] == "tracks")
        {
            Bytes in;
            if(file == "exclude.txt")
            {
                put(sMade, "0\nend\n");
                ok = true;
            }
            else if(file == "terrain.txt")
            {
                if((ok = load(path, in)))
                    makeTerrain(in, sMade);
            }
            else if(file == "laptrack.lpf")
                ok = makeLapTrack(part[2], sMade);
            else if(part[3] == "ai" && file.size() > 3 && file.compare(0, 3, "rec") == 0)
                ok = makeLine(part[2], sMade);
            else if(part[3] == "record" && file.compare(0, 3, "car") == 0 && ends(file, ".phy") && atoi(file.c_str() + 3) < kMostCars)
            {
                Settings s;
                settings("data/tracks/" + part[2] + "/track.str", s);
                // Some tracks of the second game have places from the middle of a race, spread round the whole lap.
                ours = WiiFiles::game() == 1 || s.get("", "game") == "2";
                ok = ours && makeGridPlace(part[2], atoi(file.c_str() + 3), sMade);
            }
            else
                ours = false;
        }
        else if(part.size() >= 5 && part[1] == "cars")
        {
            if(part[2] == "global" && file == "params.str")
                ok = makeAllCarSettings(sMade);
            else if(part[2] == "global" && file == "graphs.str")
            {
                std::string text;
                if((ok = loadText("data/global_cars/graphs.str", text)))
                    putTurned(sMade, text);
            }
            else if(file == "params.str")
                ok = makeCarSettings(part[2], sMade);
            else if(part.size() == 7 && part[3] == "textures" && part[4] == "default")
                ok = file == "texture_m_1.tex" && makePaint(part[5], sMade);
            else
                ours = false;
        }
        else
            ours = false;
        if(!ours && ends(path, ".str"))
        {
            // As it is, but turned over, which the reader always undoes.
            std::string text;
            if((ok = ours = loadText(path, text)))
                putTurned(sMade, text);
        }
        sMadePath = ok ? path : "";
        return ok;
    }
}
