
#include "RacingGridGeneration.h"

#include "../GameState.h"
#include "../tools/Randomizer.h"
#include "../../wii_stubs/DirtData.h"

#include <algorithm>
#include <map>

namespace{
    //dword_4C3970
    size_t slotRemapper[]={0, 1, 5, 1, 2, 6, 4, 2, 3, 4, 7, 7, 0, 3, 8, 9, 3, 4, 9, 1, 6, 10, 11, 5, 8, 2, 7, 8, 9, 6, 5, 0};
}


// Cars of the player's own class, as in the original, each with a paint job of its own.
std::vector<std::string> RacingGridGeneration::generate(GameState& gameState, const std::vector<std::string>& playersCharacters, std::vector<size_t>& resAISlot) const
{
    const std::vector<DirtData::Skin>& skins = DirtData::skins();
    std::map<std::string, std::string> kinds;
    for(size_t q = 0; q < DirtData::cars().size(); ++q)
        kinds[DirtData::cars()[q].folder] = DirtData::cars()[q].kind;

    std::string kind;
    std::vector<std::string> own, others;
    for(size_t q = 0; q < skins.size(); ++q)
        if(!playersCharacters.empty() && skins[q].folder == playersCharacters[0])
            kind = kinds[skins[q].car];
    for(size_t q = 0; q < skins.size(); ++q)
        if(std::find(playersCharacters.begin(), playersCharacters.end(), skins[q].folder) == playersCharacters.end())
            (kinds[skins[q].car] == kind ? own : others).push_back(skins[q].folder);

    for(int pass = 0; pass < 2; ++pass)
    {
        std::vector<std::string>& names = pass ? others : own;
        for(size_t q = names.size(); q > 1; --q)
        {
            const size_t other = std::min(static_cast<size_t>(Randomizer::GetInstance().GetRandomFloat(0.0f, static_cast<float>(q))), q - 1);
            std::swap(names[q - 1], names[other]);
        }
    }
    own.insert(own.end(), others.begin(), others.end());

    resAISlot.clear();
    std::vector<std::string> res;
    for(size_t q = 0; q < gameState.getAICountInRace(); ++q)
    {
        res.push_back(own.empty() ? std::string() : own[q % own.size()]);
        resAISlot.push_back(q);
    }
    return res;
}

std::vector<size_t> RacingGridGeneration::getEasyIndexes() const
{
    std::vector<size_t> aiIndexes;

    //from original 'random' generator
    //sub_48C4A0
    aiIndexes.push_back(8);
    aiIndexes.push_back(20);
    aiIndexes.push_back(10);
    aiIndexes.push_back(9);
    aiIndexes.push_back(14);
    aiIndexes.push_back(15);
    aiIndexes.push_back(2);
    aiIndexes.push_back(21);
    aiIndexes.push_back(22);
    aiIndexes.push_back(1);
    aiIndexes.push_back(0);
    aiIndexes.push_back(7);

    return aiIndexes;
}

std::vector<size_t> RacingGridGeneration::getMediumIndexes() const
{
    std::vector<size_t> aiIndexes;

    //from original 'random' generator
    //sub_48C530
    aiIndexes.push_back(16);
    aiIndexes.push_back(5);
    aiIndexes.push_back(3);
    aiIndexes.push_back(11);
    aiIndexes.push_back(24);
    aiIndexes.push_back(18);
    aiIndexes.push_back(4);
    aiIndexes.push_back(17);
    aiIndexes.push_back(23);
    aiIndexes.push_back(12);
    aiIndexes.push_back(8);
    aiIndexes.push_back(20);

    return aiIndexes;
}

std::vector<size_t> RacingGridGeneration::getHardIndexes() const
{
    std::vector<size_t> aiIndexes;

    //from original 'random' generator
    //sub_48C5C0                - hard
    //sub_48C650 -> sub_48C5C0  - insane
    aiIndexes.push_back(29);
    aiIndexes.push_back(26);
    aiIndexes.push_back(6);
    aiIndexes.push_back(13);
    aiIndexes.push_back(27);
    aiIndexes.push_back(25);
    aiIndexes.push_back(28);
    aiIndexes.push_back(19);
    aiIndexes.push_back(30);
    aiIndexes.push_back(31);
    aiIndexes.push_back(16);
    aiIndexes.push_back(5);

    return aiIndexes;
}

size_t RacingGridGeneration::getSlot(const GameState&, const std::string& character) const
{
    for(size_t q = 0; q < DirtData::skins().size(); ++q)
        if(DirtData::skins()[q].folder == character)
            return q % GameState::mRaceGridCarsMax;
    return 0;
}

size_t RacingGridGeneration::getSlotIndex(size_t index) const
{
    return slotRemapper[index];
}

size_t RacingGridGeneration::getSlotInsaneIndex(size_t index) const
{
    size_t ret = 0;

    //sub_40F2A0
    switch(index)
    {
    case 29: ret = 6; break;
    case 26: ret = 7; break;
    case 6: ret = 4; break;
    case 13: ret = 3; break;
    case 27: ret = 8; break;
    case 25: ret = 2; break;
    case 28: ret = 9; break;
    case 19: ret = 1; break;
    case 30: ret = 5; break;
    case 16: ret = 10; break;
    case 5: ret = 11; break;
    default : ret = 0;
    }

    return ret;
}

std::vector<size_t> RacingGridGeneration::getLinearIndexes(size_t aiAmount) const
{
    std::vector<size_t> aiLinearIndexes;

    switch(aiAmount)
    {
    case 3:
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(10);
        break;
    case 4:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(10);
        break;
    case 5:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(11);
        break;
    case 6:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(10);
        aiLinearIndexes.push_back(11);
        break;
    case 7:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(10);
        break;
    case 8:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(10);
        aiLinearIndexes.push_back(11);
        break;
    case 9:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(9);
        aiLinearIndexes.push_back(11);
        break;
    case 10:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(9);
        aiLinearIndexes.push_back(11);
        break;
    case 11:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(9);
        aiLinearIndexes.push_back(10);
        break;
    default:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(9);
        aiLinearIndexes.push_back(10);
        aiLinearIndexes.push_back(11);
    }

    return aiLinearIndexes;
}

std::vector<size_t> RacingGridGeneration::getLinearInsaneIndexes(size_t aiAmount) const
{
    std::vector<size_t> aiLinearIndexes;

    switch(aiAmount)
    {
    case 3:
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(8);
        break;
    case 4:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(8);
        break;
    case 5:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(8);
        break;
    case 6:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(9);
        break;
    case 7:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(9);
        break;
    case 8:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        break;
    case 9:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(9);
        break;
    case 10:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(10);
        break;
    case 11:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(9);
        aiLinearIndexes.push_back(10);
        break;
    default:
        aiLinearIndexes.push_back(0);
        aiLinearIndexes.push_back(1);
        aiLinearIndexes.push_back(2);
        aiLinearIndexes.push_back(3);
        aiLinearIndexes.push_back(4);
        aiLinearIndexes.push_back(5);
        aiLinearIndexes.push_back(6);
        aiLinearIndexes.push_back(7);
        aiLinearIndexes.push_back(8);
        aiLinearIndexes.push_back(9);
        aiLinearIndexes.push_back(10);
        aiLinearIndexes.push_back(11);
    }

    return aiLinearIndexes;
}

/*
//easy/medium/hard
dd 0//3ai
dd 4
dd 9
dd 0
dd 1//
dd 3
dd 0Ah
dd 0

dd 0//4ai
dd 1
dd 4
dd 0Bh
dd 0//
dd 2
dd 5
dd 0Ah

dd 0//5ai
dd 1
dd 4
dd 7
dd 0Bh
dd 0
dd 0//
dd 1
dd 5
dd 6
dd 0Bh
dd 0

dd 0//6ai
dd 1
dd 3
dd 7
dd 9
dd 0Bh
dd 0//
dd 1
dd 4
dd 6
dd 0Ah
dd 0Bh

dd 0//7ai
dd 1
dd 2
dd 4
dd 6
dd 9
dd 0Bh
dd 0
dd 0//
dd 1
dd 2
dd 5
dd 7
dd 8
dd 0Ah
dd 0

dd 0//8ai
dd 1
dd 2
dd 3
dd 4
dd 6
dd 9
dd 0Bh
dd 0//
dd 1
dd 2
dd 4
dd 5
dd 7
dd 0Ah
dd 0Bh

dd 0//9ai
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 8
dd 0Ah
dd 0
dd 0//
dd 1
dd 2
dd 3
dd 4
dd 5
dd 7
dd 9
dd 0Bh
dd 0

dd 0//10ai
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 7
dd 0Ah
dd 0Bh
dd 0//
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 8
dd 9
dd 0Bh

dd 0//11ai
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 7
dd 8
dd 9
dd 0Ah
dd 0



//insane
dd 0//3 AI
dd 4
dd 9
dd 0
dd 1//
dd 3
dd 8
dd 0

dd 0//4ai
dd 1
dd 4
dd 9
dd 0//
dd 2
dd 5
dd 8

dd 0//5ai
dd 1
dd 4
dd 7
dd 9
dd 0
dd 0//
dd 1
dd 5
dd 6
dd 8
dd 0

dd 0//6ai
dd 1
dd 3
dd 5
dd 7
dd 8
dd 0//
dd 1
dd 4
dd 6
dd 7
dd 9

dd 0//7ai
dd 1
dd 2
dd 3
dd 6
dd 8
dd 9
dd 0
dd 0//
dd 1
dd 2
dd 4
dd 5
dd 7
dd 9
dd 0

dd 0//8ai
dd 1
dd 2
dd 3
dd 4
dd 5
dd 8
dd 9
dd 0//
dd 1
dd 2
dd 4
dd 5
dd 6
dd 7
dd 9

dd 0//9ai
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 7
dd 8
dd 0
dd 0//
dd 1
dd 2
dd 3
dd 4
dd 5
dd 7
dd 8
dd 9
dd 0

dd 0//10ai
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 7
dd 8
dd 9
dd 0//
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 7
dd 8
dd 0Ah

dd 0//11 ai
dd 1
dd 2
dd 3
dd 4
dd 5
dd 6
dd 7
dd 8
dd 9
dd 0Ah
dd 0

*/
