/*
 * mod-dnd story: what carries over from one encounter to another - one shared world for every character on the server.
 * The content is tools/story.py (world: dnd_story_*); the state is the server's (characters: dnd_story_state, one row a
 * flag: story flags, "rep:<faction>" standing, "lean", and the engine's own "@resolved:<encounter>", "@node:<id>").
 *
 *   Effects  (a conversation line's `story`, an encounter's outcome): "flag", "flag=3", "!flag", "rep:<faction>+2",
 *            "lean-1" - comma-separated
 *   Conditions (a dialogue option's need, the story tables): "story:flag", "!story:flag", "story:flag>=2",
 *            "rep:<faction>>=3", "lean<=-2", "resolved:<encounter>" - comma-separated, all must hold
 *
 * An encounter's outcome (peace / sour / fight) and a line's effects apply once, the first time anyone gets there. An
 * encounter ABSENT by the story is gone (its creatures phased away) and counts as resolved for every character (its XP
 * paid). WORLD spawns show or hide with their conditions (phase 1 << 30 hides them: no player is ever in it). A change
 * that brings a new Journal entry into view tells everyone online.
 *
 * Addon messages (the Journal, DnDJournal.lua): YO (it follows), YF^id^name^standing^about, YL^lean^ruthless^merciful,
 * YT^thread^title, YE^thread^text / Y+^more text, YD (done), YN^thread title (a new entry: a toast).
 * The Chronicle (one shared record): YK (it follows), YC^time^who^kind^text (an entry; live, as it happens).
 * The addon sends "journal" (the lot again).
 */
#include "Dnd.h"

#include "Chat.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "Item.h"
#include "Mail.h"
#include "Map.h"
#include "MapMgr.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "StringFormat.h"
#include "Tokenize.h"
#include <deque>
#include <map>

namespace Dnd
{
    namespace
    {
        uint32 const PHASE_STORY_HIDDEN = 1u << 30;

        struct Faction { std::string id, name, about; };
        struct Entry { std::string cond, text; };
        struct Thread { std::string id, title; std::vector<Entry> entries; };
        struct Rumor { uint32 zone; std::string cond, text; };

        std::vector<Faction> sFactions;
        std::vector<Thread> sThreads;
        std::map<std::pair<uint32, std::string>, std::string> sOutcomes;
        std::map<uint32, std::vector<std::pair<std::string, uint32>>> sStarts;
        std::map<uint32, std::string> sAbsent;
        std::unordered_map<uint32, std::string> sStorySpawns;      // creature guid -> the condition to be there
        std::vector<Rumor> sRumors;
        // a thread's turning point: a banner for everyone online, and a letter with a reward for every character
        struct Milestone { std::string id, cond, title, headline, subject, letter; uint32 sender = 0, money = 0, item = 0; };
        std::vector<Milestone> sMilestones;
        // a quest's stage (tools/quests.py): fires once, in order, the first time its condition holds
        struct Stage
        {
            std::string id, quest, cond, effects;
            uint32 xp = 0, zone = 0;
            std::vector<std::pair<uint32, uint32>> items;        // to whoever did it (item, count)
        };
        std::vector<Stage> sStages;
        // a place the story waits for someone to reach ("reached:<id>"), once its condition holds
        struct Place { std::string id, cond, text; uint32 map = 0; float x = 0, y = 0, z = 0, radius = 10.f; };
        std::vector<Place> sPlaces;
        std::unordered_map<ObjectGuid, std::set<std::string>> sStagePaid;   // the stages whose XP a character has had
        std::unordered_map<ObjectGuid, uint32> sPlaceTimer;
        bool sCheckingStages = false;
        std::map<std::string, int> sState;
        std::string sLeanNeg = "Ruthless", sLeanPos = "Merciful";
        struct LogEntry { uint32 at; std::string who, kind, text; };
        std::deque<LogEntry> sChronicle;                       // the Chronicle's last entries (oldest first)
        std::size_t const LOG_KEEP = 150;

        std::string LogLine(LogEntry const& e)
        {
            std::string text = e.text.substr(0, 180);
            for (char& ch : text)
                if (ch == '^')
                    ch = ' ';
            return Acore::StringFormat("YC^{}^{}^{}^{}", e.at, e.who, e.kind, text);
        }

        std::vector<std::string> Split(std::string const& s, char sep)
        {
            std::vector<std::string> out;
            for (std::string_view v : Acore::Tokenize(s, sep, false))
            {
                std::string t(v);
                t.erase(0, t.find_first_not_of(' '));
                t.erase(t.find_last_not_of(' ') + 1);
                if (!t.empty())
                    out.push_back(t);
            }
            return out;
        }

        void Store(std::string const& key, int value)
        {
            if (value)
                sState[key] = value;
            else
                sState.erase(key);
            std::string k = key;
            CharacterDatabase.EscapeString(k);
            if (value)
                CharacterDatabase.Execute("REPLACE INTO dnd_story_state (flag, value, at) VALUES ('{}', {}, UNIX_TIMESTAMP())", k, value);
            else
                CharacterDatabase.Execute("DELETE FROM dnd_story_state WHERE flag = '{}'", k);
        }

        // a comparison: "name>=3" / "name<=-2" / "name" (>= 1)
        bool Compare(std::string const& expr, std::string const& prefix)
        {
            std::string body = expr.substr(prefix.size());
            std::size_t ge = body.find(">="), le = body.find("<=");
            if (ge != std::string::npos)
                return StoryValue(prefix + body.substr(0, ge)) >= std::atoi(body.c_str() + ge + 2);
            if (le != std::string::npos)
                return StoryValue(prefix + body.substr(0, le)) <= std::atoi(body.c_str() + le + 2);
            return StoryValue(prefix + body) >= 1;
        }

        std::set<std::string> VisibleEntries()
        {
            std::set<std::string> out;
            for (Thread const& t : sThreads)
                for (std::size_t i = 0; i < t.entries.size(); ++i)
                    if (StoryConds(t.entries[i].cond))
                        out.insert(t.id + "#" + std::to_string(i));
            return out;
        }

        void SendLongTo(Player* p, std::string const& first, std::string const& text)
        {
            std::size_t pos = 0;
            bool start = true;
            while (pos < text.size() || start)
            {
                std::size_t len = std::min<std::size_t>(200, text.size() - pos);
                if (pos + len < text.size())
                    if (std::size_t sp = text.rfind(' ', pos + len); sp != std::string::npos && sp > pos)
                        len = sp - pos + 1;
                Send(p, (start ? first : std::string("Y+^")) + text.substr(pos, len));
                pos += len;
                start = false;
            }
        }

        // the story's spawns and the absent encounters' creatures, shown or hidden to match the story now
        void PhaseCreature(Creature* c)
        {
            if (!c || !c->GetSpawnId())
                return;
            bool known = false, there = true;
            if (auto w = sStorySpawns.find(c->GetSpawnId()); w != sStorySpawns.end())
            {
                known = true;
                there = StoryConds(w->second);
            }
            if (EncounterDef const* def = GetEncounterDefBySpawn(c->GetSpawnId()))
                if (StoryAbsent(def->id))
                {
                    known = true;
                    there = false;
                }
            if (!known)
                return;
            uint32 want = there ? PHASEMASK_NORMAL : PHASE_STORY_HIDDEN;
            if (c->GetPhaseMask() != want)
                c->SetPhaseMask(want, true);
        }

        void PhaseSpawn(uint32 guid)
        {
            CreatureData const* d = sObjectMgr->GetCreatureData(guid);
            if (!d)
                return;
            Map* m = sMapMgr->FindBaseMap(d->mapid);
            if (!m)
                return;
            auto range = m->GetCreatureBySpawnIdStore().equal_range(guid);
            for (auto itr = range.first; itr != range.second; ++itr)
                PhaseCreature(itr->second);
        }

        void ApplyWorld()
        {
            for (auto const& [guid, cond] : sStorySpawns)
                PhaseSpawn(guid);
            for (auto const& [enc, cond] : sAbsent)
                if (EncounterDef const* def = GetEncounterDef(enc))
                    for (uint32 spawn : def->spawns)
                        PhaseSpawn(spawn);
        }
    }

    int StoryValue(std::string const& key)
    {
        auto itr = sState.find(key);
        return itr == sState.end() ? 0 : itr->second;
    }

    bool StoryCond(std::string const& raw)
    {
        std::string c = raw;
        bool neg = !c.empty() && c[0] == '!';
        if (neg)
            c.erase(0, 1);
        bool v;
        if (c.rfind("story:", 0) == 0)
            v = Compare(c, "story:") || false;
        else if (c.rfind("rep:", 0) == 0)
            v = Compare(c, "rep:");
        else if (c.rfind("lean", 0) == 0)
        {
            std::string body = c.substr(4);
            int lean = StoryValue("lean");
            v = body.rfind(">=", 0) == 0 ? lean >= std::atoi(body.c_str() + 2) : (body.rfind("<=", 0) == 0 ? lean <= std::atoi(body.c_str() + 2) : lean != 0);
        }
        else if (c.rfind("resolved:", 0) == 0)
            v = StoryValue("@resolved:" + c.substr(9)) > 0;
        else if (c.rfind("found:", 0) == 0)
            v = TreatFlagTaken(c.substr(6));     // (the Journal's, a rumour's, a spawn's: anyone took it. A conversation
                                                 // asks the clues instead - IsStoryCond says no - which counts a bot's own)
        else if (c.rfind("stage:", 0) == 0)
            v = StoryValue("@stage:" + c.substr(6)) > 0;
        else if (c.rfind("reached:", 0) == 0)
            v = StoryValue("@reached:" + c.substr(8)) > 0;
        else if (c.rfind("count:", 0) == 0)
        {
            // "count:a|b|c>=2": how many of the conditions hold (a preparation: two of the three things found or done)
            std::string body = c.substr(6);
            std::size_t ge = body.find(">=");
            int need = ge == std::string::npos ? 1 : std::atoi(body.c_str() + ge + 2);
            int n = 0;
            for (std::string const& part : Split(body.substr(0, ge), '|'))
                n += StoryCond(part) ? 1 : 0;
            v = n >= need;
        }
        else
            return true;                         // (not the story's: a clue or a find - the conversation decides those)
        return v != neg;
    }

    bool StoryConds(std::string const& list)
    {
        for (std::string const& c : Split(list, ','))
            if (!StoryCond(c))
                return false;
        return true;
    }

    bool IsStoryCond(std::string const& c)
    {
        std::string b = !c.empty() && c[0] == '!' ? c.substr(1) : c;
        return b.rfind("story:", 0) == 0 || b.rfind("rep:", 0) == 0 || b.rfind("lean", 0) == 0 || b.rfind("resolved:", 0) == 0 ||
            b.rfind("stage:", 0) == 0 || b.rfind("reached:", 0) == 0 || b.rfind("count:", 0) == 0;
    }

    bool HasItemNeed(Player* p, std::string const& spec)
    {
        std::size_t x = spec.find('x');
        uint32 item = uint32(std::atoi(spec.c_str()));
        uint32 count = x == std::string::npos ? 1 : uint32(std::max(1, std::atoi(spec.c_str() + x + 1)));
        return p && item && p->GetItemCount(item, false) >= count;
    }

    // into the bags - and what doesn't fit, by post (a find, a gift, a reward happens once: it mustn't be lost). AddItem
    // stores what it can and calls that a success, so what arrived is counted; a share each of a thing that doesn't stack
    // is several items
    void GiveOrMail(Player* p, uint32 item, uint32 count)
    {
        ItemTemplate const* t = sObjectMgr->GetItemTemplate(item);
        if (!t || !count)
            return;
        uint32 before = p->GetItemCount(item, true);
        p->AddItem(item, count);
        uint32 got = p->GetItemCount(item, true) - before;
        if (got >= count)
            return;
        uint32 left = count - got;
        uint32 stack = std::max<uint32>(1, t->GetMaxStackSize());
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        while (left)
        {
            MailDraft draft("Kept for you", "Your bags were full, so this was sent on.");
            for (uint32 n = 0; left && n < MAX_MAIL_ITEMS; ++n)
            {
                uint32 here = std::min(left, stack);
                left -= here;
                if (Item* it = Item::CreateItem(item, here))
                {
                    it->SaveToDB(trans);
                    draft.AddItem(it);
                }
            }
            draft.SendMailTo(trans, MailReceiver(p), MailSender(MAIL_NORMAL, 0), MAIL_CHECK_MASK_COPIED);
        }
        CharacterDatabase.CommitTransaction(trans);
        Log(p, Acore::StringFormat("|cffff8040Your bags are full - {} {} sent to your mailbox.|r", t->Name1,
            count - got > 1 ? Acore::StringFormat("x{} were", count - got) : "was"));
    }

    // a delivery from a merchant to every character on the server, online or not (.dnd mailall): `count` of `item`, each
    // its own attachment, as the merchant's own letter - never the GM's
    uint32 MailEveryone(uint32 item, uint32 count, uint32 senderEntry)
    {
        ItemTemplate const* t = sObjectMgr->GetItemTemplate(item);
        CreatureTemplate const* from = sObjectMgr->GetCreatureTemplate(senderEntry);
        if (!t || !from || !count || count > MAX_MAIL_ITEMS)
            return 0;
        std::string subject = Acore::StringFormat("{} x{}", t->Name1, count);
        std::string text = Acore::StringFormat("Your order, delivered: {} {}{}, good stitching and no holes. Pleasure doing "
            "business.\n\n- {}{}", count, t->Name1, count > 1 ? "s" : "", from->Name,
            from->SubName.empty() ? "" : ", " + from->SubName);
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        uint32 sent = 0;
        if (QueryResult r = CharacterDatabase.Query("SELECT guid FROM characters"))
            do
            {
                uint32 low = r->Fetch()[0].Get<uint32>();
                MailDraft draft(subject, text);
                for (uint32 i = 0; i < count; ++i)
                    if (Item* it = Item::CreateItem(item, 1))
                    {
                        it->SaveToDB(trans);
                        draft.AddItem(it);
                    }
                Player* online = ObjectAccessor::FindPlayerByLowGUID(low);
                draft.SendMailTo(trans, online ? MailReceiver(online) : MailReceiver(low), MailSender(MAIL_CREATURE, senderEntry),
                    MAIL_CHECK_MASK_COPIED);
                ++sent;
            } while (r->NextRow());
        CharacterDatabase.CommitTransaction(trans);
        FileLog(Acore::StringFormat("mailall: {} x{} from {} to {} characters", t->Name1, count, from->Name, sent));
        return sent;
    }

    // (the story key behind a flag: "story:" flags are stored by their bare name)
    // a letter (and the reward with it) to every character on the server, from whoever the milestone names
    static void MailMilestone(Milestone const& m)
    {
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        uint32 sent = 0;
        if (QueryResult r = CharacterDatabase.Query("SELECT guid FROM characters"))
            do
            {
                uint32 low = r->Fetch()[0].Get<uint32>();
                MailDraft draft(m.subject, m.letter);
                if (m.money)
                    draft.AddMoney(m.money);
                if (m.item)
                    if (Item* it = Item::CreateItem(m.item, 1))
                    {
                        it->SaveToDB(trans);
                        draft.AddItem(it);
                    }
                Player* online = ObjectAccessor::FindPlayerByLowGUID(low);
                draft.SendMailTo(trans, online ? MailReceiver(online) : MailReceiver(low), MailSender(MAIL_CREATURE, m.sender),
                    MAIL_CHECK_MASK_COPIED);
                ++sent;
            } while (r->NextRow());
        CharacterDatabase.CommitTransaction(trans);
        FileLog(Acore::StringFormat("story: milestone {} - {} letters", m.id, sent));
    }

    // the milestones that have just come true (announce: a live change; false: found true at start-up - mailed quietly)
    static void CheckMilestones(bool announce)
    {
        if (Test::Running())
            return;                              // (a self-test's flags never earn the world a milestone)
        for (Milestone const& m : sMilestones)
        {
            std::string key = "@milestone:" + m.id;
            if (StoryValue(key) || !StoryConds(m.cond))
                continue;
            Store(key, 1);
            MailMilestone(m);
            StoryLog("", "milestone", m.title + ": " + m.headline);
            if (!announce)
                continue;
            for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
                if (p && p->IsInWorld())
                    Send(p, "YM^" + m.title + "^" + m.headline);
        }
    }

    void StoryApply(std::string const& effects, Player* by)
    {
        if (effects.empty())
            return;
        std::set<std::string> before = VisibleEntries();
        std::set<uint32> wasAbsent;
        for (auto const& [enc, cond] : sAbsent)
            if (StoryConds(cond))
                wasAbsent.insert(enc);
        for (std::string const& e : Split(effects, ','))
        {
            if (e.rfind("@stage:", 0) == 0 || e.rfind("@reached:", 0) == 0)
            {
                Store(e, 1);                     // a quest's stage done (CheckStages), a place reached (UpdatePlaces)
                continue;
            }
            if (e.empty() || e[0] == '@')
                continue;                        // ("@find": nothing to set - only see what follows from it)
            if (e.rfind("rep:", 0) == 0)
            {
                std::size_t at = e.find_first_of("+-", 4);
                if (at == std::string::npos)
                    continue;
                std::string fac = e.substr(4, at - 4);
                int delta = std::atoi(e.c_str() + at);
                int now = std::clamp(StoryValue("rep:" + fac) + delta, -10, 10);
                Store("rep:" + fac, now);
                for (Faction const& f : sFactions)
                    if (f.id == fac)
                    {
                        AnnounceToAll(Acore::StringFormat("|cffffd100Your standing with {} {}.|r", f.name, delta > 0 ? "rises" : "falls"));
                        StoryLog(by ? by->GetName() : "", "standing", Acore::StringFormat("Standing with {} {} ({:+d}).", f.name,
                            delta > 0 ? "rose" : "fell", now));
                    }
            }
            else if (e.rfind("lean", 0) == 0 && (e.size() > 4 && (e[4] == '+' || e[4] == '-')))
                Store("lean", std::clamp(StoryValue("lean") + std::atoi(e.c_str() + 4), -10, 10));
            else if (e.rfind("take:", 0) == 0 || e.rfind("give:", 0) == 0)
            {
                // a hand-in ("take:<item>[xN]", from whoever reached it) or something handed over ("give:...")
                std::string spec = e.substr(5);
                std::size_t x = spec.find('x');
                uint32 item = uint32(std::atoi(spec.c_str()));
                uint32 count = x == std::string::npos ? 1 : uint32(std::max(1, std::atoi(spec.c_str() + x + 1)));
                if (!by || !item)
                    continue;
                if (e[0] == 't')
                    by->DestroyItemCount(item, count, true);
                else
                    GiveOrMail(by, item, count);
            }
            else if (e[0] == '!')
                Store("story:" + e.substr(1), 0);
            else if (std::size_t eq = e.find('='); eq != std::string::npos)
                Store("story:" + e.substr(0, eq), std::atoi(e.c_str() + eq + 1));
            else
                Store("story:" + e, 1);
        }
        if (effects[0] != '@')
            FileLog(Acore::StringFormat("story: {} ({})", effects, by ? by->GetName() : std::string("the world")));
        ApplyWorld();
        // an encounter the story just took away: resolved for everyone online (the rest when they next log in)
        for (auto const& [enc, cond] : sAbsent)
            if (!wasAbsent.count(enc) && StoryConds(cond))
                for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
                    if (p && p->IsInWorld())
                        CreditAbsent(p);
        std::set<std::string> after = VisibleEntries();
        std::set<std::string> told;
        for (std::string const& key : after)
            if (!before.count(key))
                for (Thread const& t : sThreads)
                    if (key.rfind(t.id + "#", 0) == 0)
                    {
                        std::size_t idx = std::size_t(std::atoi(key.c_str() + t.id.size() + 1));
                        if (idx < t.entries.size())
                            StoryLog(by ? by->GetName() : "", "journal", t.title + ": " + t.entries[idx].text);
                        if (told.insert(t.title).second)
                            for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
                                if (p && p->IsInWorld())
                                    Send(p, "YN^" + t.title);
                    }
        for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
            if (p && p->IsInWorld())
                PushJournal(p);
        CheckMilestones(true);
        CheckStages(by);
    }

    void StoryOutcome(uint32 encounterId, std::string const& how, Player* by)
    {
        std::string key = "@resolved:" + std::to_string(encounterId);
        if (StoryValue(key))
            return;                              // (the story remembers the first ending only)
        Store(key, 1);
        if (EncounterDef const* def = GetEncounterDef(encounterId))
            StoryLog(by ? by->GetName() : "", "settled", Acore::StringFormat("{} - {}.", def->name,
                how == "fight" ? "settled by force" : (how == "sour" ? "settled, on a sour note" : "settled without bloodshed")));
        auto itr = sOutcomes.find({ encounterId, how });
        if (itr != sOutcomes.end())
            StoryApply(itr->second, by);
        else
        {
            ApplyWorld();
            CheckMilestones(true);               // (a milestone can wait on an encounter being resolved)
            CheckStages(by);                     // (and so can a quest's stage)
        }
    }

    // ------------------------------------------------------------------ the quests' stages
    // Each fires once, the first time its condition holds (it includes "stage:<the one before>": they go in order). A
    // stage's effects may make the next one true at once - so round again until nothing fires. Its XP goes to every
    // character (CreditStages: the ones online now, the rest when they log in - one shared world, like an encounter the
    // story takes away); its items to whoever did it and their group nearby.
    void CheckStages(Player* by)
    {
        if (sCheckingStages || (by && Test::IsBot(by->GetGUID())))
            return;
        for (;;)
        {
            Stage const* next = nullptr;
            for (Stage const& s : sStages)
                if (!StoryValue("@stage:" + s.id) && StoryConds(s.cond))
                {
                    next = &s;
                    break;
                }
            if (!next)
                break;
            Stage const& s = *next;
            FileLog(Acore::StringFormat("story: stage {} ({})", s.id, by ? by->GetName() : std::string("the world")));
            // marked and its effects applied as one change (the Journal sees the new entries; the world follows); the
            // StoryApply would call back in here - this loop goes round instead
            sCheckingStages = true;
            StoryApply("@stage:" + s.id + (s.effects.empty() ? std::string() : "," + s.effects), by);
            sCheckingStages = false;
            {
                if (by && !s.items.empty())
                {
                    std::vector<Player*> doers{ by };
                    if (Group* g = by->GetGroup())
                        for (GroupReference* ref = g->GetFirstMember(); ref; ref = ref->next())
                            if (Player* m = ref->GetSource(); m && m != by && m->IsInWorld() && m->GetMap() == by->GetMap() &&
                                m->GetExactDist(by) < 60.f)
                                doers.push_back(m);
                    for (Player* d : doers)
                        for (auto const& [item, count] : s.items)
                        {
                            GiveOrMail(d, item, count);
                            if (ItemTemplate const* t = sObjectMgr->GetItemTemplate(item))
                                Log(d, Acore::StringFormat("|cffffd100{}: {}{}.|r", s.quest, t->Name1,
                                    count > 1 ? Acore::StringFormat(" x{}", count) : std::string()));
                        }
                }
                for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
                    if (p && p->IsInWorld())
                        CreditStages(p);
            }
        }
    }

    // the XP of every stage that has fired, once to each character (dnd_character_stage)
    void CreditStages(Player* p)
    {
        if (!p || Test::IsBot(p->GetGUID()))
            return;
        auto itr = sStagePaid.find(p->GetGUID());
        if (itr == sStagePaid.end())
        {
            itr = sStagePaid.emplace(p->GetGUID(), std::set<std::string>()).first;
            if (QueryResult r = CharacterDatabase.Query("SELECT stage FROM dnd_character_stage WHERE guid = {}", p->GetGUID().GetCounter()))
                do
                    itr->second.insert(r->Fetch()[0].Get<std::string>());
                while (r->NextRow());
        }
        for (Stage const& s : sStages)
        {
            if (!s.xp || itr->second.count(s.id) || !StoryValue("@stage:" + s.id))
                continue;
            itr->second.insert(s.id);
            std::string id = s.id;
            CharacterDatabase.EscapeString(id);
            CharacterDatabase.Execute("REPLACE INTO dnd_character_stage (guid, stage) VALUES ({}, '{}')", p->GetGUID().GetCounter(), id);
            Log(p, Acore::StringFormat("|cff40ff40{}: +{} XP|r", s.quest, s.xp));
            p->GiveXP(s.xp, nullptr);
        }
    }

    uint32 QuestXp(uint32 zone)
    {
        uint32 n = 0;
        for (Stage const& s : sStages)
            if (s.zone == zone)
                n += s.xp;
        return n;
    }

    void ForgetStagesPaid(ObjectGuid guid) { sStagePaid.erase(guid); sPlaceTimer.erase(guid); }

    // the story's places: walking into one (once its condition holds) is "reached:<id>" - for everyone, once
    void UpdatePlaces(Player* p, uint32 diff)
    {
        if (sPlaces.empty() || !p || !p->IsAlive())
            return;
        bool bot = Test::IsBot(p->GetGUID());    // (a bot reaches only the self-test's own places: "test...")
        uint32& t = sPlaceTimer[p->GetGUID()];
        t += diff;
        if (t < 1000)
            return;
        t = 0;
        for (Place const& pl : sPlaces)
        {
            if ((bot && pl.id.rfind("test", 0) != 0) || pl.map != p->GetMapId() || p->GetExactDist(pl.x, pl.y, pl.z) > pl.radius)
                continue;
            std::string key = "@reached:" + pl.id;
            if (StoryValue(key) || !StoryConds(pl.cond))
                continue;
            if (!pl.text.empty())
            {
                Log(p, "|cffc8b890" + pl.text + "|r");
                StoryLog(p->GetName(), "reached", pl.text);
            }
            StoryApply(key, p);                  // (the world, the Journal and the quests' stages follow)
        }
    }

    void StoryNodeReached(uint32 node, std::string const& effects, Player* by)
    {
        if (effects.empty())
            return;
        std::string key = "@node:" + std::to_string(node);
        if (StoryValue(key))
            return;
        Store(key, 1);
        StoryApply(effects, by);
    }

    uint32 StoryStartNode(uint32 encounterId, uint32 node)
    {
        auto itr = sStarts.find(encounterId);
        if (itr != sStarts.end())
            for (auto const& [cond, alt] : itr->second)
                if (StoryConds(cond))
                    return alt;
        return node;
    }

    bool StoryAbsent(uint32 encounterId)
    {
        auto itr = sAbsent.find(encounterId);
        return itr != sAbsent.end() && StoryConds(itr->second);
    }

    std::string StoryRumor(uint32 zone)
    {
        std::vector<Rumor const*> fit;
        for (Rumor const& r : sRumors)
            if ((r.zone == 0 || r.zone == zone) && StoryConds(r.cond))
                fit.push_back(&r);
        return fit.empty() ? std::string() : fit[urand(0, uint32(fit.size()) - 1)]->text;
    }

    void StoryCreatureAdded(Creature* c) { PhaseCreature(c); }

    // the encounters the story took away, and those anyone has already resolved (one shared world: resolved for one is
    // resolved for all), count as resolved for this character - their XP paid
    void CreditAbsent(Player* p)
    {
        if (!p || Test::IsBot(p->GetGUID()))
            return;
        std::vector<uint32> resolved;
        for (auto const& [key, value] : sState)
            if (value && key.rfind("@resolved:", 0) == 0)
                resolved.push_back(uint32(std::atoi(key.c_str() + 10)));
        for (uint32 enc : resolved)
            if (EncounterDef const* def = GetEncounterDef(enc); def && !HasCleared(p, enc))
            {
                Log(p, Acore::StringFormat("|cffc8b890{} was settled while you were away - it counts for you too.|r", def->name));
                OnEncounterWon(p, *def, true, false);
            }
        for (auto const& [enc, cond] : sAbsent)
            if (StoryConds(cond))
                if (EncounterDef const* def = GetEncounterDef(enc); def && !HasCleared(p, enc))
                {
                    Log(p, Acore::StringFormat("|cffc8b890{} is no longer there to be dealt with - the story moved on without it.|r",
                        def->name));
                    OnEncounterWon(p, *def, true, false);
                }
    }

    void PushJournal(Player* p)
    {
        Send(p, "YO");
        for (Faction const& f : sFactions)
            Send(p, Acore::StringFormat("YF^{}^{}^{}^{}", f.id, f.name, StoryValue("rep:" + f.id), f.about.substr(0, 150)));
        Send(p, Acore::StringFormat("YL^{}^{}^{}", StoryValue("lean"), sLeanNeg, sLeanPos));
        for (Thread const& t : sThreads)
        {
            bool any = false;
            for (Entry const& e : t.entries)
                if (StoryConds(e.cond))
                {
                    if (!any)
                        Send(p, "YT^" + t.id + "^" + t.title);
                    any = true;
                    SendLongTo(p, "YE^" + t.id + "^", e.text);
                }
        }
        Send(p, "YD");
    }

    void StoryLog(std::string const& who, std::string const& kind, std::string const& text)
    {
        LogEntry e{ uint32(time(nullptr)), who.empty() ? std::string("The world") : who, kind, text };
        sChronicle.push_back(e);
        while (sChronicle.size() > LOG_KEEP)
            sChronicle.pop_front();
        std::string w = e.who, k = kind, t = text.substr(0, 480);
        CharacterDatabase.EscapeString(w);
        CharacterDatabase.EscapeString(k);
        CharacterDatabase.EscapeString(t);
        CharacterDatabase.Execute("INSERT INTO dnd_story_log (at, who, kind, text) VALUES ({}, '{}', '{}', '{}')", e.at, w, k, t);
        std::string line = LogLine(e);
        for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
            if (p && p->IsInWorld() && !Test::IsBot(guid))
                Send(p, line);
    }

    void StoryLearnClue(std::string const& scope, std::string const& clue)
    {
        std::string key = "@clue:" + scope + ":" + clue;
        if (!StoryValue(key))
            Store(key, 1);
    }

    std::vector<std::string> StoryClues(std::string const& scope)
    {
        std::vector<std::string> out;
        std::string prefix = "@clue:" + scope + ":";
        for (auto itr = sState.lower_bound(prefix); itr != sState.end() && itr->first.rfind(prefix, 0) == 0; ++itr)
            out.push_back(itr->first.substr(prefix.size()));
        return out;
    }

    void PushChronicle(Player* p)
    {
        Send(p, "YK");
        for (LogEntry const& e : sChronicle)
            Send(p, LogLine(e));
    }

    void LoadStory()
    {
        sFactions.clear();
        sThreads.clear();
        sOutcomes.clear();
        sStarts.clear();
        sAbsent.clear();
        sStorySpawns.clear();
        sRumors.clear();
        sMilestones.clear();
        if (QueryResult r = WorldDatabase.Query("SELECT id, cond, title, headline, sender, subject, letter, money, item "
                                                "FROM dnd_story_milestone ORDER BY sort"))
            do
            {
                Field* f = r->Fetch();
                Milestone m;
                m.id = f[0].Get<std::string>();
                m.cond = f[1].Get<std::string>();
                m.title = f[2].Get<std::string>();
                m.headline = f[3].Get<std::string>();
                m.sender = f[4].Get<uint32>();
                m.subject = f[5].Get<std::string>();
                m.letter = f[6].Get<std::string>();
                m.money = f[7].Get<uint32>();
                m.item = f[8].Get<uint32>();
                sMilestones.push_back(std::move(m));
            } while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT id, name, description FROM dnd_story_faction ORDER BY sort"))
            do
                sFactions.push_back({ r->Fetch()[0].Get<std::string>(), r->Fetch()[1].Get<std::string>(), r->Fetch()[2].Get<std::string>() });
            while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT id, title FROM dnd_story_thread ORDER BY sort"))
            do
                sThreads.push_back({ r->Fetch()[0].Get<std::string>(), r->Fetch()[1].Get<std::string>(), {} });
            while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT thread, cond, text FROM dnd_story_entry ORDER BY thread, idx"))
            do
            {
                std::string tid = r->Fetch()[0].Get<std::string>();
                for (Thread& t : sThreads)
                    if (t.id == tid)
                        t.entries.push_back({ r->Fetch()[1].Get<std::string>(), r->Fetch()[2].Get<std::string>() });
            } while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT encounter_id, how, effects FROM dnd_story_outcome"))
            do
                sOutcomes[{ r->Fetch()[0].Get<uint32>(), r->Fetch()[1].Get<std::string>() }] = r->Fetch()[2].Get<std::string>();
            while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT encounter_id, cond, node FROM dnd_story_start ORDER BY encounter_id, idx"))
            do
                sStarts[r->Fetch()[0].Get<uint32>()].push_back({ r->Fetch()[1].Get<std::string>(), r->Fetch()[2].Get<uint32>() });
            while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT encounter_id, cond FROM dnd_story_absent"))
            do
                sAbsent[r->Fetch()[0].Get<uint32>()] = r->Fetch()[1].Get<std::string>();
            while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT guid, cond FROM dnd_story_world"))
            do
                sStorySpawns[r->Fetch()[0].Get<uint32>()] = r->Fetch()[1].Get<std::string>();
            while (r->NextRow());
        if (QueryResult r = WorldDatabase.Query("SELECT zone, cond, text FROM dnd_story_rumor ORDER BY id"))
            do
                sRumors.push_back({ r->Fetch()[0].Get<uint32>(), r->Fetch()[1].Get<std::string>(), r->Fetch()[2].Get<std::string>() });
            while (r->NextRow());
        sStages.clear();
        if (QueryResult r = WorldDatabase.Query("SELECT id, quest, cond, effects, xp, items, zone FROM dnd_story_stage ORDER BY sort"))
            do
            {
                Field* f = r->Fetch();
                Stage s;
                s.id = f[0].Get<std::string>();
                s.quest = f[1].Get<std::string>();
                s.cond = f[2].Get<std::string>();
                s.effects = f[3].Get<std::string>();
                s.xp = f[4].Get<uint32>();
                s.zone = f[6].Get<uint32>();
                for (std::string const& part : Split(f[5].Get<std::string>(), ','))   // "118:1,2514:2"
                    if (std::size_t colon = part.find(':'); colon != std::string::npos)
                        s.items.emplace_back(uint32(std::atoi(part.c_str())), uint32(std::atoi(part.c_str() + colon + 1)));
                sStages.push_back(std::move(s));
            } while (r->NextRow());
        sPlaces.clear();
        if (QueryResult r = WorldDatabase.Query("SELECT id, cond, text, map, x, y, z, radius FROM dnd_story_place"))
            do
            {
                Field* f = r->Fetch();
                sPlaces.push_back({ f[0].Get<std::string>(), f[1].Get<std::string>(), f[2].Get<std::string>(), f[3].Get<uint32>(),
                    f[4].Get<float>(), f[5].Get<float>(), f[6].Get<float>(), f[7].Get<float>() });
            } while (r->NextRow());
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS dnd_character_stage (guid INT UNSIGNED NOT NULL, "
            "stage VARCHAR(64) NOT NULL, PRIMARY KEY (guid, stage)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        sStagePaid.clear();
        // the story so far (one shared world: the characters database keeps it)
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS dnd_story_state (flag VARCHAR(80) NOT NULL, value INT NOT NULL, "
            "at INT UNSIGNED NOT NULL DEFAULT 0, PRIMARY KEY (flag)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS dnd_story_log (id INT UNSIGNED NOT NULL AUTO_INCREMENT, "
            "at INT UNSIGNED NOT NULL, who VARCHAR(48) NOT NULL, kind VARCHAR(12) NOT NULL, text VARCHAR(500) NOT NULL, "
            "PRIMARY KEY (id)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
        sChronicle.clear();
        if (QueryResult r = CharacterDatabase.Query("SELECT at, who, kind, text FROM (SELECT * FROM dnd_story_log ORDER BY id DESC "
            "LIMIT {}) recent ORDER BY id", LOG_KEEP))
            do
                sChronicle.push_back({ r->Fetch()[0].Get<uint32>(), r->Fetch()[1].Get<std::string>(), r->Fetch()[2].Get<std::string>(),
                    r->Fetch()[3].Get<std::string>() });
            while (r->NextRow());
        sState.clear();
        if (QueryResult r = CharacterDatabase.Query("SELECT flag, value FROM dnd_story_state"))
            do
                sState[r->Fetch()[0].Get<std::string>()] = r->Fetch()[1].Get<int32>();
            while (r->NextRow());
        LOG_INFO("module", "mod-dnd: the story - {} factions, {} threads, {} outcomes, {} story flags set, {} milestones, {} quest "
            "stages, {} places", sFactions.size(), sThreads.size(), sOutcomes.size(), sState.size(), sMilestones.size(),
            sStages.size(), sPlaces.size());
        CheckMilestones(false);                  // (what the party earned before milestones existed, or while it was down)
    }

    // the self-test's: a story flag set or cleared directly (no outcome, no journal), and forgetting what it set
    void StoryTestSet(std::string const& key, int value) { Store(key, value); }
    // a stage or a place of the self-test's own (ids "test..."), and taking them all away again
    void StoryTestStage(std::string const& id, std::string const& cond, std::string const& effects, uint32 xp, uint32 item)
    {
        Stage s;
        s.id = id;
        s.quest = "Test Quest";
        s.cond = cond;
        s.effects = effects;
        s.xp = xp;
        if (item)
            s.items.emplace_back(item, 1);
        sStages.push_back(s);
    }
    void StoryTestPlace(std::string const& id, uint32 map, float x, float y, float z, float radius, std::string const& cond)
    {
        sPlaces.push_back({ id, cond, "", map, x, y, z, radius });
    }
    void StoryTestClearQuests()
    {
        std::erase_if(sStages, [](Stage const& s) { return s.id.rfind("test", 0) == 0; });
        std::erase_if(sPlaces, [](Place const& p) { return p.id.rfind("test", 0) == 0; });
    }
    void StoryTestCheckMilestones() { CheckMilestones(true); }
}
