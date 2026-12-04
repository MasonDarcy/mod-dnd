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
 * the hero's native model is their tribe's (Razormane, Bristleback, Razorfen; the subrace), a warrior's or a mystic's
 * by class. Wild Shape and other morphs go over the top of it and DeMorph() brings it back.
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
        return p && (IsClass(p, CLASS_DND_ROGUE) || IsClass(p, CLASS_MONK)) && Level(p) >= 7;
    }

    namespace
    {
        // the tribes' models: a warrior's, and a mystic's for the spellcasters (stock quillboar creatures' displays)
        struct TribeLook { char const* tribe; uint32 warrior, mystic; };
        TribeLook const sLooks[] =
        {
            { "Razormane",   1218, 6093 },      // Razormane Quilboar / Razormane Geomancer
            { "Bristleback", 1967, 6092 },      // Bristleback Quilboar / Bristleback Mystic
            { "Razorfen",    6109, 6110 },      // Razorfen Quilguard / Razorfen Geomancer
        };

        uint32 QuillboarDisplay(Player* p)
        {
            TribeLook const* look = &sLooks[0];             // not yet chosen: a Razormane, like most of the Barrens
            for (TribeLook const& t : sLooks)
                if (IsSubrace(p, t.tribe))
                    look = &t;
            return IsCaster(p) ? look->mystic : look->warrior;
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
