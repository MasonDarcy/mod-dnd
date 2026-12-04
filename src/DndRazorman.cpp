/*
 * mod-dnd: what one realm's campaign changes in the rules - the main campaign (levels 1-6, the Alliance lands, every
 * race) or Razorman Christmas (levels 1-8, the Barrens to Orgrimmar, every hero a quillboar).
 *
 *   worldserver.conf
 *     Dnd.Campaign  = "main" | "razorman"
 *     Dnd.MaxLevel  = the last level of this realm (1-8, BUILT_DND_LEVEL; default 6)
 *     Dnd.TownZones = "17,14,1637"   the zones that are towns here (no ambushes, townsfolk talk); empty: the built-in list
 *
 * Also the two level-7 defensive features that need no class file of their own (Evasion), and the quillboar look:
 * the hero's native model is their class's in their tribe (Razormane, Bristleback, Razorfen; the subrace): thirty
 * looks, so no two classes in a tribe look alike. Wild Shape and other morphs go over the top of it and DeMorph() brings it back.
 */

#include "Dnd.h"

#include "Config.h"
#include "Player.h"
#include "StringFormat.h"

#include <algorithm>
#include <set>
#include <sstream>

namespace Dnd
{
    int MaxLevel()
    {
        static int const level = std::clamp(sConfigMgr->GetOption<int32>("Dnd.MaxLevel", 6), 1, BUILT_DND_LEVEL);
        return level;
    }

    std::string const& Campaign()
    {
        static std::string const name = [] {
            std::string s = sConfigMgr->GetOption<std::string>("Dnd.Campaign", "main");
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return s.empty() ? std::string("main") : s;
        }();
        return name;
    }

    bool IsRazorman() { return Campaign() == "razorman"; }

    bool ConfiguredTownZone(uint32 zone, bool& configured)
    {
        static std::set<uint32> const towns = [] {
            std::set<uint32> out;
            std::stringstream in(sConfigMgr->GetOption<std::string>("Dnd.TownZones", ""));
            for (std::string part; std::getline(in, part, ',');)
                if (part.find_first_not_of(" \t") != std::string::npos)
                    out.insert(uint32(std::stoul(part)));
            return out;
        }();
        configured = !towns.empty();
        return towns.count(zone) > 0;
    }

    bool HasEvasion(Unit* u)
    {
        Player* p = u ? u->ToPlayer() : nullptr;
        return p && (ClassLevel(p, CLASS_DND_ROGUE) >= 7 || ClassLevel(p, CLASS_MONK) >= 7);
    }

    namespace
    {
        // the heroes' models: one for each class in each tribe, so a party doesn't look alike - stock quillboar creatures'
        // displays (QuillBoar: the light, quick ones; QuillBoarWarrior: the armoured; QuillBoarCaster: the robed), none
        // of them worn by anyone the campaign puts in the world, so a hero never looks like a foe or one of the cast
        struct ClassLook { uint8 cls; uint32 razormane, bristleback, razorfen; };
        ClassLook const sLooks[] =
        {
            { CLASS_FIGHTER,     1964,  1342,  6103 },   // Battleguard / Defender / Defender: the armoured line
            { CLASS_BARBARIAN,   1253,  1967,  4758 },   // Defender / Quilboar / Warden: bristling brutes
            { CLASS_DND_ROGUE,   1252,  1274,  6106 },   // Scout / Interloper / Stalker
            { CLASS_MONK,        6116,  4745,  6105 },   // Gukk'rok's / Hunter / Beastmaster: lean and unarmoured
            { CLASS_WIZARD,      6095,  6091,  4647 },   // Seer / Geomancer / Geomancer: the scholars' robes
            { CLASS_SORCERER,    6093,  6077,  6111 },   // Geomancer / Thornweaver / Groundshaker
            { CLASS_DND_WARLOCK, 6098,  6100, 11381 },   // the Death's Head's: Adept / Seer / Necromancer
            { CLASS_BARD,        4643,  6090,  6112 },   // Mystic / Shaman / Totemic
            { CLASS_DND_DRUID,   6096,  6102,  6110 },   // Thornweaver / Halmgar's / Dustweaver
            { CLASS_CLERIC,      6088,  6101,  6113 },   // Dustrunner / Ward Keeper / Mottle's
        };

        // the class the look follows: the one with the most levels (the first class, on a tie)
        uint8 LookClass(Player* p)
        {
            uint8 best = CLASS_NONE;
            int most = 0;
            for (auto const& [c, lvl] : ClassLevels(p))
                if (lvl > most)
                {
                    best = c;
                    most = lvl;
                }
            return best;
        }

        uint32 QuillboarDisplay(Player* p)
        {
            uint8 cls = LookClass(p);
            ClassLook const* look = &sLooks[0];          // no class yet: a fighter's
            for (ClassLook const& l : sLooks)
                if (l.cls == cls)
                    look = &l;
            if (IsSubrace(p, "Bristleback"))
                return look->bristleback;
            if (IsSubrace(p, "Razorfen"))
                return look->razorfen;
            return look->razormane;                       // Razormane, or no tribe chosen yet: like most of the Barrens
        }
    }


    void KeepQuillboarLook(Player* p)
    {
        if (!p || !IsRazorman())
            return;
        uint32 want = QuillboarDisplay(p);
        uint32 native = p->GetNativeDisplayId();
        if (native == want)
            return;
        bool morphed = p->GetDisplayId() != native;     // a Wild Shape or a disguise: keep it, the native model waits under it
        p->SetNativeDisplayId(want);
        if (!morphed)
            p->SetDisplayId(want);
    }
}
