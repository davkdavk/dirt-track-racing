#include "WiiFiles.h"
#include "DirtData.h"
#include "../orig_src/WiiDebugLog.h"

#include <algorithm>
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace WiiFiles
{
    namespace
    {
        // Patches come first, as the first file of a name is the one that counts.
        const char* const kPacks[] = {"patch.pf", "store.pf", "min.pf", "data.pf"};
        const int kPackCount = 4;
        const int kNeeded = 1;// all but patch.pf
        const char* const kFolders[kGames] = {"sd:/dirttrack/dtr1/", "sd:/dirttrack/dtr2/", "sd:/dirttrack/leadfoot/"};
        const char* const kLast = "sd:/dirttrack/last_game.txt";
        const size_t kNone = 0xFFFFFFFFu;

#if defined(PC)
        int openToRead(const std::string& path) { return pc::openToRead(path.c_str()); }
        bool exists(const std::string& path) { return pc::exists(path.c_str()); }
#else
        int openToRead(const std::string& path) { return ::open(path.c_str(), O_RDONLY); }
        bool exists(const std::string& path)
        {
            struct stat info;
            return ::stat(path.c_str(), &info) == 0;
        }
#endif

        struct Entry
        {
            size_t name;// in sNames
            size_t offset;
            size_t length;
            int pack;
        };

        bool sStarted = false;
        int sGame = 0;
        bool sOpen = false;
        int sPack[kPackCount] = {-1, -1, -1, -1};
        std::vector<char> sNames;
        std::vector<Entry> sEntries;

        struct ByName
        {
            bool operator()(const Entry& a, const Entry& b) const { return strcmp(&sNames[a.name], &sNames[b.name]) < 0; }
            bool operator()(const Entry& a, const char* b) const { return strcmp(&sNames[a.name], b) < 0; }
        };

        std::string tidy(const std::string& path)
        {
            std::string out;
            for(size_t i = 0; i < path.size(); ++i)
            {
                const char c = path[i] == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(path[i])));
                if(c == '/' && (out.empty() || out[out.size() - 1] == '/'))
                    continue;
                out += c;
            }
            return out;
        }

        bool readAt(int fd, size_t offset, void* to, size_t size)
        {
            if(::lseek(fd, static_cast<off_t>(offset), SEEK_SET) != static_cast<off_t>(offset))
                return false;
            size_t got = 0;
            while(got < size)
            {
                const ssize_t part = ::read(fd, static_cast<char*>(to) + got, size - got);
                if(part <= 0)
                    return false;
                got += part;
            }
            return true;
        }

        size_t le32(const unsigned char* p)
        {
            return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<size_t>(p[3]) << 24);
        }

        struct Item
        {
            const char* name;
            size_t next;
            size_t folder;// kNone for a file
            size_t offset;
            size_t length;
        };

        // The list of files at the end of a pack: a tree of folders, each a chain of items.
        bool addPack(int pack)
        {
            struct stat info;
            unsigned char word[4];
            const int fd = sPack[pack];
            if(::fstat(fd, &info) != 0 || info.st_size < 16)
                return false;
            const size_t end = static_cast<size_t>(info.st_size) - 4;
            if(!readAt(fd, end, word, 4))
                return false;
            const size_t start = le32(word);
            if(start >= end || end - start < 8 || end - start > 4u * 1024 * 1024)
                return false;
            std::vector<unsigned char> list(end - start);
            if(!readAt(fd, start, &list[0], list.size()))
                return false;

            std::vector<Item> items;
            for(size_t at = 4; at < list.size();)
            {
                const void* zero = memchr(&list[at], 0, list.size() - at);
                if(!zero)
                    break;
                Item item = {reinterpret_cast<const char*>(&list[at]), 0, 0, 0, 0};
                at = static_cast<const unsigned char*>(zero) - &list[0] + 1;
                if(list.size() - at < 8)
                    break;
                item.next = le32(&list[at]);
                item.folder = le32(&list[at + 4]);
                at += 8;
                if(item.folder == kNone)
                {
                    if(list.size() - at < 10)
                        break;
                    item.offset = le32(&list[at]);
                    item.length = le32(&list[at + 4]);
                    at += 10;
                }
                items.push_back(item);
            }
            if(items.empty())
                return false;

            struct Folder { size_t head; std::string path; };
            std::vector<Folder> todo(1);
            todo[0].head = strcmp(items[0].name, ".") == 0 ? items[0].next : 0;
            // Each item belongs to one folder; a damaged file could loop for ever.
            std::vector<bool> seen(items.size(), false);
            while(!todo.empty())
            {
                const Folder folder = todo.back();
                todo.pop_back();
                for(size_t i = folder.head; i < items.size() && !seen[i]; i = items[i].next)
                {
                    seen[i] = true;
                    const Item& item = items[i];
                    const std::string path = tidy(folder.path + item.name);
                    if(item.folder != kNone)
                    {
                        if(strcmp(item.name, ".") != 0 && strcmp(item.name, "..") != 0)
                        {
                            Folder inner = {item.folder, path + "/"};
                            todo.push_back(inner);
                        }
                        continue;
                    }
                    if(item.offset > start || item.length > start - item.offset)
                        continue;
                    Entry entry = {sNames.size(), item.offset, item.length, pack};
                    sNames.insert(sNames.end(), path.c_str(), path.c_str() + path.size() + 1);
                    sEntries.push_back(entry);
                }
            }
            return true;
        }

        void closePacks()
        {
            for(int pack = 0; pack < kPackCount; ++pack)
            {
                if(sPack[pack] >= 0)
                    ::close(sPack[pack]);
                sPack[pack] = -1;
            }
            sNames.clear();
            sEntries.clear();
            sOpen = false;
        }

        bool openPacks(int game);

        void start()
        {
            if(sStarted)
                return;
            sStarted = true;
            int last = 0;
            if(FILE* f = fopen(kLast, "rb"))
            {
                if(fscanf(f, "%d", &last) != 1 || last < 0 || last >= kGames)
                    last = 0;
                fclose(f);
            }
            if(!openPacks(last))
                for(int game = 0; game < kGames && !sOpen; ++game)
                    openPacks(game);
        }

        const Entry* lookUp(const std::string& path)
        {
            const std::string name = tidy(path);
            const std::vector<Entry>::const_iterator found = std::lower_bound(sEntries.begin(), sEntries.end(), name.c_str(), ByName());
            return found != sEntries.end() && name == &sNames[found->name] ? &*found : NULL;
        }

        struct Packs : DirtData::Source
        {
            bool find(const std::string& path, size_t& size)
            {
                const Entry* entry = lookUp(path);
                if(entry)
                    size = entry->length;
                return entry != NULL;
            }
            bool read(const std::string& path, void* to, size_t size)
            {
                const Entry* entry = lookUp(path);
                return entry && size <= entry->length && readAt(sPack[entry->pack], entry->offset, to, size);
            }
            void list(const std::string& start, std::vector<std::string>& paths)
            {
                std::vector<Entry>::const_iterator at = std::lower_bound(sEntries.begin(), sEntries.end(), start.c_str(), ByName());
                for(; at != sEntries.end() && strncmp(&sNames[at->name], start.c_str(), start.size()) == 0; ++at)
                    if(paths.empty() || paths.back() != &sNames[at->name])
                        paths.push_back(&sNames[at->name]);
            }
        };
        Packs sSource;

        bool openPacks(int game)
        {
            closePacks();
            sGame = game;
            bool all = true;
            for(int pack = 0; pack < kPackCount; ++pack)
            {
                sPack[pack] = openToRead(std::string(kFolders[game]) + kPacks[pack]);
                if(sPack[pack] >= 0 && !addPack(pack))
                {
                    WiiDebugLog("[FILES] fail: %s cannot be read\n", kPacks[pack]);
                    ::close(sPack[pack]);
                    sPack[pack] = -1;
                }
                all = all && (pack < kNeeded || sPack[pack] >= 0);
            }
            std::stable_sort(sEntries.begin(), sEntries.end(), ByName());
            sOpen = all && DirtData::open(sSource);
            WiiDebugLog("[FILES] game %d: %u files, %u tracks, %u cars, %u paint jobs, %s\n", game + 1, static_cast<unsigned int>(sEntries.size()),
                static_cast<unsigned int>(DirtData::tracks().size()), static_cast<unsigned int>(DirtData::cars().size()),
                static_cast<unsigned int>(DirtData::skins().size()), sOpen ? "ok" : "not complete");
            return sOpen;
        }
    }

    bool find(const std::string& path, size_t& size)
    {
        start();
        size = 0;
        const DirtData::Bytes* made;
        const std::string name = tidy(path);
        if(DirtData::make(name, made))
        {
            size = made->size();
            return true;
        }
        return sSource.find(name, size);
    }

    bool read(const std::string& path, void* to, size_t size)
    {
        start();
        const DirtData::Bytes* made;
        const std::string name = tidy(path);
        if(DirtData::make(name, made))
        {
            if(size > made->size())
                return false;
            memcpy(to, made->data(), size);
            return true;
        }
        return sSource.read(name, to, size);
    }

    bool has(int game)
    {
        for(int pack = kNeeded; pack < kPackCount; ++pack)
        {
            if(!exists(std::string(kFolders[game]) + kPacks[pack]))
                return false;
        }
        return true;
    }

    int game()
    {
        start();
        return sGame;
    }

    bool choose(int game)
    {
        start();
        if(game == sGame && sOpen)
            return true;
        if(game < 0 || game >= kGames || !has(game) || !openPacks(game))
            return false;
        if(FILE* f = fopen(kLast, "wb"))
        {
            fprintf(f, "%d\n", game);
            fclose(f);
        }
        return true;
    }

    const char* prefix()
    {
        start();
        static const char* const names[kGames] = {"", "dtr2_", "leadfoot_"};
        return names[sGame];
    }

    std::string missing()
    {
        start();
        if(sOpen)
            return std::string();
        for(int pack = kNeeded; pack < kPackCount; ++pack)
        {
            if(!exists(std::string(kFolders[0]) + kPacks[pack]))
                return kPacks[pack];
        }
        return "data.pf";
    }
}
