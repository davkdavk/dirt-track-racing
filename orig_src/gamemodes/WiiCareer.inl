// The screens of the career. The rules are in DirtCareer. Part of WiiFrontEnd.cpp.

    namespace
    {
        using namespace DirtCareer;

        std::string careerFile() { return std::string("sd:/dirttrack/") + WiiFiles::prefix() + "career.txt"; }

        // The settings start with a driver of Powerslide.
        std::string careerName(const GameState& gs)
        {
            const std::string name = gs.getPlayerName();
            return name.empty() || lower(name) == "rasputin" ? "Player" : name;
        }

        std::string placed(int place)
        {
            const int n = place + 1;
            const char* const end = n % 100 / 10 == 1 ? "TH" : n % 10 == 1 ? "ST" : n % 10 == 2 ? "ND" : n % 10 == 3 ? "RD" : "TH";
            return number(n) + end;
        }

        std::string percent(float part) { return number(static_cast<size_t>(std::max(part, 0.0f) * 100.0f + 0.5f)) + "%"; }

        std::string dayName(int day) { return dateOf(day); }

        // ---- a table with buttons under it ----

        struct Column { const char* name; float x, room; Align align; };
        typedef std::vector<std::vector<std::string> > Rows;

        struct Table
        {
            std::string name, about, none;
            const char* area;
            std::vector<Column> columns;
            Rows rows;
            std::vector<std::string> under;
            int lit;            // the player's row
            std::string note;   // a line over the buttons
            std::function<std::string(int)> tell;
            std::function<void(int)> draw;
            Table() : area("mm"), lit(-1) {}
        };

        // Up and down choose a row, left and right a button. The button, or -1 for back.
        int show(const Table& t, int& row, int button = 0)
        {
            const int count = static_cast<int>(t.rows.size()), buttonsCount = static_cast<int>(t.under.size());
            const float step = 21.0f, size = 13.0f;
            const int fits = 14;
            row = std::min(std::max(row, 0), std::max(count - 1, 0));
            // All of a column in one size.
            std::vector<float> sizes(t.columns.size(), size);
            for(size_t c = 0; c < t.columns.size(); ++c)
                for(int i = 0; i < count; ++i)
                    if(c < t.rows[i].size())
                    {
                        const float wide = textWidth(Small, t.rows[i][c], size);
                        if(wide > t.columns[c].room)
                            sizes[c] = std::max(std::min(sizes[c], size * t.columns[c].room / wide), 8.0f);
                    }
            int first = 0;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    return -1;
                }
                if((in.up || in.down) && count > 1)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, count - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                if((in.left || in.right) && buttonsCount > 1)
                {
                    button = cycle(button, in.right ? 1 : -1, 0, buttonsCount - 1);
                    WiiSound::play(WiiSound::MenuMove);
                }
                if(in.accept || in.pause)
                {
                    WiiSound::play(WiiSound::MenuPick);
                    return button;
                }
                first = std::max(std::min(first, row), row - fits + 1);
                first = std::max(std::min(first, count - fits), 0);
                beginScreen();
                background(t.area);
                title(t.name, t.about);
                rect(kLeft - 6, 60, kRight - kLeft + 12, 328, kDark);
                for(size_t c = 0; c < t.columns.size(); ++c)
                    fitText(Small, t.columns[c].x, 65, 11, t.columns[c].room, t.columns[c].name, kDim, t.columns[c].align);
                if(!count)
                    fitText(Small, 320, 180, 15, 480, t.none, kWhite, Center);
                for(int i = first; i < count && i < first + fits; ++i)
                {
                    const float y = 84 + (i - first) * step;
                    if(i == row)
                        rect(kLeft - 2, y - 3, kRight - kLeft + 4, step - 1, kRowBack);
                    const u32 colour = i == t.lit ? kOrange : kWhite;
                    for(size_t c = 0; c < t.columns.size() && c < t.rows[i].size(); ++c)
                        fitText(Small, t.columns[c].x, y + (size - sizes[c]) * 0.5f, sizes[c], t.columns[c].room, t.rows[i][c], colour, t.columns[c].align);
                }
                if(t.draw && count)
                    t.draw(row);
                const std::string note = t.tell && count ? t.tell(row) : t.note;
                if(!note.empty())
                    fitText(Small, 320, 392, 12, 520, upper(note), kOrange, Center);
                buttons(t.under, button);
                endScreen();
            }
        }

        // One thing to read or to answer. True for the first answer.
        bool ask(const std::string& name, const std::vector<std::string>& lines, const std::string& yes = "CONTINUE", const std::string& no = "")
        {
            const std::vector<std::string> options = no.empty() ? list(yes.c_str()) : list(yes.c_str(), no.c_str());
            int choice = 0;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back)
                    return no.empty();
                if(pick(in, choice, options.size()))
                    return choice == 0;
                beginScreen();
                background("ev");
                title(name, money(state().money));
                for(size_t i = 0; i < lines.size(); ++i)
                    fitText(i ? Small : Big, 320, 130 + i * 32.0f, i ? 16.0f : 21.0f, 500, upper(lines[i]), i ? kWhite : kOrange, Center);
                buttons(options, choice);
                endScreen();
            }
        }
        void say(const std::string& name, const std::string& line) { ask(name, std::vector<std::string>(1, line)); }

        // ---- the garage and the shops ----

        std::string carName(const std::string& skin)
        {
            const DirtData::Car* const car = carOf(skin);
            return (car ? upper(car->title) : std::string()) + " - " + driverTitle(skin);
        }

        void carPicture(const GameState& gs, const std::string& skin, float x = 400, float y = 272, float w = 180, float h = 112)
        {
            drawMenuCar(gs, skin, driverPicture(gs, skin), x, y, w, h);
        }

        void upgradePage(const GameState& gs)
        {
            int row = 0;
            for(;;)
            {
                OwnCar& car = state().cars[state().car];
                std::vector<Upgrade> all;
                upgrades(car, all);
                Table t;
                t.name = "PARTS";
                t.about = money(state().money);
                t.area = "car";
                const Column columns[] = {{"PART", 60, 110, Left}, {"FITTED", 176, 150, Left}, {"NEXT", 334, 165, Left}, {"PRICE", 578, 74, Right}};
                t.columns.assign(columns, columns + 4);
                for(size_t i = 0; i < all.size(); ++i)
                {
                    std::vector<std::string> r;
                    r.push_back(all[i].group);
                    r.push_back(upper(all[i].now));
                    r.push_back(upper(all[i].cost < 0 ? "" : all[i].next));
                    r.push_back(all[i].cost < 0 ? "" : money(all[i].cost));
                    t.rows.push_back(r);
                }
                t.draw = [&gs, &car](int) { carPicture(gs, car.skin); };
                t.note = carName(car.skin);
                t.under = list("BUY", "BACK");
                if(show(t, row) != 0 || all.empty())
                    break;
                const Upgrade& u = all[row];
                if(u.cost < 0)
                    continue;
                if(u.cost > state().money)
                {
                    say("PARTS", "You can not afford that");
                    continue;
                }
                const int cls = classOfCar(car);
                OwnCar after = car;
                ++after.parts.exhaust;
                if(WiiFiles::game() == 0 && cls == PureStock && classOfCar(after) != cls)
                {
                    std::vector<std::string> lines(1, "Upgrading your stock car will put it");
                    lines.push_back("into the pro stock class.");
                    lines.push_back("You will no longer be eligible for stock races.");
                    if(!ask("PARTS", lines, "BUY", "BACK"))
                        continue;
                }
                upgrade(car, u);
            }
        }

        void repairPage(const GameState& gs)
        {
            int row = 0;
            for(;;)
            {
                OwnCar& car = state().cars[state().car];
                Table t;
                t.name = "REPAIR";
                t.about = money(state().money);
                t.area = "car";
                const Column columns[] = {{"PART", 60, 150, Left}, {"CONDITION", 330, 100, Right}, {"REPAIR COST", 578, 120, Right}};
                t.columns.assign(columns, columns + 3);
                static const char* const kNames[] = {"ENGINE", "GEARBOX", "CHASSIS"};
                const float conditions[] = {car.parts.engineCondition, car.parts.gearboxCondition, car.parts.chassis()};
                for(int i = 0; i < 3; ++i)
                {
                    std::vector<std::string> r(1, kNames[i]);
                    r.push_back(percent(conditions[i]));
                    const int cost = repairCost(car, static_cast<Wear>(i));
                    r.push_back(cost ? money(cost) : "");
                    t.rows.push_back(r);
                }
                t.draw = [&gs, &car](int) { carPicture(gs, car.skin); };
                t.note = meeting().on ? "You can only repair 10% during an event" : carName(car.skin);
                t.under = list("REPAIR", "BACK");
                if(show(t, row) != 0)
                    break;
                const int cost = repairCost(car, static_cast<Wear>(row));
                if(car.most[row] - conditionOf(car, static_cast<Wear>(row)) < 0.001f)
                {
                    if(meeting().on && conditionOf(car, static_cast<Wear>(row)) < 0.999f)
                        say("REPAIR", "You can only repair 10% during an event");
                    continue;
                }
                if(cost > state().money)
                    say("REPAIR", "You can not afford that");
                else
                    repair(car, static_cast<Wear>(row));
            }
        }

        void tunePage(const GameState& gs)
        {
            static const char* const kCompounds[] = {"SOFT", "MEDIUM SOFT", "MEDIUM", "MEDIUM HARD", "HARD"};
            int row = 0;
            for(;;)
            {
                DirtData::Parts& p = state().cars[state().car].parts;
                const WiiInput::Controls in = readControls();
                if(in.back || in.pause || (in.accept && row == 2))
                    break;
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, 2);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const int by = in.right || in.accept ? 1 : in.left ? -1 : 0;
                if(by && row < 2)
                {
                    if(row == 0)
                        p.compound = cycle(p.compound, by, 0, 4);
                    else
                        p.pressure = cycle(p.pressure, by, 4, 20);
                    WiiSound::play(WiiSound::MenuMove);
                }
                beginScreen();
                background("tu");
                title("TUNE", carName(state().cars[state().car].skin));
                setting(80, 130, 230, "TYRE COMPOUND", kCompounds[std::min(std::max(p.compound, 0), 4)], row == 0);
                setting(80, 190, 230, "TYRE PRESSURE", number(p.pressure) + " PSI", row == 1);
                item(80, 260, "BACK", row == 2, Left);
                if(meeting().on)
                    text(Small, 80, 310, 12, "TRACK WETNESS: " + percent(DirtData::wetness()), kDim);
                text(Small, 80, 330, 12, "MORE PRESSURE FOR A DRY TRACK, LESS FOR A WET ONE", kDim);
                carPicture(gs, state().cars[state().car].skin);
                endScreen();
            }
            WiiSound::play(WiiSound::MenuPick);
            if(!meeting().on)
                save();
        }

        bool needCar(const char* name, const char* line)
        {
            if(state().car >= 0)
                return true;
            say(name, line);
            return false;
        }

        void garagePage(const GameState& gs)
        {
            int row = state().car, button = 0;
            for(;;)
            {
                Table t;
                t.name = "GARAGE";
                t.about = money(state().money);
                t.area = "car";
                t.none = "YOU DON'T HAVE ANY CARS!";
                const Column columns[] = {{"CAR", 60, 230, Left}, {"CLASS", 296, 80, Left}, {"ENGINE", 440, 50, Right}, {"GEARBOX", 510, 58, Right}, {"CHASSIS", 580, 58, Right}};
                t.columns.assign(columns, columns + 5);
                for(size_t i = 0; i < state().cars.size(); ++i)
                {
                    const OwnCar& c = state().cars[i];
                    std::vector<std::string> r(1, carName(c.skin));
                    r.push_back(className(classOfCar(c)));
                    r.push_back(percent(c.parts.engineCondition));
                    r.push_back(percent(c.parts.gearboxCondition));
                    r.push_back(percent(c.parts.chassis()));
                    t.rows.push_back(r);
                }
                t.lit = state().car;
                t.draw = [&gs](int i) { carPicture(gs, state().cars[i].skin); };
                if(meeting().on)
                {
                    t.under = list("REPAIR", "TUNE", "BACK");
                    row = state().car;
                    const int picked = show(t, row, button);
                    button = std::max(picked, 0);
                    row = state().car;
                    if(picked == 0) repairPage(gs);
                    else if(picked == 1) tunePage(gs);
                    else break;
                    continue;
                }
                t.tell = [](int i) { return "WORTH " + money(worth(state().cars[i])); };
                t.under = list("USE", "PARTS", "REPAIR");
                t.under.push_back("TUNE");
                t.under.push_back("SELL");
                t.under.push_back("BACK");
                const int picked = show(t, row, button);
                button = std::max(picked, 0);
                if(picked < 0 || picked == 5 || state().cars.empty())
                    break;
                if(picked != 4)
                {
                    state().car = row;
                    save();
                }
                if(picked == 1) upgradePage(gs);
                if(picked == 2) repairPage(gs);
                if(picked == 3) tunePage(gs);
                if(picked == 4)
                {
                    std::vector<std::string> lines(1, "SELL '" + driverTitle(state().cars[row].skin) + "' FOR " + money(worth(state().cars[row])) + "?");
                    if(ask("SELL CAR", lines, "SELL", "BACK"))
                        sell(row);
                }
            }
            freeImages();
        }

        void dealerPage(const GameState& gs, char where, const char* name)
        {
            std::vector<Offer> all;
            offers(where, all);
            int row = 0;
            for(;;)
            {
                Table t;
                t.name = name;
                t.about = money(state().money);
                t.area = "car";
                t.none = "NOTHING FOR SALE";
                const Column columns[] = {{"CAR", 60, 205, Left}, {"CLASS", 272, 80, Left}, {"PRICE", 412, 54, Right}};
                t.columns.assign(columns, columns + 3);
                for(size_t i = 0; i < all.size(); ++i)
                {
                    OwnCar c;
                    c.skin = all[i].skin;
                    std::vector<std::string> r(1, carName(c.skin));
                    const DirtData::Car* const car = carOf(c.skin);
                    r.push_back(className(classOf(car ? car->kind : "")));
                    r.push_back(money(all[i].price));
                    t.rows.push_back(r);
                }
                t.draw = [&gs, &all](int i) { carPicture(gs, all[i].skin, 416, 140, 170, 150); };
                t.under = list("BUY", "BACK");
                if(show(t, row) != 0 || all.empty())
                    break;
                if(all[row].price > state().money)
                    say(name, "You can not afford this car");
                else if(state().cars.size() >= 8)
                    say(name, "Your garage is full");
                else
                {
                    std::vector<std::string> lines(1, "BUY '" + driverTitle(all[row].skin) + "' FOR " + money(all[row].price) + "?");
                    if(ask("BUY NEW CAR", lines, "BUY", "BACK"))
                    {
                        buy(all[row]);
                        break;
                    }
                }
            }
            freeImages();
        }

        void shopMenu(const GameState& gs)
        {
            int row = 0;
            for(;;)
            {
                std::vector<std::string> names;
                std::string which;
                std::vector<Offer> any;
                offers('j', any);
                if(!any.empty()) { names.push_back("JUNKYARD"); which += 'j'; }
                offers('c', any);
                if(!any.empty()) { names.push_back("CAR YARD"); which += 'c'; }
                offers('r', any);
                if(!any.empty()) { names.push_back("CAR DEALER"); which += 'r'; }
                names.push_back("PARTS"); which += 'p';
                names.push_back("REPAIR"); which += 'x';
                names.push_back("BACK"); which += 'b';
                row = choose("SHOP", names, std::max(row, 0), true);
                if(row < 0 || which[row] == 'b')
                    break;
                if(which[row] == 'p')
                {
                    if(needCar("PARTS", "You have no car to upgrade!"))
                        upgradePage(gs);
                }
                else if(which[row] == 'x')
                {
                    if(needCar("REPAIR", "You don't have any cars!"))
                        repairPage(gs);
                }
                else
                    dealerPage(gs, which[row], names[row].c_str());
            }
        }

        // ---- sponsors, standings and what was won ----

        void sponsorPage()
        {
            int row = 0;
            for(;;)
            {
                std::vector<int> all;
                sponsorOffers(all);
                const Sponsor* const now = sponsorNow();
                Table t;
                t.name = "SPONSORSHIPS";
                t.about = now ? upper(now->title) + ": " + number(state().sponsorEvents) + (state().sponsorEvents == 1 ? " EVENT REMAINING" : " EVENTS REMAINING") : "NO CURRENT SPONSOR";
                t.area = "ev";
                t.none = "NO CURRENT SPONSORSHIP OFFERS";
                const Column columns[] = {{"SPONSOR", 60, 190, Left}, {className(0), 356, 92, Right}, {className(1), 448, 84, Right}, {className(2), 532, 78, Right}, {"EVENTS", 580, 44, Right}};
                t.columns.assign(columns, columns + 5);
                for(size_t i = 0; i < all.size(); ++i)
                {
                    const Sponsor& s = sponsors()[all[i]];
                    std::vector<std::string> r(1, upper(s.title));
                    for(int k = 0; k < 3; ++k)
                        r.push_back(money(s.money[k]));
                    r.push_back(number(sponsorLength(s)));
                    t.rows.push_back(r);
                }
                t.note = all.empty() ? "Do well in the A and B mains and they will come" : "Paid for every event";
                t.under = all.empty() ? list("BACK") : list("SIGN", "BACK");
                if(show(t, row) != 0 || all.empty())
                    break;
                take(all[row]);
            }
        }

        void standingsPage(int which)
        {
            const int count = static_cast<int>(series().size());
            int row = 0;
            for(;;)
            {
                const Series& s = series()[which];
                std::vector<std::pair<int, int> > order;
                DirtCareer::standings(which, order);
                Table t;
                t.name = "POINTS STANDINGS";
                t.about = upper(s.title);
                t.area = "ev";
                const Column columns[] = {{"", 84, 40, Right}, {"DRIVER", 100, 200, Left}, {"CAR", 310, 190, Left}, {"POINTS", 578, 70, Right}};
                t.columns.assign(columns, columns + 4);
                for(size_t i = 0; i < order.size(); ++i)
                {
                    const int driver = order[i].second;
                    std::vector<std::string> r(1, number(i + 1));
                    r.push_back(upper(driver < 0 ? state().name : s.drivers[driver].name));
                    const std::string skin = driver >= 0 ? s.drivers[driver].skin : state().car >= 0 ? state().cars[state().car].skin : "";
                    const DirtData::Car* const car = carOf(skin);
                    r.push_back(car ? upper(car->title) : "");
                    r.push_back(number(order[i].first));
                    t.rows.push_back(r);
                    if(driver < 0)
                        t.lit = static_cast<int>(i);
                }
                t.note = "After " + number(s.next) + " of " + number(s.events.size()) + " events";
                t.under = list("BACK", "NEXT SERIES");
                if(show(t, row) != 1)
                    break;
                which = (which + 1) % count;
                row = 0;
            }
        }

        // True if the player wants to start all over.
        bool highlightsPage()
        {
            const Highlights& h = state().high;
            Table t;
            t.name = "CAREER HIGHLIGHTS";
            t.about = upper(state().name);
            t.area = "hs";
            const Column columns[] = {{"", 80, 300, Left}, {"", 560, 160, Right}};
            t.columns.assign(columns, columns + 2);
            const std::pair<const char*, std::string> all[] = {
                std::make_pair("SEASON", number(state().season)), std::make_pair("MONEY", money(state().money)),
                std::make_pair("EVENTS ENTERED", number(h.events)), std::make_pair("A MAINS WON", number(h.wins)),
                std::make_pair("HEATS WON", number(h.heats)), std::make_pair("FASTEST QUALIFIER", number(h.poles)),
                std::make_pair("SERIES WON", number(h.series)), std::make_pair("ALL WINNINGS", money(h.earned)),
                std::make_pair("THIS SEASON", money(h.earned - state().seasonStart)), std::make_pair("BEST SEASON", money(h.bestSeason))};
            for(size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i)
            {
                std::vector<std::string> r(1, all[i].first);
                r.push_back(all[i].second);
                t.rows.push_back(r);
            }
            t.under = list("BACK", "NEW CAREER");
            int row = 0;
            if(show(t, row) != 1)
                return false;
            std::vector<std::string> lines(1, "START A NEW CAREER?");
            lines.push_back("THIS ONE WILL BE LOST");
            return ask("NEW CAREER", lines, "NEW CAREER", "BACK");
        }

        bool newCareer(const GameState& gs)
        {
            static int sOpponents = 1, sLength = 1, sDifficulty = 0;
            static const char* const kField[] = {"7 (HEATS OF 8)", "11 (HEATS OF 12)", "15 (HEATS OF 16)"};
            static const char* const kLength[] = {"THIRD", "HALF", "THREE-QUARTER", "FULL"};
            static const char* const kHard[] = {"NOVICE", "AMATEUR", "PROFESSIONAL"};
            static const char* const kAbout[3][2] = {{"0% HANDLING REALISM, LOW AI DIFFICULTY,", "NO DAMAGE, NO YELLOW FLAGS"},
                {"60% HANDLING REALISM, MEDIUM AI DIFFICULTY,", "LIGHT DAMAGE, NO YELLOW FLAGS"}, {"100% HANDLING REALISM, HIGH AI DIFFICULTY,", "FULL DAMAGE, YELLOW FLAGS"}};
            int row = 3;
            for(;;)
            {
                const WiiInput::Controls in = readControls();
                if(in.back || (in.accept && row == 4))
                    return false;
                if((in.accept && row == 3) || in.pause)
                    break;
                if(in.up || in.down)
                {
                    row = cycle(row, in.down ? 1 : -1, 0, 4);
                    WiiSound::play(WiiSound::MenuMove);
                }
                const int by = in.right || in.accept ? 1 : in.left ? -1 : 0;
                if(by && row < 3)
                {
                    if(row == 0) sOpponents = cycle(sOpponents, by, 0, 2);
                    if(row == 1) sLength = cycle(sLength, by, 0, 3);
                    if(row == 2) sDifficulty = cycle(sDifficulty, by, 0, 2);
                    WiiSound::play(WiiSound::MenuMove);
                }
                beginScreen();
                background("ev");
                title("NEW CAREER", upper(careerName(gs)));
                setting(80, 110, 260, "CAREER OPPONENTS", kField[sOpponents], row == 0);
                setting(80, 165, 260, "RACE LENGTH", kLength[sLength], row == 1);
                setting(80, 220, 260, "DIFFICULTY", kHard[sDifficulty], row == 2);
                text(Small, 80, 256, 12, kAbout[sDifficulty][0], kDim);
                text(Small, 80, 271, 12, kAbout[sDifficulty][1], kDim);
                item(80, 300, "START CAREER", row == 3, Left);
                item(80, 336, "BACK", row == 4, Left);
                endScreen();
            }
            WiiSound::play(WiiSound::MenuPick);
            begin(careerName(gs), sOpponents, sLength, sDifficulty);
            return true;
        }

        // ---- the season ----

        void seasonEnd()
        {
            std::vector<Award> awards;
            const int season = state().season, best = state().high.bestSeason;
            endSeason(awards);
            Table t;
            t.name = "SEASON " + number(season) + " OVER";
            t.about = money(state().money);
            t.area = "ev";
            t.none = "YOU WERE IN NO SERIES";
            const Column columns[] = {{"SERIES", 60, 300, Left}, {"PLACE", 450, 80, Right}, {"PRIZE MONEY", 578, 110, Right}};
            t.columns.assign(columns, columns + 3);
            for(size_t i = 0; i < awards.size(); ++i)
            {
                std::vector<std::string> r(1, upper(awards[i].series));
                r.push_back(placed(awards[i].place));
                r.push_back(money(awards[i].prize));
                t.rows.push_back(r);
            }
            if(state().high.bestSeason > best)
                t.note = "New Season Earnings Record!";
            t.under = list("NEXT SEASON");
            int row = 0;
            show(t, row);
        }

        // True if an event was entered.
        bool schedulePage()
        {
            static int sRow = 0;
            for(;;)
            {
                Table t;
                t.name = "RACE SCHEDULE";
                t.about = "SEASON " + number(state().season) + "  " + dayName(state().day) + "  " + money(state().money);
                t.area = "ev";
                const Column columns[] = {{"SERIES", 60, 190, Left}, {"CLASS", 256, 78, Left}, {"TRACK", 340, 116, Left}, {"DATE", 516, 54, Right}, {"EVENT", 578, 60, Right}};
                t.columns.assign(columns, columns + 5);
                // What the car can enter comes first.
                std::vector<int> which;
                for(int pass = 0; pass < 2; ++pass)
                    for(size_t i = 0; i < series().size(); ++i)
                        if((state().car >= 0 && classOfCar(state().cars[state().car]) == series()[i].cls) == (pass == 0))
                            which.push_back(static_cast<int>(i));
                for(size_t k = 0; k < which.size(); ++k)
                {
                    const Series& s = series()[which[k]];
                    std::vector<std::string> r(1, upper(s.title));
                    r.push_back(className(s.cls));
                    const bool more = hasNext(which[k]);
                    r.push_back(more ? upper(DirtData::tracks()[trackIndex(s.events[s.next].track)].title) : "SERIES OVER");
                    r.push_back(more ? dayName(s.events[s.next].day) : "");
                    r.push_back(number(std::min(s.next + 1, static_cast<int>(s.events.size()))) + "/" + number(s.events.size()));
                    t.rows.push_back(r);
                }
                t.tell = [&which](int i)
                {
                    const Series& s = series()[which[i]];
                    if(!hasNext(which[i]))
                        return std::string();
                    const Event& e = s.events[s.next];
                    return "ENTRY " + money(e.cost) + "   A MAIN " + money(e.mainMoney[0]) + "   HEAT " + money(e.heatMoney) + "   APPEARANCE " + money(e.appearance);
                };
                t.under = list("ENTER", "SKIP", "STANDINGS");
                t.under.push_back("BACK");
                const int picked = show(t, sRow);
                if(picked < 0 || picked == 3)
                    return false;
                if(picked == 2)
                {
                    standingsPage(which[sRow]);
                    continue;
                }
                if(!hasNext(which[sRow]))
                    continue;
                if(picked == 1)
                {
                    std::vector<std::string> lines(1, "SKIP THIS EVENT?");
                    if(ask("RACE SCHEDULE", lines, "SKIP", "BACK"))
                        DirtCareer::skip(which[sRow]);
                }
                else
                {
                    const std::string why = barred(which[sRow]);
                    if(!why.empty())
                    {
                        say("RACE SCHEDULE", why);
                        continue;
                    }
                    const Series& s = series()[which[sRow]];
                    const int day = s.events[s.next].day;
                    int missed = 0;
                    for(size_t i = 0; i < series().size(); ++i)
                        if(static_cast<int>(i) != which[sRow] && series()[i].done)
                            for(size_t e = series()[i].next; e < series()[i].events.size(); ++e)
                                missed += series()[i].events[e].day <= day;
                    if(missed)
                    {
                        std::vector<std::string> lines(1, "ENTER THIS EVENT?");
                        lines.push_back("YOU WILL MISS " + number(missed) + (missed == 1 ? " EVENT" : " EVENTS") + " IN OTHER SERIES");
                        if(!ask("RACE SCHEDULE", lines, "ENTER", "BACK"))
                            continue;
                    }
                    enter(which[sRow]);
                    return true;
                }
                if(seasonOver())
                {
                    seasonEnd();
                    return false;
                }
            }
        }

        // ---- an event ----

        std::string stageName(Stage stage)
        {
            return stage == Qualifying ? "QUALIFYING" : stage == Heat ? "HEAT " + number(meeting().heat + 1) :
                stage == Main ? std::string(1, static_cast<char>('A' + meeting().main)) + " MAIN" : "EVENT OVER";
        }

        std::vector<Column> driverColumns(const char* last)
        {
            const Column columns[] = {{"", 84, 40, Right}, {"DRIVER", 100, 180, Left}, {"CAR", 290, 180, Left}, {last, 578, 100, Right}};
            return std::vector<Column>(columns, columns + 4);
        }

        std::vector<std::string> driverRow(size_t place, int driver, const std::string& last)
        {
            std::vector<std::string> r(1, number(place + 1));
            r.push_back(upper(nameOf(driver)));
            const DirtData::Car* const car = carOf(DirtCareer::skinOf(driver));
            r.push_back(car ? upper(car->title) : "");
            r.push_back(last);
            return r;
        }

        void qualifyingPage()
        {
            const Meeting& m = meeting();
            Table t;
            t.name = "QUALIFYING";
            t.about = upper(series()[m.series].title);
            t.area = "ev";
            t.columns = driverColumns("LAP");
            for(size_t i = 0; i < m.order.size(); ++i)
            {
                t.rows.push_back(driverRow(i, m.order[i].driver, m.order[i].time < 900.0f ? clock(m.order[i].time) : "NO TIME"));
                if(m.order[i].driver < 0)
                    t.lit = static_cast<int>(i);
            }
            t.note = t.lit == 0 ? "You Qualified The Fastest!  " + (m.prize ? money(m.prize) : std::string()) : "You are " + placed(t.lit) + ", and in heat " + number(m.heat + 1);
            t.under = list("CONTINUE");
            int row = t.lit;
            show(t, row);
        }

        void racePageOver(const std::string& name)
        {
            const Meeting& m = meeting();
            Table t;
            t.name = name + " RESULTS";
            t.about = upper(series()[m.series].title);
            t.area = "ev";
            t.columns = driverColumns("");
            for(size_t i = 0; i < m.result.size(); ++i)
            {
                t.rows.push_back(driverRow(i, m.result[i], ""));
                if(m.result[i] < 0)
                    t.lit = static_cast<int>(i);
            }
            std::string note = "You placed " + placed(m.place) + "!";
            if(m.prize) note += "   " + money(m.prize);
            if(m.points) note += "   " + number(m.points) + " points";
            if(!m.said.empty()) note += "   " + m.said;
            t.note = note;
            t.under = list("CONTINUE");
            int row = t.lit;
            show(t, row);
        }

        void startList()
        {
            const Meeting& m = meeting();
            const std::vector<int>& in = m.stage == Heat ? m.heats[m.heat] : m.mains[m.main];
            Table t;
            t.name = stageName(m.stage) + " START";
            t.about = upper(series()[m.series].title);
            t.area = "ev";
            t.columns = driverColumns("");
            for(size_t i = 0; i < in.size(); ++i)
            {
                t.rows.push_back(driverRow(i, in[i], ""));
                if(in[i] < 0)
                    t.lit = static_cast<int>(i);
            }
            t.under = list("BACK");
            int row = t.lit;
            show(t, row);
        }

        // What race the career wants, for the rest of the game.
        void startCareerRace(GameState& gs, bool practice)
        {
            const Meeting& m = meeting();
            const Series& s = series()[m.series];
            const Event& e = s.events[m.event];
            Race& r = race();
            r.on = true;
            r.practice = practice;
            r.rivals.clear();
            r.place = 0;
            r.laps = practice ? e.practiseLaps : raceLaps();
            if(!practice)
                grid(r.rivals, r.place);
            const OwnCar& own = state().cars[state().car];
            gs.setTransmissionType(sChoice.gears ? trAuto : trManual);
            gs.setKMPh(sChoice.units != 0);
            gs.setAICount(static_cast<unsigned>(r.rivals.size()));
            gs.getPlayerCar().setCharacterName(own.skin);
            gs.setRaceParameters(e.track, static_cast<AIStrength>(state().difficulty), r.laps);
            gs.setAICountInRace(r.rivals.size());
            DirtData::setPlayerParts(&own.parts);
            checkFiles(gs);
        }

        // True if there is a race to be driven now.
        bool eventMenu(GameState& gs)
        {
            int row = 1;
            while(meeting().on)
            {
                const Meeting& m = meeting();
                const Series& s = series()[m.series];
                const Event& e = s.events[m.event];
                if(m.stage == Over)
                {
                    leave();
                    if(seasonOver())
                        seasonEnd();
                    return false;
                }
                std::vector<std::string> names;
                names.push_back("PRACTICE");
                names.push_back(m.stage == Qualifying ? "QUALIFY" : "RACE " + stageName(m.stage));
                names.push_back("GARAGE");
                names.push_back("START LIST");
                names.push_back("POINTS STANDINGS");
                names.push_back("SKIP REST OF EVENT");
                sMenuNote = trackTitle(gs, trackIndex(e.track)) + "  " + number(m.stage == Qualifying ? 3 : raceLaps()) + " LAPS  " +
                    (DirtData::wetness() < 0.25f ? "VERY DRY" : DirtData::wetness() < 0.5f ? "DRY" : DirtData::wetness() < 0.75f ? "TACKY" : "WET") + "  " +
                    (wind() < 0.25f ? "CALM" : wind() < 0.5f ? "LIGHT BREEZE" : wind() < 0.75f ? "WINDY" : "VERY WINDY");
                row = choose(upper(s.title), names, row, false);
                sMenuNote.clear();
                if((row == 0 || row == 1) && tooWorn(state().cars[state().car]))
                    say("TOO DAMAGED", "Your car is too damaged. Go to the garage to repair it.");
                else if(row == 0 || row == 1)
                {
                    startCareerRace(gs, row == 0);
                    return true;
                }
                if(row == 2)
                    garagePage(gs);
                if(row == 3)
                {
                    if(m.stage == Qualifying)
                        say("START LIST", "Qualifying decides who starts where");
                    else
                        startList();
                }
                if(row == 4)
                    standingsPage(m.series);
                if(row == 5)
                {
                    std::vector<std::string> lines(1, "SKIP REST OF THIS EVENT?");
                    if(ask("SKIP REST OF EVENT", lines, "SKIP", "BACK"))
                    {
                        skipRest();
                        racePageOver("EVENT");
                    }
                }
            }
            return false;
        }

        // True if there is a race to be driven, false for back to the main menu.
        bool careerMenu(GameState& gs)
        {
            if(!DirtCareer::open(careerFile()))
                return false;
            static int sRow = 0;
            for(;;)
            {
                if(!state().on && !newCareer(gs))
                    return false;
                if(meeting().on)
                {
                    if(eventMenu(gs))
                        return true;
                    continue;
                }
                std::vector<std::string> names;
                names.push_back("RACE SCHEDULE");
                names.push_back("GARAGE");
                names.push_back("SHOP");
                names.push_back("SPONSORSHIPS");
                names.push_back("POINTS STANDINGS");
                names.push_back("CAREER HIGHLIGHTS");
                names.push_back("BACK");
                sMenuNote = "SEASON " + number(state().season) + "  " + dayName(state().day) + "  " + money(state().money);
                sRow = choose("SEASON MENU", names, sRow, true);
                sMenuNote.clear();
                if(sRow < 0 || sRow == 6)
                {
                    sRow = 0;
                    freeImages();
                    return false;
                }
                if(sRow == 0) schedulePage();
                if(sRow == 1) garagePage(gs);
                if(sRow == 2) shopMenu(gs);
                if(sRow == 3) sponsorPage();
                if(sRow == 4) standingsPage(0);
                if(sRow == 5 && highlightsPage())
                    newCareer(gs);
            }
        }
    }

    void careerRaceOver(const GameState&, const std::vector<int>& order, float bestLap, int laps)
    {
        Race& r = race();
        const bool practice = r.practice;
        r.on = false;
        DirtData::setPlayerParts(NULL);
        WiiDebugLog("[CAREER] race over: practice=%d best=%.2f laps=%d engine=%.4f gearbox=%.4f chassis=%.3f\n", practice ? 1 : 0, bestLap, laps, state().cars[state().car].parts.engineCondition,
            state().cars[state().car].parts.gearboxCondition, state().cars[state().car].parts.chassis());
        if(practice)
            return;
        const std::string name = stageName(meeting().stage);
        if(meeting().stage == Qualifying)
        {
            qualified(bestLap);
            qualifyingPage();
            return;
        }
        // The numbers are of the cars: 0 for the player, and the others after that.
        std::vector<int> drivers;
        for(size_t i = 0; i < order.size(); ++i)
            drivers.push_back(order[i] == 0 ? -1 : r.rivals[order[i] - 1].driver);
        raced(drivers);
        racePageOver(name);
    }
