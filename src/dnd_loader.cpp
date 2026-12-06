/*
 * mod-dnd: hooks into the core (players, movement, damage gate, world tick), the encounter creature AI,
 * the addon channel and the .dnd GM commands.
 */
#include "Dnd.h"

#include "AllCreatureScript.h"
#include "AllSpellScript.h"
#include "Chat.h"
#include "CommandScript.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "CreatureAI.h"
#include "CreatureScript.h"
#include "Map.h"
#include "MapMgr.h"
#include "MovementHandlerScript.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Group.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "ScriptedGossip.h"
#include "ServerScript.h"
#include "Opcodes.h"
#include "WorldPacket.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellMgr.h"
#include "SpellInfo.h"
#include "StringFormat.h"
#include "UnitScript.h"
#include "WorldScript.h"
#include "WorldSessionMgr.h"
#include <unordered_set>

using namespace Acore::ChatCommands;

namespace Dnd
{
    void HandleClientMessage(Player* p, std::string const& msg)
    {
        if (msg == "hello" || msg == "sheet")
        {
            PushSheet(p);
            PushSkills(p);
            // a new character's prologue plays first (DndCinema.cpp), and opens character creation when it ends
            bool held = msg == "hello" && CinemaHello(p);
            if (!GetSheet(p).created && !held && !InCinema(p))
                Send(p, "C^open");           // not built yet: the addon opens character creation
            PushEconomy(p);
            if (Encounter* e = EncounterOf(p->GetGUID()))
                PushOrder(*e);
            else
                Send(p, "Z");
            PushProgress(p);
        }
        else if (msg.rfind("build^", 0) == 0)
            HandleBuild(p, msg.substr(6));
        else if (msg.rfind("pick^", 0) == 0)
            HandlePick(p, msg.substr(5));
        else if (msg.rfind("treatgame^", 0) == 0)
            TreatGameResult(p, msg.substr(10));
        else if (msg.rfind("treattrial^", 0) == 0)
            TreatTrialAction(p, msg.substr(11));
        else if (msg.rfind("tav^", 0) == 0)
            TavernMessage(p, msg.substr(4));
        else if (msg.rfind("jig^", 0) == 0)
            JigMessage(p, msg.substr(4));
        else if (msg.rfind("cine^", 0) == 0)
            CinemaMessage(p, msg.substr(5));
        else if (msg.rfind("aoe^", 0) == 0)
            AoePreview(p, msg.substr(4));
        else if (msg == "inspect")
            Inspect(p);
        else if (msg.rfind("hpreport^", 0) == 0)
        {
            // /bg3 hp: what this client shows, beside the server's own numbers for them and their group (an HP that
            // looks wrong on one screen and not another)
            std::string server = Acore::StringFormat("{} {}/{}", p->GetName(), p->GetHealth(), p->GetMaxHealth());
            if (Group* g = p->GetGroup())
                for (GroupReference* r = g->GetFirstMember(); r; r = r->next())
                    if (Player* m = r->GetSource(); m && m != p)
                        server += Acore::StringFormat("; {} {}/{}", m->GetName(), m->GetHealth(), m->GetMaxHealth());
            LOG_INFO("module", "mod-dnd: HP report from {} - client: {} | server: {}", p->GetName(), msg.substr(9), server);
            Dnd::Log(p, "|cffffd100[D&D HP]|r the server has: " + server);
        }
        else if (msg.rfind("upcast^", 0) == 0)
        {
            std::size_t sep = msg.find('^', 7);  // upcast^<spell id>^<slot level>
            if (sep != std::string::npos)
                ArmUpcast(p, uint32(std::strtoul(msg.c_str() + 7, nullptr, 10)), std::atoi(msg.c_str() + sep + 1));
        }
        else if (msg == "classinfo")
            PushClassInfo(p);
        else if (msg == "pending")
            PushPendingChoices(p);    // (the Classes window: "choose now")
        else if (msg == "throwlist")
            PushThrowables(p);
        else if (msg.rfind("throw^", 0) == 0)
            ThrowFromBag(p, msg.substr(6));
        else if (msg.rfind("review^", 0) == 0)
            ReviewMessage(p, msg.substr(7));
        else if (msg == "journal")
        {
            PushJournal(p);
            PushChronicle(p);
        }
        else if (msg.rfind("say^", 0) == 0)
            DialogueChoose(p, uint32(std::atoi(msg.c_str() + 4)));
        else if (msg.rfind("hover^", 0) == 0)
            DialogueHover(p, uint32(std::atoi(msg.c_str() + 6)));
        else if (msg.rfind("listen^", 0) == 0)
            ListenIn(p, msg.substr(7));
        else if (msg.rfind("tavwatch^", 0) == 0)
            TavernWatch(p, msg.substr(9));
        else if (msg == "bye")
            CloseDialogue(p, true, 8000);      // Escape / the panel closed: walk back up (or right-click) to resume
        else if (msg == "endturn")
        {
            if (IsTurnOf(p))
                EndTurn(p);
            else
                Error(p, "It is not your turn.");
        }
    }
}

using namespace Dnd;

static std::unordered_set<ObjectGuid> sClearHearthCooldown;

class DndWorldScript : public WorldScript
{
public:
    DndWorldScript() : WorldScript("DndWorldScript") { }

    void OnStartup() override { LoadWorldData(); }
    void OnUpdate(uint32 diff) override
    {
        UpdateCombat(diff);
        UpdateWeather(diff);
        Test::Update(diff);
    }
};

// gear changed: the sheet (its Armour Class above all) goes out again on the next update, once the swap is done -
// playtest 2026-12-05: new armour on, the AC shown stayed the old armour's
static std::unordered_set<ObjectGuid> sGearChanged;

class DndPlayerScript : public PlayerScript
{
public:
    DndPlayerScript() : PlayerScript("DndPlayerScript") { }

    void OnPlayerLevelChanged(Player* p, uint8 oldLevel) override
    {
        OnLevelUp(p, oldLevel);              // HP, new spells on the bars, the popup and any choice due
    }

    void OnPlayerFirstLogin(Player* p) override
    {
        SetupNewCharacter(p);                // (its welcome and choices wait for the prologue, queued at login)
    }

    void OnPlayerLogin(Player* p) override
    {
        LoadSheet(p);
        // a new character: the campaign's prologue, if it has one (DndCinema.cpp). Queued here, not at first login -
        // the core runs this hook first, and the choices pushed below must already wait for the scene
        if (p->HasAtLoginFlag(AT_LOGIN_FIRST))
            QueueFirstLoginCinema(p);
        LoadProgress(p);
        SyncXp(p);                           // XP a crash lost since the last save, where the clears were kept
        LoadTreatProgress(p);
        LoadTownProgress(p);
        CreditAbsent(p);                     // encounters the story took away while they were gone
        CreditStages(p);                     // and the quests' stages done meanwhile: their XP
        PushJournal(p);
        PushChronicle(p);
        p->UpdateObjectVisibility();         // treats already claimed: their tells go (DndTreats.cpp)
        EnsureKit(p);
        KeepQuillboarLook(p);                // Razorman Christmas: a quillboar, whatever the race (DndRazorman.cpp)
        PushPendingChoices(p);               // a subclass / ASI still to choose comes back after a relog
        p->UpdateMaxHealth();
        PushSheet(p);
        Send(p, "Z");
    }

    void OnPlayerLogout(Player* p) override
    {
        sGearChanged.erase(p->GetGUID());
        ForgetCinema(p);                         // (the cast and the camera go, the view and the phase come back)
        ForgetJig(p);                            // (the spell jig's borrowed build goes back before anything is saved)
        ForgetReview(p);                         // (out of GM mode before anything is saved)
        AoePreview(p, "");
        ForgetAoePreview(p->GetGUID());
        ForgetDowned(p->GetGUID());
        CloseDialogue(p, false);
        OnPlayerLeft(p);
        SaveSheet(p);
        ForgetSheet(p->GetGUID());
        ForgetProgress(p->GetGUID());
        ForgetDialogue(p->GetGUID());
        ForgetClasses(p->GetGUID());
        ForgetTreats(p->GetGUID());
        ForgetTavern(p->GetGUID());
        ForgetWeather(p->GetGUID());
        ForgetStagesPaid(p->GetGUID());
    }

    void OnPlayerJustDied(Player* p) override
    {
        StopSneaking(p, "");
    }

    void OnPlayerMapChanged(Player* p) override
    {
        StopCinema(p, false);
        StopSneaking(p, "");
        CloseDialogue(p, false);
        OnPlayerLeft(p);
    }

    void OnPlayerAfterUpdateMaxHealth(Player* p, float& value) override { value = float(MaxHp(p)); }

    void OnPlayerCalculateTalentsPoints(Player const* /*p*/, uint32& points) override { points = 0; }

    bool OnPlayerCanUseChat(Player* p, uint32 /*type*/, uint32 lang, std::string& msg, Player* /*receiver*/) override
    {
        if (lang == LANG_ADDON && msg.rfind("DNDC\t", 0) == 0)
        {
            HandleClientMessage(p, msg.substr(5));
            return false;
        }
        return true;
    }

    bool OnPlayerCanEnterMap(Player* /*p*/, MapEntry const* entry, InstanceTemplate const* /*instance*/, MapDifficulty const* /*diff*/,
        bool /*loginCheck*/) override
    {
        // 1-60 world only: Eastern Kingdoms, Kalimdor and classic instances
        return entry->Expansion() == 0;
    }

    void OnPlayerSpellCast(Player* p, Spell* spell, bool /*skipCheck*/) override
    {
        if (spell && spell->GetSpellInfo()->Id == SPELL_HEARTHSTONE)
            sClearHearthCooldown.insert(p->GetGUID());
    }

    void OnPlayerEquip(Player* p, Item* /*it*/, uint8 /*bag*/, uint8 /*slot*/, bool /*update*/) override
    {
        sGearChanged.insert(p->GetGUID());
    }

    void OnPlayerUnequip(Player* p, Item* /*it*/) override
    {
        sGearChanged.insert(p->GetGUID());
    }

    void OnPlayerUpdate(Player* p, uint32 diff) override
    {
        if (!sGearChanged.empty() && sGearChanged.erase(p->GetGUID()) && p->IsInWorld())
            PushSheet(p);
        UpdateCinema(p, diff);
        bool watching = InCinema(p);             // (a scene is playing: the world waits - its phase is the scene's)
        if (!watching)
            UpdateGate(p, diff);
        KeepQuillboarLook(p);
        UpdateWeatherAura(p, diff);
        if (!watching)
            UpdatePlaces(p, diff);
        UpdateFood(p, diff);
        if (!watching)
        {
            UpdateDialogue(p, diff);
            UpdateTreats(p, diff);
            UpdateTavern(p, diff);
        }
        UpdateDowned(p);
        UpdateFallen(p, diff);
        // a released spirit has no corpse to run back to: Brother Marrow, at the graveyard, raises the dead
        if (!p->IsAlive() && p->HasPlayerFlag(PLAYER_FLAGS_GHOST) && !p->IsBeingTeleported() && p->GetCorpse())
        {
            p->SpawnCorpseBones();
            Dnd::Log(p, "|cffc8b890Your spirit drifts to the graveyard, where Brother Marrow waits for the dead. Go to him - or "
                "a friend can pay him to raise you.|r");
        }
        // no white swings, ever, and never WoW "in combat": the D&D engine owns combat, and WoW's combat flag
        // would lock the addon's secure buttons (click-to-target on the turn bar)
        if (p->GetVictim() && !IsDealing())
            p->AttackStop();
        if (p->IsInCombat() && !IsDealing())
            p->CombatStop();
        if (!sClearHearthCooldown.empty() && sClearHearthCooldown.count(p->GetGUID()) && !p->IsNonMeleeSpellCast(false))
        {
            sClearHearthCooldown.erase(p->GetGUID());
            p->RemoveSpellCooldown(SPELL_HEARTHSTONE, true);
            if (SpellInfo const* info = sSpellMgr->GetSpellInfo(SPELL_HEARTHSTONE))
                if (info->GetCategory())
                    p->RemoveCategoryCooldown(info->GetCategory());
        }
    }
};

class DndMovementScript : public MovementHandlerScript
{
public:
    DndMovementScript() : MovementHandlerScript("DndMovementScript") { }

    void OnPlayerMove(Player* p, MovementInfo info, uint32 opcode) override
    {
        PlayerFallMove(p, info, opcode);         // (a landing from high enough hurts: DndSpells.cpp)
        OnPlayerMoved(p, info.pos);
    }
};

class DndUnitScript : public UnitScript
{
public:
    DndUnitScript() : UnitScript("DndUnitScript") { }

    // The damage gate: only the D&D engine hurts things.
    uint32 DealDamage(Unit* /*attacker*/, Unit* /*victim*/, uint32 damage, DamageEffectType /*type*/) override
    {
        return IsDealing() ? damage : 0;
    }

    void OnUnitDeath(Unit* unit, Unit* /*killer*/) override
    {
        if (Player* dead = unit->ToPlayer())
        {
            if (Encounter* e = EncounterOf(dead->GetGUID()))
                Announce(dead, Acore::StringFormat("{} has fallen fighting {} in {}.", dead->GetName(), e->name, ZoneName(dead)));
            else
                Announce(dead, Acore::StringFormat("{} has died in {}.", dead->GetName(), ZoneName(dead)));
        }
        OnUnitDied(unit);
        // testing aid: dying hands back your spell slots
        static bool restore = sConfigMgr->GetOption<bool>("Dnd.RestoreSlotsOnDeath", true);
        if (Player* p = unit->ToPlayer())
            if (restore)
            {
                GetSheet(p).slotsUsed.fill(0);
                SaveSheet(p);
                PushSheet(p);
                Dnd::Log(p, "|cff8080ff(testing) Spell slots restored on death.|r");
            }
    }

    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        if (Player* p = unit->ToPlayer())
            if (aura && GetAction(aura->GetId()))
                PushSheet(p);
    }

    void OnAuraRemove(Unit* unit, AuraApplication* app, AuraRemoveMode /*mode*/) override
    {
        if (Player* p = unit->ToPlayer())
            if (app && GetAction(app->GetBase()->GetId()))
                PushSheet(p);
    }
};

// Mounting up: only between fights (checked again as the cast ends, so a fight that starts meanwhile stops it).
class DndMountScript : public AllSpellScript
{
public:
    DndMountScript() : AllSpellScript("DndMountScript", { ALLSPELLHOOK_ON_SPELL_CHECK_CAST }) { }

    void OnSpellCheckCast(Spell* spell, bool /*strict*/, SpellCastResult& res) override
    {
        Player* p = spell->GetCaster() ? spell->GetCaster()->ToPlayer() : nullptr;
        if (!p || !spell->GetSpellInfo()->HasAura(SPELL_AURA_MOUNTED))
            return;
        std::string why;
        if (!CanMount(p, why))
        {
            Error(p, why);
            res = SPELL_FAILED_DONT_REPORT;
            return;
        }
        StopSneaking(p);
    }
};

// Every encounter creature runs this AI. It never acts on its own: the engine moves it and rolls for it.
struct npc_dnd_combatant : public CreatureAI
{
    explicit npc_dnd_combatant(Creature* c) : CreatureAI(c) { }

    void ApplyStats()
    {
        CreatureStats const& s = StatsOrDefault(me);
        me->SetCreateHealth(s.hp);
        me->SetMaxHealth(s.hp);
        me->SetHealth(s.hp);
        me->SetRegeneratingHealth(false);
        me->SetReactState(REACT_PASSIVE);
        // town guards and other NPCs leave it alone: a guard used to wade into a fight with white swings the engine
        // throws away (the D&D rolls never go through WoW's NPC combat, so nothing is lost)
        me->SetImmuneToNPC(true);
        if (!InCombat(me))
            me->RestoreFaction();            // talkers that were turned hostile come back friendly
    }

    // encounter spawns are placed by hand; stand them on the ground so a guessed height never leaves one floating
    // or buried (and their walk home after a wipe ends on the ground too)
    void SnapToGround()
    {
        if (snapped || me->IsInCombat() || InCombat(me) || !me->FindMap())
            return;
        float x, y, z, o;
        me->GetRespawnPosition(x, y, z, &o);
        float ground = me->GetMapHeight(x, y, z + 4.f, true, 12.f);
        if (ground <= INVALID_HEIGHT || std::fabs(ground - z) > 8.f)
            return;                          // terrain not loaded yet: try again later
        snapped = true;
        if (std::fabs(ground - z) < 0.05f)
            return;
        me->SetHomePosition(x, y, ground, o);
        if (me->GetExactDist2d(x, y) < 1.f)
        {
            if (me->IsInWorld())
                me->NearTeleportTo(x, y, ground, o);
            else
                me->Relocate(x, y, ground, o);
        }
    }

    bool snapped = false;

    void InitializeAI() override { ApplyStats(); SnapToGround(); TalkerAtRest(me); }
    void Reset() override { ApplyStats(); snapped = false; SnapToGround(); TalkerAtRest(me); }
    void JustRespawned() override { ClearLeaving(me->GetGUID()); ApplyStats(); snapped = false; SnapToGround(); TalkerAtRest(me); }

    void MoveInLineOfSight(Unit* who) override
    {
        SnapToGround();
        if (InCombat(me) || !who || !who->IsPlayer() || !who->IsAlive() || !me->IsAlive())
            return;
        Player* p = who->ToPlayer();
        if (p->IsGameMaster())
            return;
        EncounterDef const* def = GetEncounterDefBySpawn(me->GetSpawnId());
        if (def && def->dialogueNode && HasGrudge(p, def->id))
        {
            // fought them before: no more talking
            if (!HasCleared(p, def->id) && p->IsAlive() && !InCombat(p) && me->GetExactDist(p) <= def->aggroRange
                && me->IsWithinLOSInMap(p))
            {
                if (InGrace(p))
                    return;
                Dnd::Log(p, Acore::StringFormat("|cffff8060{} remembers you - no more talking.|r", me->GetName()));
                for (uint32 spawn : def->spawns)
                {
                    auto range = me->GetMap()->GetCreatureBySpawnIdStore().equal_range(spawn);
                    for (auto itr = range.first; itr != range.second; ++itr)
                        if (itr->second->IsAlive())
                            itr->second->SetFaction(14);
                }
                StartEncounter(me, p);
            }
            return;
        }
        if (def && def->dialogueNode)
        {
            // talkers open a conversation instead of rolling initiative - unless a sneaking rogue slips past them
            if (!InDialogue(p) && !HasCleared(p, def->id) && !DialogueDeclined(p, def->id) && p->IsAlive() && !InCombat(p)
                && me->GetExactDist(p) <= def->aggroRange && me->IsWithinLOSInMap(p))
            {
                if (IsSneaking(p))
                {
                    if (!NoticesSneaker(me, p))
                        return;
                    StopSneaking(p, "You've been spotted.");
                }
                StartDialogue(p, me);
            }
            return;
        }
        if (!me->IsHostileTo(p))
            return;
        float range = def ? def->aggroRange : 10.f;
        if (me->GetExactDist(p) <= range && me->IsWithinLOSInMap(p))
        {
            // a sneaking rogue: each creature gets one Perception roll when they come close
            if (IsSneaking(p))
            {
                if (SneakStruck(p))
                    StopSneaking(p, "Your strike gave you away.");
                else if (!NoticesSneaker(me, p))
                    return;
            }
            StartEncounter(me, p);
        }
    }

    void AttackStart(Unit* /*who*/) override { }
    void UpdateAI(uint32 /*diff*/) override { }
    void EnterEvadeMode(EvadeReason /*why*/) override { }
    void JustEngagedWith(Unit* who) override
    {
        // only a real pull; WoW's "call for help" must not drag a neighbouring encounter in
        if (who && who->IsPlayer() && !InCombat(me) && me->GetExactDist(who) <= 20.f)
            StartEncounter(me, who);
    }

    void SpellHit(Unit* caster, SpellInfo const* /*spell*/) override
    {
        // (a blast that catches a second group mid-fight pulls that group into the same fight)
        if (caster && caster->IsPlayer() && !InCombat(me) && me->IsAlive())
        {
            if (InCombat(caster))
                PullGroupIntoFight(me, caster->ToPlayer());
            else
                StartEncounter(me, caster);
        }
    }

    void MovementInform(uint32 type, uint32 /*id*/) override
    {
        if (type == POINT_MOTION_TYPE)
            OnCreatureMoveDone(me);
    }
};

CreatureAI* Dnd::MakeCombatantAI(Creature* c) { return new npc_dnd_combatant(c); }

// The AI plus a right-click: talkers open their conversation instead of a gossip window.
class npc_dnd_combatant_script : public CreatureScript
{
public:
    npc_dnd_combatant_script() : CreatureScript("npc_dnd_combatant") { }

    CreatureAI* GetAI(Creature* creature) const override { return new npc_dnd_combatant(creature); }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        CloseGossipMenuFor(player);
        if (!InDialogue(player))
            StartDialogue(player, creature, true);
        return true;
    }
};

class dnd_commandscript : public CommandScript
{
public:
    dnd_commandscript() : CommandScript("dnd_commandscript") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable dndTable =
        {
            { "reload",  HandleReload,  rbac::RBAC_PERM_COMMAND_RELOAD, Console::Yes },
            { "rest",    HandleRest,    rbac::RBAC_PERM_COMMAND_DEBUG,  Console::No },
            { "mailall", HandleMailAll, rbac::RBAC_PERM_COMMAND_RELOAD, Console::Yes },
            { "sheet",   HandleSheet,   rbac::RBAC_PERM_COMMAND_DEBUG,  Console::No },
            { "fight",   HandleFight,   rbac::RBAC_PERM_COMMAND_DEBUG,  Console::No },
            { "endturn", HandleEndTurn, rbac::RBAC_PERM_COMMAND_DEBUG,  Console::No },
            { "setup",   HandleSetup,   rbac::RBAC_PERM_COMMAND_DEBUG,  Console::No },
            { "resetfights", HandleResetFights, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "restart", HandleRestart, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "progress", HandleProgress, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "spawncheck", HandleSpawnCheck, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "scenerycheck", HandleSceneryCheck, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "gateprobe", HandleGateProbe, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "gatefit", HandleGateFit, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "level", HandleLevel, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "tour", HandleTour, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "review", HandleReview, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "selftest", HandleSelfTest, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "weather", HandleWeather, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "whereis", HandleWhereIs, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "fightdump", HandleFightDump, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "treatsback", HandleTreatsBack, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "jig", HandleJig, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
            { "party", HandleParty, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "difficulty", HandleDifficulty, rbac::RBAC_PERM_COMMAND_DEBUG, Console::Yes },
            { "cinema", HandleCinema, rbac::RBAC_PERM_COMMAND_DEBUG, Console::No },
        };
        static ChatCommandTable root = { { "dnd", dndTable } };
        return root;
    }

    // .dnd party [1-4]: the party every fight is tuned for - shown, or set (saved; fights that start from now on use it,
    // and a running fight is worked out again when someone joins it). tools/hostctl.py and the control panel use it.
    static bool HandleParty(ChatHandler* handler, Optional<uint32> players)
    {
        if (players)
        {
            if (*players < 1 || *players > 4)
            {
                handler->SendSysMessage("mod-dnd: a party of 1 to 4.");
                return false;
            }
            SetPartySetting(int(*players));
            std::string line = Acore::StringFormat("|cffffd100Fights are now tuned for a party of {}.|r", *players);
            sWorldSessionMgr->DoForAllOnlinePlayers([&](Player* p) { Dnd::Log(p, line); });
        }
        handler->PSendSysMessage("mod-dnd: fights are tuned for a party of {}.", TunedPartySize());
        return true;
    }

    // .dnd difficulty [hp%] [dc%]: creatures' hit points and encounters' talk-check DCs, in percent of what's written -
    // shown, or set (saved; a fight starting from now on, and the next check, use it). The control panel uses it.
    static bool HandleDifficulty(ChatHandler* handler, Optional<uint32> hpPct, Optional<uint32> dcPct)
    {
        if (hpPct)
        {
            SetDifficulty(int(*hpPct), dcPct ? int(*dcPct) : DifficultyDcPct());
            std::string line = Acore::StringFormat("|cffffd100Difficulty: creatures' hit points {}%, talk checks {}%.|r",
                DifficultyHpPct(), DifficultyDcPct());
            sWorldSessionMgr->DoForAllOnlinePlayers([&](Player* p) { Dnd::Log(p, line); });
        }
        handler->PSendSysMessage("mod-dnd: difficulty - creatures' hit points {}%, talk checks {}% (100: as written).",
            DifficultyHpPct(), DifficultyDcPct());
        return true;
    }

    // .dnd mailall <item> <count> <merchant entry>: a delivery to every character, from that merchant
    static bool HandleMailAll(ChatHandler* handler, uint32 item, uint32 count, uint32 sender)
    {
        uint32 sent = MailEveryone(item, count, sender);
        handler->PSendSysMessage(sent ? "mod-dnd: mailed {} character(s)." : "mod-dnd: nothing sent (item, count 1-12, merchant?).",
            sent);
        return true;
    }

    static bool HandleReload(ChatHandler* handler)
    {
        LoadWorldData();
        ReloadCinemas();
        handler->SendSysMessage("mod-dnd: stat blocks and encounters reloaded.");
        return true;
    }

    static bool HandleRest(ChatHandler* handler)
    {
        if (Player* p = handler->GetPlayer())
            LongRest(p);
        return true;
    }

    // the spell jig: every spell, class action and consumable, by hand, on the Shimmering Flats (DndJig.cpp)
    static bool HandleJig(ChatHandler* handler)
    {
        if (Player* p = handler->GetPlayer())
            OpenJig(p);
        return true;
    }

    static bool HandleSetup(ChatHandler* handler)
    {
        if (Player* p = handler->GetPlayer())
            SetupNewCharacter(p);
        return true;
    }

    static bool HandleSheet(ChatHandler* handler)
    {
        Player* p = handler->GetPlayer();
        if (!p)
            return false;
        Sheet& s = GetSheet(p);
        handler->PSendSysMessage("Lvl {} STR {} DEX {} CON {} INT {} WIS {} CHA {} | AC {} HP {}/{} (+{} temp) | DC {} atk +{} | slots L1 {}/{}",
            Level(p), s.abil[STR], s.abil[DEX], s.abil[CON], s.abil[Dnd::INT], s.abil[WIS], s.abil[CHA], ArmorClass(p), p->GetHealth(),
            p->GetMaxHealth(), s.tempHp, SpellSaveDC(p), SpellAttackBonus(p), SlotsLeft(p, 1), SlotsMax(p, 1));
        PushSheet(p);
        return true;
    }

    static bool HandleFight(ChatHandler* handler)
    {
        Creature* c = handler->getSelectedCreature();
        if (!c)
        {
            handler->SendSysMessage("Select a creature.");
            return true;
        }
        StartEncounter(c, handler->GetPlayer());
        return true;
    }

    // testing: every encounter on this map comes back to life (won fights included)
    static bool HandleResetFights(ChatHandler* handler)
    {
        Player* p = handler->GetPlayer();
        if (!p)
            return false;
        // by spawn id, not by the creatures present: a fallen creature whose corpse is gone isn't on the map at all
        uint32 n = 0;
        for (EncounterDef const* def : AllEncounters())
            for (uint32 spawnId : def->spawns)
                if (RespawnSpawn(p->GetMap(), spawnId))
                    ++n;
        CharacterDatabase.Execute("DELETE FROM creature_respawn WHERE guid BETWEEN 9000000 AND 9000999");
        handler->PSendSysMessage("mod-dnd: {} encounter creatures respawned or sent home.", n);
        return true;
    }

    // every treat back in the world for everyone (they're gone for all once anyone takes one)
    static bool HandleTreatsBack(ChatHandler* handler)
    {
        handler->PSendSysMessage("mod-dnd: {} taken treats returned to the world (characters who took them keep what they got).",
            ReturnAllTreats());
        return true;
    }

    // testing: back to a fresh level 1 character with every encounter alive and uncleared
    static bool HandleRestart(ChatHandler* handler)
    {
        Player* p = handler->GetPlayer();
        if (!p || InCombat(p))
            return false;
        ResetProgress(p);
        ResetTreats(p);
        ResetTownsfolk(p);
        ResetTavern(p);
        ClearLevelChoices(p);
        ClearGrudges(p);
        if (p->GetLevel() != 1)
            p->GiveLevel(1);
        p->SetUInt32Value(PLAYER_XP, 0);
        p->SetUInt32Value(PLAYER_NEXT_LEVEL_XP, sObjectMgr->GetXPForLevel(1));
        LongRest(p);
        HandleResetFights(handler);
        PushProgress(p);
        handler->SendSysMessage("mod-dnd: progress reset - level 1, no encounters cleared.");
        return true;
    }

    static bool HandleProgress(ChatHandler* handler)
    {
        Player* p = handler->GetPlayer();
        if (!p)
            return false;
        for (EncounterDef const* e : AllEncounters())
        {
            ZoneDef const* z = GetZone(e->zoneId);
            handler->PSendSysMessage("[{}] {} - {} ({} XP){}", e->id, z ? z->name : "no zone", e->name, e->xp,
                HasCleared(p, e->id) ? " - cleared" : "");
        }
        PushProgress(p);
        return true;
    }

    // every encounter spawn against the collision data; "fix" moves the bad ones (see DndPlacement.cpp)
    // testing: jump to a D&D level (the level-up popup, new spells and choices fire as they would in play)
    static bool HandleLevel(ChatHandler* handler, uint8 level)
    {
        Player* p = handler->GetPlayer();
        if (!p || InCombat(p))
            return false;
        level = std::clamp<uint8>(level, 1, uint8(MaxLevel()));
        p->GiveLevel(level);
        p->SetUInt32Value(PLAYER_XP, 0);
        p->SetUInt32Value(PLAYER_NEXT_LEVEL_XP, sObjectMgr->GetXPForLevel(level));
        handler->PSendSysMessage("mod-dnd: level {}.", level);
        return true;
    }

    static bool HandleGateProbe(ChatHandler* handler, float x1, float y1, float z1, float x2, float y2, float z2)
    {
        ProbeGate(handler, 0, x1, y1, z1, x2, y2, z2);
        return true;
    }

    // along a straight stretch of tunnel: wall-to-wall width and roof height every metre, and the best fit for a gate
    static bool HandleGateFit(ChatHandler* handler, float x1, float y1, float z1, float x2, float y2, float z2)
    {
        FitGate(handler, 0, x1, y1, z1, x2, y2, z2);
        return true;
    }

    // .dnd scenerycheck [first last]: Razorman's snow scenery spawns (tools/rm_scenery.py) against the collision data
    static bool HandleSceneryCheck(ChatHandler* handler, Optional<uint32> first, Optional<uint32> last)
    {
        CheckScenery(handler, first.value_or(9006001), last.value_or(9006999));
        return true;
    }

    // a scene (DndCinema.cpp): .dnd cinema [id] plays it for you (the first one with no id); stop, reload (its tables),
    // list; a second number plays it that many times faster (the timing, not the moves)
    static bool HandleCinema(ChatHandler* handler, Optional<std::string> what, Optional<float> speed)
    {
        Player* p = handler->GetPlayer();
        if (!p)
            return false;
        std::string w = what.value_or("");
        if (w == "stop")
        {
            StopCinema(p, false);
            return true;
        }
        if (w == "reload")
        {
            ReloadCinemas();
            handler->SendSysMessage("Cinematics reloaded.");
            return true;
        }
        std::vector<uint32> ids = CinemaIds();
        if (w == "list" || ids.empty())
        {
            for (uint32 id : ids)
                handler->PSendSysMessage("cinema {}: {} s", id, CinemaLength(id) / 1000);
            if (ids.empty())
                handler->SendSysMessage("This realm has no cinematics.");
            return true;
        }
        uint32 id = w.empty() ? ids.front() : uint32(std::strtoul(w.c_str(), nullptr, 10));
        std::string why = CinemaCheck(p, id);
        if (!why.empty())
        {
            handler->PSendSysMessage("Can't play cinema {}: {}.", id, why);
            return true;
        }
        StartCinema(p, id, speed.value_or(1.f));
        return true;
    }

    static bool HandleSpawnCheck(ChatHandler* handler, Optional<std::string> arg, Optional<uint32> reach)
    {
        CheckSpawns(handler, arg && *arg == "fix", float(std::clamp<uint32>(reach.value_or(12), 1, 60)));
        return true;
    }

    // the placement review: .dnd review [first|next|prev|good|note <text>|stop] (the addon's panel does the same)
    static bool HandleReview(ChatHandler* handler, Tail args)
    {
        Player* p = handler->GetPlayer();
        if (!p)
            return false;
        std::string a(args);
        if (a.empty())
            a = "start";
        else if (a == "first")
            a = "start^first";
        else if (a.rfind("note ", 0) == 0)
            a = "note^" + a.substr(5);
        Send(p, "RV^open");
        ReviewMessage(p, a);
        return true;
    }

    // teleport to the next encounter (or encounter N) to look at how it's placed
    static bool HandleTour(ChatHandler* handler, Optional<uint32> which)
    {
        Player* p = handler->GetPlayer();
        if (!p)
            return false;
        static std::unordered_map<ObjectGuid, uint32> next;
        std::vector<EncounterDef const*> all = AllEncounters();
        if (all.empty())
            return true;
        uint32 i = which ? *which : next[p->GetGUID()];
        EncounterDef const* def = nullptr;
        for (EncounterDef const* e : all)
            if (which ? e->id == i : true)
            {
                def = e;
                if (which)
                    break;
            }
        if (!which)
            def = all[i % all.size()];
        if (!def || def->spawns.empty())
            return true;
        next[p->GetGUID()] = (which ? 0 : i) + 1;
        CreatureData const* d = sObjectMgr->GetCreatureData(def->spawns.front());
        if (!d)
            return true;
        float x = d->posX + 6.f, y = d->posY, z = d->posZ + 1.f;
        p->TeleportTo(d->mapid, x, y, z, std::atan2(d->posY - y, d->posX - x));
        handler->PSendSysMessage("Encounter {}: {} ({} spawns). .dnd tour for the next one.", def->id, def->name, def->spawns.size());
        return true;
    }

    // the automatic test jig (DndTest.cpp): bots in the Shimmering Flats try every action; results in logs/dnd_selftest.log
    static bool HandleSelfTest(ChatHandler* handler, Optional<std::string> filter)
    {
        Test::Start(handler, filter ? *filter : "");
        return true;
    }

    // .dnd weather [clear|fog|flurries|snowfall|blizzard|drizzle|downpour|thunderstorm|gale]: what's falling here, or
    // set it for this zone (30 minutes, then the climate takes over again)
    static bool HandleWeather(ChatHandler* handler, Optional<std::string> what)
    {
        Player* p = handler->GetPlayer();
        if (!p)
            return false;
        if (!what)
        {
            handler->PSendSysMessage("Weather here: {}{}", WeatherName(WeatherAt(p)), p->IsOutdoors() ? "" : " (you're indoors)");
            return true;
        }
        for (uint8 k = 0; k < WEATHER_COUNT; ++k)
            if (StringEqualI(*what, WeatherName(WeatherKind(k))))
            {
                SetWeather(p->GetMapId(), p->GetZoneId(), WeatherKind(k), true);
                handler->PSendSysMessage("Weather in this zone: {}.", WeatherName(WeatherKind(k)));
                return true;
            }
        handler->SendSysMessage("clear, fog, flurries, snowfall, blizzard, drizzle, downpour, thunderstorm or gale");
        return true;
    }

    // .dnd whereis <spawn guid> [...]: the area each creature spawn stands in and whether it's indoors (for writing
    // townsfolk / guard lines that fit where they are; tools/check_places.py)
    static bool HandleWhereIs(ChatHandler* handler, std::vector<uint32> guids)
    {
        for (uint32 guid : guids)
        {
            CreatureData const* d = sObjectMgr->GetCreatureData(guid);
            Map* map = d ? sMapMgr->CreateBaseMap(d->mapid) : nullptr;
            if (!d || !map)
            {
                handler->PSendSysMessage("{} ?", guid);
                continue;
            }
            map->LoadGrid(d->posX, d->posY);
            Creature* c = nullptr;
            auto range = map->GetCreatureBySpawnIdStore().equal_range(guid);
            if (range.first != range.second)
                c = range.first->second;
            uint32 areaId = map->GetAreaId(PHASEMASK_NORMAL, d->posX, d->posY, d->posZ);
            AreaTableEntry const* area = sAreaTableStore.LookupEntry(areaId);
            handler->PSendSysMessage("{} {} | {} | {}", guid, c ? c->GetName() : "-", area ? area->area_name[0] : "?",
                c ? (c->IsOutdoors() ? "outdoors" : "indoors") : "not loaded");
        }
        return true;
    }

    static bool HandleFightDump(ChatHandler* handler)
    {
        std::string all = FightDump();
        std::size_t at = 0;
        while (at < all.size())
        {
            std::size_t nl = all.find('\n', at);
            if (nl == std::string::npos)
                nl = all.size();
            handler->SendSysMessage(all.substr(at, nl - at));
            at = nl + 1;
        }
        return true;
    }

    static bool HandleEndTurn(ChatHandler* handler)
    {
        if (Player* p = handler->GetPlayer())
            EndTurn(p);
        return true;
    }
};

// Friendly villagers: a right-click opens their D&D talk instead of WoW's gossip window
class DndTownsfolkScript : public AllCreatureScript
{
public:
    DndTownsfolkScript() : AllCreatureScript("DndTownsfolkScript") { }

    void OnCreatureAddWorld(Creature* c) override
    {
        StoryCreatureAdded(c);                   // (shown or hidden as the story stands)
        if (IsTownsfolk(c))
            c->SetNpcFlag(UNIT_NPC_FLAG_GOSSIP);   // the speech-bubble cursor: they can be talked to
    }

    bool CanCreatureGossipHello(Player* p, Creature* c) override { return StartTownTalk(p, c); }
};

// No WoW auto-attack: a right-click on an enemy would start white swings whose damage the engine throws away
// (the client still shows the number). Attacks are the D&D Attack action only.
class DndPacketScript : public ServerScript
{
public:
    DndPacketScript() : ServerScript("DndPacketScript") { }

    bool CanPacketReceive(WorldSession* /*session*/, WorldPacket const& packet) override
    {
        return packet.GetOpcode() != CMSG_ATTACKSWING;
    }
};

// ------------------------------------------------------------------ Brother Marrow
uint32 Dnd::RaiseCost(Player* dead) { return dead ? 200u * std::max<uint32>(1, dead->GetLevel()) : 0; }

bool Dnd::MarrowRaise(Creature* marrow, Player* dead, Player* payer)
{
    if (!marrow || !dead || dead->IsAlive())
        return false;
    uint32 cost = payer ? RaiseCost(dead) : 0;
    if (payer && !payer->HasEnoughMoney(cost))
    {
        Dnd::Log(payer, Acore::StringFormat("|cffc8b890Brother Marrow: \"Bones don't raise themselves, friend. {} silver - and "
            "you're short.\"|r", cost / 100));
        return false;
    }
    if (payer)
        payer->ModifyMoney(-int32(cost));
    if (EncounterOf(dead->GetGUID()))
        OnPlayerLeft(dead);                  // (fell in a fight that's still going: out of it now)
    static char const* const freeLines[] = {
        "Up you get. No charge - the dead have troubles enough.",
        "Back again? Never mind. Bones knit, and so will you.",
        "There we are. Mind the step - you're a bit wobbly for the first while.",
    };
    static char const* const paidLines[] = {
        "Your friend paid. Lucky you - most people's friends just take their boots.",
        "Coin received, soul returned. Try to keep it in you this time.",
    };
    std::string line = payer ? paidLines[urand(0, 1)] : freeLines[urand(0, 2)];
    Position at = marrow->GetFirstCollisionPosition(2.f, 0.f);
    dead->RemoveAurasDueToSpell(SPELL_FALLEN);
    dead->ResurrectPlayer(1.0f);
    dead->SpawnCorpseBones();
    GrantGrace(dead, 10000);
    if (dead->GetMap() == marrow->GetMap())
        dead->NearTeleportTo(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), marrow->GetAngle(&at) + float(M_PI));
    else
        dead->TeleportTo(marrow->GetMapId(), at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), marrow->GetOrientation());
    marrow->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
    Dnd::Log(dead, Acore::StringFormat("|cffc8b890Brother Marrow: \"{}\"|r", line));
    if (payer)
    {
        Dnd::Log(payer, Acore::StringFormat("|cffc8b890You pay Brother Marrow {} silver, and {} is raised beside him.|r", cost / 100,
            dead->GetName()));
        Announce(dead, Acore::StringFormat("{} paid Brother Marrow to raise {}.", payer->GetName(), dead->GetName()));
    }
    else
        Announce(dead, Acore::StringFormat("{} was raised by Brother Marrow in {}.", dead->GetName(), ZoneName(dead)));
    PushSheet(dead);
    return true;
}

// the dead who come to him (ghosts are released at his graveyard) are raised for nothing
struct npc_dnd_marrow_ai : public CreatureAI
{
    explicit npc_dnd_marrow_ai(Creature* c) : CreatureAI(c) { }
    uint32 timer = 0;

    void UpdateAI(uint32 diff) override
    {
        timer += diff;
        if (timer < 1000)
            return;
        timer = 0;
        std::vector<Player*> ghosts;
        me->GetMap()->DoForAllPlayers([&](Player* p)
        {
            if (!p->IsAlive() && p->HasPlayerFlag(PLAYER_FLAGS_GHOST) && !p->IsBeingTeleported() && p->GetExactDist(me) <= 15.f)
                ghosts.push_back(p);
        });
        for (Player* p : ghosts)
            MarrowRaise(me, p, nullptr);
    }
    void AttackStart(Unit* /*who*/) override { }
    void MoveInLineOfSight(Unit* /*who*/) override { }
};

class npc_dnd_marrow : public CreatureScript
{
public:
    npc_dnd_marrow() : CreatureScript("npc_dnd_marrow") { }

    CreatureAI* GetAI(Creature* c) const override { return new npc_dnd_marrow_ai(c); }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        ClearGossipMenuFor(player);
        if (!player->IsAlive())
        {
            CloseGossipMenuFor(player);
            MarrowRaise(creature, player, nullptr);
            return true;
        }
        int n = 0;
        for (auto const& [guid, other] : ObjectAccessor::GetPlayers())
            if (other && other != player && !other->IsAlive() && other->IsInWorld() && !Test::IsBot(guid) && n < 20)
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, Acore::StringFormat("Raise {} ({} silver)", other->GetName(),
                    RaiseCost(other) / 100), GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + other->GetGUID().GetCounter());
                ++n;
            }
        // a respec (BG3's Withers): every choice the levels made, set down to make again - the client asks first, with the price
        uint32 fee = RespecCost(player);
        AddGossipItemFor(player, GOSSIP_ICON_TRAINER, Acore::StringFormat("Unmake me - I want to choose again. ({} gold {} silver)",
            fee / 10000, fee / 100 % 100), GOSSIP_SENDER_MAIN + 1, GOSSIP_ACTION_INFO_DEF,
            "Brother Marrow will undo every choice your levels made - abilities, classes, subclasses, feats - for you to make "
            "again. What the world taught you stays.", fee, false);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, creature->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 sender, uint32 action) override
    {
        CloseGossipMenuFor(player);
        if (sender == GOSSIP_SENDER_MAIN + 1)
        {
            std::string why;
            creature->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
            if (!Respec(player, why))
                Dnd::Log(player, "|cffc8b890Brother Marrow: \"Not now. " + why + "\"|r");
            else
                Dnd::Log(player, "|cffc8b890Brother Marrow: \"Bones remember, but they can be persuaded. There - who are you "
                    "this time?\"|r");
            return true;
        }
        Player* dead = ObjectAccessor::FindPlayerByLowGUID(action - GOSSIP_ACTION_INFO_DEF);
        if (!dead || dead->IsAlive())
        {
            Dnd::Log(player, "|cffc8b890Brother Marrow: \"That one's already up and about. Good for them.\"|r");
            return true;
        }
        MarrowRaise(creature, dead, player);
        return true;
    }
};

void AddSC_dnd_spells();
void AddSC_dnd_treats();
void AddSC_dnd_endgame();

void Addmod_dndScripts()
{
    new DndWorldScript();
    new DndPlayerScript();
    new DndMovementScript();
    new DndUnitScript();
    new DndMountScript();
    new npc_dnd_combatant_script();
    new DndTownsfolkScript();
    new DndPacketScript();
    new dnd_commandscript();
    new npc_dnd_marrow();
    AddSC_dnd_spells();
    AddSC_dnd_treats();
    AddSC_dnd_endgame();
}
