/*
 * mod-dnd actions and spells: the BG3 common actions (Attack, Dash, Disengage, Jump, Shove, End Turn, Short Rest),
 * the level 1 wizard kit, creature attacks and rests.
 *
 * Every custom spell is a DBC clone of a stock spell (for its icon, animation and missile) whose effects were
 * replaced by SPELL_EFFECT_DUMMY / SPELL_AURA_DUMMY (tools/make_patch.py). spell_dnd_generic routes the cast
 * through this file: CheckCast enforces turns, the action economy and spell slots; AfterCast pays; each dummy
 * hit resolves the dice.
 */
#include "Dnd.h"
#include <functional>

#include "Creature.h"
#include "GameObject.h"
#include "GameObjectScript.h"
#include "Map.h"
#include "GameTime.h"
#include "Bag.h"
#include "Item.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "LootMgr.h"
#include "Containers.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "StringFormat.h"
#include "Random.h"
#include "Config.h"
#include "DBCStores.h"
#include <fstream>
#include <set>
#include <cmath>
#include <deque>

namespace Dnd
{
    static ActionInfo const sActions[] =
    {
        //  spell                  cost          slot  combatOnly  outOfCombatOnly
        { SPELL_END_TURN,         COST_NONE,    -1,   true,       false },
        { SPELL_ATTACK,           COST_ACTION,  -1,   false,      false },
        { SPELL_DASH,             COST_ACTION,  -1,   true,       false },
        { SPELL_DISENGAGE,        COST_ACTION,  -1,   true,       false },      // (a Bonus Action is Cunning Action's)
        { SPELL_JUMP,             COST_BONUS,   -1,   false,      false },
        { SPELL_SHOVE,            COST_BONUS,   -1,   false,      false },
        { SPELL_HELP,             COST_ACTION,  -1,   false,      false },
        { SPELL_VICIOUS_MOCKERY,  COST_ACTION,   0,   false,      false },
        { SPELL_BARDIC_INSPIRATION, COST_BONUS, -1,   false,      false },
        { SPELL_HEALING_WORD,     COST_BONUS,    1,   false,      false },
        { SPELL_CURE_WOUNDS,      COST_ACTION,   1,   false,      false },
        { SPELL_THUNDERWAVE,      COST_ACTION,   1,   false,      false },
        { SPELL_HYPNOTIC_PATTERN, COST_ACTION,   3,   false,      false },
        { SPELL_PRODUCE_FLAME,    COST_ACTION,   0,   false,      false },
        { SPELL_SHILLELAGH,       COST_BONUS,    0,   true,       false },
        { SPELL_ENTANGLE,         COST_ACTION,   1,   false,      false },
        { SPELL_MOONBEAM,         COST_ACTION,   2,   false,      false },
        { SPELL_CALL_LIGHTNING,   COST_ACTION,   3,   false,      false },
        { SPELL_BARKSKIN,         COST_ACTION,   2,   false,      false },
        { SPELL_SHAPE_WOLF,       COST_ACTION,  -1,   false,      false },
        { SPELL_SHAPE_BEAR,       COST_ACTION,  -1,   false,      false },
        { SPELL_SHAPE_DIRE_WOLF,  COST_ACTION,  -1,   false,      false },
        { SPELL_SHAPE_SABRETOOTH, COST_ACTION,  -1,   false,      false },
        { SPELL_REVERT_SHAPE,     COST_BONUS,   -1,   false,      false },
        { SPELL_CHILL_TOUCH,      COST_ACTION,   0,   false,      false },
        { SPELL_ACID_SPLASH,      COST_ACTION,   0,   false,      false },
        { SPELL_POISON_SPRAY,     COST_ACTION,   0,   false,      false },
        { SPELL_RAY_OF_SICKNESS,  COST_ACTION,   1,   false,      false },
        { SPELL_WITCH_BOLT,       COST_ACTION,   1,   false,      false },
        { SPELL_SLEEP,            COST_ACTION,   1,   false,      false },
        { SPELL_HEROISM,          COST_ACTION,   1,   false,      false },
        { SPELL_CLOUD_OF_DAGGERS, COST_ACTION,   2,   false,      false },
        { SPELL_WEB,              COST_ACTION,   2,   false,      false },
        { SPELL_BLUR,             COST_ACTION,   2,   false,      false },
        { SPELL_FEAR,             COST_ACTION,   3,   false,      false },
        { SPELL_STINKING_CLOUD,   COST_ACTION,   3,   false,      false },
        { SPELL_HUNGER_OF_HADAR,  COST_ACTION,   3,   false,      false },
        { SPELL_SLEET_STORM,      COST_ACTION,   3,   false,      false },
        { SPELL_THORN_WHIP,       COST_ACTION,   0,   false,      false },
        { SPELL_FROSTBITE,        COST_ACTION,   0,   false,      false },
        { SPELL_MIND_SLIVER,      COST_ACTION,   0,   false,      false },
        { SPELL_WORD_OF_RADIANCE, COST_ACTION,   0,   false,      false },
        { SPELL_THUNDERCLAP,      COST_ACTION,   0,   false,      false },
        { SPELL_INFESTATION,      COST_ACTION,   0,   false,      false },
        { SPELL_PRIMAL_SAVAGERY,  COST_ACTION,   0,   false,      false },
        { SPELL_BLADE_WARD,       COST_ACTION,   0,   true,       false },
        { SPELL_CREATE_BONFIRE,   COST_ACTION,   0,   false,      false },
        { SPELL_COMMAND,          COST_ACTION,   1,   false,      false },
        { SPELL_HIDEOUS_LAUGHTER, COST_ACTION,   1,   false,      false },
        { SPELL_BANE,             COST_ACTION,   1,   false,      false },
        { SPELL_EARTH_TREMOR,     COST_ACTION,   1,   false,      false },
        { SPELL_CATAPULT,         COST_ACTION,   1,   false,      false },
        { SPELL_CHAOS_BOLT,       COST_ACTION,   1,   false,      false },
        { SPELL_SANCTUARY,        COST_BONUS,    1,   true,       false },
        { SPELL_COLOR_SPRAY,      COST_ACTION,   1,   false,      false },
        { SPELL_SPIRITUAL_WEAPON, COST_BONUS,    2,   false,      false },
        { SPELL_ACID_ARROW,       COST_ACTION,   2,   false,      false },
        { SPELL_BLINDNESS,        COST_ACTION,   2,   false,      false },
        { SPELL_MIRROR_IMAGE,     COST_ACTION,   2,   true,       false },
        { SPELL_MIND_SPIKE,       COST_ACTION,   2,   false,      false },
        { SPELL_SNOWBALL_SWARM,   COST_ACTION,   2,   false,      false },
        { SPELL_FLAMING_SPHERE,   COST_ACTION,   2,   false,      false },
        { SPELL_RAY_OF_ENFEEBLEMENT, COST_ACTION, 2,  false,      false },
        { SPELL_HASTE,            COST_ACTION,   3,   true,       false },
        { SPELL_SLOW,             COST_ACTION,   3,   false,      false },
        { SPELL_DISPEL_MAGIC,     COST_ACTION,   3,   false,      false },
        { SPELL_THUNDER_STEP,     COST_ACTION,   3,   false,      false },
        { SPELL_TIDAL_WAVE,       COST_ACTION,   3,   false,      false },
        { SPELL_AURA_OF_VITALITY, COST_BONUS,    3,   false,      false },
        { SPELL_REVIVIFY,         COST_ACTION,   3,   true,       false },
        { SPELL_ICE_STORM,        COST_ACTION,   4,   false,      false },
        { SPELL_BLIGHT,           COST_ACTION,   4,   false,      false },
        { SPELL_VITRIOLIC_SPHERE, COST_ACTION,   4,   false,      false },
        { SPELL_BANISHMENT,       COST_ACTION,   4,   false,      false },
        { SPELL_GREATER_INVISIBILITY, COST_ACTION, 4, true,       false },
        { SPELL_STONESKIN,        COST_ACTION,   4,   true,       false },
        { SPELL_DEATH_WARD,       COST_ACTION,   4,   true,       false },
        { SPELL_DIMENSION_DOOR,   COST_ACTION,   4,   false,      false },
        { SPELL_BLACK_TENTACLES,  COST_ACTION,   4,   false,      false },
        { SPELL_PHANTASMAL_KILLER, COST_ACTION,  4,   false,      false },
        { SPELL_FIRE_SHIELD,      COST_ACTION,   4,   true,       false },
        { SPELL_SACRED_FLAME,     COST_ACTION,   0,   false,      false },
        { SPELL_TOLL_THE_DEAD,    COST_ACTION,   0,   false,      false },
        { SPELL_BLESS,            COST_ACTION,   1,   false,      false },
        { SPELL_GUIDING_BOLT,     COST_ACTION,   1,   false,      false },
        { SPELL_INFLICT_WOUNDS,   COST_ACTION,   1,   false,      false },
        { SPELL_SHIELD_OF_FAITH,  COST_BONUS,    1,   false,      false },
        { SPELL_AID,              COST_ACTION,   2,   false,      false },
        { SPELL_LESSER_RESTORATION, COST_ACTION, 2,   false,      false },
        { SPELL_PRAYER_OF_HEALING, COST_ACTION,  2,   false,      true  },
        { SPELL_SPIRIT_GUARDIANS, COST_ACTION,   3,   false,      false },
        { SPELL_MASS_HEALING_WORD, COST_BONUS,   3,   false,      false },
        { SPELL_TURN_UNDEAD,      COST_ACTION,  -1,   true,       false },
        { SPELL_PRESERVE_LIFE,    COST_ACTION,  -1,   false,      false },
        { SPELL_DESTRUCTIVE_WRATH, COST_NONE,   -1,   false,      false },
        { SPELL_FLEE,             COST_NONE,    -1,   true,       false },
        { SPELL_SHORT_REST,       COST_NONE,    -1,   false,      true  },
        { SPELL_RANGED_ATTACK,    COST_ACTION,  -1,   false,      false },
        { SPELL_THROW,            COST_ACTION,  -1,   false,      false },
        { SPELL_OFFHAND_ATTACK,   COST_BONUS,   -1,   false,      false },
        { SPELL_FIRE_BOLT,        COST_ACTION,   0,   false,      false },
        { SPELL_RAY_OF_FROST,     COST_ACTION,   0,   false,      false },
        { SPELL_SHOCKING_GRASP,   COST_ACTION,   0,   false,      false },
        { SPELL_MAGIC_MISSILE,    COST_ACTION,   1,   false,      false },
        { SPELL_BURNING_HANDS,    COST_ACTION,   1,   false,      false },
        { SPELL_CHROMATIC_FIRE,   COST_ACTION,   1,   false,      false },
        { SPELL_CHROMATIC_COLD,   COST_ACTION,   1,   false,      false },
        { SPELL_CHROMATIC_LIGHT,  COST_ACTION,   1,   false,      false },
        { SPELL_ICE_KNIFE,        COST_ACTION,   1,   false,      false },
        { SPELL_MAGE_ARMOR,       COST_ACTION,   1,   false,      false },
        { SPELL_FALSE_LIFE,       COST_ACTION,   1,   false,      false },
        { SPELL_GREASE,           COST_ACTION,   1,   false,      false },
        { SPELL_ENHANCED_LEAP,    COST_ACTION,   1,   false,      false },
        { SPELL_SCORCHING_RAY,    COST_ACTION,   2,   false,      false },
        { SPELL_MISTY_STEP,       COST_BONUS,    2,   false,      false },
        { SPELL_SHATTER,          COST_ACTION,   2,   false,      false },
        { SPELL_HOLD_PERSON,      COST_ACTION,   2,   false,      false },
        { SPELL_FIREBALL,         COST_ACTION,   3,   false,      false },
        { SPELL_LIGHTNING_BOLT,   COST_ACTION,   3,   false,      false },
        { SPELL_SECOND_WIND,      COST_BONUS,   -1,   false,      false },
        { SPELL_ACTION_SURGE,     COST_NONE,    -1,   true,       false },
        { SPELL_TRIP_ATTACK,      COST_ACTION,  -1,   false,      false },
        { SPELL_PUSHING_ATTACK,   COST_ACTION,  -1,   false,      false },
        { SPELL_MENACING_ATTACK,  COST_ACTION,  -1,   false,      false },
        { SPELL_RAGE,             COST_BONUS,   -1,   true,       false },
        { SPELL_RECKLESS_ATTACK,  COST_NONE,    -1,   true,       false },
        { SPELL_FRENZIED_STRIKE,  COST_BONUS,   -1,   true,       false },
        { SPELL_HIDE,             COST_ACTION,  -1,   false,      false },      // a Bonus Action with Cunning Action; out of combat: sneak
        { SPELL_CUNNING_DASH,     COST_BONUS,   -1,   true,       false },
        { SPELL_CUNNING_DISENGAGE,COST_BONUS,   -1,   true,       false },
        { SPELL_UNARMED_STRIKE,   COST_BONUS,   -1,   false,      false },
        { SPELL_FLURRY,           COST_BONUS,   -1,   false,      false },
        { SPELL_PATIENT_DEFENSE,  COST_BONUS,   -1,   true,       false },
        { SPELL_STEP_OF_THE_WIND, COST_BONUS,   -1,   true,       false },
        { SPELL_STUNNING_STRIKE,  COST_ACTION,  -1,   false,      false },
        { SPELL_WHOLENESS,        COST_ACTION,  -1,   false,      false },
        { SPELL_CLOAK_OF_SHADOWS, COST_BONUS,   -1,   true,       false },
        { SPELL_SHADOW_STEP,      COST_BONUS,   -1,   false,      false },
        { SPELL_QUICKENED,        COST_NONE,    -1,   false,      false },
        { SPELL_TWINNED,          COST_NONE,    -1,   false,      false },
        { SPELL_HEIGHTENED,       COST_NONE,    -1,   false,      false },
        { SPELL_EMPOWERED,        COST_NONE,    -1,   false,      false },
        { SPELL_CREATE_SLOT,      COST_BONUS,   -1,   false,      false },
        { SPELL_CONVERT_SLOT,     COST_BONUS,   -1,   false,      false },
        { SPELL_TIDES_OF_CHAOS,   COST_NONE,    -1,   false,      false },
        { SPELL_BEND_LUCK,        COST_NONE,    -1,   false,      false },
        { SPELL_ELDRITCH_BLAST,   COST_ACTION,   0,   false,      false },
        { SPELL_HEX,              COST_BONUS,    1,   true,       false },
        { SPELL_ARMOR_OF_AGATHYS, COST_ACTION,   1,   false,      false },
        { SPELL_HELLISH_REBUKE,   COST_NONE,     1,   true,       false },      // the slot goes when it answers
        { SPELL_ARMS_OF_HADAR,    COST_ACTION,   1,   false,      false },
        { SPELL_DISSONANT_WHISPERS, COST_ACTION, 1,   false,      false },
        { SPELL_FAERIE_FIRE,      COST_ACTION,   1,   false,      false },
        { SPELL_VAMPIRIC_TOUCH,   COST_ACTION,   3,   false,      false },
        { SPELL_FEY_PRESENCE,     COST_ACTION,  -1,   false,      false },
        { SPELL_DARK_ONES_LUCK,   COST_NONE,    -1,   true,       false },
        { SPELL_ARROW_FIRE,       COST_ACTION,  -1,   false,      false },
        { SPELL_ARROW_ICE,        COST_ACTION,  -1,   false,      false },
        { SPELL_ARROW_ACID,       COST_ACTION,  -1,   false,      false },
        { SPELL_ARROW_LIGHTNING,  COST_ACTION,  -1,   false,      false },
        { SPELL_ARROW_SLAYING,    COST_ACTION,  -1,   false,      false },
        { SPELL_ALCHEMISTS_FIRE,  COST_ACTION,  -1,   false,      false },
        { SPELL_ACID_VIAL,        COST_ACTION,  -1,   false,      false },
        { SPELL_SMOKEPOWDER,      COST_ACTION,  -1,   false,      false },
        { SPELL_HOLY_WATER,       COST_ACTION,  -1,   false,      false },
        { SPELL_FROST_BOMB,       COST_ACTION,  -1,   false,      false },
    };

    std::vector<uint32> AllActionIds()
    {
        std::vector<uint32> out;
        for (ActionInfo const& a : sActions)
            out.push_back(a.spellId);
        return out;
    }

    ActionInfo const* GetAction(uint32 spellId)
    {
        for (ActionInfo const& a : sActions)
            if (a.spellId == spellId)
                return &a;
        return nullptr;
    }

    bool IsSpellAction(uint32 spellId)
    {
        ActionInfo const* a = GetAction(spellId);
        return a && a->slotLevel >= 0;
    }

    std::vector<uint32> const& CommonActions()
    {
        static std::vector<uint32> const v = { SPELL_END_TURN, SPELL_ATTACK, SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_SHOVE,
            SPELL_SHORT_REST, SPELL_HELP, SPELL_FLEE, SPELL_THROW };
        return v;
    }

    std::vector<uint32> const& WizardKit()
    {
        static std::vector<uint32> const v = { SPELL_FIRE_BOLT, SPELL_RAY_OF_FROST, SPELL_SHOCKING_GRASP, SPELL_MAGIC_MISSILE,
            SPELL_BURNING_HANDS, SPELL_CHROMATIC_FIRE, SPELL_CHROMATIC_COLD, SPELL_CHROMATIC_LIGHT, SPELL_ICE_KNIFE, SPELL_MAGE_ARMOR,
            SPELL_FALSE_LIFE, SPELL_GREASE, SPELL_ENHANCED_LEAP, SPELL_SCORCHING_RAY, SPELL_MISTY_STEP, SPELL_SHATTER,
            SPELL_HOLD_PERSON, SPELL_FIREBALL, SPELL_LIGHTNING_BOLT };
        return v;
    }

    // the fighter's own actions, by the level they arrive (maneuvers need the Battle Master archetype)
    std::vector<uint32> const& FighterKit()
    {
        static std::vector<uint32> const v = { SPELL_RANGED_ATTACK, SPELL_SECOND_WIND, SPELL_ACTION_SURGE, SPELL_TRIP_ATTACK,
            SPELL_PUSHING_ATTACK, SPELL_MENACING_ATTACK };
        return v;
    }

    static bool IsManeuver(uint32 id) { return id == SPELL_TRIP_ATTACK || id == SPELL_PUSHING_ATTACK || id == SPELL_MENACING_ATTACK; }
    static bool IsArrow(uint32 id) { return id >= SPELL_ARROW_FIRE && id <= SPELL_ARROW_SLAYING; }
    static bool IsGrenade(uint32 id) { return id >= SPELL_ALCHEMISTS_FIRE && id <= SPELL_FROST_BOMB; }
    // (an arrow is a shot of the Attack action: Extra Attack can follow it)
    static bool IsAttackAction(uint32 id)
    {
        return id == SPELL_ATTACK || id == SPELL_RANGED_ATTACK || id == SPELL_THROW || IsManeuver(id) || id == SPELL_STUNNING_STRIKE ||
            IsArrow(id);
    }
    static bool HoldsBow(Player* p)
    {
        Item* r = p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        if (!r)
            return false;
        ItemTemplate const* t = r->GetTemplate();
        return t->Class == ITEM_CLASS_WEAPON && (t->SubClass == ITEM_SUBCLASS_WEAPON_BOW || t->SubClass == ITEM_SUBCLASS_WEAPON_CROSSBOW);
    }

    // what an action costs this character right now: Cunning Action makes Hide a Bonus Action; Quickened Spell makes
    // an Action spell a Bonus Action
    Cost CostFor(Player* p, uint32 id, Cost base)
    {
        if (id == SPELL_HIDE && ClassLevel(p, CLASS_DND_ROGUE) >= 2)
            return COST_BONUS;
        if (GetBeastForm(id) && IsSubclass(p, "Moon"))
            return COST_BONUS;               // Combat Wild Shape
        if (IsGrenade(id) && IsSubclass(p, "Thief") && ClassLevel(p, CLASS_DND_ROGUE) >= 3)
            return COST_BONUS;               // Fast Hands: using an object (a flask thrown) is a Bonus Action
        if (base == COST_ACTION && IsSpellAction(id) && (MetaArmed(p, "quicken") || CastHas(p, id, "quicken")))
            return COST_BONUS;
        return base;
    }

    // a metamagic option's price in sorcery points
    int MetaCost(uint32 id)
    {
        switch (id)
        {
            case SPELL_QUICKENED: return 2;
            case SPELL_HEIGHTENED: return 3;
            case SPELL_BEND_LUCK: return 2;
            default: return 1;
        }
    }

    static char const* MetaKey(uint32 id)
    {
        switch (id)
        {
            case SPELL_QUICKENED: return "quicken";
            case SPELL_TWINNED: return "twin";
            case SPELL_HEIGHTENED: return "heighten";
            case SPELL_EMPOWERED: return "empower";
            default: return "bend";
        }
    }

    bool KitHas(Player* p, uint32 id);

    // ------------------------------------------------------------------ narration
    static std::string Who(Unit* u)
    {
        if (!u)
            return "?";
        return Acore::StringFormat(u->IsPlayer() ? "|cff40c0ff{}|r" : "|cffff6060{}|r", u->GetName());
    }

    // to everyone in the fight (or just the player when exploring)
    static void Narrate(Unit* a, Unit* b, std::string const& text)
    {
        Encounter* e = a ? EncounterOf(a->GetGUID()) : nullptr;
        if (!e && b)
            e = EncounterOf(b->GetGUID());
        if (e)
        {
            for (Combatant const& c : e->order)
                if (c.player && !c.gone)
                    if (Player* p = ObjectAccessor::FindPlayer(c.guid))
                        SendLog(p, "L", text);
            FileLog(Acore::StringFormat("[E{} R{}] {}", e->id, e->round, text));
            return;
        }
        if (a && a->IsPlayer())
            Log(a->ToPlayer(), text);
        else if (b && b->IsPlayer())
            Log(b->ToPlayer(), text);
        else
            FileLog(text);
    }

    // structured rolls for the addon's roll feed, to the same people as Narrate
    static void SendRoll(Unit* a, Unit* b, std::string const& msg)
    {
        Encounter* e = a ? EncounterOf(a->GetGUID()) : nullptr;
        if (!e && b)
            e = EncounterOf(b->GetGUID());
        if (e)
        {
            for (Combatant const& c : e->order)
                if (c.player && !c.gone)
                    if (Player* p = ObjectAccessor::FindPlayer(c.guid))
                        Send(p, msg.substr(0, 250));
            return;
        }
        if (a && a->IsPlayer())
            Send(a->ToPlayer(), msg.substr(0, 250));
        else if (b && b->IsPlayer())
            Send(b->ToPlayer(), msg.substr(0, 250));
    }

    static std::string JoinRolls(std::vector<int> const& rolls)
    {
        std::string out;
        for (std::size_t i = 0; i < rolls.size() && i < 24; ++i)
            out += (i ? "," : "") + std::to_string(rolls[i]);
        return out;
    }

    static std::string Clean(std::string s)
    {
        for (char& ch : s)
            if (ch == '^')
                ch = ' ';
        return s;
    }

    // an enemy's attack, rolled at the start of its wind-up and applied when the blow lands
    struct PendingAttack
    {
        ObjectGuid target;
        bool hit = false;
        bool crit = false;
        int amount = 0;
        DmgType type = DMG_BLUDGEONING;
        bool melee = false;
    };
    static std::unordered_map<ObjectGuid, PendingAttack> sPending;

    static int CantripDice(Unit* caster)
    {
        int lvl = caster->IsPlayer() ? Level(caster->ToPlayer()) : 1;
        return lvl >= 11 ? 3 : (lvl >= 5 ? 2 : 1);
    }

    static bool HostileAdjacent(Unit* u)
    {
        Encounter* e = EncounterOf(u->GetGUID());
        if (!e)
            return false;
        for (Combatant const& c : e->order)
        {
            if (c.gone || !c.alive || c.player == u->IsPlayer() || c.prone)
                continue;
            if (Unit* o = e->GetUnit(c))
                if (o->IsAlive() && o->GetExactDist(u) <= MeleeRange(o, u))
                    return true;
        }
        return false;
    }

    static bool sPointBlank = false;         // Crossbow Expert: set while a crossbow shot is rolled
    static bool sLastCrit = false;           // the last AttackRoll was a critical hit (Great Weapon Master)

    // advantage/disadvantage from conditions: prone targets, ranged attacks in melee
    // a spell whose concentration 'by' still holds (Bane, Haste, Slow...: the effect lasts while it does)
    static bool Held(ObjectGuid by, uint32 spell)
    {
        Combatant* c = by.IsEmpty() ? nullptr : CombatantOf(by);
        return c && c->concentration == spell;
    }

    static bool PackBeside(Unit* attacker, Unit* target);
    static bool sLongRange = false;          // a throw past its normal range: disadvantage (ThrowFromBag)
    static int AttackAdv(Unit* attacker, Unit* target, bool melee, std::string& why)
    {
        int adv = 0;
        Combatant* tc = CombatantOf(target->GetGUID());
        if (tc && tc->held)
        {
            ++adv;
            why += " target held: advantage;";
        }
        if (tc && tc->prone)
        {
            if (melee || attacker->GetExactDist(target) <= MeleeRange(attacker, target))
            {
                ++adv;
                why += " target prone: advantage;";
            }
            else
            {
                --adv;
                why += " target prone at range: disadvantage;";
            }
        }
        if (!melee && WeatherRangedDisadvantage(attacker, target, why))
            --adv;
        if (!melee && sLongRange)
        {
            --adv;
            why += " long range: disadvantage;";
        }
        if (!melee && HostileAdjacent(attacker))
        {
            if (sPointBlank)
                why += " Crossbow Expert: no disadvantage in melee;";
            else
            {
                --adv;
                why += " ranged attack in melee: disadvantage;";
            }
        }
        if (tc)
        {
            if (tc->hidden)
            {
                --adv;
                why += " target hidden: disadvantage;";
            }
            if (tc->dodging)
            {
                --adv;
                why += " Patient Defense: disadvantage;";
            }
            if (tc->reckless)
            {
                ++adv;
                why += " reckless target: advantage;";
            }
            if (tc->stunned)
            {
                ++adv;
                why += " target stunned: advantage;";
            }
        }
        if (Player* sp = attacker->ToPlayer())
            if (IsSneaking(sp) && !CombatantOf(sp->GetGUID()))
            {
                ++adv;
                why += " unseen: advantage;";
            }
        if (tc && tc->outlined)
        {
            ++adv;
            why += " outlined by Faerie Fire: advantage;";
        }
        if (tc && tc->restrained)
        {
            ++adv;
            why += " target restrained: advantage;";
        }
        if (tc && tc->asleep)
        {
            ++adv;
            why += " target asleep: advantage;";
        }
        if (tc && tc->blinded)
        {
            ++adv;
            why += " target blinded: advantage;";
        }
        if (tc && Held(tc->invisibleBy, SPELL_GREATER_INVISIBILITY))
        {
            --adv;
            why += " target invisible: disadvantage;";
        }
        if (Combatant* ic = CombatantOf(attacker->GetGUID()); ic && Held(ic->invisibleBy, SPELL_GREATER_INVISIBILITY))
        {
            ++adv;
            why += " unseen: advantage;";
        }
        if (Combatant* bc = CombatantOf(attacker->GetGUID()); bc && bc->blinded)
        {
            --adv;
            why += " blinded: disadvantage;";
        }
        if (tc && tc->guided)
        {
            ++adv;
            tc->guided = false;                  // Guiding Bolt: spent on this attack
            why += " lit by a Guiding Bolt: advantage;";
        }
        if (tc && tc->concentration == SPELL_BLUR)
        {
            --adv;
            why += " blurred: disadvantage;";
        }
        // its tricks (tools/tricks.py): Pack Tactics; Reckless - its own melee attacks, and attacks against it
        if (TrickOf(attacker, "pack") && PackBeside(attacker, target))
        {
            ++adv;
            why += " Pack Tactics: advantage;";
        }
        if (melee && TrickOf(attacker, "reckless"))
        {
            ++adv;
            why += " reckless: advantage;";
        }
        if (attacker->IsPlayer() && TrickOf(target, "reckless"))
        {
            ++adv;
            why += " it fights recklessly: advantage;";
        }
        if (Combatant* fc = CombatantOf(attacker->GetGUID()); fc && fc->afraid)
        {
            --adv;
            why += " afraid: disadvantage;";
        }
        if (Combatant* mc = CombatantOf(attacker->GetGUID()))
        {
            if (mc->restrained)
            {
                --adv;
                why += " restrained: disadvantage;";
            }
            if (mc->mocked)
            {
                --adv;
                mc->mocked = false;              // Vicious Mockery: spent on this attack
                why += " mocked: disadvantage;";
            }
        }
        if (Player* ap = attacker->ToPlayer())
        {
            if (tc && !tc->hasActed && IsSubclass(ap, "Assassin"))
            {
                ++adv;
                why += " Assassinate: advantage;";
            }
            if (MetaArmed(ap, "tides"))
            {
                ++adv;                           // Tides of Chaos: spent on this roll
                why += " Tides of Chaos: advantage;";
                SetMeta(ap, "tides", false);
            }
        }
        if (Combatant* ac = CombatantOf(attacker->GetGUID()))
        {
            if (ac->hidden)
            {
                ++adv;
                why += " hidden: advantage;";
            }
            if (ac->reckless && melee)
            {
                ++adv;
                why += " Reckless Attack: advantage;";
            }
            if (ac->frightened)
            {
                --adv;
                why += " frightened: disadvantage;";
            }
            if (ac->poisoned)
            {
                --adv;
                why += " poisoned: disadvantage;";
            }
        }
        return adv > 0 ? 1 : (adv < 0 ? -1 : 0);
    }

    static int sCritMin = 20;                // Improved Critical lowers it for one weapon attack
    static bool sSneakReady = false;         // this weapon attack may carry Sneak Attack (finesse / ranged, once a turn)
    static int sLastAdv = 0;                 // the last attack roll's advantage (Sneak Attack wants it)
    // where the next attack's numbers come from ("STR +3, Proficiency +2"): its builder writes them, AttackRoll sends them
    // as RW^<to hit>^<damage> just before the roll (the roll card shows them on a mouseover) and clears them
    static std::string sHitWhy, sDmgWhy;
    static void Why(std::string& s, std::string const& what, int n)
    {
        s += (s.empty() ? "" : ", ") + Acore::StringFormat("{} {:+d}", what, n);
    }
    static void WhyNote(std::string& s, std::string const& what) { s += (s.empty() ? "" : ", ") + what; }
    static uint32 sCurSpell = 0;             // the spell whose hit is resolving (metamagic on its saves)
    static int sCreatureScrollDc = 0;        // a creature reading a scroll: the scroll's DC, not its own
    static void VenomRider(Unit* attacker, Unit* target);

    // d20 attack roll + damage. Returns true on a hit.
    static bool AttackRoll(Unit* attacker, Unit* target, std::string const& what, int bonus, Dice dice, DmgType type,
        SpellInfo const* spell, bool melee, bool showMelee, int* dealt = nullptr, bool defer = false)
    {
        std::string hitWhy = sHitWhy, dmgWhy = sDmgWhy;     // (taken now: whatever happens, the next attack starts clean)
        sHitWhy.clear();
        sDmgWhy.clear();
        if (hitWhy.empty())
        {
            Player* ap = attacker->ToPlayer();
            int prof = ap ? Prof(Level(ap)) : 0;
            if (ap && spell && IsSpellAction(spell->Id) && bonus == prof + CastingMod(ap))
            {
                Why(hitWhy, "Proficiency", prof);   // a spell attack
                Why(hitWhy, "spellcasting ability", CastingMod(ap));
            }
            else
                Why(hitWhy, ap ? "attack bonus" : "its attack bonus", bonus);
        }
        // an attack from under Sanctuary ends it
        if (attacker->IsPlayer() && !target->IsPlayer())
            if (Combatant* sc = CombatantOf(attacker->GetGUID()); sc && !sc->sanctuaryBy.IsEmpty())
            {
                sc->sanctuaryBy.Clear();
                Narrate(attacker, target, Acore::StringFormat("   {} attacks: Sanctuary ends.", Who(attacker)));
            }
        // Mirror Image: a d20 says whether a double is in the way (6+ with three, 8+ with two, 11+ with one); the double
        // has AC 10 + DEX, and a hit destroys it
        if (Combatant* mi = CombatantOf(target->GetGUID()); mi && mi->images > 0 && attacker != target)
        {
            int need = mi->images >= 3 ? 6 : (mi->images == 2 ? 8 : 11);
            int roll = D(20);
            if (roll >= need)
            {
                int iac = 10 + AbilityMod(target, DEX);
                D20Result ir = RollD20(bonus, 0);
                bool ihit = ir.natural == 20 || (ir.natural != 1 && ir.total >= iac);
                if (ihit)
                    --mi->images;
                Narrate(attacker, target, Acore::StringFormat("{} {} -> {}: a mirror image is in the way (d20 {} vs {}) - {} vs AC {}: {}",
                    Who(attacker), what, Who(target), roll, need, ir.text, iac, ihit ?
                    Acore::StringFormat("|cffffd100the double bursts|r ({} left)", int(mi->images)) : "|cffaaaaaamisses the double|r"));
                if (defer)
                {
                    PendingAttack& pa = sPending[attacker->GetGUID()];
                    pa = PendingAttack();
                    pa.target = target->GetGUID();
                    pa.hit = false;
                    pa.melee = showMelee;
                }
                if (Encounter* me = EncounterOf(target->GetGUID()))
                    PushOrder(*me);
                return false;
            }
        }
        std::string why;
        int adv = AttackAdv(attacker, target, melee, why);
        // Entropic Ward (Great Old One 6): once a short rest a creature's attack on the warlock is at disadvantage; if it
        // misses, the warlock's next attack on it has advantage
        Combatant* ward = nullptr;
        if (Player* tp = target->ToPlayer())
            if (!attacker->IsPlayer() && IsClass(tp, CLASS_DND_WARLOCK) && Level(tp) >= 6 && IsSubclass(tp, "Great Old One") &&
                !GetSheet(tp).patron6Used)
                if (Combatant* tcw = CombatantOf(tp->GetGUID()); tcw && !tcw->reactionUsed)
                {
                    ward = tcw;
                    ward->reactionUsed = true;
                    GetSheet(tp).patron6Used = 1;
                    SaveSheet(tp);
                    adv = std::max(-1, adv - 1);
                    why += " Entropic Ward: disadvantage;";
                }
        if (Combatant* acw = CombatantOf(attacker->GetGUID()); acw && !acw->entropic.IsEmpty() && acw->entropic == target->GetGUID())
        {
            acw->entropic.Clear();
            adv = std::min(1, adv + 1);
            why += " Entropic Ward: advantage;";
        }
        if (!melee)
            if (int wp = WeatherRangedPenalty(attacker))
            {
                bonus -= wp;                     // snow and rain spoil the aim
                why += Acore::StringFormat(" {}: -{};", WeatherName(WeatherAt(attacker)), wp);
                Why(hitWhy, WeatherName(WeatherAt(attacker)), -wp);
            }
        D20Result r = RollD20(bonus, adv);
        sLastAdv = adv;
        if (Combatant* bnc = CombatantOf(attacker->GetGUID()); bnc && Held(bnc->banedBy, SPELL_BANE))
        {
            int bn = D(4);                       // Bane
            r.total -= bn;
            r.text += Acore::StringFormat(" - {} (Bane) = {}", bn, r.total);
            Why(hitWhy, "Bane (d4)", -bn);
        }
        if (Player* sp = attacker->ToPlayer(); sp && IsSneaking(sp))
            MarkSneakStruck(sp);                 // the strike gives you away - the fight starts around it
        if (Combatant* hc = CombatantOf(attacker->GetGUID()); hc && hc->hidden)
            Unhide(attacker);                    // attacking gives you away
        int ac = ArmorClass(target);
        int critMin = sCritMin;
        Player* pc = attacker->ToPlayer();
        bool spellAttack = pc && spell && IsSpellAction(spell->Id);
        if (spellAttack && CastHas(pc, spell->Id, "empower"))
            dice.rerollLow = true;               // Empowered Spell: 1s and 2s rolled again
        if (spellAttack && Level(pc) >= 6 && DraconicElement(pc) == type)
            dice.bonus += AbilityMod(pc, CHA);   // Elemental Affinity
        if (spellAttack && HasFeat(pc, "Spell Sniper"))
            critMin -= 1;                    // Spell Sniper: spell attacks crit one lower
        if (spellAttack && FeatOption(pc, "Elemental Adept") == DmgTypeNames[type])
            dice.minTwo = true;
        if (pc && melee)
            if (Combatant* me = CombatantOf(pc->GetGUID()))
                me->meleeAttacked.push_back(target->GetGUID());     // Mobile: no Opportunity Attack from them this turn
        bool crit = r.natural >= critMin;
        bool hit = crit || (r.natural != 1 && r.total >= ac);
        if (pc && !hit && r.natural != 1 && HeldInspiration(pc) && r.total + HeldInspiration(pc) >= ac)
        {
            int bi = SpendInspiration(pc, "the attack");
            r.total += bi;
            r.text += Acore::StringFormat(" + {} (Bardic Inspiration) = {}", bi, r.total);
            Why(hitWhy, "Bardic Inspiration", bi);
            hit = r.total >= ac;
        }
        if (pc && !hit && SpendHeroic(pc, "attack"))
        {
            r = RollD20(bonus, adv);             // Inspiration: the miss rolled again
            r.text += " (Inspiration: rolled again)";
            crit = r.natural >= critMin;
            hit = crit || (r.natural != 1 && r.total >= ac);
        }
        if (hit && !crit && !attacker->IsPlayer() && target->IsPlayer())
            if (Encounter* ce = EncounterOf(target->GetGUID()))
                for (Combatant& bc : ce->order)
                {
                    // Cutting Words (College of Lore): a bard nearby spends a die and their reaction to spoil the blow
                    Player* bard = bc.player && !bc.gone && bc.alive && !bc.downed && !bc.reactionUsed ? ObjectAccessor::FindPlayer(bc.guid) : nullptr;
                    if (!bard || !IsSubclass(bard, "Lore") || ClassLevel(bard, CLASS_BARD) < 3 || GetSheet(bard).inspirationUsed >= InspirationMax(bard) ||
                        bard->GetExactDist(target) > 18.f || r.total - ac >= InspirationDie(bard))
                        continue;
                    int cut = D(InspirationDie(bard));
                    ++GetSheet(bard).inspirationUsed;
                    SaveSheet(bard);
                    bc.reactionUsed = true;
                    r.total -= cut;
                    r.text += Acore::StringFormat(" - {} ({}'s Cutting Words) = {}", cut, bard->GetName(), r.total);
                    Why(hitWhy, "Cutting Words", -cut);
                    hit = r.total >= ac;
                    break;
                }
        // Parry (a creature's trick): once a round, a melee hit that its AC + N would turn aside
        if (hit && !crit && melee && attacker->IsPlayer())
            if (CreatureTrick const* pt = TrickOf(target, "parry"))
                if (Combatant* pc2 = CombatantOf(target->GetGUID()); pc2 && !pc2->reactionUsed && r.total < ac + pt->n)
                {
                    pc2->reactionUsed = true;
                    r.text += Acore::StringFormat(" - parried (AC {} + {})", ac, pt->n);
                    WhyNote(hitWhy, Acore::StringFormat("parried: +{} AC", pt->n));
                    hit = false;
                }
        if (ward && !hit)
            ward->entropic = attacker->GetGUID();
        if (hit && melee)
            if (Combatant* held = CombatantOf(target->GetGUID()))
                if (held->held && attacker->GetExactDist(target) <= MeleeRange(attacker, target) + 0.5f)
                    crit = true;                 // a paralysed creature: a melee hit from within normal reach is critical
        if (hit && pc && IsSubclass(pc, "Assassin"))
            if (Combatant* tsc = CombatantOf(target->GetGUID()); tsc && tsc->surprised)
                crit = true;                     // Assassinate: a surprised foe takes a critical hit
        if (pc)
            if (Combatant* bc = CombatantOf(pc->GetGUID()); bc && !bc->blessedBy.IsEmpty())
                if (Combatant* by = CombatantOf(bc->blessedBy); by && by->concentration == SPELL_BLESS && !hit && r.natural != 1)
                {
                    int bl = D(4);
                    r.total += bl;
                    r.text += Acore::StringFormat(" + {} (Bless) = {}", bl, r.total);
                    Why(hitWhy, "Bless (d4, a near miss)", bl);
                    hit = r.total >= ac;
                }
        if (hit && pc && (type == DMG_LIGHTNING || type == DMG_THUNDER))
            if (Combatant* wc = CombatantOf(pc->GetGUID()); wc && wc->wrathArmed)
            {
                dice.maximize = true;            // Destructive Wrath
                wc->wrathFired = true;
            }
        sLastCrit = hit && crit;
        std::string head = Acore::StringFormat("{} {} -> {}: {} vs AC {}{}", Who(attacker), what, Who(target), r.text, ac,
            why.empty() ? "" : " (" + why.substr(1, why.size() - 2) + ")");
        std::string detail;
        std::vector<int> rolls;
        int dmg = hit ? dice.Roll(crit, detail, &rolls) : 0;
        // Sneak Attack: a hit with advantage adds the rogue's d6s to the same blow (doubled on a crit)
        if (hit && sSneakReady && adv > 0 && pc)
        {
            sSneakReady = false;
            if (Combatant* me = CombatantOf(pc->GetGUID()))
                me->sneakUsed = true;
            std::string sd;
            std::vector<int> sr;
            int sneak = Dice{ SneakDice(pc), 6, 0 }.Roll(crit, sd, &sr);
            SendRoll(pc, target, Acore::StringFormat("RD^{}^{}^Sneak Attack^6^0^{}^{}^{}^0^0", Clean(pc->GetName()),
                Clean(target->GetName()), JoinRolls(sr), sneak, DmgTypeNames[type]));
            dmg += sneak;
            detail += Acore::StringFormat(" + |cffffd100Sneak Attack|r {}", sd);
        }
        // a rogue's Uncanny Dodge (5) halves an attack's damage; a monk's Deflect Missiles (3) takes 1d10 + DEX + level off
        // a ranged one - each their reaction
        if (hit && dmg > 0)
            if (Player* tp = target->ToPlayer())
                if (Combatant* tcr = CombatantOf(tp->GetGUID()); tcr && !tcr->reactionUsed && !CantReact(*tcr))
                {
                    if (!melee && IsClass(tp, CLASS_MONK) && Level(tp) >= 3)
                    {
                        int cut = D(10) + AbilityMod(tp, DEX) + Level(tp);
                        dmg = std::max(0, dmg - cut);
                        tcr->reactionUsed = true;
                        detail += Acore::StringFormat(" (Deflect Missiles: -{})", cut);
                    }
                    else if (IsClass(tp, CLASS_DND_ROGUE) && Level(tp) >= 5)
                    {
                        dmg /= 2;
                        tcr->reactionUsed = true;
                        detail += " (Uncanny Dodge: halved)";
                    }
                }
        // where the numbers come from, for the card's mouseover: "RW^<to hit, and advantage>^<damage>" (just before its RA)
        if (!why.empty())
            WhyNote(hitWhy, why.substr(1, why.size() - 2));
        if (dmgWhy.empty() && hit)
            WhyNote(dmgWhy, dice.Str());
        SendRoll(attacker, target, "RW^" + Clean(hitWhy).substr(0, 170) + "^" + Clean(dmgWhy).substr(0, 70));
        // "RA^attacker^target^what^d20^bonus^ac^outcome^damage^type^adv^attackerIsPlayer^sides^dmgBonus^r1,r2,..."
        //   outcome: 2 crit, 1 hit, 0 miss, -1 natural 1
        SendRoll(attacker, target, Acore::StringFormat("RA^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}", Clean(attacker->GetName()),
            Clean(target->GetName()), Clean(what), r.natural, bonus, ac, crit ? 2 : (hit ? 1 : (r.natural == 1 ? -1 : 0)), dmg,
            DmgTypeNames[type], adv, attacker->IsPlayer() ? 1 : 0, dice.sides, dice.bonus, JoinRolls(rolls)));
        if (defer)
        {
            Narrate(attacker, target, head + (!hit ? (r.natural == 1 ? "  |cffff4040CRITICAL MISS|r" : "  |cffaaaaaaMISS|r")
                : Acore::StringFormat("  {}  {} = |cffffffff{}|r {}", crit ? "|cffffd100CRITICAL HIT|r" : "|cff40ff40HIT|r", detail, dmg,
                    DmgTypeNames[type])));
            PendingAttack& pa = sPending[attacker->GetGUID()];
            pa = PendingAttack();
            pa.target = target->GetGUID();
            pa.hit = hit;
            pa.crit = crit;
            pa.amount = dmg;
            pa.type = type;
            pa.melee = showMelee;
            return hit;
        }
        if (!hit)
        {
            Narrate(attacker, target, head + (r.natural == 1 ? "  |cffff4040CRITICAL MISS|r" : "  |cffaaaaaaMISS|r"));
            // a creature that isn't hit visibly gets out of the way (as a player does from a creature's miss): the
            // dodge animation, and "Dodge" over its head for a blow (a spell that misses still reads "Miss")
            bool dodge = target->ToCreature() && target->IsAlive();
            if (showMelee || !spell)
                attacker->SendAttackStateUpdate(HITINFO_MISS, target, 1, SPELL_SCHOOL_MASK_NORMAL, 0, 0, 0,
                    dodge ? VICTIMSTATE_DODGE : VICTIMSTATE_INTACT, 0);
            else
                attacker->SendSpellMiss(target, spell->Id, SPELL_MISS_MISS);
            if (dodge)
                target->HandleEmoteCommand(EMOTE_ONESHOT_DODGE);
            Player* caster = attacker->ToPlayer();
            ActionInfo const* a = spell ? GetAction(spell->Id) : nullptr;
            if (caster && a && a->slotLevel == 0 && IsSubclass(caster, "Evocation") && ClassLevel(caster, CLASS_WIZARD) >= 6)
            {
                std::string pd;
                int half = dice.Roll(false, pd) / 2;
                Narrate(attacker, target, Acore::StringFormat("   Potent Cantrip: {} halved = |cffffffff{}|r {}", pd, half, DmgTypeNames[type]));
                DamageCtx d;
                d.attacker = attacker;
                d.victim = target;
                d.amount = half;
                d.type = type;
                d.spell = spell;
                ApplyDamage(d);
            }
            return false;
        }
        Narrate(attacker, target, Acore::StringFormat("{}  {}  {} = |cffffffff{}|r {}", head, crit ? "|cffffd100CRITICAL HIT|r" : "|cff40ff40HIT|r",
            detail, dmg, DmgTypeNames[type]));
        DamageCtx d;
        d.attacker = attacker;
        d.victim = target;
        d.amount = dmg;
        d.type = type;
        d.spell = spell;
        d.crit = crit;
        d.melee = showMelee;
        int taken = ApplyDamage(d);
        if (dealt)
            *dealt = taken;
        if (pc && target->IsAlive())
            if (Combatant* hc = CombatantOf(target->GetGUID()); hc && hc->hexedBy == pc->GetGUID())
            {
                std::string hd;
                std::vector<int> hr;
                int hex = Dice{ 1, 6, 0 }.Roll(crit, hd, &hr);
                SendRoll(pc, target, Acore::StringFormat("RD^{}^{}^Hex^6^0^{}^{}^Necrotic^0^0", Clean(pc->GetName()), Clean(target->GetName()),
                    JoinRolls(hr), hex));
                Narrate(pc, target, Acore::StringFormat("   |cffa040ffHex|r: {} = |cffffffff{}|r Necrotic", hd, hex));
                DamageCtx hx;
                hx.attacker = pc;
                hx.victim = target;
                hx.amount = hex;
                hx.type = DMG_NECROTIC;
                hx.spell = spell;
                ApplyDamage(hx);
            }
        if (melee)
            VenomRider(attacker, target);
        return true;
    }

    // saving throw against a DC; returns true when the target saves
    // Countercharm (a bard of level 6, within 9 m - the bard too): advantage on saves against being frightened or charmed
    static bool Countercharmed(Player* p, std::string const& what)
    {
        static char const* const kinds[] = { "Fear", "Roar", "Hypnotic Pattern", "Command", "Hideous Laughter",
            "Dissonant Whispers", "Phantasmal Killer", "Charm" };
        if (std::none_of(std::begin(kinds), std::end(kinds), [&](char const* k) { return what.find(k) != std::string::npos; }))
            return false;
        bool found = false;
        p->GetMap()->DoForAllPlayers([&](Player* o)
        {
            if (!found && ClassLevel(o, CLASS_BARD) >= 6 && o->IsAlive() && !IsDowned(o) && o->GetExactDist(p) <= 9.f)
                found = true;
        });
        return found;
    }

    static bool SavingThrow(Unit* caster, Unit* target, Ability a, int dc, bool magic, std::string const& what, bool poison = false,
        bool extraAdv = false)
    {
        int adv = SaveAdvantage(target, a, magic, poison) || extraAdv ? 1 : 0;
        if (Player* rp = target->ToPlayer(); rp && RacialSaveAdvantage(rp, a, what, poison))
            adv = 1;                             // racial: Fey Ancestry, Duergar Resilience, Brave...
        if (Player* cp = target->ToPlayer(); cp && Countercharmed(cp, what))
            adv = 1;                             // Countercharm: a bard's music, against fear and charms
        Player* pcaster = caster ? caster->ToPlayer() : nullptr;
        if (pcaster && sCurSpell && CastHas(pcaster, sCurSpell, "heighten"))
            --adv;                               // Heightened Spell: the first save is at disadvantage
        Combatant* stc = CombatantOf(target->GetGUID());
        if (stc && a == DEX && Held(stc->hastedBy, SPELL_HASTE))
            adv = std::min(1, adv + 1);          // Haste: advantage on DEX saves
        bool slowSave = stc && a == DEX && Held(stc->slowBy, SPELL_SLOW);
        if (pcaster && !target->IsPlayer())
            if (Combatant* sc = CombatantOf(pcaster->GetGUID()); sc && !sc->sanctuaryBy.IsEmpty())
            {
                sc->sanctuaryBy.Clear();         // a spell at a foe ends Sanctuary
                Narrate(pcaster, target, Acore::StringFormat("   {} turns a spell on a foe: Sanctuary ends.", Who(pcaster)));
            }
        D20Result r = RollD20(SaveBonus(target, a) - (slowSave ? 2 : 0), adv);
        if (slowSave)
            r.text += " (Slow: -2)";
        if (stc && !stc->sliverBy.IsEmpty())
        {
            int sl = D(4);                       // Mind Sliver: spent on this save
            stc->sliverBy.Clear();
            r.total -= sl;
            r.text += Acore::StringFormat(" - {} (Mind Sliver) = {}", sl, r.total);
        }
        if (stc && Held(stc->banedBy, SPELL_BANE))
        {
            int bn = D(4);
            r.total -= bn;
            r.text += Acore::StringFormat(" - {} (Bane) = {}", bn, r.total);
        }
        if (Combatant* lc = target->IsPlayer() ? CombatantOf(target->GetGUID()) : nullptr; lc && lc->luckArmed)
        {
            int luck = D(10);                    // Dark One's Own Luck: +1d10 on this save
            lc->luckArmed = false;
            r.total += luck;
            r.text += Acore::StringFormat(" + {} (Dark One's Own Luck) = {}", luck, r.total);
        }
        if (pcaster && sCurSpell && CastHas(pcaster, sCurSpell, "bend"))
        {
            int luck = D(4);                     // Bend Luck: -1d4 on the save
            r.total -= luck;
            r.text += Acore::StringFormat(" - {} (Bend Luck) = {}", luck, r.total);
        }
        bool ok = r.total >= dc;
        if (Player* tp = target->ToPlayer(); tp && !ok)
            if (Combatant* bc = CombatantOf(tp->GetGUID()); bc && !bc->blessedBy.IsEmpty())
                if (Combatant* by = CombatantOf(bc->blessedBy); by && by->concentration == SPELL_BLESS)
                {
                    int bl = D(4);
                    r.total += bl;
                    r.text += Acore::StringFormat(" + {} (Bless) = {}", bl, r.total);
                    ok = r.total >= dc;
                }
        if (Player* tp = target->ToPlayer(); tp && !ok && HeldInspiration(tp) && r.total + HeldInspiration(tp) >= dc)
        {
            int bi = SpendInspiration(tp, "the save");
            r.total += bi;
            r.text += Acore::StringFormat(" + {} (Bardic Inspiration) = {}", bi, r.total);
            ok = r.total >= dc;
        }
        if (Player* tp = target->ToPlayer(); tp && !ok && SpendHeroic(tp, "save"))
        {
            r = RollD20(SaveBonus(target, a) - (slowSave ? 2 : 0), adv);   // Inspiration: the failed save rolled again
            r.text += " (Inspiration: rolled again)";
            ok = r.total >= dc;
        }
        // "RS^target^ability^what^d20^bonus^dc^saved^adv^targetIsPlayer"
        SendRoll(caster, target, Acore::StringFormat("RS^{}^{}^{}^{}^{}^{}^{}^{}^{}", Clean(target->GetName()), AbilityNames[a],
            Clean(what), r.natural, SaveBonus(target, a), dc, ok ? 1 : 0, adv, target->IsPlayer() ? 1 : 0));
        Narrate(caster, target, Acore::StringFormat("{} {} save vs {} DC {}: {}  {}", Who(target), AbilityNames[a], what, dc, r.text,
            ok ? "|cff40ff40SAVED|r" : "|cffff4040FAILED|r"));
        return ok;
    }

    bool LairSave(Unit* source, Unit* target, Ability a, int dc, std::string const& what)
    {
        return SavingThrow(source, target, a, dc, true, what);
    }

    // a venomous creature's melee hit: CON save, poison damage (half on a save) and Poisoned on a failure
    static void VenomRider(Unit* attacker, Unit* target)
    {
        Creature* c = attacker ? attacker->ToCreature() : nullptr;
        if (!c || !target || !target->IsAlive())
            return;
        CreatureStats const& s = StatsOrDefault(c);
        if (s.venomDc <= 0 || s.venom.sides <= 0)
            return;
        bool saved = SavingThrow(c, target, CON, s.venomDc, false, "Venom", true);
        std::string detail;
        std::vector<int> rolls;
        int dmg = s.venom.Roll(false, detail, &rolls);
        if (saved)
            dmg /= 2;
        SendRoll(c, target, Acore::StringFormat("RD^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}", Clean(c->GetName()), Clean(target->GetName()),
            "Venom", s.venom.sides, s.venom.bonus, JoinRolls(rolls), dmg, DmgTypeNames[DMG_POISON], saved ? 1 : 0,
            target->IsPlayer() ? 1 : 0));
        Narrate(c, target, Acore::StringFormat("   {} takes {} = |cffffffff{}|r Poison{}", Who(target), detail, dmg, saved ? " (halved)" : ""));
        DamageCtx d;
        d.attacker = c;
        d.victim = target;
        d.amount = dmg;
        d.type = DMG_POISON;
        ApplyDamage(d);
        if (saved || !target->IsAlive())
            return;
        if (Player* tp = target->ToPlayer(); tp && ItemImmune(tp, "poisoned"))
            Narrate(c, target, Acore::StringFormat("   {} shrugs the venom off (their gear): not Poisoned.", Who(target)));
        else if (Combatant* tc = CombatantOf(target->GetGUID()))
        {
            tc->poisoned = 2;
            Narrate(c, target, Acore::StringFormat("   {} is |cff40c040Poisoned|r: disadvantage on attack rolls and ability checks until the "
                "end of their next turn.", Who(target)));
        }
    }

    static bool SaveForDamage(Unit* caster, Unit* target, SpellInfo const* spell, Ability a, Dice dice, DmgType type, bool halfOnSave,
        std::string const& what)
    {
        int dc = caster->IsPlayer() ? SpellSaveDC(caster->ToPlayer()) : (caster->ToCreature() ?
            (sCreatureScrollDc ? sCreatureScrollDc : CreatureSpellDC(caster->ToCreature())) : 12);
        if (caster->IsPlayer() && spell && (IsArrow(spell->Id) || IsGrenade(spell->Id)))
            dc = 13;                             // a grenade's (or an arrow's arc) is its own: DC 13 whoever throws it
        if (Player* pc = caster->ToPlayer())
        {
            if (spell && IsSpellAction(spell->Id) && FeatOption(pc, "Elemental Adept") == DmgTypeNames[type])
                dice.minTwo = true;
            if (spell && CastHas(pc, spell->Id, "empower"))
                dice.rerollLow = true;
            if (spell && Level(pc) >= 6 && DraconicElement(pc) == type)
                dice.bonus += AbilityMod(pc, CHA);
            if (type == DMG_LIGHTNING || type == DMG_THUNDER)
                if (Combatant* wc = CombatantOf(pc->GetGUID()); wc && wc->wrathArmed)
                {
                    dice.maximize = true;        // Destructive Wrath
                    wc->wrathFired = true;
                }
        }
        bool saved = SavingThrow(caster, target, a, dc, true, what);
        bool evade = a == DEX && halfOnSave && HasEvasion(target);       // a rogue's or monk's Evasion (7)
        if (saved && evade)
            Narrate(caster, target, Acore::StringFormat("   {} twists clear: |cffffd100Evasion|r - no damage.", Who(target)));
        if (saved && (!halfOnSave || evade))
            return true;
        std::string detail;
        std::vector<int> rolls;
        int dmg = dice.Roll(false, detail, &rolls);
        if (saved || evade)
            dmg /= 2;
        saved = saved || evade;                  // (told as halved)
        // "RD^caster^target^what^sides^bonus^r1,r2,...^total^type^halved^targetIsPlayer"
        SendRoll(caster, target, Acore::StringFormat("RD^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}", Clean(caster->GetName()),
            Clean(target->GetName()), Clean(what), dice.sides, dice.bonus, JoinRolls(rolls), dmg, DmgTypeNames[type],
            saved ? 1 : 0, target->IsPlayer() ? 1 : 0));
        Narrate(caster, target, Acore::StringFormat("   {} takes {} = |cffffffff{}|r {}{}", Who(target), detail, dmg, DmgTypeNames[type],
            saved ? " (halved)" : ""));
        DamageCtx d;
        d.attacker = caster;
        d.victim = target;
        d.amount = dmg;
        d.type = type;
        d.spell = spell;
        ApplyDamage(d);
        return saved;
    }

    uint32 const BOLT_DELAY_MS = 700;        // Call Lightning: the thunder, then the strike

    // ------------------------------------------------------------------ falling
    // 1d6 Bludgeoning for every 9 m fallen, 20d6 at most (5e's 1d6 a 3 m hit too hard among WoW's cliffs). It goes
    // through the engine like any damage, so a fall can drop a player (or kill one outright) and kill a creature shoved
    // off a ledge (`by`, the one who shoved it, has the kill). WoW's own fall damage is held at the gate as ever.
    constexpr float FALL_STEP = 9.f;
    int FallDice(float drop) { return std::clamp(int(drop / FALL_STEP), 0, 20); }

    void FallDamage(Unit* u, float drop, Unit* by)
    {
        int n = FallDice(drop);
        if (!n || !u || !u->IsAlive())
            return;
        std::string detail;
        int dmg = Dice{ n, 6, 0 }.Roll(false, detail);
        Narrate(u, by, Acore::StringFormat("{} falls {:.0f} m: {} = |cffffffff{}|r Bludgeoning", Who(u), drop, detail, dmg));
        DamageCtx d;
        d.attacker = by;
        d.victim = u;
        d.amount = dmg;
        d.type = DMG_BLUDGEONING;
        ApplyDamage(d);
    }

    // a player's own falls, from their movement: the highest point since they left the ground, against where they land
    // (in water there's no landing, and no damage). Only a real fall counts: a landing far from where the fall began, or
    // long after (a teleport - a raise at the graveyard, a hearth, a summons), or while dead or down, is forgotten.
    struct FallStart { float x, y, top; uint32 ms; };
    static std::unordered_map<ObjectGuid, FallStart> sFallTop;
    void PlayerFallMove(Player* p, MovementInfo const& info, uint32 opcode)
    {
        Position const& pos = info.pos;
        if (!p->IsAlive() || IsDowned(p))
        {
            sFallTop.erase(p->GetGUID());
            return;
        }
        uint32 now = GameTime::GetGameTimeMS().count();
        if (opcode == MSG_MOVE_FALL_LAND)
        {
            auto itr = sFallTop.find(p->GetGUID());
            if (itr == sFallTop.end())
                return;
            FallStart f = itr->second;
            sFallTop.erase(itr);
            float drop = f.top - pos.GetPositionZ();
            float across = std::hypot(pos.GetPositionX() - f.x, pos.GetPositionY() - f.y);
            if (across > 40.f || now - f.ms > 15000)
                return;                          // not a fall: moved there some other way
            if (!p->IsGameMaster() && !p->IsInFlight() && !p->HasFeatherFallAura() && !p->HasHoverAura() && !p->HasFlyAura())
                FallDamage(p, drop, nullptr);
            return;
        }
        if (info.HasMovementFlag(MovementFlags(MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR)))
        {
            auto [itr, fresh] = sFallTop.try_emplace(p->GetGUID(), FallStart{ pos.GetPositionX(), pos.GetPositionY(),
                pos.GetPositionZ(), now });
            if (!fresh)
                itr->second.top = std::max(itr->second.top, pos.GetPositionZ());
        }
        else
            sFallTop.erase(p->GetGUID());
    }

    // a shove's worth of push straight away from 'from' (Pushing Attack, Shove, Repelling Blast)
    // a shove's flight to (x, y, z); a player in a fight may be moved off their turn this way (OnPlayerMoved lets it).
    // The one shoved keeps facing `facing` (whoever pushed it) - a jump spline otherwise turns it to face where it
    // lands, so it'd fly back and land with its back to you
    static void ShoveTo(Unit* target, float x, float y, float z, Unit const* facing = nullptr)
    {
        if (Combatant* tc = CombatantOf(target->GetGUID()); tc && target->IsPlayer())
        {
            tc->ignoreMoveUntil = GameTime::GetGameTimeMS().count() + 1500;
            tc->lastPos.Relocate(x, y, z);
        }
        float drop = target->GetPositionZ() - z;
        target->GetMotionMaster()->Clear();
        target->GetMotionMaster()->MoveJump(x, y, z, 12.f, 4.f, 0, facing);
        // shoved off a ledge: the fall hurts once it lands (a player's own landing is measured from their movement)
        if (!target->IsPlayer() && FallDice(drop))
        {
            ObjectGuid by = facing ? facing->GetGUID() : ObjectGuid::Empty;
            target->m_Events.AddEventAtOffset([target, by, drop]()
            {
                FallDamage(target, drop, by.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*target, by));
            }, 1s);
        }
    }

    static void PushAway(Unit* from, Unit* target, float dist)
    {
        float ang = from->GetAngle(target);
        float x = target->GetPositionX() + std::cos(ang) * dist;
        float y = target->GetPositionY() + std::sin(ang) * dist;
        float z = target->GetPositionZ();
        target->UpdateGroundPositionZ(x, y, z);
        ShoveTo(target, x, y, z, from);
    }

    // the creatures in the fight within r m of u (Arms of Hadar, Fey Presence)
    static std::vector<Unit*> FoesNear(Player* p, float r)
    {
        std::vector<Unit*> out;
        if (Encounter* e = EncounterOf(p->GetGUID()))
            for (Combatant const& c : e->order)
                if (!c.gone && c.alive && !c.player)
                    if (Unit* u = e->GetUnit(c))
                        if (u->IsAlive() && InArea(u, p->GetPosition(), r))
                            out.push_back(u);
        return out;
    }

    static void KnockProne(Unit* source, Unit* target)
    {
        Combatant* c = CombatantOf(target->GetGUID());
        if (!c || c->prone)
            return;
        if (Player* tp = target->ToPlayer(); tp && ItemImmune(tp, "prone"))
        {
            Narrate(source, target, Acore::StringFormat("{} keeps their footing (their gear).", Who(target)));
            return;
        }
        c->prone = true;
        // feet go out from under them: a stagger, then down (the combat tick keeps them down, see KeepProneDown)
        target->HandleEmoteCommand(EMOTE_ONESHOT_WOUND_CRITICAL);
        target->SetStandState(UNIT_STAND_STATE_SLEEP);
        Narrate(source, target, Acore::StringFormat("{} is knocked |cffff8000Prone|r.", Who(target)));
        if (Encounter* e = EncounterOf(target->GetGUID()))
            PushOrder(*e);
    }

    // ------------------------------------------------------------------ weapons
    struct WeaponInfo { Dice dice; DmgType type; Ability ability; bool proficient; std::string name; bool twoHanded = false;
        bool offhandWeapon = false; bool unarmed = false; bool thrown = false; bool crossbow = false; bool finesse = false;
        bool monk = false; };

    // Sneak Attack is possible on this attack: a rogue who hasn't used it this turn (the hit still needs advantage)
    static bool SneakReady(Player* p)
    {
        Combatant* me = CombatantOf(p->GetGUID());
        return SneakDice(p) > 0 && !(me && me->sneakUsed);
    }
    static bool sForceUnarmed = false;       // Martial Arts' and Flurry of Blows' strikes are fists, whatever's in hand

    // a magic weapon's +N (attack and damage): marked on the item as hit rating N (tools/make_treats_sql.py MAGIC)
    static int MagicOf(ItemTemplate const* t)
    {
        for (uint32 i = 0; t && i < t->StatsCount && i < MAX_ITEM_PROTO_STATS; ++i)
            if (t->ItemStat[i].ItemStatType == ITEM_MOD_HIT_RATING)
                return t->ItemStat[i].ItemStatValue;
        return 0;
    }

    int MagicBonus(Player* p, uint8 slot)
    {
        Item* item = p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        return item && item->GetTemplate()->Class == ITEM_CLASS_WEAPON ? MagicOf(item->GetTemplate()) : 0;
    }

    // proficiency by class: fighters and barbarians everything; rogues and monks what isn't big and two-handed (and no
    // guns); wizards and sorcerers daggers, staves, light crossbows and thrown
    static bool ClassProficient(uint8 cls, uint32 sub)
    {
        switch (cls)
        {
            case CLASS_FIGHTER:
            case CLASS_BARBARIAN:
                return true;
            case CLASS_DND_ROGUE:
            case CLASS_MONK:
                return sub != ITEM_SUBCLASS_WEAPON_AXE2 && sub != ITEM_SUBCLASS_WEAPON_MACE2 && sub != ITEM_SUBCLASS_WEAPON_SWORD2 &&
                    sub != ITEM_SUBCLASS_WEAPON_POLEARM && sub != ITEM_SUBCLASS_WEAPON_GUN;
            case CLASS_CLERIC:
            case CLASS_DND_WARLOCK:          // simple weapons
                return sub == ITEM_SUBCLASS_WEAPON_STAFF || sub == ITEM_SUBCLASS_WEAPON_DAGGER || sub == ITEM_SUBCLASS_WEAPON_MACE ||
                    sub == ITEM_SUBCLASS_WEAPON_SPEAR || sub == ITEM_SUBCLASS_WEAPON_CROSSBOW || sub == ITEM_SUBCLASS_WEAPON_THROWN;
            default:
                return sub == ITEM_SUBCLASS_WEAPON_STAFF || sub == ITEM_SUBCLASS_WEAPON_DAGGER ||
                    sub == ITEM_SUBCLASS_WEAPON_CROSSBOW || sub == ITEM_SUBCLASS_WEAPON_THROWN;
        }
    }

    static bool AnyClassProficient(Player* p, uint32 sub)
    {
        for (auto const& [c, lvl] : ClassLevels(p))
            if (ClassProficient(c, sub))
                return true;
        return false;
    }

    // a monk: unarmed strikes and monk weapons use the better of STR and DEX, and the Martial Arts die if it's bigger
    static void MartialArts(Player* p, WeaponInfo& w, uint32 sub)
    {
        if (!IsClass(p, CLASS_MONK))
            return;
        bool monkWeapon = w.unarmed || ((sub == ITEM_SUBCLASS_WEAPON_DAGGER || sub == ITEM_SUBCLASS_WEAPON_STAFF ||
            sub == ITEM_SUBCLASS_WEAPON_MACE || sub == ITEM_SUBCLASS_WEAPON_AXE || sub == ITEM_SUBCLASS_WEAPON_SPEAR ||
            sub == ITEM_SUBCLASS_WEAPON_SWORD || sub == ITEM_SUBCLASS_WEAPON_FIST));
        if (!monkWeapon)
            return;
        w.monk = true;
        w.proficient = true;
        if (AbilityMod(p, DEX) > AbilityMod(p, STR))
            w.ability = DEX;
        int die = MartialDie(p);
        if (w.unarmed)
            w.dice = Dice{ 1, die, 0 };
        else if (w.dice.count == 1 && w.dice.sides < die)
            w.dice.sides = die;
    }

    // the to-hit and damage pieces every weapon attack starts from: the ability, and proficiency - or plainly not
    static void WeaponWhy(Player* p, WeaponInfo const& w, int mod)
    {
        static char const* const names[] = { "STR", "DEX", "CON", "INT", "WIS", "CHA" };
        Why(sHitWhy, names[w.ability], mod);
        if (w.proficient)
            Why(sHitWhy, "Proficiency", Prof(Level(p)));
        else
            WhyNote(sHitWhy, "not proficient with " + w.name + " +0");
        Why(sDmgWhy, names[w.ability], mod);
    }

    static Item* sWeaponItem = nullptr;      // a weapon thrown from the bags: PlayerWeapon reads it instead of the slot
    static WeaponInfo PlayerWeapon(Player* p, uint8 slot = EQUIPMENT_SLOT_MAINHAND)
    {
        WeaponInfo w{ Dice::Parse("1"), DMG_BLUDGEONING, STR, true, "Unarmed Strike" };
        w.unarmed = true;
        Item* item = sForceUnarmed ? nullptr : (sWeaponItem ? sWeaponItem : p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
        if (!item)
        {
            MartialArts(p, w, 0);
            return w;
        }
        w.unarmed = false;
        ItemTemplate const* t = item->GetTemplate();
        // weapon dice are written into item_template as dmg_min = dice count, dmg_max = count * sides (1d6 -> 1-6)
        int count = std::max(1, int(t->Damage[0].DamageMin));
        int sides = std::max(1, int(t->Damage[0].DamageMax) / count);
        w.dice.count = count;
        w.dice.sides = sides;
        w.dice.bonus = 0;
        w.name = t->Name1;
        w.twoHanded = t->InventoryType == INVTYPE_2HWEAPON;
        if (Item* off = p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND))
            w.offhandWeapon = off->GetTemplate()->Class == ITEM_CLASS_WEAPON;
        switch (t->SubClass)
        {
            case ITEM_SUBCLASS_WEAPON_DAGGER:   w.type = DMG_PIERCING; w.ability = DEX; w.finesse = true; break;
            case ITEM_SUBCLASS_WEAPON_SWORD:    w.type = DMG_SLASHING; w.finesse = true; break;   // rapiers, scimitars
            case ITEM_SUBCLASS_WEAPON_SWORD2:
            case ITEM_SUBCLASS_WEAPON_AXE:
            case ITEM_SUBCLASS_WEAPON_AXE2:
            case ITEM_SUBCLASS_WEAPON_POLEARM:  w.type = DMG_SLASHING; break;
            case ITEM_SUBCLASS_WEAPON_SPEAR:    w.type = DMG_PIERCING; break;
            default:                            w.type = DMG_BLUDGEONING; break;
        }
        w.proficient = AnyClassProficient(p, t->SubClass);
        if (RacialWeapon(p, t->SubClass))
            w.proficient = true;             // Dwarven Combat Training (axes, hammers), Civil Militia (spears, polearms)
        if (HasFeat(p, "Weapon Master"))
            w.proficient = true;
        if (w.ability == DEX && AbilityMod(p, STR) > AbilityMod(p, DEX))
            w.ability = STR;
        if (w.finesse && AbilityMod(p, DEX) > AbilityMod(p, STR))
            w.ability = DEX;                 // a finesse weapon goes by the better of the two
        MartialArts(p, w, t->SubClass);
        if (IsSubclass(p, "Valor") || IsSubclass(p, "Tempest"))
            w.proficient = true;             // College of Valor, Tempest Domain: martial weapons
        if (Combatant* sc = CombatantOf(p->GetGUID()); sc && sc->shillelagh &&
            (t->SubClass == ITEM_SUBCLASS_WEAPON_STAFF || t->SubClass == ITEM_SUBCLASS_WEAPON_MACE))
        {
            w.proficient = true;             // Shillelagh: the druid's magic in the wood
            if (AbilityMod(p, WIS) > AbilityMod(p, w.ability))
                w.ability = WIS;
            if (w.dice.count * w.dice.sides < 8)
                w.dice = Dice{ 1, 8, 0 };
        }
        if (HasPact(p, "Blade"))
        {
            w.proficient = true;             // Pact of the Blade: your pact weapon, and Charisma behind it
            if (AbilityMod(p, CHA) > AbilityMod(p, w.ability))
                w.ability = CHA;
        }
        return w;
    }

    // the weapon in the ranged slot: bows, crossbows and guns shoot (DEX, piercing); thrown weapons use the better of
    // STR / DEX. Returns false when there's none.
    static bool PlayerRangedWeapon(Player* p, WeaponInfo& w)
    {
        Item* item = p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        if (!item || item->GetTemplate()->Class != ITEM_CLASS_WEAPON)
            return false;
        ItemTemplate const* t = item->GetTemplate();
        if (t->SubClass == ITEM_SUBCLASS_WEAPON_WAND)
            return false;
        int count = std::max(1, int(t->Damage[0].DamageMin));
        w.dice = Dice{ count, std::max(1, int(t->Damage[0].DamageMax) / count), 0 };
        w.type = DMG_PIERCING;
        w.ability = DEX;
        w.name = t->Name1;
        bool thrown = t->SubClass == ITEM_SUBCLASS_WEAPON_THROWN;
        if (thrown && AbilityMod(p, STR) > AbilityMod(p, DEX))
            w.ability = STR;
        w.proficient = AnyClassProficient(p, t->SubClass) || HasFeat(p, "Weapon Master") || InJig(p);
        w.thrown = thrown;
        w.crossbow = t->SubClass == ITEM_SUBCLASS_WEAPON_CROSSBOW;
        return true;
    }

    static void ApplyItemRiders(Player* p, Unit* target, uint8 slot);

    static bool PlayerRangedAttack(Player* p, Unit* target, SpellInfo const* spell)
    {
        WeaponInfo w{ Dice::Parse("1"), DMG_PIERCING, DEX, false, "" };
        if (!PlayerRangedWeapon(p, w))
            return false;
        int mod = AbilityMod(p, w.ability);
        int bonus = mod + (w.proficient ? Prof(Level(p)) : 0);
        WeaponWhy(p, w, mod);
        if (HasStyle(p, "Archery"))
        {
            bonus += 2;                      // Fighting Style: Archery
            Why(sHitWhy, "Archery", 2);
        }
        w.dice.bonus = mod;
        if (int magic = MagicBonus(p, EQUIPMENT_SLOT_RANGED))
        {
            bonus += magic;
            w.dice.bonus += magic;
            Why(sHitWhy, "magic weapon", magic);
            Why(sDmgWhy, "magic weapon", magic);
        }
        if (w.thrown && HasFeat(p, "Tavern Brawler"))
        {
            int str = AbilityMod(p, STR);    // Tavern Brawler: Strength again on thrown attacks and damage
            bonus += str;
            w.dice.bonus += str;
            Why(sHitWhy, "Tavern Brawler", str);
            Why(sDmgWhy, "Tavern Brawler", str);
        }
        if (ClassLevel(p, CLASS_FIGHTER) >= 3 && IsSubclass(p, "Champion"))
            sCritMin = 19;                   // Improved Critical
        p->SetFacingToObject(target);
        sPointBlank = w.crossbow && HasFeat(p, "Crossbow Expert");
        sSneakReady = SneakReady(p);
        bool hit = AttackRoll(p, target, w.name, bonus, w.dice, w.type, spell, false, false);
        sSneakReady = false;
        sPointBlank = false;
        if (hit)
            ApplyItemRiders(p, target, EQUIPMENT_SLOT_RANGED);
        sCritMin = 20;
        return hit;
    }

    // a main-hand weapon with 5e's "thrown" property: any dagger or thrown weapon; otherwise by name, since WoW's types
    // are too coarse (a Battleaxe is a one-handed axe like the Handaxe, but only the Handaxe flies)
    bool ThrowableWeapon(Player* p)
    {
        Item* item = p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
        if (!item || item->GetTemplate()->Class != ITEM_CLASS_WEAPON)
            return false;
        ItemTemplate const* t = item->GetTemplate();
        if (t->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER || t->SubClass == ITEM_SUBCLASS_WEAPON_THROWN)
            return true;
        for (char const* name : { "Handaxe", "Hand Axe", "Hatchet", "Javelin", "Spear", "Light Hammer", "Throwing" })
            if (t->Name1.find(name) != std::string::npos)
                return true;
        return false;
    }

    // Throw: the main-hand weapon at range - its own dice and damage, the ability it swings with (a dagger the better of
    // STR and DEX), proficiency and its magic; Tavern Brawler adds Strength again. A ranged attack: disadvantage with an
    // enemy beside you (AttackRoll). It comes back to hand - nothing to pick up.
    static bool PlayerThrowAttack(Player* p, Unit* target, SpellInfo const* spell)
    {
        if (!ThrowableWeapon(p))
            return false;
        WeaponInfo w = PlayerWeapon(p, EQUIPMENT_SLOT_MAINHAND);
        w.thrown = true;
        int mod = AbilityMod(p, w.ability);
        int bonus = mod + (w.proficient ? Prof(Level(p)) : 0);
        WeaponWhy(p, w, mod);
        w.dice.bonus = mod;
        if (int magic = MagicBonus(p, EQUIPMENT_SLOT_MAINHAND))
        {
            bonus += magic;
            w.dice.bonus += magic;
            Why(sHitWhy, "magic weapon", magic);
            Why(sDmgWhy, "magic weapon", magic);
        }
        if (HasFeat(p, "Tavern Brawler"))
        {
            int str = AbilityMod(p, STR);    // Tavern Brawler: Strength again on thrown attacks and damage
            bonus += str;
            w.dice.bonus += str;
            Why(sHitWhy, "Tavern Brawler", str);
            Why(sDmgWhy, "Tavern Brawler", str);
        }
        if (ClassLevel(p, CLASS_FIGHTER) >= 3 && IsSubclass(p, "Champion"))
            sCritMin = 19;                   // Improved Critical
        p->SetFacingToObject(target);
        sSneakReady = SneakReady(p);
        bool hit = AttackRoll(p, target, w.name + " (thrown)", bonus, w.dice, w.type, spell, false, false);
        sSneakReady = false;
        if (hit)
            ApplyItemRiders(p, target, EQUIPMENT_SLOT_MAINHAND);
        sCritMin = 20;
        return hit;
    }

    // ---------------------------------------------------------------- arrows and grenades
    static void SetBurning(Player* p, Unit* target)
    {
        if (Combatant* tc = CombatantOf(target->GetGUID()))
        {
            tc->burningBy = p->GetGUID();
            Narrate(p, target, Acore::StringFormat("   {} |cffff8040catches fire|r: 1d4 Fire at the start of each of its turns until it "
                "beats the flames out (DC 10 Dexterity save).", Who(target)));
        }
    }

    static void Corrode(Player* p, Unit* target)
    {
        if (Combatant* tc = CombatantOf(target->GetGUID()))
        {
            tc->corroded = 2;
            Narrate(p, target, Acore::StringFormat("   {}'s armour |cff80ff40hisses and pits|r: -2 Armour Class for two rounds.", Who(target)));
        }
    }

    void BurnTurnStart(Unit* u)
    {
        Combatant* c = CombatantOf(u->GetGUID());
        if (!c || c->burningBy.IsEmpty())
            return;
        Player* by = ObjectAccessor::FindPlayer(c->burningBy);
        if (!by)
        {
            c->burningBy.Clear();                // (whoever lit it is gone: the fire goes out with them)
            return;
        }
        std::string detail;
        DamageCtx d;
        d.attacker = by;
        d.victim = u;
        d.amount = Dice{ 1, 4, 0 }.Roll(false, detail);
        d.type = DMG_FIRE;
        Narrate(by, u, Acore::StringFormat("   {} burns: {} = {} Fire", Who(u), detail, d.amount));
        ApplyDamage(d);
        if (!u->IsAlive())
            return;
        if (SavingThrow(by, u, DEX, 10, false, "beating out the flames"))
        {
            if (Combatant* again = CombatantOf(u->GetGUID()))
                again->burningBy.Clear();
            Narrate(by, u, Acore::StringFormat("   {} beats the flames out.", Who(u)));
        }
    }

    static bool PlayerRangedAttack(Player* p, Unit* target, SpellInfo const* spell);

    // a special arrow: a shot with the bow or crossbow, and on a hit the arrow's own dice (doubled on a critical) and effect
    static void ArrowShot(Player* p, Unit* target, SpellInfo const* spell)
    {
        uint32 id = spell->Id;
        if (!PlayerRangedAttack(p, target, spell) || !target->IsAlive())
            return;
        bool crit = sLastCrit;
        std::string name = spell->SpellName[0];
        Dice dice{ 1, 6, 0 };
        DmgType type = DMG_FIRE;
        switch (id)
        {
            case SPELL_ARROW_ICE:       type = DMG_COLD; break;
            case SPELL_ARROW_ACID:      type = DMG_ACID; break;
            case SPELL_ARROW_LIGHTNING: type = DMG_LIGHTNING; break;
            case SPELL_ARROW_SLAYING:
            {
                Creature* tc = target->ToCreature();
                if (!tc || tc->GetCreatureType() == CREATURE_TYPE_HUMANOID)
                {
                    Narrate(p, target, Acore::StringFormat("   The slaying runes stay dark: {} is no monster.", Who(target)));
                    return;
                }
                dice = Dice{ 2, 8, 0 };
                type = DMG_PIERCING;
                break;
            }
            default: break;
        }
        std::string detail;
        DamageCtx d;
        d.attacker = p;
        d.victim = target;
        d.amount = dice.Roll(crit, detail);
        d.type = type;
        d.spell = spell;
        Narrate(p, target, Acore::StringFormat("   {}: +{} = {} {}", name, detail, d.amount, DmgTypeNames[type]));
        ApplyDamage(d);
        if (id == SPELL_ARROW_LIGHTNING)
        {
            // the bolt leaps to the nearest other foe within 3 m of where it struck (even if that one fell)
            Unit* next = nullptr;
            if (Encounter* e = EncounterOf(p->GetGUID()))
                for (Combatant const& c : e->order)
                    if (!c.gone && c.alive && !c.player)
                        if (Unit* u = e->GetUnit(c))
                            if (u != target && u->IsAlive() && u->GetExactDist(target) <= 3.f + u->GetCombatReach() &&
                                (!next || u->GetExactDist(target) < next->GetExactDist(target)))
                                next = u;
            if (next)
            {
                Narrate(p, next, Acore::StringFormat("   The lightning leaps to {}.", Who(next)));
                SaveForDamage(p, next, spell, DEX, Dice{ 1, 6, 0 }, DMG_LIGHTNING, true, name + " (arc)");
            }
        }
        if (!target->IsAlive())
            return;
        if (id == SPELL_ARROW_FIRE)
            SetBurning(p, target);
        else if (id == SPELL_ARROW_ACID)
            Corrode(p, target);
        else if (id == SPELL_ARROW_ICE)
            if (Combatant* tc = CombatantOf(target->GetGUID()))
            {
                tc->slowed = true;
                Narrate(p, target, Acore::StringFormat("   Frost creeps over {}: slowed, -3 m on its next turn.", Who(target)));
            }
        if (Encounter* e = EncounterOf(target->GetGUID()))
            PushOrder(*e);
    }

    // a grenade: each creature in the burst (the spell's area finds them) makes a DC 13 Dexterity save
    static void Grenade(Player* p, Unit* target, SpellInfo const* spell)
    {
        switch (spell->Id)
        {
            case SPELL_ALCHEMISTS_FIRE:
                if (!SaveForDamage(p, target, spell, DEX, Dice{ 2, 4, 0 }, DMG_FIRE, true, "Alchemist's Fire") && target->IsAlive())
                    SetBurning(p, target);
                break;
            case SPELL_ACID_VIAL:
                if (!SaveForDamage(p, target, spell, DEX, Dice{ 2, 6, 0 }, DMG_ACID, true, "Acid Vial") && target->IsAlive())
                    Corrode(p, target);
                break;
            case SPELL_SMOKEPOWDER:
                SaveForDamage(p, target, spell, DEX, Dice{ 3, 6, 0 }, DMG_FIRE, true, "Smokepowder Bomb");
                break;
            case SPELL_HOLY_WATER:
            {
                Creature* tc = target->ToCreature();
                if (!tc || (tc->GetCreatureType() != CREATURE_TYPE_UNDEAD && tc->GetCreatureType() != CREATURE_TYPE_DEMON))
                {
                    Narrate(p, target, Acore::StringFormat("   The holy water splashes {} harmlessly.", Who(target)));
                    break;
                }
                SaveForDamage(p, target, spell, DEX, Dice{ 2, 6, 0 }, DMG_RADIANT, true, "Holy Water");
                break;
            }
            case SPELL_FROST_BOMB:
                if (!SaveForDamage(p, target, spell, DEX, Dice{ 2, 4, 0 }, DMG_COLD, true, "Frost Bomb") && target->IsAlive())
                    KnockProne(p, target);
                break;
            default:
                break;
        }
        if (Encounter* e = EncounterOf(target->GetGUID()))
            PushOrder(*e);
    }


    // ---------------------------------------------------------------- throwing what you carry (the addon's throw bar)
    // Anything throwable in your bags, at your target, as your Action (an Attack action: Extra Attack throws again):
    //   - a weapon made for throwing (dagger, handaxe, javelin, spear, light hammer, darts): its own dice, ability,
    //     proficiency and magic, like Throw; Sneak Attack with a dagger
    //   - junk (dnd_throwable, tools/throwables.py): an improvised weapon - its dice and Strength, proficient only with
    //     Tavern Brawler (which adds Strength again) - and maybe an effect on a hit: poisoned, blinded to your next turn,
    //     netted (restrained), knocked prone (DC 10 saves)
    //   - a grenade: cast at the target's feet, the item used up as if clicked
    // Normal range, or out to long range at disadvantage. What doesn't break lands at the target's feet on a hit, a few
    // metres past it on a miss: a glint anyone can click to pick it up (DndSpells.cpp go_dnd_thrown). Your main-hand
    // weapon is still Throw's (it comes back to hand).
    struct JunkDef { std::string name; Dice dice; DmgType type = DMG_BLUDGEONING; float range = 6.f, longRange = 18.f; int breaks = 0;
        std::string effect; };
    static std::unordered_map<uint32, JunkDef> sJunk;
    static uint32 const THROWN_ENTRY = 9100191;      // tools/throwables.py: the glint where something thrown lies
    struct Thrown { uint32 item = 0; ObjectGuid by; };
    static std::unordered_map<ObjectGuid, Thrown> sThrown;   // glint -> what lies there

    void LoadThrowables()
    {
        sJunk.clear();
        if (QueryResult r = WorldDatabase.Query("SELECT item, name, dice, dmg_type, range_m, long_m, breaks, effect FROM dnd_throwable"))
            do
            {
                Field* f = r->Fetch();
                JunkDef d;
                d.name = f[1].Get<std::string>();
                d.dice = Dice::Parse(f[2].Get<std::string>());
                d.type = ParseDmgType(f[3].Get<std::string>());
                d.range = f[4].Get<float>();
                d.longRange = f[5].Get<float>();
                d.breaks = f[6].Get<int32>();
                d.effect = f[7].Get<std::string>();
                sJunk[f[0].Get<uint32>()] = d;
            } while (r->NextRow());
        LOG_INFO("module", "mod-dnd: {} kinds of junk to throw", sJunk.size());
    }

    // a weapon template made for throwing (by its type, or its name: WoW's types are too coarse) - its range in metres
    static bool ThrowableTemplate(ItemTemplate const* t, float* range = nullptr, float* longRange = nullptr)
    {
        if (!t || t->Class != ITEM_CLASS_WEAPON)
            return false;
        bool ok = t->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER || t->SubClass == ITEM_SUBCLASS_WEAPON_THROWN;
        for (char const* name : { "Handaxe", "Hand Axe", "Hatchet", "Javelin", "Spear", "Light Hammer", "Throwing", "Dart" })
            if (t->Name1.find(name) != std::string::npos)
                ok = true;
        bool javelin = t->Name1.find("Javelin") != std::string::npos;
        if (range)
            *range = javelin ? 9.f : 6.f;          // 5e: a javelin 30/120 ft, the rest 20/60
        if (longRange)
            *longRange = javelin ? 36.f : 18.f;
        return ok;
    }

    // a healing potion (spell_dnd_potion): thrown to a friend from the throw bar
    static uint32 PotionSpellOf(ItemTemplate const* t)
    {
        for (auto const& sp : t->Spells)
            if (sp.SpellId == 439 || sp.SpellId == 440 || sp.SpellId == 2024)
                return uint32(sp.SpellId);
        return 0;
    }

    static uint32 GrenadeSpellOf(ItemTemplate const* t)
    {
        for (auto const& s : t->Spells)
            if (s.SpellId > 0 && IsGrenade(uint32(s.SpellId)))
                return uint32(s.SpellId);
        return 0;
    }

    // the throw bar's contents: TL^<entry>:<count>:<kind>:<dice>:<type>:<range>:<long>:<breaks>:<effect>^... (kind w weapon,
    // j junk, g grenade; m your main hand, which Throw takes), split over several messages if long; TL alone: nothing
    void PushThrowables(Player* p)
    {
        std::map<uint32, uint32> have;
        auto look = [&](Item* it)
        {
            if (!it)
                return;
            ItemTemplate const* t = it->GetTemplate();
            if (sJunk.count(t->ItemId) || ThrowableTemplate(t) || GrenadeSpellOf(t) || PotionSpellOf(t))
                have[t->ItemId] += it->GetCount();
        };
        for (uint8 s = INVENTORY_SLOT_ITEM_START; s < INVENTORY_SLOT_ITEM_END; ++s)
            look(p->GetItemByPos(INVENTORY_SLOT_BAG_0, s));
        for (uint8 b = INVENTORY_SLOT_BAG_START; b < INVENTORY_SLOT_BAG_END; ++b)
            if (Bag* bag = p->GetBagByPos(b))
                for (uint32 s = 0; s < bag->GetBagSize(); ++s)
                    look(bag->GetItemByPos(uint8(s)));
        std::vector<std::string> parts;
        if (ThrowableWeapon(p))
            if (Item* main = p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
            {
                float r = 6.f, l = 18.f;
                ThrowableTemplate(main->GetTemplate(), &r, &l);
                parts.push_back(Acore::StringFormat("{}:1:m:::{:.0f}:{:.0f}:0:", main->GetEntry(), r, l));
            }
        for (auto const& [entry, count] : have)
        {
            ItemTemplate const* t = sObjectMgr->GetItemTemplate(entry);
            if (auto j = sJunk.find(entry); j != sJunk.end())
                parts.push_back(Acore::StringFormat("{}:{}:j:{}:{}:{:.0f}:{:.0f}:{}:{}", entry, count, j->second.dice.Str(),
                    DmgTypeNames[j->second.type], j->second.range, j->second.longRange, j->second.breaks, j->second.effect));
            else if (float r = 6.f, l = 18.f; ThrowableTemplate(t, &r, &l))
            {
                int n = std::max(1, int(t->Damage[0].DamageMin));
                int sides = std::max(1, int(t->Damage[0].DamageMax) / n);
                parts.push_back(Acore::StringFormat("{}:{}:w:{}d{}::{:.0f}:{:.0f}:0:", entry, count, n, sides, r, l));
            }
            else if (PotionSpellOf(t))
                parts.push_back(Acore::StringFormat("{}:{}:p:::18:18:100:", entry, count));
            else
                parts.push_back(Acore::StringFormat("{}:{}:g:::18:18:100:", entry, count));
        }
        std::string msg = "TL";
        for (std::string const& part : parts)
        {
            if (msg.size() + part.size() > 240)
            {
                Send(p, msg + "^more");
                msg = "TL+";
            }
            msg += "^" + part;
        }
        Send(p, msg);
    }

    static Item* FirstItem(Player* p, uint32 entry)
    {
        for (uint8 s = INVENTORY_SLOT_ITEM_START; s < INVENTORY_SLOT_ITEM_END; ++s)
            if (Item* it = p->GetItemByPos(INVENTORY_SLOT_BAG_0, s); it && it->GetEntry() == entry)
                return it;
        for (uint8 b = INVENTORY_SLOT_BAG_START; b < INVENTORY_SLOT_BAG_END; ++b)
            if (Bag* bag = p->GetBagByPos(b))
                for (uint32 s = 0; s < bag->GetBagSize(); ++s)
                    if (Item* it = bag->GetItemByPos(uint8(s)); it && it->GetEntry() == entry)
                        return it;
        return nullptr;
    }

    // where it comes down: at the target's feet on a hit, a few metres past it (and a little aside) on a miss
    static void DropThrown(Player* p, Unit* target, uint32 entry, bool hit, std::string const& name)
    {
        float ang = std::atan2(target->GetPositionY() - p->GetPositionY(), target->GetPositionX() - p->GetPositionX());
        float past = hit ? frand(0.4f, 1.2f) : frand(2.f, 4.5f);
        float aside = frand(-1.5f, 1.5f) * (hit ? 0.5f : 1.f);
        float x = target->GetPositionX() + std::cos(ang) * past - std::sin(ang) * aside;
        float y = target->GetPositionY() + std::sin(ang) * past + std::cos(ang) * aside;
        float z = target->GetPositionZ();
        float ground = target->GetMap()->GetHeight(target->GetPhaseMask(), x, y, z + 3.f, true, 10.f);
        if (ground <= INVALID_HEIGHT || std::fabs(ground - z) > 5.f || target->GetMap()->IsInWater(target->GetPhaseMask(), x, y, ground, 1.8f))
        {
            Narrate(p, nullptr, Acore::StringFormat("   The {} is lost - it fell somewhere nobody will find it.", name));
            return;
        }
        if (GameObject* go = p->SummonGameObject(THROWN_ENTRY, x, y, ground + 0.05f, ang, 0, 0, std::sin(ang / 2), std::cos(ang / 2), 1800))
            sThrown[go->GetGUID()] = { entry, p->GetGUID() };
        Narrate(p, nullptr, Acore::StringFormat("   The {} lands {} - you can pick it up again.", name,
            hit ? "at its feet" : Acore::StringFormat("{:.0f} m past it", past)));
    }

    void ThrowFromBag(Player* p, std::string const& what)
    {
        DismountPlayer(p);
        Unit* target = p->GetSelectedUnit();
        if (Item* potion = what != "main" ? FirstItem(p, uint32(std::strtoul(what.c_str(), nullptr, 10))) : nullptr)
            if (uint32 spell = PotionSpellOf(potion->GetTemplate()))
            {
                // a healing potion: to the friend targeted (spell_dnd_potion throws it - the catch roll, the range, the cost)
                if (!target || target == p || !target->IsPlayer() || target->IsHostileTo(p))
                {
                    Error(p, "Target the friend you want to throw it to.");
                    return;
                }
                p->CastSpell(p, spell, false, potion);
                return;
            }
        if (!target || target == p || !target->IsAlive() || target->IsPlayer())
        {
            Error(p, "Target what you want to hit first.");
            return;
        }
        if (what == "main")
        {
            p->CastSpell(target, SPELL_THROW, false);         // the main-hand weapon: Throw, which brings it back
            return;
        }
        uint32 entry = uint32(std::strtoul(what.c_str(), nullptr, 10));
        Item* item = entry ? FirstItem(p, entry) : nullptr;
        if (!item)
        {
            Error(p, "You aren't carrying that any more.");
            PushThrowables(p);
            return;
        }
        ItemTemplate const* t = item->GetTemplate();
        if (uint32 grenade = GrenadeSpellOf(t))
        {
            // a grenade: as if clicked, at the target's feet (the spell checks the turn and the Action, and uses it up)
            p->CastSpell(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(), grenade, false, item);
            return;
        }
        auto junk = sJunk.find(entry);
        float range = 6.f, longRange = 18.f;
        bool weapon = junk == sJunk.end() && ThrowableTemplate(t, &range, &longRange);
        if (junk == sJunk.end() && !weapon)
        {
            Error(p, "That isn't made for throwing.");
            return;
        }
        if (!weapon)
        {
            range = junk->second.range;
            longRange = junk->second.longRange;
        }
        if (IsDowned(p))
        {
            Error(p, "You're down - you can't act.");
            return;
        }
        // (first: a throw that couldn't reach does nothing at all - out of a fight it mustn't start one)
        float dist = p->GetExactDist(target);
        if (dist > longRange + target->GetCombatReach())
        {
            Error(p, Acore::StringFormat("Out of range: {:.0f} m - it carries {:.0f} m at most.", dist, longRange));
            return;
        }
        if (!p->IsWithinLOSInMap(target))
        {
            Error(p, "You can't see it from here.");
            return;
        }
        if (!InCombat(p))
        {
            // out of a fight: a throw at a group starts it (you act on your turn, like anyone joining one)
            if (Creature* c = target->ToCreature(); c && GetEncounterDefBySpawn(c->GetSpawnId()) && !InCombat(c))
            {
                StartEncounter(c, p);
                Error(p, "The fight starts - throw it when your turn comes.");
            }
            else
                Error(p, "Throwing is for fights: target a creature you're fighting, on your turn.");
            return;
        }
        Encounter* e = EncounterOf(p->GetGUID());
        if (!e || EncounterOf(target->GetGUID()) != e)
        {
            Error(p, "That isn't in your fight.");
            return;
        }
        Combatant* me = CombatantOf(p->GetGUID());
        bool extra = me && IsTurnOf(p) && me->actionUsed && me->extraAttacks > 0;
        std::string why;
        if (!extra && !CanPay(p, COST_ACTION, why))
        {
            Error(p, why);
            return;
        }
        std::string name = weapon ? t->Name1 : junk->second.name;
        SpellInfo const* spell = sSpellMgr->GetSpellInfo(SPELL_THROW);
        p->SetFacingToObject(target);
        p->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK_THROWN);
        sLongRange = dist > range + target->GetCombatReach();
        bool hit;
        if (weapon)
        {
            sWeaponItem = item;                  // (PlayerWeapon reads this one, not the main hand)
            WeaponInfo w = PlayerWeapon(p);
            sWeaponItem = nullptr;
            w.thrown = true;
            int mod = AbilityMod(p, w.ability);
            int bonus = mod + (w.proficient ? Prof(Level(p)) : 0);
            WeaponWhy(p, w, mod);
            w.dice.bonus = mod;
            if (int magic = MagicOf(t))
            {
                bonus += magic;
                w.dice.bonus += magic;
                Why(sHitWhy, "magic weapon", magic);
                Why(sDmgWhy, "magic weapon", magic);
            }
            if (HasFeat(p, "Tavern Brawler"))
            {
                int str = AbilityMod(p, STR);
                bonus += str;
                w.dice.bonus += str;
                Why(sHitWhy, "Tavern Brawler", str);
                Why(sDmgWhy, "Tavern Brawler", str);
            }
            if (sLongRange)
                WhyNote(sHitWhy, "long range: disadvantage");
            sSneakReady = w.finesse && SneakReady(p);
            hit = AttackRoll(p, target, name + " (thrown)", bonus, w.dice, w.type, spell, false, false);
            sSneakReady = false;
        }
        else
        {
            // an improvised weapon: Strength; proficiency (and Strength again) only with Tavern Brawler
            JunkDef const& j = junk->second;
            int mod = AbilityMod(p, STR);
            int bonus = mod;
            Dice dice = j.dice;
            dice.bonus += mod;
            Why(sHitWhy, "STR", mod);
            Why(sDmgWhy, "STR", mod);
            if (HasFeat(p, "Tavern Brawler"))
            {
                bonus += Prof(Level(p)) + mod;
                dice.bonus += mod;
                Why(sHitWhy, "Proficiency (Tavern Brawler)", Prof(Level(p)));
                Why(sHitWhy, "Tavern Brawler", mod);
                Why(sDmgWhy, "Tavern Brawler", mod);
            }
            else
                WhyNote(sHitWhy, "improvised: not proficient +0");
            if (sLongRange)
                WhyNote(sHitWhy, "long range: disadvantage");
            if (dice.count == 0)
                dice.bonus = 0;                  // (a pouch of sand: no damage, only what it does)
            hit = AttackRoll(p, target, name + " (thrown)", bonus, dice, j.type, spell, false, false);
            if (hit && target->IsAlive())
            {
                Combatant* tc = CombatantOf(target->GetGUID());
                if (j.effect == "poison" && tc && !SavingThrow(p, target, CON, 10, true, name))
                {
                    tc->poisoned = 2;
                    Narrate(p, target, Acore::StringFormat("   {} is |cff40c040Poisoned|r: disadvantage on attack rolls until the end of "
                        "its next turn.", Who(target)));
                }
                else if (j.effect == "blind" && tc && !SavingThrow(p, target, CON, 10, true, name))
                {
                    tc->blinded = true;
                    tc->blindSave = false;
                    tc->blindedBy = p->GetGUID();
                    Narrate(p, target, Acore::StringFormat("   {} is |cffc0c0c0Blinded|r until your next turn: its attacks at "
                        "disadvantage, attacks on it at advantage.", Who(target)));
                }
                else if (j.effect == "net" && tc)
                {
                    tc->restrained = true;
                    tc->restrainedBy = p->GetGUID();
                    Narrate(p, target, Acore::StringFormat("   {} is tangled in the net: |cffff8000Restrained|r until it tears free.",
                        Who(target)));
                }
                else if (j.effect == "prone" && tc && !SavingThrow(p, target, STR, 10, true, name))
                    KnockProne(p, target);
            }
        }
        sLongRange = false;
        // what's thrown has left your hands
        bool breaks = !weapon && junk->second.breaks > 0 && int(urand(1, 100)) <= junk->second.breaks;
        p->DestroyItemCount(entry, 1, true);
        if (breaks)
            Narrate(p, nullptr, Acore::StringFormat("   The {} breaks.", name));
        else
            DropThrown(p, target, entry, hit, name);
        // the Action (or one of Extra Attack's)
        if (Combatant* mc = CombatantOf(p->GetGUID()))
        {
            if (extra)
                --mc->extraAttacks;
            else
            {
                Pay(p, COST_ACTION);
                if (ExtraAttacks(p))              // (a fighter's, barbarian's or monk's 5th level, Valor 6, Thirsting Blade)
                    mc->extraAttacks = 1;
                if (Held(mc->hastedBy, SPELL_HASTE))
                    ++mc->extraAttacks;
            }
        }
        PushEconomy(p);
        PushThrowables(p);
        if (Encounter* te = EncounterOf(target->GetGUID()))
            PushOrder(*te);
    }

    // a glint clicked: whoever clicks it picks it up
    void PickUpThrown(Player* p, GameObject* go)
    {
        auto itr = sThrown.find(go->GetGUID());
        if (itr == sThrown.end())
        {
            go->DespawnOrUnsummon();
            return;
        }
        uint32 item = itr->second.item;
        sThrown.erase(itr);
        go->DespawnOrUnsummon();
        ItemTemplate const* t = sObjectMgr->GetItemTemplate(item);
        if (!p->AddItem(item, 1))
        {
            Error(p, "Your bags are full.");
            return;
        }
        Log(p, Acore::StringFormat("|cffc8b890You pick up the {}.|r", t ? t->Name1 : std::string("thing")));
        PushThrowables(p);
    }

    bool IsThrownGlint(GameObject* go) { return go && go->GetEntry() == THROWN_ENTRY; }


    // ---------------------------------------------------------------- creature tricks (tools/tricks.py)
    // What makes one creature fight differently from another, beyond its attacks and spells: 5e monster traits and
    // actions, each with a save where it does something to you.
    //   passive    pack (advantage with a friend beside its target), reckless (advantage on its melee attacks, and on
    //              attacks against it), parry:N (once a round, +N AC turns a melee hit into a miss), regen:N (heals N at
    //              the start of its turn unless fire or acid hurt it since), fortitude (undead: CON save DC 5 + the
    //              damage to stay up at 1 hit point - not against radiant or a critical hit)
    //   on a hit   trip:DC (STR save or prone), pounce:DC:dice (after running 6 m or more: the dice more, and STR save
    //              or prone), grab:DC (STR save or restrained - a STR save each turn breaks it), paralyze:DC (once a fight:
    //              CON save or it loses its next turn)
    //   its Action roar:DC (once a fight: everyone within 9 m, WIS save or frightened), breath:dice:type:DC:radius
    //              (recharge 5-6: a burst at its target, DEX save for half), web:DC / net:DC (recharge 5-6, up to 12 m:
    //              DEX save or restrained), sand:DC (once a fight, close by: CON save or blinded until its next turn),
    //              shove:DC (now and then, beside you: STR save or prone)
    //   a bonus    potion:dice (once a fight, under half its hit points: it drinks)
    static char const* const TRICK_KINDS[] = { "pack", "reckless", "parry", "regen", "fortitude", "trip", "pounce", "grab",
        "paralyze", "roar", "breath", "web", "net", "sand", "shove", "potion" };
    static char const* const TRICK_NAMES[] = { "Pack Tactics", "Reckless", "Parry", "Regeneration", "Undead Fortitude", "Trip",
        "Pounce", "Grab", "Paralysing Touch", "Terrifying Roar", "Breath Weapon", "Web", "Net", "Sand in the Eyes", "Shove",
        "Healing Potion" };

    static int TrickIndex(std::string const& kind)
    {
        for (int i = 0; i < int(std::size(TRICK_KINDS)); ++i)
            if (kind == TRICK_KINDS[i])
                return i;
        return -1;
    }

    bool IsTrickKind(std::string const& kind) { return TrickIndex(kind) >= 0; }

    CreatureTrick const* TrickOf(Unit* u, char const* kind)
    {
        Creature* c = u ? u->ToCreature() : nullptr;
        if (!c)
            return nullptr;
        for (CreatureTrick const& t : StatsOrDefault(c).tricks)
            if (t.kind == kind)
                return &t;
        return nullptr;
    }

    std::string TrickNames(Creature* c)
    {
        std::string out;
        for (CreatureTrick const& t : StatsOrDefault(c).tricks)
            if (int i = TrickIndex(t.kind); i >= 0)
                out += (out.empty() ? "" : ", ") + std::string(TRICK_NAMES[i]);
        return out;
    }

    static bool TrickSpent(Combatant const& c, char const* kind) { return c.trickSpent & (1u << TrickIndex(kind)); }
    static void SpendTrick(Combatant& c, char const* kind) { c.trickSpent |= 1u << TrickIndex(kind); }

    // a creature's ally beside the target (Pack Tactics)
    static bool PackBeside(Unit* attacker, Unit* target)
    {
        Encounter* e = EncounterOf(attacker->GetGUID());
        if (!e)
            return false;
        for (Combatant const& o : e->order)
            if (!o.player && !o.gone && o.alive && o.guid != attacker->GetGUID())
                if (Unit* u = e->GetUnit(o); u && u->IsAlive() && u->GetExactDist(target) <= MeleeRange(u, target))
                    return true;
        return false;
    }

    // a hit landed in melee: the creature's riders (after its venom)
    static void TrickOnHit(Unit* attacker, Unit* target)
    {
        if (!attacker || !target || !target->IsAlive() || !attacker->ToCreature())
            return;
        Combatant* me = CombatantOf(attacker->GetGUID());
        Combatant* tc = CombatantOf(target->GetGUID());
        if (!me || !tc)
            return;
        if (CreatureTrick const* t = TrickOf(attacker, "pounce"); t && me->movedThisTurn >= 6.f)
        {
            std::string detail;
            int extra = t->dice.Roll(false, detail);
            Narrate(attacker, target, Acore::StringFormat("   {} |cffff8000pounces|r from a running start: {} = |cffffffff{}|r more.",
                Who(attacker), detail, extra));
            DamageCtx d;
            d.attacker = attacker;
            d.victim = target;
            d.amount = extra;
            d.type = StatsOrDefault(attacker->ToCreature()).melee.type;
            d.melee = true;
            ApplyDamage(d);
            if (target->IsAlive() && !tc->prone && !SavingThrow(attacker, target, STR, t->dc, false, "Pounce"))
                KnockProne(attacker, target);
            me->movedThisTurn = 0.f;             // (once a turn)
        }
        if (CreatureTrick const* t = TrickOf(attacker, "trip"); t && target->IsAlive() && !tc->prone &&
            !SavingThrow(attacker, target, STR, t->dc, false, "Trip"))
            KnockProne(attacker, target);
        if (CreatureTrick const* t = TrickOf(attacker, "grab"); t && target->IsAlive() && !tc->restrained &&
            !SavingThrow(attacker, target, STR, t->dc, false, "Grab"))
        {
            tc->restrained = true;
            tc->restrainedBy = attacker->GetGUID();
            Narrate(attacker, target, Acore::StringFormat("   {} has {} in its grip: |cffff8000Restrained|r (a STR save each turn to break "
                "free).", Who(attacker), Who(target)));
        }
        if (CreatureTrick const* t = TrickOf(attacker, "paralyze"); t && target->IsAlive() && !TrickSpent(*me, "paralyze"))
        {
            SpendTrick(*me, "paralyze");
            if (!SavingThrow(attacker, target, CON, t->dc, false, "Paralysing Touch"))
            {
                tc->stunned = std::max<uint8>(tc->stunned, 1);
                Narrate(attacker, target, Acore::StringFormat("   {}'s limbs lock: |cffffff40Paralysed|r - {} loses their next turn.",
                    Who(target), Who(target)));
            }
        }
        if (Encounter* e = EncounterOf(target->GetGUID()))
            PushOrder(*e);
    }

    // Undead Fortitude: a blow that would drop it - CON save DC 5 + the damage, and it stays up at 1 (true: it does)
    bool TrickFortitude(Creature* c, int amount, DmgType type, bool crit)
    {
        if (!TrickOf(c, "fortitude") || type == DMG_RADIANT || crit)
            return false;
        return SavingThrow(c, c, CON, 5 + amount, false, "Undead Fortitude");
    }

    // the start of its turn: regeneration and the recharges (a creature); a grip whose holder is gone lets go (anyone)
    void TrickTurnStart(Encounter& e, Combatant& c, Unit* u)
    {
        if (c.restrained && !c.restrainedBy.IsEmpty() && c.restrainedBy.IsCreature())
        {
            Combatant* hc = e.Find(c.restrainedBy);
            Unit* holder = hc && hc->alive && !hc->gone ? e.GetUnit(*hc) : nullptr;
            if (!holder || !holder->IsAlive())
            {
                c.restrained = false;
                c.restrainedBy.Clear();
                Narrate(u, nullptr, Acore::StringFormat("   {} is free of the grip.", Who(u)));
            }
        }
        Creature* cr = u->ToCreature();
        if (!cr)
            return;
        c.movedThisTurn = 0.f;
        for (char const* kind : { "breath", "web", "net" })
            if (TrickOf(cr, kind) && TrickSpent(c, kind) && D(6) >= 5)
            {
                c.trickSpent &= ~(1u << TrickIndex(kind));
                Narrate(cr, nullptr, Acore::StringFormat("   {}'s {} is ready again.", Who(cr), TRICK_NAMES[TrickIndex(kind)]));
            }
        if (CreatureTrick const* t = TrickOf(cr, "regen"); t && cr->IsAlive() && cr->GetHealth() < cr->GetMaxHealth())
        {
            if (c.regenBlocked)
                Narrate(cr, nullptr, Acore::StringFormat("   {}'s burns don't close: no regeneration this turn.", Who(cr)));
            else
            {
                uint32 heal = std::min<uint32>(uint32(t->n), cr->GetMaxHealth() - cr->GetHealth());
                cr->SetHealth(cr->GetHealth() + heal);
                Narrate(cr, nullptr, Acore::StringFormat("   {}'s wounds knit closed: |cff80ff80+{}|r hit points (Regeneration).",
                    Who(cr), heal));
            }
        }
        c.regenBlocked = false;
    }

    // a bonus, before it acts: a potion when it's hurt
    void TrickBonus(Encounter& e, Creature* cr)
    {
        Combatant* me = e.Find(cr->GetGUID());
        CreatureTrick const* t = TrickOf(cr, "potion");
        if (!me || !t || TrickSpent(*me, "potion") || cr->GetHealth() * 2 >= cr->GetMaxHealth())
            return;
        SpendTrick(*me, "potion");
        std::string detail;
        uint32 heal = std::min<uint32>(uint32(t->dice.Roll(false, detail)), cr->GetMaxHealth() - cr->GetHealth());
        cr->SetHealth(cr->GetHealth() + heal);
        cr->HandleEmoteCommand(EMOTE_ONESHOT_EAT);
        Narrate(cr, nullptr, Acore::StringFormat("{} gulps down a healing potion (Bonus Action): {} = |cff80ff80{}|r hit points.",
            Who(cr), detail, heal));
        PushOrder(e);
    }

    // its Action, if a trick suits better than an attack this turn (true: it used one)
    bool CreatureTrickAct(Encounter& e, Creature* cr, Unit* target)
    {
        Combatant* me = e.Find(cr->GetGUID());
        Combatant* tc = target ? e.Find(target->GetGUID()) : nullptr;
        if (!me || !tc || StatsOrDefault(cr).tricks.empty())
            return false;
        float dist = cr->GetExactDist(target);
        bool beside = dist <= MeleeRange(cr, target) + 0.5f;
        auto players = [&](Position const& at, float r)
        {
            std::vector<Unit*> out;
            for (Combatant const& o : e.order)
                if (o.player && !o.gone && o.alive && !o.downed)
                    if (Unit* u = e.GetUnit(o); u && u->IsAlive() && u->GetExactDist2d(&at) <= r)
                        out.push_back(u);
            return out;
        };
        // a roar: once, as soon as there's anyone to frighten
        if (CreatureTrick const* t = TrickOf(cr, "roar"); t && !TrickSpent(*me, "roar"))
        {
            std::vector<Unit*> within = players(cr->GetPosition(), 9.f);
            if (!within.empty())
            {
                SpendTrick(*me, "roar");
                cr->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
                Narrate(cr, nullptr, Acore::StringFormat("{} lets out a |cffff8000terrifying roar|r!", Who(cr)));
                for (Unit* u : within)
                    if (Combatant* oc = CombatantOf(u->GetGUID()); oc && !oc->afraid && !SavingThrow(cr, u, WIS, t->dc, false, "Roar"))
                    {
                        oc->afraid = true;
                        oc->afraidBy = cr->GetGUID();
                        Narrate(cr, u, Acore::StringFormat("   {} is |cffc080ffFrightened|r: disadvantage on attacks (a WIS save each turn ends "
                            "it).", Who(u)));
                    }
                PushOrder(e);
                return true;
            }
        }
        // a breath weapon: whenever it's charged and the target is within 9 m
        if (CreatureTrick const* t = TrickOf(cr, "breath"); t && !TrickSpent(*me, "breath") && dist <= 9.f && cr->IsWithinLOSInMap(target))
        {
            SpendTrick(*me, "breath");
            cr->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
            Narrate(cr, target, Acore::StringFormat("{} |cffff8000breathes|r {} at {}!", Who(cr), DmgTypeNames[t->type], Who(target)));
            for (Unit* u : players(target->GetPosition(), t->radius))
            {
                bool saved = SavingThrow(cr, u, DEX, t->dc, false, "Breath Weapon");
                std::string detail;
                int dmg = t->dice.Roll(false, detail);
                if (saved)
                    dmg /= 2;
                Narrate(cr, u, Acore::StringFormat("   {}: {} = |cffffffff{}|r {}{}", Who(u), detail, dmg, DmgTypeNames[t->type],
                    saved ? " (half)" : ""));
                DamageCtx d;
                d.attacker = cr;
                d.victim = u;
                d.amount = dmg;
                d.type = t->type;
                ApplyDamage(d);
            }
            PushOrder(e);
            return true;
        }
        // a web or a net: charged, a target not already held, within 12 m
        for (char const* kind : { "web", "net" })
            if (CreatureTrick const* t = TrickOf(cr, kind); t && !TrickSpent(*me, kind) && !tc->restrained && dist <= 12.f &&
                cr->IsWithinLOSInMap(target) && D(10) <= 7)
            {
                SpendTrick(*me, kind);
                bool web = kind[0] == 'w';
                cr->HandleEmoteCommand(web ? EMOTE_ONESHOT_SPELL_CAST : EMOTE_ONESHOT_ATTACK_THROWN);
                Narrate(cr, target, Acore::StringFormat("{} {} at {}.", Who(cr), web ? "spits a sticky web" : "flings a weighted net",
                    Who(target)));
                if (!SavingThrow(cr, target, DEX, t->dc, false, web ? "Web" : "Net"))
                {
                    tc->restrained = true;
                    tc->restrainedBy = cr->GetGUID();
                    Narrate(cr, target, Acore::StringFormat("   {} is |cffff8000Restrained|r (a STR save each turn to tear free).",
                        Who(target)));
                }
                PushOrder(e);
                return true;
            }
        // sand in the eyes: once, close in, half the time
        if (CreatureTrick const* t = TrickOf(cr, "sand"); t && !TrickSpent(*me, "sand") && dist <= 3.f && !tc->blinded && D(2) == 1)
        {
            SpendTrick(*me, "sand");
            cr->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK_THROWN);
            Narrate(cr, target, Acore::StringFormat("{} flings a fistful of grit at {}'s eyes.", Who(cr), Who(target)));
            if (!SavingThrow(cr, target, CON, t->dc, false, "Sand in the Eyes"))
            {
                tc->blinded = true;
                tc->blindSave = false;
                tc->blindedBy = cr->GetGUID();
                Narrate(cr, target, Acore::StringFormat("   {} is |cffc0c0c0Blinded|r until its next turn.", Who(target)));
            }
            PushOrder(e);
            return true;
        }
        // a shove: beside a target still on its feet, now and then
        if (CreatureTrick const* t = TrickOf(cr, "shove"); t && beside && !tc->prone && D(3) == 1)
        {
            cr->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK_UNARMED);
            Narrate(cr, target, Acore::StringFormat("{} throws its weight against {}.", Who(cr), Who(target)));
            if (!SavingThrow(cr, target, STR, t->dc, false, "Shove"))
                KnockProne(cr, target);
            else
                Narrate(cr, target, Acore::StringFormat("   {} keeps their feet.", Who(target)));
            PushOrder(e);
            return true;
        }
        return false;
    }

    // magic gear on a weapon hit: extra dice (bane ones only against their creature type), a condition with a save, and a
    // little healing on a kill
    static void ApplyItemRiders(Player* p, Unit* target, uint8 slot)
    {
        bool crit = sLastCrit;
        // Divine Strike (a cleric from 8): once a turn, a weapon hit deals 1d8 more - Radiant, or Thunder for Tempest
        if (ClassLevel(p, CLASS_CLERIC) >= 8 && target->IsAlive())
            if (Combatant* me = CombatantOf(p->GetGUID()); me && !me->divineUsed)
            {
                me->divineUsed = true;
                std::string detail;
                DamageCtx d;
                d.attacker = p;
                d.victim = target;
                d.amount = Dice{ 1, 8, 0 }.Roll(crit, detail);
                d.type = IsSubclass(p, "Tempest") ? DMG_THUNDER : DMG_RADIANT;
                Narrate(p, target, Acore::StringFormat("   |cffffd100Divine Strike|r: +{} = {} {}", detail, d.amount, DmgTypeNames[d.type]));
                ApplyDamage(d);
            }
        std::vector<ItemRider> dmg = ItemRiders(p, slot, "on_hit");
        for (ItemRider const& r : ItemRiders(p, slot, "bane"))
            if (Creature* tc = target->ToCreature(); tc && int(tc->GetCreatureType()) == r.creatureType)
                dmg.push_back(r);
        for (ItemRider const& r : dmg)
        {
            if (!target->IsAlive())
                break;
            std::string detail;
            DamageCtx d;
            d.attacker = p;
            d.victim = target;
            d.amount = r.dice.Roll(crit, detail);
            d.type = r.type;
            Narrate(p, target, Acore::StringFormat("   {}: +{} = {} {}", r.item, detail, d.amount, DmgTypeNames[r.type]));
            ApplyDamage(d);
        }
        if (target->IsAlive())
            for (ItemRider const& r : ItemRiders(p, slot, "on_hit_cond"))
            {
                if (!target->IsAlive() || SavingThrow(p, target, r.ability, r.dc, true, r.item))
                    continue;
                Combatant* tc = CombatantOf(target->GetGUID());
                if (r.condition == "prone")
                    KnockProne(p, target);
                else if (tc && r.condition == "frightened")
                {
                    tc->frightened = true;
                    tc->frightenedBy = p->GetGUID();
                    Narrate(p, target, Acore::StringFormat("   {} is |cffc080ffFrightened|r until your next turn.", Who(target)));
                }
                else if (tc && r.condition == "poisoned")
                {
                    tc->poisoned = 2;
                    Narrate(p, target, Acore::StringFormat("   {} is |cff40c040Poisoned|r.", Who(target)));
                }
                else if (tc && r.condition == "slowed")
                {
                    tc->slowed = true;
                    Narrate(p, target, Acore::StringFormat("   {} is slowed: -3 m on its next turn.", Who(target)));
                }
                if (Encounter* e = EncounterOf(target->GetGUID()))
                    PushOrder(*e);
            }
        if (!target->IsAlive())
            if (int h = ItemHealOnKill(p))
            {
                ApplyHeal(p, p, h, nullptr);
                Narrate(p, nullptr, Acore::StringFormat("   {} drinks in the kill: |cff80ff80{}|r hit points.", Who(p), h));
            }
    }

    // the weapon in the off hand, if it's a weapon that can strike (not a shield or a held-in-off-hand item)
    static bool HasOffhandWeapon(Player* p)
    {
        Item* off = p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
        Item* main = p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
        return off && main && off->GetTemplate()->Class == ITEM_CLASS_WEAPON && main->GetTemplate()->InventoryType != INVTYPE_2HWEAPON;
    }

    // two-weapon fighting: a Bonus Action strike with the off-hand weapon after the Attack action. No ability modifier
    // on its damage (unless it's negative) without the Two-Weapon Fighting style; it can carry Sneak Attack.
    static bool PlayerOffhandAttack(Player* p, Unit* target, SpellInfo const* spell)
    {
        WeaponInfo w = PlayerWeapon(p, EQUIPMENT_SLOT_OFFHAND);
        int mod = AbilityMod(p, w.ability);
        int bonus = mod + (w.proficient ? Prof(Level(p)) : 0);
        WeaponWhy(p, w, mod);
        w.dice.bonus = (mod < 0 || HasStyle(p, "Two-Weapon Fighting")) ? mod : 0;
        sDmgWhy.clear();
        if (w.dice.bonus)
            Why(sDmgWhy, mod < 0 ? "ability" : "Two-Weapon Fighting", w.dice.bonus);
        else
            WhyNote(sDmgWhy, "off hand: no ability modifier (Two-Weapon Fighting style adds it)");
        if (int magic = MagicBonus(p, EQUIPMENT_SLOT_OFFHAND))
        {
            bonus += magic;
            w.dice.bonus += magic;
            Why(sHitWhy, "magic weapon", magic);
            Why(sDmgWhy, "magic weapon", magic);
        }
        Combatant* me = CombatantOf(p->GetGUID());
        if (me && me->raging && w.ability == STR)
        {
            w.dice.bonus += 2;               // Rage
            Why(sDmgWhy, "Rage", 2);
        }
        p->SetFacingToObject(target);
        sSneakReady = w.finesse && SneakReady(p);
        bool hit = AttackRoll(p, target, "Off-Hand Attack (" + w.name + ")", bonus, w.dice, w.type, spell, true, false);
        sSneakReady = false;
        if (hit)
            ApplyItemRiders(p, target, EQUIPMENT_SLOT_OFFHAND);
        return hit;
    }

    // a player's swing with the main-hand weapon; returns true on a hit
    static bool PlayerWeaponAttack(Player* p, Unit* target, SpellInfo const* spell, bool opportunity, std::string const& label)
    {
        if (BeastForm const* bf = WildShapeOf(p))
        {
            // Wild Shape: the beast's own attack (its second, the bite, for the Attack action's follow-up)
            Combatant* bme = CombatantOf(p->GetGUID());
            bool second = bf->attack2 && bme && bme->actionUsed && bme->extraAttacks > 0;
            p->SetFacingToObject(target);
            bool hit = AttackRoll(p, target, opportunity ? Acore::StringFormat("Opportunity Attack ({})", bf->attack) :
                std::string(second ? bf->attack2 : bf->attack), bf->bonus, Dice::Parse(second ? bf->dice2 : bf->dice), second ? bf->type2 : bf->type,
                spell, true, spell == nullptr);
            if (hit && bf->proneDc && !second && target->IsAlive() && !SavingThrow(p, target, STR, bf->proneDc, false, bf->name))
                KnockProne(p, target);
            return hit;
        }
        WeaponInfo w = PlayerWeapon(p);
        int mod = AbilityMod(p, w.ability);
        int bonus = mod + (w.proficient ? Prof(Level(p)) : 0);
        WeaponWhy(p, w, mod);
        w.dice.bonus = mod + (w.unarmed && !w.monk ? 1 : 0);  // an unarmed strike: 1 + Strength (a monk: the die)
        if (w.unarmed && !w.monk)
            Why(sDmgWhy, "unarmed", 1);
        if (w.unarmed && HasFeat(p, "Tavern Brawler"))
        {
            int str = AbilityMod(p, STR);    // Tavern Brawler: Strength again on unarmed attacks and damage
            bonus += str;
            w.dice.bonus += str;
            Why(sHitWhy, "Tavern Brawler", str);
            Why(sDmgWhy, "Tavern Brawler", str);
        }
        if (!w.unarmed && HasFeat(p, "Savage Attacker"))
            w.dice.rollTwice = true;
        Combatant* me = CombatantOf(p->GetGUID());
        if (me && me->raging && w.ability == STR)
        {
            w.dice.bonus += 2;               // Rage
            Why(sDmgWhy, "Rage", 2);
        }
        if (!w.unarmed)
            if (int magic = MagicBonus(p, EQUIPMENT_SLOT_MAINHAND))
            {
                bonus += magic;              // a +1 weapon: +1 to hit and to damage
                w.dice.bonus += magic;
                Why(sHitWhy, "magic weapon", magic);
                Why(sDmgWhy, "magic weapon", magic);
            }
        if (me && w.monk && spell && (spell->Id == SPELL_ATTACK || spell->Id == SPELL_STUNNING_STRIKE))
            me->attackedUnarmed = true;      // Martial Arts: a bonus strike follows
        if (me && spell && spell->Id == SPELL_ATTACK && !w.unarmed && !w.twoHanded)
            me->attackedLight = true;        // two-weapon fighting: the off-hand may follow as a Bonus Action
        if (w.name != "Unarmed Strike")
        {
            if (!w.twoHanded && !w.offhandWeapon && HasStyle(p, "Dueling"))
            {
                w.dice.bonus += 2;           // Fighting Style: Dueling
                Why(sDmgWhy, "Dueling", 2);
            }
            if (w.twoHanded && HasStyle(p, "Great Weapon Fighting"))
                w.dice.rerollLow = true;     // Fighting Style: Great Weapon Fighting
        }
        if (ClassLevel(p, CLASS_FIGHTER) >= 3 && IsSubclass(p, "Champion"))
            sCritMin = 19;                   // Improved Critical
        p->SetFacingToObject(target);
        std::string what = opportunity ? "Opportunity Attack (" + w.name + ")" : (label.empty() ? w.name : label + " (" + w.name + ")");
        sSneakReady = !opportunity && w.finesse && SneakReady(p);
        bool hit = AttackRoll(p, target, what, bonus, w.dice, w.type, spell, true, spell == nullptr);
        sSneakReady = false;
        if (hit)
            ApplyItemRiders(p, target, EQUIPMENT_SLOT_MAINHAND);
        sCritMin = 20;
        // Great Weapon Master: a critical hit or a kill with a melee weapon earns one more attack as a Bonus Action
        if (hit && !opportunity && !w.unarmed && (sLastCrit || !target->IsAlive()) && HasFeat(p, "Great Weapon Master"))
            if (Combatant* me = CombatantOf(p->GetGUID()))
                if (!me->gwmReady && !me->bonusUsed)
                {
                    me->gwmReady = true;
                    Log(p, "|cffffd100Great Weapon Master:|r attack once more as a Bonus Action.");
                    PushEconomy(p);
                }
        return hit;
    }

    void WeaponAttack(Unit* attacker, Unit* target, SpellInfo const* spell, bool opportunity)
    {
        if (!attacker || !target || !target->IsAlive())
            return;
        if (Creature* c = attacker->ToCreature())
        {
            CreatureAttack(c, target, false, opportunity);
            return;
        }
        PlayerWeaponAttack(attacker->ToPlayer(), target, spell, opportunity, "");
    }

    // the missile a ranged attack flies as: Spark Bolt is lightning, a frostbolt is frost, a gun fires a shot,
    // and anything else is a thrown rock
    uint32 CreatureMissile(Creature* c)
    {
        if (!c)
            return SPELL_CREATURE_THROW;
        switch (StatsOrDefault(c).ranged.type)
        {
            case DMG_LIGHTNING: case DMG_THUNDER: return SPELL_CREATURE_SPARK;
            case DMG_COLD:                        return SPELL_CREATURE_FROST;
            case DMG_FIRE:                        return SPELL_CREATURE_FIRE;
            default: break;
        }
        if (uint32 ranged = c->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID + 2))
        {
            ItemTemplate const* t = sObjectMgr->GetItemTemplate(ranged);
            return t && t->Class == ITEM_CLASS_WEAPON && t->SubClass == ITEM_SUBCLASS_WEAPON_GUN ? SPELL_CREATURE_GUN
                                                                                                   : SPELL_CREATURE_SHOOT;
        }
        // nothing in the ranged slot: what flies is what the attack does - a spear, a hand axe, or a rock
        switch (StatsOrDefault(c).ranged.type)
        {
            case DMG_PIERCING: return SPELL_CREATURE_SPEAR;
            case DMG_SLASHING: return SPELL_CREATURE_AXE;
            default:           return SPELL_CREATURE_THROW;
        }
    }

    bool IsCreatureMissile(uint32 id) { return id >= SPELL_CREATURE_THROW && id <= SPELL_CREATURE_GUN; }

    static char const* SpellName(uint32 id);

    // ------------------------------------------------------------------ buffs that last some fights
    // Bless, Shield of Faith, Haste... live on the fight's Combatant. Between fights they're kept here - on whom, by whom,
    // how many fights are left (BUFF_FIGHTS, counting the one they're cast in or carried into; Death Ward until it's
    // used) - with what each caster is concentrating on. They're handed to the Combatant when that player joins a fight
    // (ApplyPreBuffs, from MakeCombatant) and taken back, a fight fewer, when it ends (CarryBuffs, from Cleanup); a long
    // rest ends them all (ForgetBuffs, from LongRest). A concentration buff lasts while its caster holds that same spell -
    // casting another concentration spell, or losing it in a fight, ends it. Their icons show the fights left.
    constexpr uint8 BUFF_FIGHTS = 3;
    constexpr uint8 UNTIL_REST = 255;
    struct PreBuff { uint32 spell; ObjectGuid caster; uint8 fights; };
    static std::unordered_map<ObjectGuid, std::vector<PreBuff>> sPreBuffs;    // target -> buffs
    static std::unordered_map<ObjectGuid, uint32> sPreConcentration;          // caster -> the buff spell they hold

    // the buff icon each one shows (the fight's status auras), so it's there to see between fights too
    static uint32 PreBuffStatus(uint32 spell)
    {
        switch (spell)
        {
            case SPELL_BLESS:                return STATUS_BLESSED;
            case SPELL_SHIELD_OF_FAITH:      return STATUS_SHIELD_OF_FAITH;
            case SPELL_SANCTUARY:            return STATUS_SANCTUARY;
            case SPELL_HASTE:                return STATUS_HASTED;
            case SPELL_GREATER_INVISIBILITY: return STATUS_INVISIBLE;
            case SPELL_STONESKIN:            return STATUS_STONESKIN;
            case SPELL_HEROISM:              return STATUS_HEROISM;
            case SPELL_DEATH_WARD:           return STATUS_DEATH_WARD;
            default:                         return 0;
        }
    }

    // a status icon between fights, its stack count the fights left (none for "until a long rest")
    static void ShowBuffStatus(Unit* u, uint32 status, uint8 fights)
    {
        if (!u || !status)
            return;
        u->RemoveAurasDueToSpell(status);
        if (Aura* a = u->AddAura(status, u))
            if (fights != UNTIL_REST && fights > 1)
                a->SetStackAmount(fights);
    }

    // every buff a caster's concentration holds up ends (another concentration spell, a long rest)
    static void DropBuffsOf(ObjectGuid caster, uint32 spell)
    {
        for (auto itr = sPreBuffs.begin(); itr != sPreBuffs.end();)
        {
            auto& v = itr->second;
            for (auto b = v.begin(); b != v.end();)
            {
                if (b->caster == caster && b->spell == spell)
                {
                    if (Player* t = ObjectAccessor::FindPlayer(itr->first); t && !CombatantOf(itr->first))
                        t->RemoveAurasDueToSpell(PreBuffStatus(b->spell));
                    b = v.erase(b);
                }
                else
                    ++b;
            }
            itr = v.empty() ? sPreBuffs.erase(itr) : std::next(itr);
        }
    }

    // a concentration spell cast outside a fight: the one held before ends (its buffs - and their icons - with it),
    // this one begins
    static void NotePreConcentration(Player* caster, uint32 spell)
    {
        auto old = sPreConcentration.find(caster->GetGUID());
        if (old != sPreConcentration.end() && old->second != spell)
            DropBuffsOf(caster->GetGUID(), old->second);
        sPreConcentration[caster->GetGUID()] = spell;
        ShowBuffStatus(caster, STATUS_CONCENTRATING, UNTIL_REST);
    }

    // a buff laid on someone (in a fight or out of one): it starts its count afresh
    static void RecordBuff(Player* caster, Unit* target, uint32 spell)
    {
        if (!target || !target->IsPlayer())
            return;
        std::vector<PreBuff>& v = sPreBuffs[target->GetGUID()];
        v.erase(std::remove_if(v.begin(), v.end(), [&](PreBuff const& b) { return b.spell == spell; }), v.end());
        v.push_back({ spell, caster->GetGUID(), spell == SPELL_DEATH_WARD ? UNTIL_REST : BUFF_FIGHTS });
    }

    static void AddPreBuff(Player* caster, Unit* target, uint32 spell)
    {
        if (!target->IsPlayer())
            return;
        if (IsConcentrationSpell(spell))
            NotePreConcentration(caster, spell);         // (first: a switch takes the old icons off)
        RecordBuff(caster, target, spell);
        ShowBuffStatus(target, PreBuffStatus(spell), spell == SPELL_DEATH_WARD ? UNTIL_REST : BUFF_FIGHTS);
    }

    // what a buff cast outside a fight lasts, for its line
    static std::string BuffLasts()
    {
        return Acore::StringFormat(" (for the next {} fights, or until a long rest)", BUFF_FIGHTS);
    }

    void ApplyPreBuffs(Combatant& c)
    {
        if (auto pc = sPreConcentration.find(c.guid); pc != sPreConcentration.end() && !c.concentration)
            c.concentration = pc->second;                // still holding it as the fight starts
        auto itr = sPreBuffs.find(c.guid);
        if (itr == sPreBuffs.end())
            return;
        for (PreBuff const& b : itr->second)
        {
            if (IsConcentrationSpell(b.spell))
            {
                // the caster must still hold it: in the fight already (their Combatant), or about to join (the note)
                Combatant const* by = CombatantOf(b.caster);
                auto note = sPreConcentration.find(b.caster);
                bool held = (by && by->concentration == b.spell) || (note != sPreConcentration.end() && note->second == b.spell) ||
                    (b.caster == c.guid && c.concentration == b.spell);
                if (!held)
                    continue;
            }
            switch (b.spell)
            {
                case SPELL_BLESS:                c.blessedBy = b.caster; break;
                case SPELL_SHIELD_OF_FAITH:      c.faithBy = b.caster; break;
                case SPELL_SANCTUARY:            c.sanctuaryBy = b.caster; break;
                case SPELL_HASTE:                c.hastedBy = b.caster; break;
                case SPELL_GREATER_INVISIBILITY: c.invisibleBy = b.caster; break;
                case SPELL_STONESKIN:            c.stoneskinBy = b.caster; break;
                case SPELL_HEROISM:              c.heroismBy = b.caster; break;
                case SPELL_DEATH_WARD:           c.deathWard = true; break;
                default: break;
            }
        }
    }

    // the fight is over: what's still on each player goes on, a fight fewer; what ended in it (a broken concentration,
    // a used Death Ward, a fall) is gone. Runs after the fight's own icons are cleared, and puts the lasting ones back.
    void CarryBuffs(Encounter& e)
    {
        // first the casters: a buff spell still held stays held between fights; anything else held ends with the fight
        for (Combatant const& c : e.order)
        {
            if (!c.player || c.gone)
                continue;
            if (c.alive && !c.downed && c.concentration && PreBuffStatus(c.concentration) && ConcentrationLive(e, c))
                sPreConcentration[c.guid] = c.concentration;
            else
                sPreConcentration.erase(c.guid);
        }
        for (Combatant const& c : e.order)
        {
            if (!c.player || c.gone)
                continue;
            Player* p = ObjectAccessor::FindPlayer(c.guid);
            std::vector<PreBuff> before;
            if (auto itr = sPreBuffs.find(c.guid); itr != sPreBuffs.end())
            {
                before = std::move(itr->second);
                sPreBuffs.erase(itr);
            }
            std::vector<PreBuff> after;
            auto keep = [&](uint32 spell, ObjectGuid by)
            {
                if (by.IsEmpty())
                    return;
                uint8 left = spell == SPELL_DEATH_WARD ? UNTIL_REST : BUFF_FIGHTS;
                for (PreBuff const& b : before)
                    if (b.spell == spell && (b.caster == by || spell == SPELL_DEATH_WARD))
                        left = b.fights;                 // its count goes on
                if (left != UNTIL_REST)
                {
                    if (left <= 1)
                        return;                          // that was its last fight
                    --left;
                }
                if (IsConcentrationSpell(spell))
                {
                    auto note = sPreConcentration.find(by);
                    if (note == sPreConcentration.end() || note->second != spell)
                        return;                          // its caster let it go
                }
                after.push_back({ spell, by, left });
            };
            if (c.alive && !c.downed)
            {
                keep(SPELL_BLESS, c.blessedBy);
                keep(SPELL_SHIELD_OF_FAITH, c.faithBy);
                keep(SPELL_SANCTUARY, c.sanctuaryBy);
                keep(SPELL_HASTE, c.hastedBy);
                keep(SPELL_GREATER_INVISIBILITY, c.invisibleBy);
                keep(SPELL_STONESKIN, c.stoneskinBy);
                keep(SPELL_HEROISM, c.heroismBy);
                if (c.deathWard)
                {
                    ObjectGuid by = c.guid;
                    for (PreBuff const& b : before)
                        if (b.spell == SPELL_DEATH_WARD)
                            by = b.caster;
                    keep(SPELL_DEATH_WARD, by);
                }
            }
            std::vector<std::string> ended;
            for (PreBuff const& b : before)
                if (std::none_of(after.begin(), after.end(), [&](PreBuff const& a) { return a.spell == b.spell; }) && b.fights == 1)
                    ended.push_back(SpellName(b.spell));
            if (!after.empty())
                sPreBuffs[c.guid] = after;
            if (!p)
                continue;
            for (PreBuff const& b : after)
                ShowBuffStatus(p, PreBuffStatus(b.spell), b.fights);
            if (sPreConcentration.count(c.guid))
                ShowBuffStatus(p, STATUS_CONCENTRATING, UNTIL_REST);
            if (!ended.empty())
            {
                std::string list;
                for (std::size_t i = 0; i < ended.size(); ++i)
                    list += (i ? ", " : "") + ended[i];
                Log(p, Acore::StringFormat("|cffc0c0c0{} wears off - that was its last fight.|r", list));
            }
        }
        // a caster whose buff no longer rests on anyone holds nothing
        for (auto itr = sPreConcentration.begin(); itr != sPreConcentration.end();)
        {
            bool anyone = false;
            for (auto const& [target, buffs] : sPreBuffs)
                for (PreBuff const& b : buffs)
                    if (b.caster == itr->first && b.spell == itr->second)
                        anyone = true;
            if (anyone)
            {
                ++itr;
                continue;
            }
            if (Player* cp = ObjectAccessor::FindPlayer(itr->first); cp && !InCombat(cp))
                cp->RemoveAurasDueToSpell(STATUS_CONCENTRATING);   // (this fight's over; one elsewhere keeps its own)
            itr = sPreConcentration.erase(itr);
        }
    }

    // a long rest: every lasting buff on them ends, and every one their concentration held up on others
    void ForgetBuffs(Player* p)
    {
        if (auto itr = sPreBuffs.find(p->GetGUID()); itr != sPreBuffs.end())
        {
            for (PreBuff const& b : itr->second)
                p->RemoveAurasDueToSpell(PreBuffStatus(b.spell));
            sPreBuffs.erase(itr);
        }
        if (auto note = sPreConcentration.find(p->GetGUID()); note != sPreConcentration.end())
        {
            DropBuffsOf(p->GetGUID(), note->second);
            sPreConcentration.erase(note);
        }
        p->RemoveAurasDueToSpell(STATUS_CONCENTRATING);
    }

    static void ForgetPreConcentration(ObjectGuid caster) { sPreConcentration.erase(caster); }
    void ForgetPreBuffs(ObjectGuid g) { sPreBuffs.erase(g); sPreConcentration.erase(g); }   // (a test bot starts clean)

    // ------------------------------------------------------------------ concentration
    bool IsConcentrationSpell(uint32 id)
    {
        return id == SPELL_HOLD_PERSON || id == SPELL_HEX || id == SPELL_FAERIE_FIRE || id == SPELL_HYPNOTIC_PATTERN ||
            id == SPELL_ENTANGLE || id == SPELL_MOONBEAM || id == SPELL_CALL_LIGHTNING || id == SPELL_BARKSKIN ||
            id == SPELL_WITCH_BOLT || id == SPELL_HEROISM || id == SPELL_CLOUD_OF_DAGGERS || id == SPELL_WEB || id == SPELL_BLUR ||
            id == SPELL_FEAR || id == SPELL_STINKING_CLOUD || id == SPELL_HUNGER_OF_HADAR || id == SPELL_SLEET_STORM ||
            id == SPELL_BLESS || id == SPELL_SHIELD_OF_FAITH || id == SPELL_SPIRIT_GUARDIANS || id == SPELL_CREATE_BONFIRE ||
            id == SPELL_HIDEOUS_LAUGHTER || id == SPELL_BANE || id == SPELL_FLAMING_SPHERE || id == SPELL_RAY_OF_ENFEEBLEMENT ||
            id == SPELL_HASTE || id == SPELL_SLOW || id == SPELL_AURA_OF_VITALITY || id == SPELL_BANISHMENT ||
            id == SPELL_GREATER_INVISIBILITY || id == SPELL_STONESKIN || id == SPELL_BLACK_TENTACLES || id == SPELL_PHANTASMAL_KILLER;
    }

    bool ConcentrationLive(Encounter const& e, Combatant const& caster)
    {
        if (!caster.concentration)
            return false;
        if (caster.concentration == SPELL_HEX || caster.concentration == SPELL_CALL_LIGHTNING || caster.concentration == SPELL_BARKSKIN ||
            caster.concentration == SPELL_BLUR || caster.concentration == SPELL_AURA_OF_VITALITY)
            return true;                         // a hex outlives its target (it can be moved); the storm, bark and blur last
        for (Area const& a : e.areas)            // the lasting areas: Moonbeam, Cloud of Daggers, the clouds and storms
            if (a.spellId == caster.concentration && a.owner == caster.guid)
                return true;
        if (caster.concentration == SPELL_WITCH_BOLT)
        {
            for (Combatant const& o : e.order)
                if (o.guid == caster.witchTarget && o.alive && !o.gone)
                    return true;
            return false;
        }
        for (Combatant const& o : e.order)
            if (!o.gone && o.alive && ((caster.concentration == SPELL_HOLD_PERSON && o.held && o.heldBy == caster.guid) ||
                (caster.concentration == SPELL_FAERIE_FIRE && o.outlined && o.outlinedBy == caster.guid) ||
                (caster.concentration == SPELL_HYPNOTIC_PATTERN && o.entranced && o.entrancedBy == caster.guid) ||
                ((caster.concentration == SPELL_ENTANGLE || caster.concentration == SPELL_WEB) && o.restrained &&
                    o.restrainedBy == caster.guid) ||
                (caster.concentration == SPELL_FEAR && o.afraid && o.afraidBy == caster.guid) ||
                (caster.concentration == SPELL_HEROISM && o.heroismBy == caster.guid) ||
                (caster.concentration == SPELL_BLESS && o.blessedBy == caster.guid) ||
                (caster.concentration == SPELL_SHIELD_OF_FAITH && o.faithBy == caster.guid) ||
                (caster.concentration == SPELL_HIDEOUS_LAUGHTER && o.laughingBy == caster.guid) ||
                (caster.concentration == SPELL_BANE && o.banedBy == caster.guid) ||
                (caster.concentration == SPELL_RAY_OF_ENFEEBLEMENT && o.enfeebledBy == caster.guid) ||
                (caster.concentration == SPELL_HASTE && o.hastedBy == caster.guid) ||
                (caster.concentration == SPELL_SLOW && o.slowBy == caster.guid) ||
                (caster.concentration == SPELL_BANISHMENT && o.banishedBy == caster.guid) ||
                (caster.concentration == SPELL_GREATER_INVISIBILITY && o.invisibleBy == caster.guid) ||
                (caster.concentration == SPELL_STONESKIN && o.stoneskinBy == caster.guid) ||
                (caster.concentration == SPELL_PHANTASMAL_KILLER && o.killerBy == caster.guid)))
                return true;
        return false;
    }

    static char const* SpellName(uint32 id)
    {
        switch (id)
        {
            case SPELL_HOLD_PERSON: return "Hold Person";
            case SPELL_HEX:         return "Hex";
            case SPELL_FAERIE_FIRE: return "Faerie Fire";
            case SPELL_HYPNOTIC_PATTERN: return "Hypnotic Pattern";
            case SPELL_ENTANGLE:    return "Entangle";
            case SPELL_MOONBEAM:    return "Moonbeam";
            case SPELL_CALL_LIGHTNING: return "Call Lightning";
            case SPELL_BARKSKIN:    return "Barkskin";
            case SPELL_WITCH_BOLT:  return "Witch Bolt";
            case SPELL_HEROISM:     return "Heroism";
            case SPELL_CLOUD_OF_DAGGERS: return "Cloud of Daggers";
            case SPELL_WEB:         return "Web";
            case SPELL_BLUR:        return "Blur";
            case SPELL_FEAR:        return "Fear";
            case SPELL_STINKING_CLOUD: return "Stinking Cloud";
            case SPELL_HUNGER_OF_HADAR: return "Hunger of Hadar";
            case SPELL_SLEET_STORM: return "Sleet Storm";
            case SPELL_BLESS:       return "Bless";
            case SPELL_SHIELD_OF_FAITH: return "Shield of Faith";
            case SPELL_SPIRIT_GUARDIANS: return "Spirit Guardians";
            case SPELL_CREATE_BONFIRE: return "Create Bonfire";
            case SPELL_HIDEOUS_LAUGHTER: return "Hideous Laughter";
            case SPELL_BANE:        return "Bane";
            case SPELL_FLAMING_SPHERE: return "Flaming Sphere";
            case SPELL_RAY_OF_ENFEEBLEMENT: return "Ray of Enfeeblement";
            case SPELL_HASTE:       return "Haste";
            case SPELL_SLOW:        return "Slow";
            case SPELL_AURA_OF_VITALITY: return "Aura of Vitality";
            case SPELL_BANISHMENT:  return "Banishment";
            case SPELL_GREATER_INVISIBILITY: return "Greater Invisibility";
            case SPELL_STONESKIN:   return "Stoneskin";
            case SPELL_BLACK_TENTACLES: return "Black Tentacles";
            case SPELL_PHANTASMAL_KILLER: return "Phantasmal Killer";
            default:                return "a spell";
        }
    }

    void EndConcentration(Unit* caster, std::string const& why)
    {
        if (caster)
            ForgetPreConcentration(caster->GetGUID());    // (a buff cast before the fight ends with it, for good)
        Encounter* e = caster ? EncounterOf(caster->GetGUID()) : nullptr;
        Combatant* me = e ? e->Find(caster->GetGUID()) : nullptr;
        if (!me || !me->concentration)
            return;
        uint32 spell = me->concentration;
        bool live = ConcentrationLive(*e, *me);
        me->concentration = 0;
        for (Combatant& o : e->order)
        {
            Unit* u = e->GetUnit(o);
            if (spell == SPELL_HOLD_PERSON && o.heldBy == me->guid)
            {
                if (o.held && u)
                    u->SetUInt32Value(UNIT_NPC_EMOTESTATE, 0);
                o.held = false;
                o.heldBy.Clear();
            }
            if (spell == SPELL_FAERIE_FIRE && o.outlinedBy == me->guid)
            {
                o.outlined = false;
                o.outlinedBy.Clear();
            }
            if (spell == SPELL_HYPNOTIC_PATTERN && o.entrancedBy == me->guid)
            {
                o.entranced = false;
                o.entrancedBy.Clear();
            }
            if ((spell == SPELL_ENTANGLE || spell == SPELL_WEB || spell == SPELL_BLACK_TENTACLES) && o.restrainedBy == me->guid)
            {
                o.restrained = false;
                o.restrainedBy.Clear();
            }
            if (spell == SPELL_FEAR && o.afraidBy == me->guid)
            {
                o.afraid = false;
                o.afraidBy.Clear();
            }
            if (spell == SPELL_HEROISM && o.heroismBy == me->guid)
                o.heroismBy.Clear();
            if (spell == SPELL_BLESS && o.blessedBy == me->guid)
                o.blessedBy.Clear();
            if (spell == SPELL_SHIELD_OF_FAITH && o.faithBy == me->guid)
                o.faithBy.Clear();
            if (spell == SPELL_HIDEOUS_LAUGHTER && o.laughingBy == me->guid)
                o.laughingBy.Clear();            // (still on the ground: getting up is its next turn)
            if (spell == SPELL_BANE && o.banedBy == me->guid)
                o.banedBy.Clear();
            if (spell == SPELL_RAY_OF_ENFEEBLEMENT && o.enfeebledBy == me->guid)
                o.enfeebledBy.Clear();
            if (spell == SPELL_SLOW && o.slowBy == me->guid)
                o.slowBy.Clear();
            if (spell == SPELL_BANISHMENT && o.banishedBy == me->guid)
            {
                o.banishedBy.Clear();
                o.banishLeft = 0;
                if (o.alive && !o.gone)
                    Narrate(caster, u, Acore::StringFormat("   {} is back.", o.name));
            }
            if (spell == SPELL_GREATER_INVISIBILITY && o.invisibleBy == me->guid)
                o.invisibleBy.Clear();
            if (spell == SPELL_STONESKIN && o.stoneskinBy == me->guid)
                o.stoneskinBy.Clear();
            if (spell == SPELL_PHANTASMAL_KILLER && o.killerBy == me->guid)
            {
                o.killerBy.Clear();
                if (o.afraidBy == me->guid)
                {
                    o.afraid = false;
                    o.afraidBy.Clear();
                }
            }
            if (spell == SPELL_HASTE && o.hastedBy == me->guid)
            {
                o.hastedBy.Clear();
                if (o.alive && !o.gone)
                {
                    o.lethargic = true;          // a wave of lethargy: its next turn is lost
                    Narrate(caster, u, Acore::StringFormat("   The haste leaves {}: a wave of lethargy - they lose their next turn.", o.name));
                }
            }
            if (spell == SPELL_HEX && o.hexedBy == me->guid)
            {
                o.hexedBy.Clear();
                if (u)
                    u->RemoveAurasDueToSpell(SPELL_HEX_AURA);
            }
        }
        if (spell == SPELL_HEX)
            me->hexFree = false;
        e->areas.erase(std::remove_if(e->areas.begin(), e->areas.end(), [&](Area const& a)
            { return a.spellId == spell && a.owner == me->guid; }), e->areas.end());   // its lasting area goes with it
        if (spell == SPELL_WITCH_BOLT)
            me->witchTarget.Clear();
        if (live)
        {
            Narrate(caster, nullptr, Acore::StringFormat("   |cffb48cff{} loses concentration: {} ends{}.|r", me->name, SpellName(spell), why));
            if (Player* cp = caster->ToPlayer())
                Send(cp, Acore::StringFormat("CB^{}^{}", SpellName(spell), why));
        }
        PushOrder(*e);
    }

    void ConcentrationCheck(Unit* p, int damage, Unit* attacker)
    {
        Encounter* e = p && p->IsAlive() && damage > 0 ? EncounterOf(p->GetGUID()) : nullptr;
        Combatant* me = e ? e->Find(p->GetGUID()) : nullptr;
        if (!me || !me->concentration)
            return;
        if (!ConcentrationLive(*e, *me))
        {
            me->concentration = 0;               // nobody left under it: nothing to hold on to
            PushOrder(*e);
            return;
        }
        int dc = std::max(10, damage / 2);
        if (!SavingThrow(attacker ? attacker : p, p, CON, dc, false, Acore::StringFormat("Concentration ({})", SpellName(me->concentration)),
            false, p->IsPlayer() && HasFeat(p->ToPlayer(), "War Caster")))
            EndConcentration(p, "");
    }

    // a legendary action: one swing (or shot) out of turn, resolved on the spot
    void CreatureLegendaryAttack(Creature* c, Unit* target, bool ranged)
    {
        if (!c || !target || !target->IsAlive())
            return;
        CreatureStats const& s = StatsOrDefault(c);
        Attack const& a = ranged ? s.ranged : s.melee;
        c->SetFacingToObject(target);
        c->HandleEmoteCommand(c->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID) ? EMOTE_ONESHOT_ATTACK1H : EMOTE_ONESHOT_ATTACK_UNARMED);
        AttackRoll(c, target, "Legendary Action (" + a.name + ")", a.bonus, a.dice, a.type, nullptr, !ranged, true);
    }

    void CreatureAttack(Creature* c, Unit* target, bool ranged, bool opportunity)
    {
        if (!c || !target || !target->IsAlive())
            return;
        CreatureStats const& s = StatsOrDefault(c);
        c->SetFacingToObject(target);
        if (ranged && !opportunity)
        {
            // the missile carries the attack; the roll happens when it lands (ResolveHit)
            c->CastSpell(target, CreatureMissile(c), true);
            return;
        }
        Attack const& a = s.melee;
        if (opportunity)                     // reactions swing on the spot (turn attacks wind up in the engine)
            c->HandleEmoteCommand(c->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID) ? EMOTE_ONESHOT_ATTACK1H : EMOTE_ONESHOT_ATTACK_UNARMED);
        AttackRoll(c, target, opportunity ? "Opportunity Attack (" + a.name + ")" : a.name, a.bonus, a.dice, a.type, nullptr, true, true);
    }

    void PrepareCreatureAttack(Creature* c, Unit* target, bool ranged)
    {
        if (!c)
            return;
        sPending.erase(c->GetGUID());
        if (!target || !target->IsAlive())
            return;
        CreatureStats const& s = StatsOrDefault(c);
        Attack const& a = ranged ? s.ranged : s.melee;
        SpellInfo const* throwSpell = ranged ? sSpellMgr->GetSpellInfo(CreatureMissile(c)) : nullptr;
        AttackRoll(c, target, a.name, a.bonus, a.dice, a.type, throwSpell, !ranged, !ranged, nullptr, true);
    }

    bool HasPendingAttack(Unit* attacker) { return attacker && sPending.count(attacker->GetGUID()); }

    void ApplyPendingAttack(Unit* attacker)
    {
        auto itr = attacker ? sPending.find(attacker->GetGUID()) : sPending.end();
        if (itr == sPending.end())
            return;
        PendingAttack pa = itr->second;
        sPending.erase(itr);
        Unit* target = ObjectAccessor::GetUnit(*attacker, pa.target);
        if (!target || !target->IsAlive())
            return;
        SpellInfo const* throwSpell = pa.melee ? nullptr : sSpellMgr->GetSpellInfo(CreatureMissile(attacker->ToCreature()));
        if (!pa.hit)
        {
            // a player who isn't hit visibly gets out of the way ("Dodge" over their head, the dodge animation)
            bool dodge = target->IsPlayer();
            if (pa.melee || !throwSpell)
                attacker->SendAttackStateUpdate(HITINFO_MISS, target, 1, SPELL_SCHOOL_MASK_NORMAL, 0, 0, 0,
                    dodge ? VICTIMSTATE_DODGE : VICTIMSTATE_INTACT, 0);
            else
                attacker->SendSpellMiss(target, throwSpell->Id, dodge ? SPELL_MISS_DODGE : SPELL_MISS_MISS);
            if (dodge)
                target->HandleEmoteCommand(EMOTE_ONESHOT_DODGE);
            return;
        }
        DamageCtx d;
        d.attacker = attacker;
        d.victim = target;
        d.amount = pa.amount;
        d.type = pa.type;
        d.spell = throwSpell;
        d.crit = pa.crit;
        d.melee = pa.melee;
        ApplyDamage(d);
        if (pa.melee)
        {
            VenomRider(attacker, target);
            TrickOnHit(attacker, target);
        }
    }

    // ------------------------------------------------------------------ resolution
    // the other side's combatants within r of a spot (a player's foes are the creatures; a creature's, the players still
    // on their feet)
    static std::vector<Unit*> FoesAt(Unit* caster, Position const& at, float r)
    {
        std::vector<Unit*> out;
        bool mine = caster->IsPlayer();
        if (Encounter* e = EncounterOf(caster->GetGUID()))
            for (Combatant const& o : e->order)
                if (o.player != mine && !o.gone && o.alive && !o.downed && o.banishedBy.IsEmpty())
                    if (Unit* u = e->GetUnit(o); u && u->IsAlive() && InArea(u, at, r))
                        out.push_back(u);
        return out;
    }

    // one save, two kinds of damage, half of each on a success (Ice Storm); true when it saves
    static bool SaveTwoDamages(Unit* caster, Unit* target, SpellInfo const* spell, Ability a, Dice d1, DmgType t1, Dice d2, DmgType t2,
        std::string const& what)
    {
        int dc = caster->IsPlayer() ? SpellSaveDC(caster->ToPlayer()) : (caster->ToCreature() ?
            (sCreatureScrollDc ? sCreatureScrollDc : CreatureSpellDC(caster->ToCreature())) : 12);
        bool saved = SavingThrow(caster, target, a, dc, true, what);
        for (auto const& [dice, type] : { std::make_pair(d1, t1), std::make_pair(d2, t2) })
        {
            if (!target->IsAlive())
                break;
            std::string detail;
            int dmg = dice.Roll(false, detail);
            if (saved)
                dmg /= 2;
            Narrate(caster, target, Acore::StringFormat("   {} takes {} = |cffffffff{}|r {}{}", Who(target), detail, dmg, DmgTypeNames[type],
                saved ? " (halved)" : ""));
            DamageCtx d;
            d.attacker = caster;
            d.victim = target;
            d.amount = dmg;
            d.type = type;
            d.spell = spell;
            ApplyDamage(d);
        }
        return saved;
    }

    // an attack roll with nothing to deal (Ray of Enfeeblement): true on a hit
    static bool SpellAttackHits(Unit* attacker, Unit* target, std::string const& what, int bonus)
    {
        std::string why;
        int adv = AttackAdv(attacker, target, false, why);
        D20Result r = RollD20(bonus, adv);
        int ac = ArmorClass(target);
        bool hit = r.natural == 20 || (r.natural != 1 && r.total >= ac);
        SendRoll(attacker, target, Acore::StringFormat("RA^{}^{}^{}^{}^{}^{}^{}^0^Force^{}^{}^0^0^", Clean(attacker->GetName()),
            Clean(target->GetName()), Clean(what), r.natural, bonus, ac, hit ? 1 : (r.natural == 1 ? -1 : 0), adv, attacker->IsPlayer() ? 1 : 0));
        Narrate(attacker, target, Acore::StringFormat("{} {} -> {}: {} vs AC {}{}  {}", Who(attacker), what, Who(target), r.text, ac,
            why.empty() ? "" : " (" + why.substr(1, why.size() - 2) + ")", hit ? "|cff40ff40HIT|r" : "|cffaaaaaaMISS|r"));
        return hit;
    }

    // Revivify: a friend who fell in this fight (a corpse, their spirit still with it)
    static bool RevivifyTarget(Player* p, Unit* t)
    {
        Player* tp = t ? t->ToPlayer() : nullptr;
        if (!tp || tp == p || tp->IsAlive() || tp->HasPlayerFlag(PLAYER_FLAGS_GHOST))   // (released: gone to Brother Marrow)
            return false;
        Encounter* e = EncounterOf(p->GetGUID());
        Combatant* tc = e ? e->Find(tp->GetGUID()) : nullptr;
        return tc && !tc->alive && !tc->gone;
    }

    // ---------------------------------------------------------------- lines and cones, laid toward a spot
    // the creatures in a cone from the caster: within its reach (the body touching it, as every area) and inside its 60
    // degrees about the direction it's aimed (the rangefinder's template)
    static std::vector<Unit*> InCone(Player* p, float ang, float r)
    {
        std::vector<Unit*> out;
        if (Encounter* e = EncounterOf(p->GetGUID()))
            for (Combatant const& c : e->order)
                if (!c.gone && c.alive && !c.player)
                    if (Unit* u = e->GetUnit(c); u && u->IsAlive() && InArea(u, p->GetPosition(), r))
                    {
                        float d = Position::NormalizeOrientation(p->GetAngle(u) - ang + float(M_PI)) - float(M_PI);
                        if (std::fabs(d) <= float(M_PI) / 6.f || p->GetExactDist2d(u) <= AreaEdge(u))
                            out.push_back(u);
                    }
        return out;
    }

    static void LightningLine(Player* p, float ang, SpellInfo const* spell, Unit* target);

    // ---------------------------------------------------------------- Magic Missile and Scorching Ray, a dart (a ray) at a time
    // In a fight, on your turn, each cast sends one: the first pays (Action, slot), each recast that turn is one more, free,
    // at any target - BG3's split, one click at a time. End Turn, or any other action, sends what's left at the last one's
    // target. Out of a fight, or from a scroll or wand, they all go at once.
    // What each cast in flight carries (its missile lands after the cast's bookkeeping): how many, and which number the first
    // of them is (the first of the spell gets Empowered Evocation's bonus)
    struct DartShot { int n = 0; int first = 1; };
    static std::map<std::pair<ObjectGuid, uint32>, std::deque<DartShot>> sDartsInFlight;

    static bool IsVolley(uint32 id) { return id == SPELL_MAGIC_MISSILE || id == SPELL_SCORCHING_RAY || id == SPELL_ELDRITCH_BLAST; }

    // three darts (one more a slot level above 1st); three rays (one more a slot level above 2nd); a beam per cantrip die
    static int VolleyOf(Player* p, uint32 id)
    {
        if (id == SPELL_ELDRITCH_BLAST)
            return CantripDice(p);
        return id == SPELL_SCORCHING_RAY ? 1 + CastLevel(p, id, 2) : 2 + CastLevel(p, SPELL_MAGIC_MISSILE, 1);
    }

    // a free one: the volley under way this turn is this spell's
    static bool FreeVolley(Player* p, uint32 id, bool fromItem)
    {
        Combatant* me = CombatantOf(p->GetGUID());
        return !fromItem && me && me->dartsLeft > 0 && me->dartSpell == id && IsTurnOf(p);
    }

    static void FireDarts(Player* p, Unit* target, SpellInfo const* spell, int n, int first, int total)
    {
        bool rays = spell->Id == SPELL_SCORCHING_RAY;
        for (int i = 0; i < n && target->IsAlive(); ++i)
        {
            int no = first + i;
            if (spell->Id == SPELL_ELDRITCH_BLAST)   // each beam its own attack; Agonizing Blast adds CHA, Searing Blast 2 more
            {
                int bonus = (HasInvocation(p, "Agonizing Blast") ? AbilityMod(p, CHA) : 0) + (HasInvocation(p, "Searing Blast") ? 2 : 0);
                AttackRoll(p, target, total > 1 ? Acore::StringFormat("Eldritch Blast ({} of {})", no, total) : "Eldritch Blast",
                    SpellAttackBonus(p), Dice{ 1, 10, bonus }, DMG_FORCE, spell, false, false);
                continue;
            }
            if (rays)                            // each ray its own spell attack, 2d6 Fire
            {
                AttackRoll(p, target, Acore::StringFormat("Scorching Ray ({} of {})", no, total), SpellAttackBonus(p),
                    Dice{ 2, 6, no == 1 ? EvocationBonus(p) : 0 }, DMG_FIRE, spell, false, false);
                continue;
            }
            std::string detail;
            int dmg = Dice{ 1, 4, 1 + (no == 1 ? EvocationBonus(p) : 0) }.Roll(false, detail);
            Narrate(p, target, Acore::StringFormat("   dart {} of {} -> {}: {} = |cffffffff{}|r Force", no, total, Who(target),
                detail, dmg));
            DamageCtx d;
            d.attacker = p;
            d.victim = target;
            d.amount = dmg;
            d.type = DMG_FORCE;
            d.spell = spell;
            ApplyDamage(d);
        }
    }

    // before the cast's effects: one (in a fight, on your turn, cast from memory) or all of them. True if it's a free one
    static bool TakeDart(Player* p, uint32 id, Unit* target, bool fromItem, int& looks)
    {
        Combatant* me = CombatantOf(p->GetGUID());
        int total = VolleyOf(p, id);
        auto& q = sDartsInFlight[{ p->GetGUID(), id }];
        if (fromItem || !me || !IsTurnOf(p))
        {
            q.push_back({ total, 1 });
            looks = total - 1;
            return false;
        }
        looks = 0;
        bool free = FreeVolley(p, id, fromItem);
        if (free)
            q.push_back({ 1, total - me->dartsLeft-- + 1 });
        else
        {
            q.push_back({ 1, 1 });
            me->dartsLeft = total - 1;
            me->dartSpell = id;
        }
        if (target)
            me->dartAt = target->GetGUID();
        return free;
    }

    void FlushDarts(Player* p)
    {
        Combatant* me = p ? CombatantOf(p->GetGUID()) : nullptr;
        if (!me || me->dartsLeft <= 0)
            return;
        uint32 id = me->dartSpell ? me->dartSpell : SPELL_MAGIC_MISSILE;
        bool rays = id == SPELL_SCORCHING_RAY;
        int n = me->dartsLeft, total = VolleyOf(p, id);
        me->dartsLeft = 0;
        Unit* t = ObjectAccessor::GetUnit(*p, me->dartAt);
        SpellInfo const* si = sSpellMgr->GetSpellInfo(id);
        char const* what = id == SPELL_ELDRITCH_BLAST ? (n == 1 ? "beam" : "beams") : rays ? (n == 1 ? "ray" : "rays") :
            (n == 1 ? "dart" : "darts");
        if (!t || !t->IsAlive() || !CombatantOf(t->GetGUID()) || !si)
        {
            Narrate(p, nullptr, Acore::StringFormat("{}'s last {} {} fade{} - nothing left to strike.", Who(p), n, what,
                n == 1 ? "s" : ""));
            PushEconomy(p);
            return;
        }
        Narrate(p, t, Acore::StringFormat("{}'s last {} {} fly at {}.", Who(p), n, what, Who(t)));
        for (int k = 0; k < n; ++k)
            p->m_Events.AddEventAtOffset([p, g = t->GetGUID(), look = rays ? SPELL_VIS_RAY : id == SPELL_ELDRITCH_BLAST ?
                SPELL_VIS_EB_BEAM : SPELL_VIS_DART]()
            {
                if (Unit* u = ObjectAccessor::GetUnit(*p, g))
                    p->CastSpell(u, look, true);
            }, Milliseconds(k * 170 + 1));
        FireDarts(p, t, si, n, total - n + 1, total);
        PushEconomy(p);
    }

    // Lightning Bolt: a 30 m line 1.5 m wide (5e's 100 by 5 feet) from the caster, the way it's aimed: everything whose
    // body touches it saves (the rangefinder draws the same strip)
    static void LightningLine(Player* p, float ang, SpellInfo const* spell, Unit* target)
    {
        float sx = p->GetPositionX(), sy = p->GetPositionY();
        std::vector<Unit*> caught;
        if (Encounter* e = EncounterOf(p->GetGUID()))
        {
            for (Combatant const& c : e->order)
                if (!c.gone && c.alive && !c.player)
                    if (Unit* u = e->GetUnit(c))
                    {
                        float dx = u->GetPositionX() - sx, dy = u->GetPositionY() - sy;
                        float along = dx * std::cos(ang) + dy * std::sin(ang);
                        float off = std::fabs(-dx * std::sin(ang) + dy * std::cos(ang));
                        if (u->IsAlive() && along >= -AreaEdge(u) && along <= 30.f + AreaEdge(u) && off <= 0.75f + AreaEdge(u))
                            caught.push_back(u);
                    }
        }
        else if (target && target->IsAlive())
            caught.push_back(target);
        Narrate(p, target, Acore::StringFormat("{} Lightning Bolt: a 30 m line - {} caught.", Who(p), caught.size()));
        // the look: a beam the whole 30 m (to a wall, if one's nearer), drawn to a mark left at its end for a moment,
        // and a blast on each creature in it
        {
            Position end = p->GetFirstCollisionPosition(30.f, ang - p->GetOrientation());
            end.m_positionZ += 1.2f;
            if (TempSummon* mark = p->GetMap()->SummonCreature(NPC_BOLT_END, end, nullptr, 3000))
            {
                mark->SetFaction(35);
                mark->SetReactState(REACT_PASSIVE);
                p->CastSpell(mark, SPELL_VIS_BOLT_BEAM, true);
            }
            for (Unit* u : caught)
                p->CastSpell(u, SPELL_VIS_BOLT_HIT, true);
        }
        for (Unit* u : caught)
            SaveForDamage(p, u, spell, DEX, Dice{ 5 + CastLevel(p, spell->Id, 3), 6, EvocationBonus(p) }, DMG_LIGHTNING, true,
                "Lightning Bolt");
    }

    void ResolveHit(Unit* caster, Unit* target, SpellInfo const* spell)
    {
        if (!caster || !target || !spell)
            return;
        uint32 id = spell->Id;

        if (Creature* c = caster->ToCreature())
        {
            if (IsCreatureMissile(id))
            {
                if (sPending.count(c->GetGUID()))
                    ApplyPendingAttack(c);
                else
                {
                    Attack const& a = StatsOrDefault(c).ranged;
                    AttackRoll(c, target, a.name, a.bonus, a.dice, a.type, spell, false, false);
                }
            }
            return;
        }
        Player* p = caster->ToPlayer();
        if (p && id == SPELL_HEROISM)
        {
            // the target, and the nearest friend within 18 m for each slot level above 1st
            std::vector<Player*> who;
            if (Player* tp = target->ToPlayer())
                who.push_back(tp);
            std::vector<Player*> others;
            p->GetMap()->DoForAllPlayers([&](Player* o)
            {
                if (o != target && o->IsAlive() && o->GetExactDist(p) <= 18.f)
                    others.push_back(o);
            });
            std::sort(others.begin(), others.end(), [p](Player* x, Player* y) { return x->GetExactDist(p) < y->GetExactDist(p); });
            for (Player* o : others)
                if (int(who.size()) < CastLevel(p, id, 1))
                    who.push_back(o);
            for (Player* o : who)
            {
                if (Combatant* hc = CombatantOf(o->GetGUID()))
                {
                    hc->heroismBy = p->GetGUID();
                    RecordBuff(p, o, id);
                }
                else
                    AddPreBuff(p, o, id);        // (before a fight: it lasts BUFF_FIGHTS fights)
                Narrate(p, o, Acore::StringFormat("{} fills {} with courage: temporary hit points at the start of each of their turns{}.",
                    Who(p), Who(o), CombatantOf(o->GetGUID()) ? "" : BuffLasts()));
            }
            return;
        }
        if (p && (id == SPELL_SHIELD_OF_FAITH || id == SPELL_LESSER_RESTORATION))
        {
            if (Combatant* tc = CombatantOf(target->GetGUID()))
            {
                if (id == SPELL_SHIELD_OF_FAITH)
                {
                    tc->faithBy = p->GetGUID();
                    RecordBuff(p, target, id);
                }
                else
                    tc->poisoned = 0;
            }
            else if (id == SPELL_SHIELD_OF_FAITH)
                AddPreBuff(p, target, id);
            Narrate(p, target, id == SPELL_SHIELD_OF_FAITH ? Acore::StringFormat("{} wraps {} in a shimmering field: +2 Armour Class{}.",
                Who(p), Who(target), CombatantOf(target->GetGUID()) ? "" : BuffLasts()) :
                Acore::StringFormat("{} cleanses {}: no longer Poisoned.", Who(p), Who(target)));
            if (Encounter* e = EncounterOf(target->GetGUID()))
                PushOrder(*e);
            return;
        }
        if (p && (id == SPELL_BLESS || id == SPELL_AID))
        {
            // the target and the two allies nearest the caster within 9 m (the caster among them)
            std::vector<Player*> who;
            if (Player* tp = target->ToPlayer())
                who.push_back(tp);
            std::vector<Player*> others;
            p->GetMap()->DoForAllPlayers([&](Player* o)
            {
                if (o->IsAlive() && o->GetExactDist(p) <= 9.f && std::find(who.begin(), who.end(), o) == who.end())
                    others.push_back(o);
            });
            std::sort(others.begin(), others.end(), [p](Player* x, Player* y) { return x->GetExactDist(p) < y->GetExactDist(p); });
            for (Player* o : others)
                if (who.size() < 3 + (id == SPELL_BLESS ? CastLevel(p, id, 1) - 1 : 0))   // Bless: one more a slot level above 1st
                    who.push_back(o);
            int aid = 5 * (CastLevel(p, SPELL_AID, 2) - 1);       // Aid: +5 a slot level above 2nd
            for (Player* o : who)
            {
                if (id == SPELL_BLESS)
                {
                    Combatant* oc = CombatantOf(o->GetGUID());
                    if (oc)
                    {
                        oc->blessedBy = p->GetGUID();
                        RecordBuff(p, o, id);
                    }
                    else
                        AddPreBuff(p, o, id);    // (before a fight: it lasts BUFF_FIGHTS fights)
                    Narrate(p, o, Acore::StringFormat("   {} is blessed: +1d4 on attacks and saves that would fall short{}.", Who(o),
                        oc ? std::string() : BuffLasts()));
                }
                else
                {
                    ApplyHeal(p, o, aid + HealBonus(p, CastLevel(p, id, 2)), spell);
                    Sheet& os = GetSheet(o);
                    os.tempHp = std::max(os.tempHp, aid);
                    PushSheet(o);
                    Narrate(p, o, Acore::StringFormat("   {} is bolstered: healed {} and {} temporary hit points.", Who(o),
                        aid + HealBonus(p, CastLevel(p, id, 2)), aid));
                }
            }
            return;
        }
        if (p && (id == SPELL_HEALING_WORD || id == SPELL_CURE_WOUNDS))
        {
            int lvl = CastLevel(p, spell->Id, 1);
            int mod = CastingMod(p) + HealBonus(p, lvl);
            std::string detail;
            int amount = std::max(1, Dice{ lvl, id == SPELL_HEALING_WORD ? 4 : 8, mod }.Roll(false, detail));
            if (target != p && IsSubclass(p, "Life") && ClassLevel(p, CLASS_CLERIC) >= 6)
                ApplyHeal(p, p, 2 + lvl, spell);     // Blessed Healer
            Narrate(p, target, Acore::StringFormat("{} {} -> {}: {} = |cff80ff80{}|r hit points", Who(p),
                id == SPELL_HEALING_WORD ? "Healing Word" : "Cure Wounds", Who(target), detail, amount));
            ApplyHeal(p, target, amount, spell);
            return;
        }
        if (p && id == SPELL_SANCTUARY)
        {
            Combatant* tc = CombatantOf(target->GetGUID());
            if (tc)
            {
                tc->sanctuaryBy = p->GetGUID();
                RecordBuff(p, target, id);
            }
            else
                AddPreBuff(p, target, id);
            Narrate(p, target, Acore::StringFormat("{} wards {} with |cfffff0c0Sanctuary|r: a foe that would attack them must first make a "
                "Wisdom save, or turn elsewhere. It ends if they attack or turn a spell on a foe.{}", Who(p), Who(target),
                tc ? std::string() : BuffLasts() + "."));
            if (Encounter* e = EncounterOf(target->GetGUID()))
                PushOrder(*e);
            return;
        }
        if (p && id == SPELL_HASTE)
        {
            if (Combatant* tc = CombatantOf(target->GetGUID()))
            {
                tc->hastedBy = p->GetGUID();
                RecordBuff(p, target, id);
                if (target == p && IsTurnOf(p))
                {
                    tc->moveMax *= 2.f;              // this turn too
                    if (tc->moved < tc->moveMax)
                        SetRooted(p, false);
                    PushEconomy(p);
                }
                Narrate(p, target, Acore::StringFormat("{} hastes {}: +2 Armour Class, double speed, advantage on DEX saves, and one more "
                    "swing in the Attack action. When it ends, a wave of lethargy costs them a turn.", Who(p), Who(target)));
                if (Encounter* e = EncounterOf(target->GetGUID()))
                    PushOrder(*e);
            }
            else
            {
                AddPreBuff(p, target, id);       // (before a fight: it lasts BUFF_FIGHTS fights)
                Narrate(p, target, Acore::StringFormat("{} hastes {}: +2 Armour Class, double speed, advantage on DEX saves, and one more "
                    "swing in the Attack action{}.", Who(p), Who(target), BuffLasts()));
            }
            return;
        }
        if (p && id == SPELL_AURA_OF_VITALITY)
        {
            std::string detail;
            int amount = std::max(1, Dice{ 2, 6, HealBonus(p, 3) }.Roll(false, detail));
            Narrate(p, target, Acore::StringFormat("{} Aura of Vitality -> {}: {} = |cff80ff80{}|r hit points (again on a later turn: a "
                "Bonus Action, no slot, while you concentrate)", Who(p), Who(target), detail, amount));
            ApplyHeal(p, target, amount, spell);
            return;
        }
        if (p && id == SPELL_REVIVIFY)
        {
            Player* tp = target->ToPlayer();
            if (!RevivifyTarget(p, target) || !tp)
                return;
            Combatant* tc = CombatantOf(tp->GetGUID());
            tp->RemoveAurasDueToSpell(SPELL_FALLEN);
            tp->ResurrectPlayer(0.01f);
            tp->SpawnCorpseBones();
            tp->SetHealth(1);
            if (tc)
            {
                tc->alive = true;
                tc->downed = tc->stable = false;
                tc->saveOk = tc->saveFail = 0;
                tc->prone = false;
            }
            Narrate(p, tp, Acore::StringFormat("{} speaks the words of |cfffff0c0Revivify|r: {} gasps back to life with 1 hit point.",
                Who(p), Who(tp)));
            PushSheet(tp);
            if (Encounter* e = EncounterOf(p->GetGUID()))
                PushOrder(*e);
            return;
        }
        if (p && (id == SPELL_GREATER_INVISIBILITY || id == SPELL_STONESKIN || id == SPELL_DEATH_WARD))
        {
            if (Combatant* tc = CombatantOf(target->GetGUID()))
            {
                if (id == SPELL_GREATER_INVISIBILITY)
                    tc->invisibleBy = p->GetGUID();
                else if (id == SPELL_STONESKIN)
                    tc->stoneskinBy = p->GetGUID();
                else
                    tc->deathWard = true;
                RecordBuff(p, target, id);
                Narrate(p, target, Acore::StringFormat(id == SPELL_GREATER_INVISIBILITY ? "{} turns {} |cffc0c0ffinvisible|r: their attacks "
                    "have advantage, attacks on them disadvantage." : id == SPELL_STONESKIN ? "{} hardens {}'s skin to stone: bludgeoning, "
                    "piercing and slashing damage halved." : "{} lays a |cfffff0c0Death Ward|r on {}: the first blow that would drop them "
                    "leaves them standing at 1 hit point.", Who(p), Who(target)));
                if (Encounter* e = EncounterOf(target->GetGUID()))
                    PushOrder(*e);
            }
            else
            {
                AddPreBuff(p, target, id);       // (before a fight: it lasts BUFF_FIGHTS fights; Death Ward until a long rest)
                Narrate(p, target, Acore::StringFormat(id == SPELL_GREATER_INVISIBILITY ? "{} turns {} |cffc0c0ffinvisible|r{}." :
                    id == SPELL_STONESKIN ? "{} hardens {}'s skin to stone{}: bludgeoning, piercing and slashing damage halved." :
                    "{} lays a |cfffff0c0Death Ward|r on {}{}: the first blow in a fight that would drop them leaves them standing at "
                    "1 hit point.", Who(p), Who(target), id == SPELL_DEATH_WARD ? std::string(" until it's used or a long rest") : BuffLasts()));
            }
            return;
        }
        if (p && id == SPELL_DISPEL_MAGIC)
        {
            Combatant* tc = CombatantOf(target->GetGUID());
            if (!tc)
                return;
            std::vector<std::string> ended;
            if (tc->player)
            {
                // a friend: the spells laid on them end
                if (tc->held && !tc->heldBy.IsEmpty())
                {
                    tc->held = false;
                    tc->heldBy.Clear();
                    ended.push_back("Held");
                }
                if (tc->restrained && !tc->restrainedBy.IsEmpty())
                {
                    tc->restrained = false;
                    tc->restrainedBy.Clear();
                    ended.push_back("Restrained");
                }
                if (tc->afraid)
                {
                    tc->afraid = false;
                    tc->afraidBy.Clear();
                    ended.push_back("Frightened");
                }
                if (tc->entranced || tc->asleep)
                {
                    if (tc->asleep)
                        target->SetStandState(UNIT_STAND_STATE_STAND);
                    tc->entranced = tc->asleep = false;
                    tc->entrancedBy.Clear();
                    ended.push_back("the enchantment");
                }
                if (tc->blinded)
                {
                    tc->blinded = tc->blindSave = false;
                    tc->blindedBy.Clear();
                    ended.push_back("Blinded");
                }
                if (!tc->laughingBy.IsEmpty())
                {
                    tc->laughingBy.Clear();
                    ended.push_back("the laughter");
                }
                if (tc->commanded)
                {
                    tc->commanded = false;
                    ended.push_back("the command");
                }
                if (!tc->killerBy.IsEmpty())
                {
                    tc->killerBy.Clear();
                    tc->afraid = false;
                    tc->afraidBy.Clear();
                    ended.push_back("the nightmare");
                }
                if (!tc->banishedBy.IsEmpty())
                {
                    tc->banishedBy.Clear();
                    tc->banishLeft = 0;
                    ended.push_back("the banishment");
                }
                for (ObjectGuid* g : { &tc->banedBy, &tc->slowBy, &tc->enfeebledBy, &tc->outlinedBy })
                    if (!g->IsEmpty())
                    {
                        g->Clear();
                        ended.push_back("a curse");
                    }
                tc->outlined = false;
            }
            else
            {
                // a foe: the spell it holds, and the spells on it
                if (tc->concentration)
                {
                    ended.push_back(SpellName(tc->concentration));
                    EndConcentration(target, " - dispelled");
                }
                if (tc->images)
                {
                    tc->images = 0;
                    ended.push_back("Mirror Image");
                }
                if (tc->fireShield || tc->deathWard)
                {
                    tc->fireShield = tc->deathWard = false;
                    ended.push_back("a ward");
                }
                for (ObjectGuid* g : { &tc->blessedBy, &tc->faithBy, &tc->hastedBy, &tc->sanctuaryBy, &tc->invisibleBy, &tc->stoneskinBy })
                    if (!g->IsEmpty())
                    {
                        g->Clear();
                        ended.push_back("a blessing");
                    }
                tc->bladeWard = false;
            }
            std::string list;
            for (std::string const& n : ended)
                list += (list.empty() ? "" : ", ") + n;
            Narrate(p, target, ended.empty() ? Acore::StringFormat("{} Dispel Magic on {}: nothing there to unravel.", Who(p), Who(target))
                : Acore::StringFormat("{} Dispel Magic on {}: |cffd080ff{}|r unravelled.", Who(p), Who(target), list));
            if (Encounter* e = EncounterOf(target->GetGUID()))
                PushOrder(*e);
            return;
        }
        if (!p || target == caster)
            return;
        int atk = SpellAttackBonus(p);
        int cd = CantripDice(p);
        sCurSpell = id;

        switch (id)
        {
            case SPELL_ATTACK:
                WeaponAttack(p, target, spell, false);
                break;
            case SPELL_RANGED_ATTACK:
                PlayerRangedAttack(p, target, spell);
                break;
            case SPELL_THROW:
                PlayerThrowAttack(p, target, spell);
                break;
            case SPELL_OFFHAND_ATTACK:
                PlayerOffhandAttack(p, target, spell);
                break;
            case SPELL_TRIP_ATTACK:
            case SPELL_PUSHING_ATTACK:
            case SPELL_MENACING_ATTACK:
            {
                char const* name = id == SPELL_TRIP_ATTACK ? "Trip Attack" : (id == SPELL_PUSHING_ATTACK ? "Pushing Attack" : "Menacing Attack");
                if (!PlayerWeaponAttack(p, target, spell, false, name) || !target->IsAlive())
                    break;
                Sheet& s = GetSheet(p);
                ++s.supUsed;                     // the die is only spent on a hit
                SaveSheet(p);
                PushSheet(p);
                std::string detail;
                std::vector<int> rolls;
                Dice sup{ 1, 8, 0 };
                int extra = sup.Roll(false, detail, &rolls);
                SendRoll(p, target, Acore::StringFormat("RD^{}^{}^{}^{}^{}^{}^{}^{}^{}^{}", Clean(p->GetName()), Clean(target->GetName()),
                    Clean(std::string(name) + " (superiority die)"), sup.sides, 0, JoinRolls(rolls), extra, DmgTypeNames[PlayerWeapon(p).type],
                    0, 0));
                Narrate(p, target, Acore::StringFormat("   Superiority die: {} = |cffffffff{}|r extra damage ({} left).", detail, extra,
                    std::max(0, SuperiorityMax(p) - s.supUsed)));
                DamageCtx d;
                d.attacker = p;
                d.victim = target;
                d.amount = extra;
                d.type = PlayerWeapon(p).type;
                d.melee = true;
                ApplyDamage(d);
                if (!target->IsAlive())
                    break;
                int dc = ManeuverDC(p);
                if (id == SPELL_TRIP_ATTACK)
                {
                    if (!SavingThrow(p, target, STR, dc, false, "Trip Attack"))
                        KnockProne(p, target);
                }
                else if (id == SPELL_PUSHING_ATTACK)
                {
                    if (!SavingThrow(p, target, STR, dc, false, "Pushing Attack"))
                    {
                        PushAway(p, target, 4.5f);
                        Narrate(p, target, Acore::StringFormat("   {} is driven back 4.5 m.", Who(target)));
                    }
                }
                else if (!SavingThrow(p, target, WIS, dc, false, "Menacing Attack"))
                    if (Combatant* c = CombatantOf(target->GetGUID()))
                    {
                        c->frightened = true;
                        c->frightenedBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   {} is |cffc080ffFrightened|r: disadvantage on its attacks until your next turn.",
                            Who(target)));
                        if (Encounter* e = EncounterOf(target->GetGUID()))
                            PushOrder(*e);
                    }
                break;
            }
            case SPELL_HELP:
                if (Player* tp = target->ToPlayer())
                {
                    if (CombatantOf(tp->GetGUID()))
                        Stabilize(tp, p->GetName());         // in a fight: steadied, not up
                    else
                        GetUp(tp, 1, "helped up by " + std::string(p->GetName()));
                }
                break;
            case SPELL_ARROW_FIRE:
            case SPELL_ARROW_ICE:
            case SPELL_ARROW_ACID:
            case SPELL_ARROW_LIGHTNING:
            case SPELL_ARROW_SLAYING:
                ArrowShot(p, target, spell);
                break;
            case SPELL_ALCHEMISTS_FIRE:
            case SPELL_ACID_VIAL:
            case SPELL_SMOKEPOWDER:
            case SPELL_HOLY_WATER:
            case SPELL_FROST_BOMB:
                Grenade(p, target, spell);
                break;
            case SPELL_VICIOUS_MOCKERY:
                if (!SaveForDamage(p, target, spell, WIS, Dice{ cd, 4, 0 }, DMG_PSYCHIC, false, "Vicious Mockery") && target->IsAlive())
                    if (Combatant* vc = CombatantOf(target->GetGUID()))
                    {
                        vc->mocked = true;
                        Narrate(p, target, Acore::StringFormat("   {} is rattled: disadvantage on its next attack.", Who(target)));
                    }
                break;
            case SPELL_BARDIC_INSPIRATION:
                if (Player* tp = target->ToPlayer())
                    Inspire(p, tp);
                break;
            case SPELL_PRODUCE_FLAME:
                AttackRoll(p, target, "Produce Flame", atk, Dice{ cd, 8, 0 }, DMG_FIRE, spell, false, false);
                break;
            case SPELL_CHILL_TOUCH:
                AttackRoll(p, target, "Chill Touch", atk, Dice{ cd, 8, 0 }, DMG_NECROTIC, spell, false, false);
                break;
            case SPELL_SACRED_FLAME:
                SaveForDamage(p, target, spell, DEX, Dice{ cd, 8, 0 }, DMG_RADIANT, false, "Sacred Flame");
                break;
            case SPELL_TOLL_THE_DEAD:
                SaveForDamage(p, target, spell, WIS, Dice{ cd, target->GetHealth() < target->GetMaxHealth() ? 12 : 8, 0 }, DMG_NECROTIC, false,
                    "Toll the Dead");
                break;
            case SPELL_GUIDING_BOLT:
            {
                int lvl = CastLevel(p, spell->Id, 1);
                if (AttackRoll(p, target, "Guiding Bolt", atk, Dice{ lvl + 3, 6, 0 }, DMG_RADIANT, spell, false, false) && target->IsAlive())
                    if (Combatant* gc = CombatantOf(target->GetGUID()))
                    {
                        gc->guided = true;
                        Narrate(p, target, Acore::StringFormat("   {} glows: the next attack on it has advantage.", Who(target)));
                    }
                break;
            }
            case SPELL_INFLICT_WOUNDS:
                AttackRoll(p, target, "Inflict Wounds", atk, Dice{ CastLevel(p, spell->Id, 1) + 2, 10, 0 }, DMG_NECROTIC, spell, true, false);
                break;
            case SPELL_POISON_SPRAY:
                SaveForDamage(p, target, spell, CON, Dice{ cd, 12, 0 }, DMG_POISON, false, "Poison Spray");
                break;
            case SPELL_ACID_SPLASH:
            {
                // the target, and one creature right next to it
                Unit* second = nullptr;
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    for (Combatant const& o : e->order)
                        if (!o.player && !o.gone && o.alive && o.guid != target->GetGUID())
                            if (Unit* u = e->GetUnit(o); u && u->IsAlive() && u->GetExactDist(target) <= 1.5f + u->GetCombatReach() &&
                                !second)
                                second = u;
                SaveForDamage(p, target, spell, DEX, Dice{ cd, 6, 0 }, DMG_ACID, false, "Acid Splash");
                if (second)
                    SaveForDamage(p, second, spell, DEX, Dice{ cd, 6, 0 }, DMG_ACID, false, "Acid Splash");
                break;
            }
            case SPELL_RAY_OF_SICKNESS:
            {
                int lvl = CastLevel(p, spell->Id, 1);
                if (AttackRoll(p, target, "Ray of Sickness", atk, Dice{ lvl + 1, 8, 0 }, DMG_POISON, spell, false, false) &&
                    target->IsAlive() && !SavingThrow(p, target, CON, SpellSaveDC(p), true, "Ray of Sickness", true))
                    if (Combatant* rc = CombatantOf(target->GetGUID()))
                    {
                        rc->poisoned = 2;
                        Narrate(p, target, Acore::StringFormat("   {} is |cff40c040Poisoned|r.", Who(target)));
                    }
                break;
            }
            case SPELL_WITCH_BOLT:
            {
                // while the arc holds (concentration) a bolt at the same creature hits by itself; anyone else: a new arc
                Combatant* me = CombatantOf(p->GetGUID());
                if (me && me->concentration == SPELL_WITCH_BOLT && !me->witchTarget.IsEmpty() && me->witchTarget == target->GetGUID())
                {
                    std::string detail;
                    DamageCtx d;
                    d.attacker = p;
                    d.victim = target;
                    d.amount = Dice{ 1, 12, 0 }.Roll(false, detail);
                    d.type = DMG_LIGHTNING;
                    Narrate(p, target, Acore::StringFormat("{} Witch Bolt: the arc holds - {} = {} Lightning", Who(p), detail, d.amount));
                    ApplyDamage(d);
                    break;
                }
                int lvl = CastLevel(p, spell->Id, 1);
                if (AttackRoll(p, target, "Witch Bolt", atk, Dice{ lvl, 12, 0 }, DMG_LIGHTNING, spell, false, false) && me)
                    me->witchTarget = target->GetGUID();
                break;
            }
            case SPELL_FEAR:
                if (!SavingThrow(p, target, WIS, SpellSaveDC(p), true, "Fear"))
                    if (Combatant* fc = CombatantOf(target->GetGUID()))
                    {
                        fc->afraid = true;
                        fc->afraidBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   {} is |cffc080ffterrified|r: disadvantage on its attacks while you hold "
                            "the spell (a WIS save each turn).", Who(target)));
                    }
                break;
            case SPELL_SHOVE:
            {
                int a = AbilityMod(p, STR);
                int def = std::max(AbilityMod(target, STR), AbilityMod(target, DEX));
                Combatant* pc = CombatantOf(p->GetGUID());
                // Poisoned: disadvantage on ability checks; Rage / Aspect of the Bear: advantage on Strength checks
                bool ok;
                if (target->IsPlayer() && !target->IsHostileTo(p))
                {
                    ok = true;                       // an ally lets you: out of harm's way, or into place, no contest
                    Narrate(p, target, Acore::StringFormat("{} Shoves {} along - a friend, who goes with it.", Who(p), Who(target)));
                }
                else
                {
                    D20Result r1 = RollD20(a, (pc && pc->poisoned ? -1 : 0) + (StrengthCheckAdvantage(p) ? 1 : 0));
                    D20Result r2 = RollD20(def, 0);
                    ok = r1.total > r2.total;
                    Narrate(p, target, Acore::StringFormat("{} Shoves {}: Athletics {} vs {}  {}", Who(p), Who(target), r1.text, r2.text,
                        ok ? "|cff40ff40SUCCESS|r" : "|cffaaaaaaFAILED|r"));
                }
                if (ok)
                    PushAway(p, target, 4.5f);
                break;
            }
            case SPELL_FIRE_BOLT:
                AttackRoll(p, target, "Fire Bolt", atk, Dice{ cd, 10, EvocationBonus(p) }, DMG_FIRE, spell, false, false);
                break;
            case SPELL_RAY_OF_FROST:
                if (AttackRoll(p, target, "Ray of Frost", atk, Dice{ cd, 8, EvocationBonus(p) }, DMG_COLD, spell, false, false))
                    if (Combatant* c = CombatantOf(target->GetGUID()))
                    {
                        c->slowed = true;
                        Narrate(p, target, Acore::StringFormat("   {} is |cff80c0ffChilled|r: -3 m movement next turn.", Who(target)));
                    }
                break;
            case SPELL_SHOCKING_GRASP:
                if (AttackRoll(p, target, "Shocking Grasp", atk, Dice{ cd, 8, EvocationBonus(p) }, DMG_LIGHTNING, spell, true, false))
                    if (Combatant* c = CombatantOf(target->GetGUID()))
                    {
                        c->noReaction = true;
                        Narrate(p, target, Acore::StringFormat("   {} is |cffa0a0ffShocked|r: no reactions until its turn.", Who(target)));
                    }
                break;
            case SPELL_MAGIC_MISSILE:
            case SPELL_SCORCHING_RAY:
            case SPELL_ELDRITCH_BLAST:           // (a beam per cantrip die: two at 5, split the same way)
            {
                bool rays = spell->Id == SPELL_SCORCHING_RAY;
                int total = VolleyOf(p, spell->Id);
                DartShot shot{ total, 1 };
                if (auto q = sDartsInFlight.find({ p->GetGUID(), spell->Id }); q != sDartsInFlight.end() && !q->second.empty())
                {
                    shot = q->second.front();
                    q->second.pop_front();
                }
                if (shot.n >= total && total > 1)
                    Narrate(p, target, Acore::StringFormat(rays ? "{} Scorching Ray -> {}: {} rays" : spell->Id == SPELL_ELDRITCH_BLAST ?
                        "{} Eldritch Blast -> {}: {} beams" : "{} Magic Missile -> {}: {} darts, auto-hit", Who(p), Who(target), total));
                FireDarts(p, target, spell, shot.n, shot.first, total);
                break;
            }
            case SPELL_BURNING_HANDS:
                SaveForDamage(p, target, spell, DEX, Dice{ 2 + CastLevel(p, spell->Id, 1), 6, EvocationBonus(p) }, DMG_FIRE, true,
                    "Burning Hands");
                break;
            case SPELL_CHROMATIC_FIRE:
                AttackRoll(p, target, "Chromatic Orb (Fire)", atk, Dice{ 2 + CastLevel(p, spell->Id, 1), 8, EvocationBonus(p) }, DMG_FIRE,
                    spell, false, false);
                break;
            case SPELL_CHROMATIC_COLD:
                AttackRoll(p, target, "Chromatic Orb (Cold)", atk, Dice{ 2 + CastLevel(p, spell->Id, 1), 8, EvocationBonus(p) }, DMG_COLD,
                    spell, false, false);
                break;
            case SPELL_CHROMATIC_LIGHT:
                AttackRoll(p, target, "Chromatic Orb (Lightning)", atk, Dice{ 2 + CastLevel(p, spell->Id, 1), 8, EvocationBonus(p) }, DMG_LIGHTNING,
                    spell, false, false);
                break;
            case SPELL_ICE_KNIFE:
            {
                AttackRoll(p, target, "Ice Knife", atk, Dice{ 1, 10, 0 }, DMG_PIERCING, spell, false, false);
                // the shard explodes whether it hit or not: everything within 1.5 m (+reach) of the target
                Position centre = target->GetPosition();
                std::vector<Unit*> caught;
                if (Encounter* e = EncounterOf(p->GetGUID()))
                {
                    for (Combatant const& c : e->order)
                        if (!c.gone && c.alive)
                            if (Unit* u = e->GetUnit(c))
                                if (u->IsAlive() && InArea(u, centre, 3.f))   // 3 m (5e: 1.5)
                                    caught.push_back(u);
                }
                else if (target->IsAlive())
                    caught.push_back(target);
                Narrate(p, target, "   The ice shard explodes!");
                for (Unit* u : caught)
                    SaveForDamage(p, u, spell, DEX, Dice{ 1 + CastLevel(p, spell->Id, 1), 6, 0 }, DMG_COLD, false, "Ice Knife");
                break;
            }
            case SPELL_GREASE:
            {
                if (!SavingThrow(p, target, DEX, SpellSaveDC(p), true, "Grease"))
                    KnockProne(p, target);
                break;
            }
            case SPELL_SHATTER:          // everything in the 3 m blast (the spell's area finds them)
                SaveForDamage(p, target, spell, CON, Dice{ 1 + CastLevel(p, spell->Id, 2), 8, EvocationBonus(p) }, DMG_THUNDER, true, "Shatter");
                break;
            case SPELL_FIREBALL:         // everything in the 6 m blast
                SaveForDamage(p, target, spell, DEX, Dice{ 5 + CastLevel(p, spell->Id, 3), 6, EvocationBonus(p) }, DMG_FIRE, true, "Fireball");
                break;
            case SPELL_HOLD_PERSON:
            {
                Creature* cr = target->ToCreature();
                if (cr && cr->GetCreatureType() != CREATURE_TYPE_HUMANOID)
                {
                    Narrate(p, target, Acore::StringFormat("   {} is not a person - Hold Person has no effect.", Who(target)));
                    break;
                }
                if (!SavingThrow(p, target, WIS, SpellSaveDC(p), true, "Hold Person"))
                    if (Combatant* c = CombatantOf(target->GetGUID()))
                    {
                        c->held = true;
                        c->heldBy = p->GetGUID();
                        target->SetUInt32Value(UNIT_NPC_EMOTESTATE, EMOTE_STATE_STUN);
                        Narrate(p, target, Acore::StringFormat("   {} is |cffff8000Held|r: paralysed until it shakes it off (WIS save "
                            "each turn). Attacks against it have advantage; melee hits from close by are critical.", Who(target)));
                    }
                break;
            }
            case SPELL_LIGHTNING_BOLT:
                LightningLine(p, p->GetAngle(target), spell, target);
                break;
            case SPELL_FRENZIED_STRIKE:
                PlayerWeaponAttack(p, target, spell, false, "Frenzied Strike");
                break;
            case SPELL_HEX:
            {
                Combatant* tc = CombatantOf(target->GetGUID());
                if (!tc)
                    break;
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    for (Combatant& o : e->order)
                        if (o.hexedBy == p->GetGUID())
                        {
                            o.hexedBy.Clear();       // one hex at a time: it moves
                            if (Unit* u = e->GetUnit(o))
                                u->RemoveAurasDueToSpell(SPELL_HEX_AURA);
                        }
                tc->hexedBy = p->GetGUID();
                p->AddAura(SPELL_HEX_AURA, target);
                Narrate(p, target, Acore::StringFormat("{} lays a |cffa040ffHex|r on {}: your attacks deal +1d6 Necrotic to it.", Who(p),
                    Who(target)));
                break;
            }
            case SPELL_DISSONANT_WHISPERS:
            {
                int lvl = CastLevel(p, spell->Id, 1);
                if (!SaveForDamage(p, target, spell, WIS, Dice{ lvl + 2, 6, 0 }, DMG_PSYCHIC, true, "Dissonant Whispers") && target->IsAlive())
                    if (Combatant* c = CombatantOf(target->GetGUID()))
                    {
                        c->frightened = true;
                        c->frightenedBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   {} reels from the whispers: |cffc080ffFrightened|r until your next turn.",
                            Who(target)));
                        if (Encounter* e = EncounterOf(target->GetGUID()))
                            PushOrder(*e);
                    }
                break;
            }
            case SPELL_FAERIE_FIRE:
                if (!SavingThrow(p, target, DEX, SpellSaveDC(p), true, "Faerie Fire"))
                    if (Combatant* c = CombatantOf(target->GetGUID()))
                    {
                        c->outlined = true;
                        c->outlinedBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   {} is outlined in faerie light: attacks against it have advantage.",
                            Who(target)));
                    }
                break;
            case SPELL_VAMPIRIC_TOUCH:
            {
                int dealt = 0;
                int lvl = CastLevel(p, spell->Id, 3);
                if (AttackRoll(p, target, "Vampiric Touch", atk, Dice{ lvl, 6, 0 }, DMG_NECROTIC, spell, true, false, &dealt) && dealt > 1)
                {
                    ApplyHeal(p, p, dealt / 2, spell);
                    Narrate(p, nullptr, Acore::StringFormat("   {} drinks the life: |cff80ff80{}|r hit points.", Who(p), dealt / 2));
                }
                break;
            }
            case SPELL_UNARMED_STRIKE:
                sForceUnarmed = true;
                PlayerWeaponAttack(p, target, spell, false, "Martial Arts");
                sForceUnarmed = false;
                break;
            case SPELL_FLURRY:
            {
                Sheet& s = GetSheet(p);
                ++s.kiUsed;
                SaveSheet(p);
                PushSheet(p);
                Narrate(p, target, Acore::StringFormat("{} unleashes a Flurry of Blows (1 ki).", Who(p)));
                for (int i = 0; i < 2 && target->IsAlive(); ++i)
                {
                    sForceUnarmed = true;
                    bool hit = PlayerWeaponAttack(p, target, spell, false, "Flurry of Blows");
                    sForceUnarmed = false;
                    // Open Hand: each blow can topple them
                    if (hit && target->IsAlive() && IsSubclass(p, "Open Hand") && ClassLevel(p, CLASS_MONK) >= 3 &&
                        !SavingThrow(p, target, DEX, KiDC(p), false, "Open Hand Technique"))
                        KnockProne(p, target);
                }
                break;
            }
            case SPELL_STUNNING_STRIKE:
                if (PlayerWeaponAttack(p, target, spell, false, "Stunning Strike") && target->IsAlive())
                {
                    Sheet& s = GetSheet(p);
                    ++s.kiUsed;                      // spent on the hit
                    SaveSheet(p);
                    PushSheet(p);
                    if (!SavingThrow(p, target, CON, KiDC(p), false, "Stunning Strike"))
                        if (Combatant* c = CombatantOf(target->GetGUID()))
                        {
                            c->stunned = 1;
                            Narrate(p, target, Acore::StringFormat("   {} is |cffffff40Stunned|r: it loses its next turn, and attacks "
                                "against it have advantage.", Who(target)));
                            if (Encounter* e = EncounterOf(target->GetGUID()))
                                PushOrder(*e);
                        }
                }
                break;
            case SPELL_THORN_WHIP:
                if (AttackRoll(p, target, "Thorn Whip", atk, Dice{ cd, 6, 0 }, DMG_PIERCING, spell, false, false) && target->IsAlive())
                {
                    float pull = std::min(3.f, std::max(0.f, p->GetExactDist(target) - MeleeRange(p, target)));
                    if (pull > 0.2f)
                    {
                        PushAway(p, target, -pull);
                        Narrate(p, target, Acore::StringFormat("   {} is yanked {:.1f} m closer.", Who(target), pull));
                    }
                }
                break;
            case SPELL_FROSTBITE:
                if (!SaveForDamage(p, target, spell, CON, Dice{ cd, 6, 0 }, DMG_COLD, false, "Frostbite") && target->IsAlive())
                    if (Combatant* fc = CombatantOf(target->GetGUID()))
                    {
                        fc->mocked = true;
                        Narrate(p, target, Acore::StringFormat("   {} is numbed: disadvantage on its next attack.", Who(target)));
                    }
                break;
            case SPELL_MIND_SLIVER:
                if (!SaveForDamage(p, target, spell, INT, Dice{ cd, 6, 0 }, DMG_PSYCHIC, false, "Mind Sliver") && target->IsAlive())
                    if (Combatant* mc = CombatantOf(target->GetGUID()))
                    {
                        mc->sliverBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   {}'s thoughts splinter: -1d4 on its next save before your next turn.",
                            Who(target)));
                    }
                break;
            case SPELL_INFESTATION:
                if (!SaveForDamage(p, target, spell, CON, Dice{ cd, 6, 0 }, DMG_POISON, false, "Infestation") && target->IsAlive())
                {
                    float ang = float(urand(0, 359)) * float(M_PI) / 180.f;
                    float x = target->GetPositionX() + std::cos(ang) * 1.5f;
                    float y = target->GetPositionY() + std::sin(ang) * 1.5f;
                    float z = target->GetPositionZ();
                    target->UpdateGroundPositionZ(x, y, z);
                    ShoveTo(target, x, y, z, p);
                    Narrate(p, target, Acore::StringFormat("   The mites drive {} 1.5 m.", Who(target)));
                }
                break;
            case SPELL_PRIMAL_SAVAGERY:
                AttackRoll(p, target, "Primal Savagery", atk, Dice{ cd, 10, 0 }, DMG_ACID, spell, true, false);
                break;
            case SPELL_COMMAND:
                if (AbilityScore(target, INT) <= 3)
                {
                    Narrate(p, target, Acore::StringFormat("   {} can't understand a command - no effect.", Who(target)));
                    break;
                }
                if (!SavingThrow(p, target, WIS, SpellSaveDC(p), true, "Command"))
                    if (Combatant* cc = CombatantOf(target->GetGUID()))
                    {
                        cc->commanded = true;
                        Narrate(p, target, Acore::StringFormat("   \"|cffffd100Halt!|r\" {} must obey: it loses its next turn.", Who(target)));
                        if (Encounter* e = EncounterOf(target->GetGUID()))
                            PushOrder(*e);
                    }
                break;
            case SPELL_HIDEOUS_LAUGHTER:
                if (AbilityScore(target, INT) <= 4)
                {
                    Narrate(p, target, Acore::StringFormat("   {} doesn't get the joke - no effect.", Who(target)));
                    break;
                }
                if (!SavingThrow(p, target, WIS, SpellSaveDC(p), true, "Hideous Laughter"))
                    if (Combatant* lc = CombatantOf(target->GetGUID()))
                    {
                        lc->laughingBy = p->GetGUID();
                        KnockProne(p, target);
                        Narrate(p, target, Acore::StringFormat("   {} collapses in |cffffd100helpless laughter|r: prone, and its turns are lost "
                            "until it saves (WIS, each turn).", Who(target)));
                    }
                break;
            case SPELL_BANE:
            {
                int lvl = CastLevel(p, spell->Id, 1);
                std::vector<Unit*> who{ target };
                std::vector<Unit*> others = FoesAt(p, target->GetPosition(), 9.f);
                std::sort(others.begin(), others.end(), [target](Unit* x, Unit* y) { return x->GetExactDist(target) < y->GetExactDist(target); });
                for (Unit* o : others)
                    if (o != target && int(who.size()) < 2 + lvl)
                        who.push_back(o);
                Narrate(p, target, Acore::StringFormat("{} Bane: {} must resist.", Who(p), who.size()));
                for (Unit* u : who)
                    if (!SavingThrow(p, u, CHA, SpellSaveDC(p), true, "Bane"))
                        if (Combatant* bc = CombatantOf(u->GetGUID()))
                        {
                            bc->banedBy = p->GetGUID();
                            Narrate(p, u, Acore::StringFormat("   {} is |cffa080ffbaned|r: -1d4 on its attacks and saves.", Who(u)));
                        }
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                break;
            }
            case SPELL_CATAPULT:
                SaveForDamage(p, target, spell, DEX, Dice{ CastLevel(p, spell->Id, 1) + 2, 8, 0 }, DMG_BLUDGEONING, false, "Catapult");
                break;
            case SPELL_CHAOS_BOLT:
            {
                // 2d8 + 1d6 (+1d6 a slot level above 1st); the first d8 picks the type; a double leaps to another foe within
                // 9 m (each creature once)
                static DmgType const kinds[8] = { DMG_ACID, DMG_COLD, DMG_FIRE, DMG_FORCE, DMG_LIGHTNING, DMG_POISON, DMG_PSYCHIC,
                    DMG_THUNDER };
                int lvl = CastLevel(p, spell->Id, 1);
                std::vector<ObjectGuid> struck;
                Unit* at = target;
                for (int leap = 0; leap < 6 && at && at->IsAlive(); ++leap)
                {
                    struck.push_back(at->GetGUID());
                    int a = D(8), b = D(8);
                    DmgType t = kinds[a - 1];
                    Narrate(p, at, Acore::StringFormat("   Chaos Bolt's d8s: {} and {} - {}{}", a, b, DmgTypeNames[t],
                        a == b ? " (a double: it will leap)" : ""));
                    AttackRoll(p, at, leap ? "Chaos Bolt (leap)" : "Chaos Bolt", atk, Dice{ lvl, 6, a + b }, t, spell, false, false);
                    if (a != b)
                        break;
                    Unit* next = nullptr;
                    for (Unit* o : FoesAt(p, at->GetPosition(), 9.f))
                        if (std::find(struck.begin(), struck.end(), o->GetGUID()) == struck.end() &&
                            (!next || o->GetExactDist(at) < next->GetExactDist(at)))
                            next = o;
                    at = next;
                }
                break;
            }
            case SPELL_SPIRITUAL_WEAPON:
            {
                Combatant* me = CombatantOf(p->GetGUID());
                if (me && !me->spiritWeapon)
                    Narrate(p, target, Acore::StringFormat("{} calls up a spectral weapon: it stays for the fight, and strikes again for a "
                        "Bonus Action and no slot.", Who(p)));
                if (me)
                    me->spiritWeapon = true;
                AttackRoll(p, target, "Spiritual Weapon", atk, Dice{ 1 + (CastLevel(p, spell->Id, 2) - 2) / 2, 8, CastingMod(p) }, DMG_FORCE, spell, true, false);
                break;
            }
            case SPELL_ACID_ARROW:
            {
                int lvl = CastLevel(p, spell->Id, 2);
                Dice now{ 4 + (lvl - 2), 4, 0 };
                if (AttackRoll(p, target, "Acid Arrow", atk, now, DMG_ACID, spell, false, false))
                {
                    if (Combatant* ac = CombatantOf(target->GetGUID()); ac && target->IsAlive())
                    {
                        ac->acidDice = uint8(2 + (lvl - 2));
                        ac->acidBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   The acid keeps eating: {}d4 more at the start of its next turn.",
                            int(ac->acidDice)));
                    }
                }
                else if (target->IsAlive())
                {
                    std::string detail;
                    DamageCtx d;
                    d.attacker = p;
                    d.victim = target;
                    d.amount = now.Roll(false, detail) / 2;
                    d.type = DMG_ACID;
                    d.spell = spell;
                    Narrate(p, target, Acore::StringFormat("   The acid splashes it anyway: {} halved = |cffffffff{}|r Acid", detail, d.amount));
                    ApplyDamage(d);
                }
                break;
            }
            case SPELL_BLINDNESS:
                if (!SavingThrow(p, target, CON, SpellSaveDC(p), true, "Blindness"))
                    if (Combatant* bc = CombatantOf(target->GetGUID()))
                    {
                        bc->blinded = true;
                        bc->blindedBy = p->GetGUID();
                        bc->blindSave = true;
                        Narrate(p, target, Acore::StringFormat("   {} is |cffc0c0c0blinded|r: its attacks at disadvantage, attacks on it at "
                            "advantage (a CON save at the start of each of its turns).", Who(target)));
                        if (Encounter* e = EncounterOf(target->GetGUID()))
                            PushOrder(*e);
                    }
                break;
            case SPELL_MIND_SPIKE:
                SaveForDamage(p, target, spell, WIS, Dice{ CastLevel(p, spell->Id, 2) + 1, 8, 0 }, DMG_PSYCHIC, true, "Mind Spike");
                break;
            case SPELL_SNOWBALL_SWARM:   // everything in the 3 m burst (the spell's area finds them)
                SaveForDamage(p, target, spell, DEX, Dice{ CastLevel(p, spell->Id, 2) + 1, 6, 0 }, DMG_COLD, true, "Snowball Swarm");
                break;
            case SPELL_TIDAL_WAVE:       // everything the wave reaches
                if (!SaveForDamage(p, target, spell, DEX, Dice{ 4, 8, 0 }, DMG_BLUDGEONING, true, "Tidal Wave") && target->IsAlive())
                    KnockProne(p, target);
                break;
            case SPELL_RAY_OF_ENFEEBLEMENT:
                if (SpellAttackHits(p, target, "Ray of Enfeeblement", atk))
                    if (Combatant* ec = CombatantOf(target->GetGUID()))
                    {
                        ec->enfeebledBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   {} is |cffa0a0a0enfeebled|r: its weapons deal half damage (a CON save at the "
                            "start of each of its turns ends it).", Who(target)));
                        if (Encounter* e = EncounterOf(target->GetGUID()))
                            PushOrder(*e);
                    }
                break;
            case SPELL_ICE_STORM:        // everything in the 6 m storm
                SaveTwoDamages(p, target, spell, DEX, Dice{ 2 + (CastLevel(p, spell->Id, 4) - 4), 8, 0 }, DMG_BLUDGEONING, Dice{ 4, 6, 0 }, DMG_COLD,
                    "Ice Storm");
                break;
            case SPELL_BLIGHT:
                SaveForDamage(p, target, spell, CON, Dice{ 8 + (CastLevel(p, spell->Id, 4) - 4), 8, 0 }, DMG_NECROTIC, true, "Blight");
                break;
            case SPELL_VITRIOLIC_SPHERE: // everything in the 6 m burst
                if (!SaveForDamage(p, target, spell, DEX, Dice{ 10 + 2 * (CastLevel(p, spell->Id, 4) - 4), 4, 0 }, DMG_ACID, true, "Vitriolic Sphere") &&
                    target->IsAlive())
                    if (Combatant* vc = CombatantOf(target->GetGUID()))
                    {
                        vc->acidDice = 5;
                        vc->acidBy = p->GetGUID();
                        Narrate(p, target, "   The acid clings: 5d4 more at the start of its next turn.");
                    }
                break;
            case SPELL_BANISHMENT:
                if (!SavingThrow(p, target, CHA, SpellSaveDC(p), true, "Banishment"))
                    if (Combatant* bc = CombatantOf(target->GetGUID()))
                    {
                        bc->banishedBy = p->GetGUID();
                        bc->banishLeft = 10;
                        Narrate(p, target, Acore::StringFormat("   {} |cffd080ffvanishes|r to another plane - no turns, nothing reaches it - "
                            "while you hold the spell (ten turns at most).", Who(target)));
                        if (Encounter* e = EncounterOf(target->GetGUID()))
                            PushOrder(*e);
                    }
                break;
            case SPELL_PHANTASMAL_KILLER:
                if (!SavingThrow(p, target, WIS, SpellSaveDC(p), true, "Phantasmal Killer"))
                    if (Combatant* kc = CombatantOf(target->GetGUID()))
                    {
                        kc->afraid = true;
                        kc->afraidBy = p->GetGUID();
                        kc->killerBy = p->GetGUID();
                        Narrate(p, target, Acore::StringFormat("   {} sees its deepest fear: |cffc080ffterrified|r, and each turn it fails a WIS "
                            "save the nightmare deals 4d10 Psychic.", Who(target)));
                    }
                break;
            case SPELL_SLOW:
            {
                std::vector<Unit*> who{ target };
                std::vector<Unit*> others = FoesAt(p, target->GetPosition(), 6.f);
                std::sort(others.begin(), others.end(), [target](Unit* x, Unit* y) { return x->GetExactDist(target) < y->GetExactDist(target); });
                for (Unit* o : others)
                    if (o != target && who.size() < 6)
                        who.push_back(o);
                Narrate(p, target, Acore::StringFormat("{} Slow: {} must resist.", Who(p), who.size()));
                for (Unit* u : who)
                    if (!SavingThrow(p, u, WIS, SpellSaveDC(p), true, "Slow"))
                        if (Combatant* sc = CombatantOf(u->GetGUID()))
                        {
                            sc->slowBy = p->GetGUID();
                            sc->noReaction = true;
                            Narrate(p, u, Acore::StringFormat("   {} is |cff8080ffslowed|r: -2 AC, half speed, no reactions, -2 on DEX saves "
                                "(a WIS save at the start of each of its turns).", Who(u)));
                        }
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                break;
            }
            default:
                break;
        }
        // an attack from hiding: now that it has landed, a survivor starts the fight, a kill may go unseen
        if (IsSneaking(p) && SneakStruck(p) && !InCombat(p))
            ResolveAmbush(p, target);
        // cast with a higher slot, Hold Person, Command and Blindness reach one more foe a level, within 9 m of the target
        static bool spreading = false;
        if (!spreading && (id == SPELL_HOLD_PERSON || id == SPELL_COMMAND || id == SPELL_BLINDNESS))
        {
            int more = CastLevel(p, id, id == SPELL_COMMAND ? 1 : 2) - (id == SPELL_COMMAND ? 1 : 2);
            std::vector<Unit*> others = FoesAt(p, target->GetPosition(), 9.f);
            std::sort(others.begin(), others.end(), [target](Unit* x, Unit* y) { return x->GetExactDist(target) < y->GetExactDist(target); });
            spreading = true;
            for (Unit* o : others)
            {
                if (more <= 0)
                    break;
                Creature* oc = o->ToCreature();
                if (o == target || !o->IsAlive() || (id == SPELL_HOLD_PERSON && oc && oc->GetCreatureType() != CREATURE_TYPE_HUMANOID))
                    continue;
                ResolveHit(p, o, spell);
                --more;
            }
            spreading = false;
        }
        // Twinned Spell: a single-target spell strikes a second foe too
        static bool twinning = false;
        bool single = id == SPELL_FIRE_BOLT || id == SPELL_RAY_OF_FROST || id == SPELL_SHOCKING_GRASP || id == SPELL_MAGIC_MISSILE ||
            id == SPELL_CHROMATIC_FIRE || id == SPELL_CHROMATIC_COLD || id == SPELL_CHROMATIC_LIGHT || id == SPELL_HOLD_PERSON;
        if (single && !twinning && !spreading && CastHas(p, id, "twin"))
            if (Encounter* e = EncounterOf(p->GetGUID()))
            {
                Unit* other = nullptr;
                for (Combatant const& c : e->order)
                    if (!c.player && c.alive && !c.gone)
                        if (Unit* u = e->GetUnit(c))
                            if (u != target && u->IsAlive() && u->GetExactDist(p) <= 18.f && (!other || u->GetExactDist(target) < other->GetExactDist(target)))
                                other = u;
                UseCastMeta(p, "twin");
                if (other)
                {
                    twinning = true;
                    Narrate(p, other, Acore::StringFormat("   |cffd080ffTwinned Spell|r: the magic splits toward {}!", Who(other)));
                    ResolveHit(p, other, spell);
                    twinning = false;
                }
            }
    }

    // every creature in the caster's fight within r of a spot
    static std::vector<Unit*> CreaturesNear(Player* p, Position const& at, float r)
    {
        std::vector<Unit*> out;
        if (Encounter* e = EncounterOf(p->GetGUID()))
            for (Combatant const& o : e->order)
                if (!o.player && !o.gone && o.alive)
                    if (Unit* u = e->GetUnit(o); u && u->IsAlive() && InArea(u, at, r))
                        out.push_back(u);
        return out;
    }

    // Flaming Sphere's turn: it rolls up to 9 m toward the spot; the first foe it meets on the way (not one it was already
    // touching, unless that's the one aimed at) is rammed - a DEX save against its fire - and it stops there
    static void SphereRoll(Player* p, Position const& dest, SpellInfo const* spell)
    {
        Encounter* e = EncounterOf(p->GetGUID());
        Combatant* c = e ? e->Find(p->GetGUID()) : nullptr;
        Area* a = e ? SphereArea(*e, p->GetGUID()) : nullptr;
        if (!c || !a)
            return;
        Position from = a->pos;
        float want = from.GetExactDist2d(&dest);
        float go = std::min(want, std::max(0.f, SPHERE_ROLL - c->sphereMoved));
        float ang = from.GetAngle(&dest);
        auto touching = [](Unit* u, Position const& at) { return u->GetExactDist2d(&at) <= 0.6f + AreaEdge(u); };
        std::vector<Unit*> foes = CreaturesNear(p, from, SPHERE_ROLL + 12.f);
        std::set<Unit*> already;
        for (Unit* u : foes)
            if (touching(u, from) && !touching(u, dest))
                already.insert(u);
        Unit* rammed = nullptr;
        float t = 0.f;
        while (!rammed && t < go)
        {
            t = std::min(go, t + 0.25f);
            Position at(from.GetPositionX() + std::cos(ang) * t, from.GetPositionY() + std::sin(ang) * t, from.GetPositionZ());
            for (Unit* u : foes)
                if (!already.count(u) && touching(u, at))
                {
                    rammed = u;
                    break;
                }
        }
        float x = from.GetPositionX() + std::cos(ang) * t, y = from.GetPositionY() + std::sin(ang) * t, z = from.GetPositionZ() + 2.f;
        p->UpdateAllowedPositionZ(x, y, z);
        a->pos.Relocate(x, y, z);
        c->sphereMoved = rammed ? SPHERE_ROLL : c->sphereMoved + t;    // (a ram stops it for the turn)
        if (Creature* b = SphereOf(*e, p->GetGUID()))
            b->GetMotionMaster()->MovePoint(0, x, y, z);
        else
            SyncVisuals(*e);
        if (rammed)
        {
            Narrate(p, rammed, Acore::StringFormat("{}'s Flaming Sphere rolls {:.1f} m and slams into {}.", Who(p), t, Who(rammed)));
            SaveForDamage(p, rammed, spell, DEX, Dice{ CastLevel(p, SPELL_FLAMING_SPHERE, 2), 6, 0 }, DMG_FIRE, true, "Flaming Sphere");
        }
        else
            Narrate(p, nullptr, Acore::StringFormat("{}'s Flaming Sphere rolls {:.1f} m{}.", Who(p), t,
                want > go + 0.05f ? " - as far as it goes this turn" : ""));
        PushEconomy(p);
    }

    // Spirit Guardians strike a creature that starts its turn among them, or comes in among them on its turn - once a turn:
    // a WIS save against 3d8 Radiant (half on a success), and it moves at half speed (starting there: the move is halved)
    void GuardiansStrike(Player* owner, Unit* u, bool entering)
    {
        Combatant* uc = CombatantOf(u->GetGUID());
        if (uc)
            uc->guardiansHit = true;
        Narrate(owner, u, Acore::StringFormat(entering ? "   {} comes in among {}'s spirit guardians." :
            "   {} starts its turn among {}'s spirit guardians.", Who(u), Who(owner)));
        owner->CastSpell(u, SPELL_VIS_GUARDIAN_SMITE, true);
        SpellInfo const* info = sSpellMgr->GetSpellInfo(SPELL_SPIRIT_GUARDIANS);
        SaveForDamage(owner, u, info, WIS, Dice{ CastLevel(owner, SPELL_SPIRIT_GUARDIANS, 3), 8, 0 }, DMG_RADIANT, true,
            "Spirit Guardians");
        if (uc && !entering)
            uc->moveMax *= 0.5f;
    }

    // ------------------------------------------------------------------ gore
    // A creature a player's spell kills (not a weapon, an arrow or a shove) bursts apart - big and obvious, not realistic
    // (the user's wish): Death Knight's Corpse Explosion, a ghoul's burst, a bloody explosion and a splash of blood on the
    // ground (VIS_GORE_BURST; the undead: a shower of bones, VIS_BONE_BURST), the killing spell's own mark on top (fire,
    // lightning, frost, acid), and five pieces - flesh and bones - flung out on arcs to lie about for 45 s (tools/
    // summons.py). Its body becomes a heap of bones: still there to loot, whole again when it respawns (the core puts its
    // own look back). Elementals, constructs and the like just fall.
    // how tall a creature stands: its model's geometry (CreatureModelData's geoBoxMaxZ, column 22 - the core doesn't load
    // it, so it's read from the DBC once) at the creature's scales; the core's collision height (often a stock 2.03 m)
    // only where that's missing
    static float ModelHeight(Unit const* u)
    {
        static std::unordered_map<uint32, float> tops;
        static bool loaded = false;
        if (!loaded)
        {
            loaded = true;
            std::string dir = sConfigMgr->GetOption<std::string>("DataDir", "./");
            if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
                dir += '/';
            std::ifstream f(dir + "dbc/CreatureModelData.dbc", std::ios::binary);
            char head[20];
            if (f.read(head, 20) && std::string(head, 4) == "WDBC")
            {
                uint32 n, fields, size;
                std::memcpy(&n, head + 4, 4);
                std::memcpy(&fields, head + 8, 4);
                std::memcpy(&size, head + 12, 4);
                std::vector<char> rec(size);
                for (uint32 i = 0; i < n && size >= 23 * 4 && f.read(rec.data(), size); ++i)
                {
                    uint32 id;
                    float top;
                    std::memcpy(&id, rec.data(), 4);
                    std::memcpy(&top, rec.data() + 22 * 4, 4);
                    tops[id] = top;
                }
            }
        }
        CreatureDisplayInfoEntry const* di = sCreatureDisplayInfoStore.LookupEntry(u->GetNativeDisplayId());
        CreatureModelDataEntry const* md = di ? sCreatureModelDataStore.LookupEntry(di->ModelId) : nullptr;
        auto it = md ? tops.find(md->Id) : tops.end();
        if (it == tops.end() || !(it->second > 0.1f && it->second < 100.f))
            return u->GetCollisionHeight();
        return it->second * md->Scale * di->scale * u->GetObjectScale();
    }

    // how a creature dies to a spell, by the damage that killed it (the order of tools/gore_looks.py STYLES); -1: the plain
    // burst of gore (a spell's weapon damage - Catapult's stone, Cloud of Daggers' blades)
    enum DeathStyle : int { DEATH_GORE = -1, DEATH_FIRE, DEATH_SHOCK, DEATH_THUNDER, DEATH_FROST, DEATH_ACID, DEATH_POISON,
        DEATH_FORCE, DEATH_WITHER, DEATH_RADIANT, DEATH_PSYCHIC };

    static int DeathStyleOf(DmgType t)
    {
        switch (t)
        {
            case DMG_FIRE:      return DEATH_FIRE;
            case DMG_LIGHTNING: return DEATH_SHOCK;
            case DMG_THUNDER:   return DEATH_THUNDER;
            case DMG_COLD:      return DEATH_FROST;
            case DMG_ACID:      return DEATH_ACID;
            case DMG_POISON:    return DEATH_POISON;
            case DMG_FORCE:     return DEATH_FORCE;
            case DMG_NECROTIC:  return DEATH_WITHER;
            case DMG_RADIANT:   return DEATH_RADIANT;
            case DMG_PSYCHIC:   return DEATH_PSYCHIC;
            default:            return DEATH_GORE;
        }
    }

    // the pieces, flung out on arcs from where it stood (or dropped beside it), each with what lingers on it
    static void FlingPieces(Creature* cr, int n, float size, float reach, bool fly, bool dry, uint32 look, float fromZ)
    {
        static uint32 const flesh[] = { NPC_GORE_MEAT1, NPC_GORE_BONES, NPC_GORE_MEAT2, NPC_GORE_MEAT1, NPC_GORE_MEAT2,
            NPC_GORE_BONES, NPC_GORE_MEAT1, NPC_GORE_MEAT2, NPC_GORE_BONES };
        Position at = cr->GetPosition();
        for (int i = 0; i < n; ++i)
        {
            float ang = frand(0.f, 2.f * float(M_PI)), dist = frand(1.f, 3.f) * (0.6f + size * 0.5f) * reach;
            float x = at.GetPositionX() + dist * std::cos(ang), y = at.GetPositionY() + dist * std::sin(ang);
            float z = cr->GetMap()->GetHeight(cr->GetPhaseMask(), x, y, at.GetPositionZ() + 3.f);
            if (z <= INVALID_HEIGHT || std::fabs(z - at.GetPositionZ()) > 4.f)
                z = at.GetPositionZ();
            Position from = fly ? Position(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ() + fromZ, ang) : Position(x, y, z, ang);
            if (TempSummon* g = cr->GetMap()->SummonCreature(dry ? NPC_GORE_BONES : flesh[i % 9], from, nullptr, 45000, cr))   // (its pieces: summoned by it)
            {
                g->SetFaction(35);
                g->SetReactState(REACT_PASSIVE);
                g->SetObjectScale(g->GetObjectScale() * size);
                if (look)
                    g->AddAura(look, g);
                if (fly)
                    g->GetMotionMaster()->MoveJump(x, y, z, frand(6.f, 10.f) * std::max(1.f, reach), frand(5.f, 9.f));
            }
        }
    }

    // the moment it goes: the burst, the pieces, and what's left of the body (a heap of bones - still lootable - with what
    // lingers on it; psychic leaves the body, headless in spirit)
    static void FinishDeath(Player* p, Creature* cr, int style, int tier, float size, float height, float scale0, bool dry)
    {
        Position at = cr->GetPosition();
        p->CastSpell(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ() + (style == DEATH_PSYCHIC ? height * 0.85f : 0.f),
            SPELL_VIS_DEATH_BASE + uint32(style) * 3 + uint32(tier), true);
        cr->RemoveAurasDueToSpell(SPELL_LOOK_ICE_BLOCK);
        cr->RemoveAurasDueToSpell(SPELL_LOOK_MELTING);
        cr->SetObjectScale(scale0);              // (a swell or a shrink is over)
        switch (style)
        {
            case DEATH_FIRE:    FlingPieces(cr, 3 + tier, size, 1.f, true, dry, SPELL_LOOK_SMOULDER, 0.8f); break;   // charred
            case DEATH_SHOCK:   FlingPieces(cr, 3 + tier, size, 1.f, true, dry, SPELL_LOOK_SPARKS, 0.8f); break;
            case DEATH_THUNDER: FlingPieces(cr, 5 + 2 * tier, size, 1.8f, true, dry, 0, 0.8f); break;                // far
            case DEATH_FROST:   FlingPieces(cr, 4 + tier, size, 1.2f, true, dry, SPELL_LOOK_FROST, 0.8f); break;     // chunks
            case DEATH_ACID:    FlingPieces(cr, 2, size, 0.4f, false, true, SPELL_LOOK_MELTING, 0.f); break;         // bones left
            case DEATH_POISON:  FlingPieces(cr, 3 + tier, size, 1.f, true, dry, 0, 0.8f); break;
            case DEATH_PSYCHIC: FlingPieces(cr, 2, size * 0.7f, 0.7f, true, dry, 0, height * 0.85f); break;
            default: break;                      // (force, necrotic, radiant: nothing left to fling)
        }
        uint32 const linger[] = { SPELL_LOOK_SMOULDER, SPELL_LOOK_SPARKS, 0, SPELL_LOOK_FROST, SPELL_LOOK_PUDDLE, SPELL_LOOK_HAZE,
            SPELL_LOOK_DUST, SPELL_LOOK_WISPS, SPELL_LOOK_EMBERS, 0 };
        if (style == DEATH_PSYCHIC)
            return;
        ObjectGuid me = p->GetGUID(), body = cr->GetGUID();
        uint32 look = linger[style];
        p->m_Events.AddEventAtOffset([me, body, look]()
        {
            if (Player* pp = ObjectAccessor::FindPlayer(me))
                if (Creature* c = ObjectAccessor::GetCreature(*pp, body); c && !c->IsAlive())
                {
                    c->SetDisplayId(DISPLAY_BONE_PILE);
                    if (look)
                        c->AddAura(look, c);
                }
        }, Milliseconds(200));
    }

    void SpellKillGore(DamageCtx const& d)
    {
        Creature* cr = d.victim ? d.victim->ToCreature() : nullptr;
        Player* p = d.attacker ? d.attacker->ToPlayer() : nullptr;
        if (!cr || !p || cr->IsAlive() || !cr->IsInWorld() || !d.spell || d.melee || IsAttackAction(d.spell->Id))
            return;
        uint32 type = cr->GetCreatureTemplate()->type;
        if (type == CREATURE_TYPE_ELEMENTAL || type == CREATURE_TYPE_MECHANICAL || type == CREATURE_TYPE_TOTEM ||
            type == CREATURE_TYPE_GAS_CLOUD || type == CREATURE_TYPE_NON_COMBAT_PET)
            return;
        bool dry = type == CREATURE_TYPE_UNDEAD;
        // as big as the creature (its model's height): a kobold pops, an ogre blows apart - the looks come in three sizes
        float height = ModelHeight(cr);          // (a kobold 1.2 m, a man 2.1, a wolf 1.7, an ogre 2.9)
        int tier = height < 1.5f ? 0 : (height < 2.5f ? 1 : 2);
        float const sizeScale[3] = { 0.45f, 0.7f, 1.f };
        float size = sizeScale[tier];
        int style = DeathStyleOf(d.type);
        if (style == DEATH_GORE)
        {
            // a spell's weapon damage: the plain burst of gore (make_patch.py's, in its own three sizes)
            uint32 const sizeOffset[3] = { 6, 12, 0 };
            Position at = cr->GetPosition();
            p->CastSpell(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(),
                (dry ? SPELL_VIS_BONE_BURST : SPELL_VIS_GORE_BURST) + sizeOffset[tier], true);
            Narrate(p, cr, Acore::StringFormat("   {} bursts apart in {}!", Who(cr), dry ? "a shower of bones" : "a spray of gore"));
            FlingPieces(cr, 3 + tier, size, 1.f, true, dry, 0, 0.8f);
            ObjectGuid me = p->GetGUID(), body = cr->GetGUID();
            p->m_Events.AddEventAtOffset([me, body]()
            {
                if (Player* pp = ObjectAccessor::FindPlayer(me))
                    if (Creature* c = ObjectAccessor::GetCreature(*pp, body); c && !c->IsAlive())
                        c->SetDisplayId(DISPLAY_BONE_PILE);
            }, Milliseconds(200));
            return;
        }
        static char const* const said[] = {
            "   {} is burned to a charred, smoking skeleton!",
            "   {} is fried where it stands - a smoking skeleton crackles in the scorch!",
            "   {} is blown apart by the thunder!",
            "   {} freezes solid - and shatters!",
            "   {} melts into a hissing green puddle!",
            "   {} swells, and bursts in a cloud of green!",
            "   {} is disintegrated - nothing left but a heap of grey dust!",
            "   {} withers to a husk of dry bones!",
            "   {} is burned to ash in a pillar of light!",
            "   {}'s head bursts!" };
        Narrate(p, cr, Acore::StringFormat(said[style], Who(cr)));
        // the lead-in, where it has one: frozen, then shattered; crackling, then fried; melting, then a puddle; swelling,
        // then popped; shrivelling, then bones
        float scale0 = cr->GetObjectScale();
        ObjectGuid me = p->GetGUID(), body = cr->GetGUID();
        auto later = [me, body](uint32 ms, std::function<void(Player*, Creature*)> fn)
        {
            if (Player* pp = ObjectAccessor::FindPlayer(me))
                pp->m_Events.AddEventAtOffset([me, body, fn]()
                {
                    if (Player* q = ObjectAccessor::FindPlayer(me))
                        if (Creature* c = ObjectAccessor::GetCreature(*q, body); c && !c->IsAlive() && c->IsInWorld())
                            fn(q, c);
                }, Milliseconds(ms));
        };
        uint32 wait = 0;
        switch (style)
        {
            case DEATH_FROST:  cr->AddAura(SPELL_LOOK_ICE_BLOCK, cr); wait = 1200; break;
            case DEATH_SHOCK:  cr->AddAura(SPELL_LOOK_SPARKS, cr); wait = 500; break;
            case DEATH_ACID:   cr->AddAura(SPELL_LOOK_MELTING, cr); wait = 1300; break;
            case DEATH_POISON:                   // it swells
                for (int k = 1; k <= 4; ++k)
                    later(k * 120, [scale0, k](Player*, Creature* c) { c->SetObjectScale(scale0 * (1.f + 0.09f * k)); });
                wait = 600;
                break;
            case DEATH_WITHER:                   // it shrivels
                cr->AddAura(SPELL_LOOK_WISPS, cr);
                for (int k = 1; k <= 5; ++k)
                    later(k * 200, [scale0, k](Player*, Creature* c) { c->SetObjectScale(scale0 * (1.f - 0.07f * k)); });
                wait = 1200;
                break;
            default: break;
        }
        if (!wait)
        {
            FinishDeath(p, cr, style, tier, size, height, scale0, dry);
            return;
        }
        later(wait, [style, tier, size, height, scale0, dry](Player* q, Creature* c)
            { FinishDeath(q, c, style, tier, size, height, scale0, dry); });
    }

    Area Lasting(Encounter const& e, uint32 spell, Position const& pos, float radius, ObjectGuid owner, int rounds)
    {
        // turns take what time they take: the rounds end it (DndCombat.cpp EndAreasByRound), the hour is only a backstop
        Area a{ spell, pos, radius, uint32(GameTime::GetGameTimeMS().count()) + 3600000u, owner };
        a.untilRound = e.round + rounds;
        return a;
    }

    bool AreaTurnStart(Player* owner, Unit* u, uint32 spellId)
    {
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
        switch (spellId)
        {
            case SPELL_MOONBEAM:
                MoonbeamBurn(owner, u);
                return false;
            case SPELL_CLOUD_OF_DAGGERS:
            {
                std::string detail;
                DamageCtx d;
                d.attacker = owner;
                d.victim = u;
                d.amount = Dice{ 4 + 2 * (CastLevel(owner, spellId, 2) - 2), 4, 0 }.Roll(false, detail);
                d.type = DMG_SLASHING;
                d.spell = info;                  // (its own name in the log - and no swing from the caster)
                Narrate(owner, u, Acore::StringFormat("   {} starts its turn among the daggers: {} = {} Slashing", Who(u), detail, d.amount));
                ApplyDamage(d);
                return false;
            }
            case SPELL_STINKING_CLOUD:
                if (!SavingThrow(owner, u, CON, SpellSaveDC(owner), true, "Stinking Cloud", true))
                {
                    Narrate(owner, u, Acore::StringFormat("   {} retches in the stinking cloud and loses its turn.", Who(u)));
                    return true;
                }
                return false;
            case SPELL_HUNGER_OF_HADAR:
            {
                std::string detail;
                DamageCtx d;
                d.attacker = owner;
                d.victim = u;
                d.amount = Dice{ 2, 6, 0 }.Roll(false, detail);
                d.type = DMG_COLD;
                d.spell = info;
                Narrate(owner, u, Acore::StringFormat("   The freezing dark bites {}: {} = {} Cold", Who(u), detail, d.amount));
                ApplyDamage(d);
                return false;
            }
            case SPELL_SLEET_STORM:
                if (!SavingThrow(owner, u, DEX, SpellSaveDC(owner), true, "Sleet Storm"))
                    KnockProne(owner, u);
                return false;
            case SPELL_SPIRIT_GUARDIANS:
                GuardiansStrike(owner, u, false);
                return false;
            case SPELL_CREATE_BONFIRE:
                Narrate(owner, u, Acore::StringFormat("   {} starts its turn in the bonfire.", Who(u)));
                SaveForDamage(owner, u, info, DEX, Dice{ CantripDice(owner), 8, 0 }, DMG_FIRE, false, "Create Bonfire");
                return false;
            case SPELL_BLACK_TENTACLES:
                Narrate(owner, u, Acore::StringFormat("   {} starts its turn among the black tentacles.", Who(u)));
                if (!SaveForDamage(owner, u, info, DEX, Dice{ 3, 6, 0 }, DMG_BLUDGEONING, false, "Black Tentacles") && u->IsAlive())
                    if (Combatant* uc = CombatantOf(u->GetGUID()))
                    {
                        uc->restrained = true;
                        uc->restrainedBy = owner->GetGUID();
                    }
                return false;
            case SPELL_FLAMING_SPHERE:
                Narrate(owner, u, Acore::StringFormat("   {} starts its turn beside the flaming sphere.", Who(u)));
                SaveForDamage(owner, u, info, DEX, Dice{ CastLevel(owner, spellId, 2), 6, 0 }, DMG_FIRE, true, "Flaming Sphere");
                return false;
            default:
                (void)info;
                return false;
        }
    }

    void MoonbeamBurn(Player* owner, Unit* u)
    {
        SpellInfo const* info = sSpellMgr->GetSpellInfo(SPELL_MOONBEAM);
        Narrate(owner, u, Acore::StringFormat("   {} starts its turn in the moonbeam.", Who(u)));
        SaveForDamage(owner, u, info, CON, Dice{ CastLevel(owner, SPELL_MOONBEAM, 2), 10, 0 }, DMG_RADIANT, true, "Moonbeam");
    }

    void ResolveDest(Unit* caster, Position const& dest, SpellInfo const* spell)
    {
        Player* p = caster->ToPlayer();
        if (!p)
            return;
        switch (spell->Id)
        {
            // a line or a cone laid on the ground toward the spot: the caster turns to it, and it goes that way
            case SPELL_LIGHTNING_BOLT:
            case SPELL_BURNING_HANDS:
            case SPELL_FEAR:
            case SPELL_COLOR_SPRAY:
            {
                float ang = p->GetExactDist2d(&dest) > 0.1f ? p->GetAngle(&dest) : p->GetOrientation();
                p->SetOrientation(ang);
                p->SetFacingTo(ang);
                if (spell->Id == SPELL_LIGHTNING_BOLT)
                    LightningLine(p, ang, spell, nullptr);
                else if (spell->Id != SPELL_COLOR_SPRAY)  // (Color Spray resolves with the caster's facing, after this)
                {
                    std::vector<Unit*> caught = InCone(p, ang, spell->Id == SPELL_FEAR ? 9.f : 5.f);
                    Narrate(p, nullptr, Acore::StringFormat("{} {}: a {} m cone - {} caught.", Who(p), SpellName(spell->Id),
                        spell->Id == SPELL_FEAR ? 9 : 5, caught.size()));
                    for (Unit* u : caught)
                        ResolveHit(p, u, spell);
                }
                break;
            }
            case SPELL_HYPNOTIC_PATTERN:
            {
                std::vector<Unit*> caught = CreaturesNear(p, dest, 4.5f);
                Narrate(p, nullptr, Acore::StringFormat("{} Hypnotic Pattern: a twisting web of colour - {} caught.", Who(p), caught.size()));
                for (Unit* u : caught)
                    if (!SavingThrow(p, u, WIS, SpellSaveDC(p), true, "Hypnotic Pattern"))
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                        {
                            uc->entranced = true;
                            uc->entrancedBy = p->GetGUID();
                            Narrate(p, u, Acore::StringFormat("   {} is |cffd080ffentranced|r: it does nothing until something hurts it.", Who(u)));
                        }
                break;
            }
            case SPELL_ENTANGLE:
            {
                std::vector<Unit*> caught = CreaturesNear(p, dest, 6.f);
                Narrate(p, nullptr, Acore::StringFormat("{} Entangle: grasping weeds and vines - {} caught.", Who(p), caught.size()));
                for (Unit* u : caught)
                    if (!SavingThrow(p, u, STR, SpellSaveDC(p), true, "Entangle"))
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                        {
                            uc->restrained = true;
                            uc->restrainedBy = p->GetGUID();
                            Narrate(p, u, Acore::StringFormat("   {} is |cff60c060restrained|r: going nowhere, easy to hit, and its own "
                                "attacks at disadvantage.", Who(u)));
                        }
                break;
            }
            case SPELL_MOONBEAM:
            {
                // cast again while it's held: the beam moves there (no slot - SlotToSpend), and burns what it lands on
                bool moved = false;
                if (Encounter* e = EncounterOf(p->GetGUID()))
                {
                    int until = 0;
                    for (Area const& o : e->areas)
                        if (o.spellId == SPELL_MOONBEAM && o.owner == p->GetGUID())
                            until = o.untilRound;
                    std::size_t before = e->areas.size();
                    e->areas.erase(std::remove_if(e->areas.begin(), e->areas.end(), [p](Area const& a)
                        { return a.spellId == SPELL_MOONBEAM && a.owner == p->GetGUID(); }), e->areas.end());
                    moved = e->areas.size() != before;
                    Area a = Lasting(*e, SPELL_MOONBEAM, dest, 1.5f, p->GetGUID());
                    if (until)
                        a.untilRound = until;    // (moved, it keeps its minute)
                    e->areas.push_back(a);
                    SyncVisuals(*e);
                }
                int lvl = CastLevel(p, spell->Id, 2);
                std::vector<Unit*> caught = CreaturesNear(p, dest, 1.5f);
                Narrate(p, nullptr, moved ? Acore::StringFormat("{} moves the Moonbeam - {} caught in the light.", Who(p), caught.size())
                    : Acore::StringFormat("{} Moonbeam: a column of pale light - {} caught; it burns whoever starts a turn in it. (Cast "
                    "it again while you hold it to move it - no slot.)", Who(p), caught.size()));
                for (Unit* u : caught)
                    SaveForDamage(p, u, spell, CON, Dice{ lvl, 10, 0 }, DMG_RADIANT, true, "Moonbeam");
                break;
            }
            case SPELL_SLEEP:
            {
                // 5d8 hit points' worth (+2d8 a slot level above 1st), the weakest first: they fall asleep until hurt
                int lvl = CastLevel(p, spell->Id, 1);
                std::string detail;
                int pool = Dice{ 3 + 2 * lvl, 8, 0 }.Roll(false, detail);
                std::vector<Unit*> caught = CreaturesNear(p, dest, 6.f);
                std::sort(caught.begin(), caught.end(), [](Unit* x, Unit* y) { return x->GetHealth() < y->GetHealth(); });
                Narrate(p, nullptr, Acore::StringFormat("{} Sleep: {} = {} hit points' worth of drowsiness.", Who(p), detail, pool));
                for (Unit* u : caught)
                {
                    if (int(u->GetHealth()) > pool)
                        break;
                    pool -= int(u->GetHealth());
                    if (Combatant* uc = CombatantOf(u->GetGUID()))
                    {
                        uc->asleep = true;
                        u->SetStandState(UNIT_STAND_STATE_SLEEP);
                        Narrate(p, u, Acore::StringFormat("   {} falls |cff9ad0ffasleep|r.", Who(u)));
                    }
                }
                break;
            }
            case SPELL_WEB:
            {
                std::vector<Unit*> caught = CreaturesNear(p, dest, 3.f);
                Narrate(p, nullptr, Acore::StringFormat("{} Web: thick sticky strands - {} caught.", Who(p), caught.size()));
                for (Unit* u : caught)
                    if (!SavingThrow(p, u, DEX, SpellSaveDC(p), true, "Web"))
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                        {
                            uc->restrained = true;
                            uc->restrainedBy = p->GetGUID();
                            Narrate(p, u, Acore::StringFormat("   {} is |cff60c060restrained|r in the web.", Who(u)));
                        }
                break;
            }
            case SPELL_CLOUD_OF_DAGGERS:
            case SPELL_STINKING_CLOUD:
            case SPELL_HUNGER_OF_HADAR:
            case SPELL_SLEET_STORM:
            {
                uint32 id = spell->Id;
                float r = id == SPELL_CLOUD_OF_DAGGERS ? 1.5f : (id == SPELL_SLEET_STORM ? 9.f : 6.f);
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    e->areas.push_back(Lasting(*e, id, dest, r, p->GetGUID()));
                char const* what = id == SPELL_CLOUD_OF_DAGGERS ? "a whirl of spectral daggers" : id == SPELL_STINKING_CLOUD ?
                    "a cloud of yellow, nauseating gas" : id == SPELL_HUNGER_OF_HADAR ? "a sphere of freezing blackness" :
                    "freezing rain and sleet";
                Narrate(p, nullptr, Acore::StringFormat("{} {}: {} - whoever starts a turn in it suffers.", Who(p), SpellName(id), what));
                if (id == SPELL_CLOUD_OF_DAGGERS)
                {
                    int lvl = CastLevel(p, spell->Id, 2);
                    for (Unit* u : CreaturesNear(p, dest, r))
                    {
                        std::string detail;
                        DamageCtx d;
                        d.attacker = p;
                        d.victim = u;
                        d.amount = Dice{ 4 + 2 * (lvl - 2), 4, 0 }.Roll(false, detail);
                        d.type = DMG_SLASHING;
                        Narrate(p, u, Acore::StringFormat("   The daggers slash {}: {} = {} Slashing", Who(u), detail, d.amount));
                        ApplyDamage(d);
                    }
                }
                break;
            }
            case SPELL_CALL_LIGHTNING:
            {
                // thunder first (the cast's own look); then the bolt comes down out of the sky on the spot - the damage
                // with it, to whoever stands there then - and the torn clouds start to rain
                Dice dice{ CastLevel(p, spell->Id, 3), 10, 0 };
                Narrate(p, nullptr, Acore::StringFormat("{} Call Lightning: thunder cracks overhead... (Again next turn, no slot, while "
                    "you concentrate.)", Who(p)));
                ObjectGuid me = p->GetGUID();
                Position at = dest;
                p->m_Events.AddEventAtOffset([me, at, dice, spell]()
                {
                    Player* caster = ObjectAccessor::FindPlayer(me);
                    if (!caster || !caster->IsInWorld())
                        return;
                    caster->CastSpell(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), SPELL_VIS_SKY_BOLT, true);
                    std::vector<Unit*> caught = CreaturesNear(caster, at, 1.5f);
                    Narrate(caster, nullptr, Acore::StringFormat("   The bolt comes down out of the sky - {} caught.", caught.size()));
                    for (Unit* u : caught)
                        SaveForDamage(caster, u, spell, DEX, dice, DMG_LIGHTNING, true, "Call Lightning");
                    if (!Test::IsBot(me) && BoltRain(caster))
                        Narrate(caster, nullptr, "   The storm breaks: rain begins to fall.");
                }, Milliseconds(BOLT_DELAY_MS));
                break;
            }
            case SPELL_JUMP:
            {
                float max = JumpDistance(p);
                float dist = p->GetExactDist2d(&dest);
                float go = std::min(max, dist);
                float ang = p->GetAngle(&dest);
                float sx = p->GetPositionX(), sy = p->GetPositionY(), sz = p->GetPositionZ();
                // A wall, a building or a tree trunk in the way: the leap ends against it, never through it (as Misty
                // Step's does). Then the ground on the way, every 0.75 m: where it rises higher than a leap clears
                // (LEAP_CLEARS above both ends) it ends short of there; any lower bump, the arc goes high enough to
                // clear - it's a parabola over the line from take-off to landing, so a long leap up a hill would
                // otherwise cut straight through the hillside
                float const LEAP_CLEARS = 3.f;
                Position wall = p->GetFirstCollisionPosition(go, ang - p->GetOrientation());
                float clearWay = p->GetExactDist2d(&wall);
                bool blocked = clearWay + 0.3f < go;
                go = std::min(go, clearWay);
                float x = sx + std::cos(ang) * go;
                float y = sy + std::sin(ang) * go;
                bool onSpot = !blocked && dist <= max;          // landing where they clicked
                float z = onSpot ? dest.GetPositionZ() : sz;
                p->UpdateGroundPositionZ(x, y, z);
                // the ground search can find a floor under the one clicked (a cave, the map's inner layers): a leap
                // onto a clicked spot lands on its surface, never through the world below it
                if (onSpot && z < dest.GetPositionZ() - 1.5f)
                    z = dest.GetPositionZ();
                float rise = 0.f, lastGround = sz;
                int steps = std::max(1, int(go / 0.75f));
                for (int i = 1; i < steps; ++i)
                {
                    float t = float(i) / float(steps);
                    float px = sx + std::cos(ang) * go * t, py = sy + std::sin(ang) * go * t;
                    float gz = p->GetMapHeight(px, py, std::max(sz, z) + LEAP_CLEARS + 2.f);
                    if (gz < -10000.f)
                        continue;                    // (no ground found there: a gap - the arc carries over it)
                    if (gz > std::max(sz, z) + LEAP_CLEARS)
                    {
                        float back = go * float(i - 1) / float(steps);     // too high to clear: land just short of it
                        x = sx + std::cos(ang) * back;
                        y = sy + std::sin(ang) * back;
                        z = std::max(sz, lastGround);
                        p->UpdateGroundPositionZ(x, y, z);
                        go = back;
                        blocked = true;
                        break;
                    }
                    rise = std::max(rise, gz - (sz + (z - sz) * t));
                    lastGround = gz;
                }
                // the arc's height over that line: at least a metre, a fifth of the leap, and clear of every bump
                float height = std::max({ 1.f, 0.2f * go, rise + 1.f });
                float speedZ = std::sqrt(2.f * 19.2911f * height);     // (Movement::gravity: a jump's apex is v^2 / 2g)
                // leaving a creature's reach by air still lets it swing (Mason, 2026-12-03 - BG3 itself lets a jump
                // go free; here only Disengage does); knocked down by it, they never leave the ground
                if (!OpportunityAttacks(p, p->GetPosition(), Position(x, y, z)))
                {
                    Narrate(p, nullptr, Acore::StringFormat("{} is cut down before the leap.", Who(p)));
                    break;
                }
                if (Combatant* c = CombatantOf(p->GetGUID()))
                {
                    // jumping doesn't spend movement (BG3 rules)
                    c->ignoreMoveUntil = GameTime::GetGameTimeMS().count() + 1100;   // the flight itself
                    c->lastPos.Relocate(x, y, z);
                    SetRooted(p, false);
                }
                p->GetMotionMaster()->MoveJump(x, y, z, 14.f, speedZ);
                Narrate(p, nullptr, blocked ? Acore::StringFormat("{} jumps {:.1f} m - as far as the way allows.", Who(p), go)
                    : Acore::StringFormat("{} jumps {:.1f} m (max {:.1f} m).", Who(p), go, max));
                break;
            }
            case SPELL_MISTY_STEP:
            {
                float ang = p->GetAngle(&dest);
                // as far as the way is clear (up to 18 m): a wall or a tree trunk stops the step, never through it
                Position to = p->GetFirstCollisionPosition(std::min(18.f, p->GetExactDist2d(&dest)), ang - p->GetOrientation());
                float x = to.GetPositionX(), y = to.GetPositionY(), z = to.GetPositionZ();
                float dist = p->GetExactDist2d(x, y);
                if (Combatant* c = CombatantOf(p->GetGUID()))
                {
                    c->ignoreMoveUntil = GameTime::GetGameTimeMS().count() + 1000;
                    c->lastPos.Relocate(x, y, z);
                }
                p->NearTeleportTo(x, y, z, ang);
                Narrate(p, nullptr, Acore::StringFormat("{} steps through the mist: {:.1f} m.", Who(p), dist));
                break;
            }
            case SPELL_SHADOW_STEP:
            {
                float ang = p->GetAngle(&dest);
                // as far as the way is clear (up to 18 m): a wall or a tree trunk stops the step, never through it
                Position to = p->GetFirstCollisionPosition(std::min(18.f, p->GetExactDist2d(&dest)), ang - p->GetOrientation());
                float x = to.GetPositionX(), y = to.GetPositionY(), z = to.GetPositionZ();
                float dist = p->GetExactDist2d(x, y);
                if (Combatant* c = CombatantOf(p->GetGUID()))
                {
                    c->ignoreMoveUntil = GameTime::GetGameTimeMS().count() + 1000;
                    c->lastPos.Relocate(x, y, z);
                    c->hidden = true;                // out of the shadows: the next attack has advantage
                }
                p->AddAura(SPELL_HIDDEN_AURA, p);
                p->NearTeleportTo(x, y, z, ang);
                Narrate(p, nullptr, Acore::StringFormat("{} steps through the shadows: {:.1f} m - the next attack has advantage.", Who(p), dist));
                break;
            }
            case SPELL_CREATE_BONFIRE:
            case SPELL_FLAMING_SPHERE:
            {
                bool sphere = spell->Id == SPELL_FLAMING_SPHERE;
                if (Combatant* sc = sphere ? CombatantOf(p->GetGUID()) : nullptr; sc && sc->sphereTurn)
                {
                    SphereRoll(p, dest, spell);  // its turn: the cast rolls it
                    break;
                }
                if (Encounter* e = EncounterOf(p->GetGUID()))
                {
                    e->areas.push_back(Lasting(*e, spell->Id, dest, 1.5f, p->GetGUID()));
                    if (sphere)
                        SyncVisuals(*e);         // the ball of fire appears
                }
                std::vector<Unit*> caught = CreaturesNear(p, dest, 1.5f);
                Narrate(p, nullptr, Acore::StringFormat("{} {}: {} - {} caught; whoever starts a turn {} it burns.{}", Who(p),
                    sphere ? "Flaming Sphere" : "Create Bonfire", sphere ? "a roaring ball of fire" : "a bonfire springs up", caught.size(),
                    sphere ? "beside" : "in", sphere ? " It takes a turn after yours: roll it into them." : ""));
                for (Unit* u : caught)
                    SaveForDamage(p, u, spell, DEX, sphere ? Dice{ CastLevel(p, spell->Id, 2), 6, 0 } : Dice{ CantripDice(p), 8, 0 }, DMG_FIRE, sphere,
                        sphere ? "Flaming Sphere" : "Create Bonfire");
                break;
            }
            case SPELL_BLACK_TENTACLES:
            {
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    e->areas.push_back(Lasting(*e, SPELL_BLACK_TENTACLES, dest, 6.f, p->GetGUID()));
                std::vector<Unit*> caught = CreaturesNear(p, dest, 6.f);
                Narrate(p, nullptr, Acore::StringFormat("{} Black Tentacles: writhing ebony limbs fill the ground - {} caught.", Who(p), caught.size()));
                for (Unit* u : caught)
                    if (!SaveForDamage(p, u, spell, DEX, Dice{ 3, 6, 0 }, DMG_BLUDGEONING, false, "Black Tentacles") && u->IsAlive())
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                        {
                            uc->restrained = true;
                            uc->restrainedBy = p->GetGUID();
                            Narrate(p, u, Acore::StringFormat("   {} is |cff60c060restrained|r by the tentacles.", Who(u)));
                        }
                break;
            }
            case SPELL_DIMENSION_DOOR:
            {
                float ang = p->GetAngle(&dest);
                Position to = p->GetFirstCollisionPosition(std::min(45.f, p->GetExactDist2d(&dest)), ang - p->GetOrientation());
                float x = to.GetPositionX(), y = to.GetPositionY(), z = to.GetPositionZ();
                float dist = p->GetExactDist2d(x, y);
                if (Combatant* c = CombatantOf(p->GetGUID()))
                {
                    c->ignoreMoveUntil = GameTime::GetGameTimeMS().count() + 1000;
                    c->lastPos.Relocate(x, y, z);
                }
                p->NearTeleportTo(x, y, z, ang);
                Narrate(p, nullptr, Acore::StringFormat("{} opens a door through space and steps {:.1f} m.", Who(p), dist));
                break;
            }
            case SPELL_THUNDER_STEP:
            {
                // gone in a clap of thunder: everything within 3 m of where you stood saves (CON) against 3d10
                Position from = p->GetPosition();
                std::vector<Unit*> caught = CreaturesNear(p, from, 3.f);
                float ang = p->GetAngle(&dest);
                Position to = p->GetFirstCollisionPosition(std::min(27.f, p->GetExactDist2d(&dest)), ang - p->GetOrientation());
                float x = to.GetPositionX(), y = to.GetPositionY(), z = to.GetPositionZ();
                float dist = p->GetExactDist2d(x, y);
                if (Combatant* c = CombatantOf(p->GetGUID()))
                {
                    c->ignoreMoveUntil = GameTime::GetGameTimeMS().count() + 1000;
                    c->lastPos.Relocate(x, y, z);
                }
                p->NearTeleportTo(x, y, z, ang);
                Narrate(p, nullptr, Acore::StringFormat("{} vanishes in a crack of thunder and reappears {:.1f} m away - {} caught in the boom.",
                    Who(p), dist, caught.size()));
                for (Unit* u : caught)
                    SaveForDamage(p, u, spell, CON, Dice{ CastLevel(p, spell->Id, 3), 10, 0 }, DMG_THUNDER, true, "Thunder Step");
                break;
            }
            case SPELL_GREASE:
                if (Encounter* e = EncounterOf(p->GetGUID()))
                {
                    e->areas.push_back(Lasting(*e, SPELL_GREASE, dest, 3.6f, ObjectGuid::Empty));
                    Narrate(p, nullptr, "   The ground is covered in grease: difficult terrain (double movement cost) for 1 minute.");
                }
                break;
            default:
                break;
        }
    }

    void ResolveCast(Unit* caster, SpellInfo const* spell)
    {
        Player* p = caster->ToPlayer();
        if (!p)
            return;
        Combatant* c = CombatantOf(p->GetGUID());
        switch (spell->Id)
        {
            case SPELL_END_TURN:
                EndTurn(p);
                break;
            case SPELL_THUNDERWAVE:
            {
                // everything within 4.5 m: CON save, 2d8 thunder (+1d8 a slot level above 1st), half on a save; a failure is
                // thrown 3 m back
                int lvl = CastLevel(p, spell->Id, 1);
                std::vector<Unit*> caught;
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    for (Combatant const& o : e->order)
                        if (!o.player && !o.gone && o.alive)
                            if (Unit* u = e->GetUnit(o); u && u->IsAlive() && p->GetExactDist(u) <= 4.5f + AreaEdge(u))
                                caught.push_back(u);
                Narrate(p, nullptr, Acore::StringFormat("{} Thunderwave: a crack of thunder - {} caught.", Who(p), caught.size()));
                for (Unit* u : caught)
                    if (!SaveForDamage(p, u, spell, CON, Dice{ 1 + lvl, 8, 0 }, DMG_THUNDER, true, "Thunderwave") && u->IsAlive())
                    {
                        PushAway(p, u, 3.f);
                        Narrate(p, u, Acore::StringFormat("   {} is thrown 3 m back.", Who(u)));
                    }
                break;
            }
            case SPELL_SHILLELAGH:
                if (c)
                {
                    c->shillelagh = true;
                    Narrate(p, nullptr, Acore::StringFormat("{} wakes the wood: a staff or club strikes with Wisdom and a d8 this fight.",
                        Who(p)));
                }
                break;
            case SPELL_BLUR:
                Narrate(p, nullptr, Acore::StringFormat("{}'s outline blurs: attacks on them have disadvantage while they concentrate.", Who(p)));
                break;
            case SPELL_SPIRIT_GUARDIANS:
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    e->areas.push_back(Lasting(*e, SPELL_SPIRIT_GUARDIANS, p->GetPosition(), 4.5f, p->GetGUID(), 100));   // (10 minutes)
                Narrate(p, nullptr, Acore::StringFormat("{} calls Spirit Guardians: within 4.5 m of them, a creature that starts its turn "
                    "there or comes in saves (WIS) against {}d8 Radiant, and moves at half speed. They last while {} concentrates.",
                    Who(p), CastLevel(p, spell->Id, 3), Who(p)));
                break;
            case SPELL_MASS_HEALING_WORD:
            case SPELL_PRAYER_OF_HEALING:
            {
                bool mass = spell->Id == SPELL_MASS_HEALING_WORD;
                int lvl = mass ? CastLevel(p, spell->Id, 3) : CastLevel(p, spell->Id, 2);
                int mod = CastingMod(p) + HealBonus(p, lvl);
                std::vector<Player*> who;
                p->GetMap()->DoForAllPlayers([&](Player* o)
                {
                    if (o->IsAlive() && o->GetExactDist(p) <= (mass ? 18.f : 9.f))
                        who.push_back(o);
                });
                std::sort(who.begin(), who.end(), [](Player* x, Player* y)
                    { return x->GetHealthPct() < y->GetHealthPct(); });       // the most hurt first
                if (who.size() > 6)
                    who.resize(6);
                for (Player* o : who)
                {
                    std::string detail;
                    int amount = std::max(1, (mass ? Dice{ lvl - 2, 4, mod } : Dice{ lvl, 8, mod }).Roll(false, detail));
                    Narrate(p, o, Acore::StringFormat("   {} heals {}: {} = |cff80ff80{}|r", mass ? "Mass Healing Word" : "Prayer of Healing",
                        Who(o), detail, amount));
                    ApplyHeal(p, o, amount, spell);
                }
                break;
            }
            case SPELL_TURN_UNDEAD:
            {
                ++GetSheet(p).channelUsed;
                SaveSheet(p);
                PushSheet(p);
                int turned = 0;
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    for (Combatant& o : e->order)
                        if (!o.player && !o.gone && o.alive)
                            if (Unit* u = e->GetUnit(o); u && u->IsAlive() && u->ToCreature() &&
                                u->ToCreature()->GetCreatureType() == CREATURE_TYPE_UNDEAD && p->GetExactDist(u) <= 9.f)
                            {
                                if (SavingThrow(p, u, WIS, SpellSaveDC(p), true, "Turn Undead"))
                                    continue;
                                ++turned;
                                if (ClassLevel(p, CLASS_CLERIC) >= 5 && StatsOrDefault(u->ToCreature()).xp <= 100)
                                {
                                    Narrate(p, u, Acore::StringFormat("   {} crumbles before the holy power: |cffffe080destroyed|r.", Who(u)));
                                    DamageCtx d;
                                    d.attacker = p;
                                    d.victim = u;
                                    d.amount = int(u->GetHealth());
                                    d.type = DMG_RADIANT;
                                    ApplyDamage(d);
                                    continue;
                                }
                                o.turned = true;
                                Narrate(p, u, Acore::StringFormat("   {} is |cffffe080turned|r: it cowers until something hurts it.", Who(u)));
                            }
                Narrate(p, nullptr, Acore::StringFormat("{} presents their holy symbol: Turn Undead ({} affected).", Who(p), turned));
                break;
            }
            case SPELL_PRESERVE_LIFE:
            {
                // 5 x cleric level of healing, shared out among allies within 9 m - never above half their health
                ++GetSheet(p).channelUsed;
                SaveSheet(p);
                PushSheet(p);
                int pool = 5 * ClassLevel(p, CLASS_CLERIC);
                std::vector<Player*> who;
                p->GetMap()->DoForAllPlayers([&](Player* o)
                {
                    if (o->IsAlive() && o->GetExactDist(p) <= 9.f)
                        who.push_back(o);
                });
                std::sort(who.begin(), who.end(), [](Player* x, Player* y) { return x->GetHealthPct() < y->GetHealthPct(); });
                Narrate(p, nullptr, Acore::StringFormat("{} channels Preserve Life: {} hit points to share.", Who(p), pool));
                for (Player* o : who)
                {
                    int cap = int(o->GetMaxHealth() / 2) - (IsDowned(o) ? 0 : int(o->GetHealth()));
                    int give = std::min(pool, cap);
                    if (give <= 0)
                        continue;
                    pool -= give;
                    ApplyHeal(p, o, give, spell);
                    Narrate(p, o, Acore::StringFormat("   {} regains |cff80ff80{}|r.", Who(o), give));
                }
                break;
            }
            case SPELL_DESTRUCTIVE_WRATH:
                if (c)
                {
                    ++GetSheet(p).channelUsed;
                    SaveSheet(p);
                    PushSheet(p);
                    c->wrathArmed = true;
                    Narrate(p, nullptr, Acore::StringFormat("{} channels Destructive Wrath: their next lightning or thunder roll is at its "
                        "full fury.", Who(p)));
                }
                break;
            case SPELL_BARKSKIN:
                Narrate(p, nullptr, Acore::StringFormat("{}'s skin turns to bark: Armour Class at least 16 while they concentrate.", Who(p)));
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                break;
            case SPELL_SHAPE_WOLF:
            case SPELL_SHAPE_BEAR:
            case SPELL_SHAPE_DIRE_WOLF:
            case SPELL_SHAPE_SABRETOOTH:
                StartWildShape(p, spell->Id);
                break;
            case SPELL_REVERT_SHAPE:
                EndWildShape(p, "");
                break;
            case SPELL_FLEE:
                Flee(p);
                break;
            case SPELL_STEP_OF_THE_WIND:
                ++GetSheet(p).kiUsed;
                SaveSheet(p);
                PushSheet(p);
                if (c)
                    c->stepJump = true;              // and jumps go twice as far this turn
                [[fallthrough]];
            case SPELL_DASH:
            case SPELL_CUNNING_DASH:
                if (c)
                {
                    c->moveMax += Speed(p);
                    c->dashed = true;
                    if (c->moved < c->moveMax)
                        SetRooted(p, false);
                    Narrate(p, nullptr, Acore::StringFormat("{} Dashes: +{:.1f} m movement.", Who(p), Speed(p)));
                    PushEconomy(p);
                }
                break;
            case SPELL_DISENGAGE:
            case SPELL_CUNNING_DISENGAGE:
                if (c)
                {
                    c->disengaged = true;
                    Narrate(p, nullptr, Acore::StringFormat("{} Disengages: no opportunity attacks this turn.", Who(p)));
                }
                break;
            case SPELL_FALSE_LIFE:
            {
                std::string detail;
                int t = Dice{ 1, 4, 4 + 5 * (CastLevel(p, spell->Id, 1) - 1) }.Roll(false, detail);
                Sheet& s = GetSheet(p);
                s.tempHp = std::max(s.tempHp, t);
                Narrate(p, nullptr, Acore::StringFormat("{} casts False Life: {} = {} temporary HP.", Who(p), detail, t));
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_MAGE_ARMOR:
                Narrate(p, nullptr, Acore::StringFormat("{} casts Mage Armor: base AC 13 + DEX until long rest.", Who(p)));
                RaiseArcaneWard(p, CastLevel(p, spell->Id, 1));
                break;
            case SPELL_ENHANCED_LEAP:
                Narrate(p, nullptr, Acore::StringFormat("{} casts Enhanced Leap: jump distance tripled.", Who(p)));
                break;
            case SPELL_SHORT_REST:
                ShortRest(p);
                break;
            case SPELL_SECOND_WIND:
            {
                Sheet& s = GetSheet(p);
                ++s.secondWindUsed;
                std::string detail;
                int heal = Dice{ 1, 10, ClassLevel(p, CLASS_FIGHTER) }.Roll(false, detail);
                ApplyHeal(p, p, heal, spell);
                Narrate(p, nullptr, Acore::StringFormat("{} catches a Second Wind: {} = |cff80ff80{}|r hit points.", Who(p), detail, heal));
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_RAGE:
            {
                Sheet& s = GetSheet(p);
                ++s.rageUsed;
                if (c)
                    c->raging = true;
                p->AddAura(SPELL_RAGE_AURA, p);
                Narrate(p, nullptr, Acore::StringFormat("{} flies into a |cffff4020Rage|r: +2 melee damage, resistant to weapons, "
                    "advantage on Strength ({} left).", Who(p), std::max(0, RageMax(p) - s.rageUsed)));
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_RECKLESS_ATTACK:
                if (c)
                    c->reckless = true;
                Narrate(p, nullptr, Acore::StringFormat("{} attacks recklessly: advantage on melee attacks this turn - and against "
                    "them until their next.", Who(p)));
                break;
            case SPELL_HIDE:
            {
                if (!InCombat(p))
                {
                    if (IsSneaking(p))
                        StopSneaking(p, "You step out of the shadows.");
                    else
                        StartSneaking(p);
                    break;
                }
                std::string why;
                if (!TryHide(p, why) && !why.empty())
                    Error(p, why);
                break;
            }
            case SPELL_PATIENT_DEFENSE:
                ++GetSheet(p).kiUsed;
                if (c)
                    c->dodging = true;
                p->AddAura(SPELL_DODGE_AURA, p);
                Narrate(p, nullptr, Acore::StringFormat("{} settles into Patient Defense: attacks against them have disadvantage.", Who(p)));
                SaveSheet(p);
                PushSheet(p);
                break;
            case SPELL_WHOLENESS:
            {
                GetSheet(p).wholenessUsed = 1;
                int heal = 3 * ClassLevel(p, CLASS_MONK);
                ApplyHeal(p, p, heal, spell);
                Narrate(p, nullptr, Acore::StringFormat("{} draws on Wholeness of Body: |cff80ff80{}|r hit points.", Who(p), heal));
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_CLOAK_OF_SHADOWS:
                GetSheet(p).kiUsed += 2;
                if (c)
                    c->hidden = true;
                p->AddAura(SPELL_HIDDEN_AURA, p);
                Narrate(p, nullptr, Acore::StringFormat("{} wraps themselves in shadow (2 ki): hidden.", Who(p)));
                SaveSheet(p);
                PushSheet(p);
                break;
            case SPELL_QUICKENED:
            case SPELL_TWINNED:
            case SPELL_HEIGHTENED:
            case SPELL_EMPOWERED:
            case SPELL_BEND_LUCK:
            {
                Sheet& s = GetSheet(p);
                char const* key = MetaKey(spell->Id);
                int cost = MetaCost(spell->Id);
                if (MetaArmed(p, key))
                {
                    SetMeta(p, key, false);          // cast again: called off, the points come back
                    s.spUsed = std::max(0, s.spUsed - cost);
                    Narrate(p, nullptr, Acore::StringFormat("{} lets the {} go.", Who(p), spell->SpellName[0]));
                }
                else
                {
                    SetMeta(p, key, true);
                    s.spUsed += cost;
                    Narrate(p, nullptr, Acore::StringFormat("|cffd080ff{}|r ({} sorcery points): it shapes your next spell.",
                        spell->SpellName[0], cost));
                }
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_ARMOR_OF_AGATHYS:
            {
                Sheet& s = GetSheet(p);
                int amount = 5 * CastLevel(p, spell->Id, 1);
                s.tempHp = std::max(s.tempHp, amount);
                s.agathys = amount;
                p->AddAura(SPELL_AGATHYS_AURA, p);
                Narrate(p, nullptr, Acore::StringFormat("{} is sheathed in spectral frost: {} temporary HP, and {} Cold to anything that "
                    "hits them in melee while it lasts.", Who(p), amount, amount));
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_HELLISH_REBUKE:
                if (c)
                    c->rebukeReady = true;
                p->AddAura(SPELL_REBUKE_AURA, p);
                Narrate(p, nullptr, Acore::StringFormat("{} readies a Hellish Rebuke: the next creature to hurt them burns (your reaction, "
                    "and a slot when it fires).", Who(p)));
                break;
            case SPELL_ARMS_OF_HADAR:
            {
                int lvl = CastLevel(p, spell->Id, 1);
                std::vector<Unit*> caught = FoesNear(p, 3.f);
                Narrate(p, nullptr, Acore::StringFormat("{} calls the Arms of Hadar: tendrils lash out 3 m - {} caught.", Who(p), caught.size()));
                sCurSpell = spell->Id;
                for (Unit* u : caught)
                    if (!SaveForDamage(p, u, spell, STR, Dice{ lvl + 1, 6, 0 }, DMG_NECROTIC, true, "Arms of Hadar") && u->IsAlive())
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                            uc->noReaction = true;   // a failed save: no reactions until its turn
                break;
            }
            case SPELL_FEY_PRESENCE:
            {
                GetSheet(p).patronUsed = 1;
                std::vector<Unit*> caught = FoesNear(p, 3.f);
                Narrate(p, nullptr, Acore::StringFormat("{} lets their Fey Presence show: {} within 3 m must face it.", Who(p), caught.size()));
                for (Unit* u : caught)
                    if (!SavingThrow(p, u, WIS, SpellSaveDC(p), true, "Fey Presence"))
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                        {
                            uc->frightened = true;
                            uc->frightenedBy = p->GetGUID();
                            Narrate(p, u, Acore::StringFormat("   {} is |cffc080ffFrightened|r until your next turn.", Who(u)));
                        }
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_DARK_ONES_LUCK:
                GetSheet(p).patron6Used = 1;
                if (c)
                    c->luckArmed = true;
                Narrate(p, nullptr, Acore::StringFormat("{} calls on the Dark One's luck: their next saving throw gets +1d10.", Who(p)));
                SaveSheet(p);
                PushSheet(p);
                break;
            case SPELL_TIDES_OF_CHAOS:
                GetSheet(p).tidesUsed = 1;
                SetMeta(p, "tides", true);
                Narrate(p, nullptr, Acore::StringFormat("{} calls on the Tides of Chaos: the next attack roll has advantage.", Who(p)));
                SaveSheet(p);
                PushSheet(p);
                break;
            case SPELL_CREATE_SLOT:
            {
                // Font of Magic: sorcery points into the lowest spent slot they can pay for (2 / 3 / 5 for levels 1 / 2 / 3)
                Sheet& s = GetSheet(p);
                static int const price[4] = { 0, 2, 3, 5 };
                for (int l = 1; l <= 3; ++l)
                    if (s.slotsUsed[l] > 0 && SorceryMax(p) - s.spUsed >= price[l])
                    {
                        --s.slotsUsed[l];
                        s.spUsed += price[l];
                        Narrate(p, nullptr, Acore::StringFormat("{} shapes {} sorcery points into a level {} spell slot.", Who(p), price[l], l));
                        break;
                    }
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_CONVERT_SLOT:
            {
                // Font of Magic: the lowest unspent slot melts into sorcery points (its level)
                Sheet& s = GetSheet(p);
                for (int l = 1; l <= 3; ++l)
                    if (SlotsLeft(p, l) > 0)
                    {
                        ++s.slotsUsed[l];
                        s.spUsed = std::max(0, s.spUsed - l);
                        Narrate(p, nullptr, Acore::StringFormat("{} unravels a level {} slot into {} sorcery points.", Who(p), l, l));
                        break;
                    }
                SaveSheet(p);
                PushSheet(p);
                break;
            }
            case SPELL_WORD_OF_RADIANCE:
            case SPELL_THUNDERCLAP:
            {
                bool radiance = spell->Id == SPELL_WORD_OF_RADIANCE;
                std::vector<Unit*> caught;
                for (Unit* u : FoesNear(p, NOMINAL_MELEE_RANGE))  // right beside you (melee reach: the ring shows it)
                    caught.push_back(u);
                Narrate(p, nullptr, Acore::StringFormat("{} {}: {} - {} caught.", Who(p), radiance ? "Word of Radiance" : "Thunderclap",
                    radiance ? "searing light bursts from them" : "a deafening crack", caught.size()));
                for (Unit* u : caught)
                    SaveForDamage(p, u, spell, CON, Dice{ CantripDice(p), 6, 0 }, radiance ? DMG_RADIANT : DMG_THUNDER, false,
                        radiance ? "Word of Radiance" : "Thunderclap");
                break;
            }
            case SPELL_BLADE_WARD:
                if (c)
                    c->bladeWard = true;
                Narrate(p, nullptr, Acore::StringFormat("{} wards themselves against blades: bludgeoning, piercing and slashing damage halved "
                    "until their next turn.", Who(p)));
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                break;
            case SPELL_EARTH_TREMOR:
            {
                int lvl = CastLevel(p, spell->Id, 1);
                std::vector<Unit*> caught = FoesNear(p, 3.f);
                Narrate(p, nullptr, Acore::StringFormat("{} Earth Tremor: the ground heaves - {} caught.", Who(p), caught.size()));
                for (Unit* u : caught)
                    if (!SaveForDamage(p, u, spell, DEX, Dice{ lvl, 6, 0 }, DMG_BLUDGEONING, false, "Earth Tremor") && u->IsAlive())
                        KnockProne(p, u);
                break;
            }
            case SPELL_COLOR_SPRAY:
            {
                // 6d10 (+2d10 a slot level above 1st) hit points' worth in a 4.5 m cone, weakest first: blinded to your next turn
                int lvl = CastLevel(p, spell->Id, 1);
                std::string detail;
                int pool = Dice{ 6 + 2 * (lvl - 1), 10, 0 }.Roll(false, detail);
                std::vector<Unit*> caught;
                for (Unit* u : FoesNear(p, 4.5f))
                    if (p->HasInArc(float(M_PI) / 3.f, u))
                        caught.push_back(u);
                std::sort(caught.begin(), caught.end(), [](Unit* x, Unit* y) { return x->GetHealth() < y->GetHealth(); });
                Narrate(p, nullptr, Acore::StringFormat("{} Color Spray: {} = {} hit points' worth of dazzling colour.", Who(p), detail, pool));
                for (Unit* u : caught)
                {
                    if (int(u->GetHealth()) > pool)
                        break;
                    pool -= int(u->GetHealth());
                    if (Combatant* uc = CombatantOf(u->GetGUID()))
                    {
                        uc->blinded = true;
                        uc->blindedBy = p->GetGUID();
                        uc->blindSave = false;
                        Narrate(p, u, Acore::StringFormat("   {} is |cffc0c0c0blinded|r until your next turn.", Who(u)));
                    }
                }
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                break;
            }
            case SPELL_FIRE_SHIELD:
                if (c)
                    c->fireShield = true;
                Narrate(p, nullptr, Acore::StringFormat("{} wreathes themselves in a |cffff8040Fire Shield|r: cold damage halved, and 2d8 Fire "
                    "to anything that hits them in melee.", Who(p)));
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                break;
            case SPELL_MIRROR_IMAGE:
                if (c)
                    c->images = 3;
                Narrate(p, nullptr, Acore::StringFormat("Three illusory doubles of {} appear: an attack on them may strike a double instead.",
                    Who(p)));
                if (Encounter* e = EncounterOf(p->GetGUID()))
                    PushOrder(*e);
                break;
            case SPELL_ACTION_SURGE:
                if (c)
                {
                    ++GetSheet(p).actionSurgeUsed;
                    c->actionUsed = false;
                    c->extraAttacks = 0;
                    Narrate(p, nullptr, Acore::StringFormat("{} surges into |cffffd100Action|r: one more action this turn.", Who(p)));
                    SaveSheet(p);
                    PushSheet(p);
                    PushEconomy(p);
                }
                break;
            default:
                break;
        }
    }


    // ------------------------------------------------------------------ spells at the start of a turn
    // the caster's own short-lived spells run out as their next turn comes (Mind Sliver, Color Spray); Blade Ward is
    // over; Haste doubles the turn's movement, Slow halves it and takes the reaction
    void SpellTurnReset(Encounter& e, Combatant& c)
    {
        for (Combatant& o : e.order)
        {
            if (o.sliverBy == c.guid)
                o.sliverBy.Clear();
            if (o.blinded && !o.blindSave && o.blindedBy == c.guid)
            {
                o.blinded = false;
                o.blindedBy.Clear();
            }
        }
        c.bladeWard = false;
        if (!c.hastedBy.IsEmpty() && Held(c.hastedBy, SPELL_HASTE))
            c.moveMax *= 2.f;
        if (!c.slowBy.IsEmpty() && Held(c.slowBy, SPELL_SLOW))
        {
            c.moveMax *= 0.5f;
            c.noReaction = true;
        }
    }

    static Unit* FightUnit(Encounter& e, ObjectGuid g)
    {
        if (g.IsEmpty())
            return nullptr;
        for (Combatant const& o : e.order)
            if (o.guid == g && !o.gone)
                return e.GetUnit(o);
        return nullptr;
    }

    // acid still eating, the saves against what was laid on it, the lost turns (lethargy, a command, the laughter); true
    // if the turn is lost (or it died)
    bool SpellTurnStart(Encounter& e, Combatant& c, Unit* u)
    {
        if (c.acidDice)
        {
            std::string detail;
            DamageCtx d;
            d.attacker = FightUnit(e, c.acidBy);
            d.victim = u;
            d.amount = Dice{ c.acidDice, 4, 0 }.Roll(false, detail);
            d.type = DMG_ACID;
            c.acidDice = 0;
            c.acidBy.Clear();
            Narrate(u, nullptr, Acore::StringFormat("   The acid keeps eating at {}: {} = |cffffffff{}|r Acid", Who(u), detail, d.amount));
            ApplyDamage(d);
            if (!u->IsAlive() || e.phase == Encounter::PHASE_DONE)
                return true;
        }
        auto save = [&](Ability a, ObjectGuid by, char const* what)
        {
            Unit* src = FightUnit(e, by);
            return SavingThrow(src ? src : u, u, a, ConditionDC(by), true, what);
        };
        if (c.blinded && c.blindSave && save(CON, c.blindedBy, "Blindness"))
        {
            c.blinded = c.blindSave = false;
            c.blindedBy.Clear();
            Narrate(u, nullptr, Acore::StringFormat("   {} can see again.", Who(u)));
        }
        if (!c.slowBy.IsEmpty() && (!Held(c.slowBy, SPELL_SLOW) || save(WIS, c.slowBy, "Slow")))
        {
            c.slowBy.Clear();
            Narrate(u, nullptr, Acore::StringFormat("   {} shakes off the slowness.", Who(u)));
        }
        if (!c.enfeebledBy.IsEmpty() && (!Held(c.enfeebledBy, SPELL_RAY_OF_ENFEEBLEMENT) || save(CON, c.enfeebledBy, "Ray of Enfeeblement")))
        {
            c.enfeebledBy.Clear();
            Narrate(u, nullptr, Acore::StringFormat("   {}'s strength comes back.", Who(u)));
        }
        if (c.player && c.restrained && !c.restrainedBy.IsEmpty() && save(STR, c.restrainedBy, "breaking free"))
        {
            c.restrained = false;
            c.restrainedBy.Clear();
            c.moveMax = c.player ? Speed(u->ToPlayer()) : c.moveMax;
            Narrate(u, nullptr, Acore::StringFormat("   {} tears free.", Who(u)));
        }
        if (c.player && c.afraid && save(WIS, c.afraidBy, "Fear"))
        {
            c.afraid = false;
            c.afraidBy.Clear();
            Narrate(u, nullptr, Acore::StringFormat("   {} masters their fear.", Who(u)));
        }
        if (!c.hastedBy.IsEmpty() && !Held(c.hastedBy, SPELL_HASTE))
            c.hastedBy.Clear();
        if (!c.banishedBy.IsEmpty())
        {
            if (!Held(c.banishedBy, SPELL_BANISHMENT) || c.banishLeft <= 1)
            {
                c.banishedBy.Clear();
                c.banishLeft = 0;
                Narrate(u, nullptr, Acore::StringFormat("{} comes back from wherever it was sent.", Who(u)));
            }
            else
            {
                --c.banishLeft;
                Narrate(u, nullptr, Acore::StringFormat("{} is still |cffd080ffbanished|r.", Who(u)));
                return true;
            }
        }
        if (!c.killerBy.IsEmpty())
        {
            if (!Held(c.killerBy, SPELL_PHANTASMAL_KILLER))
                c.killerBy.Clear();
            else if (save(WIS, c.killerBy, "Phantasmal Killer"))
            {
                c.killerBy.Clear();
                if (c.afraid)
                {
                    c.afraid = false;
                    c.afraidBy.Clear();
                }
                Narrate(u, nullptr, Acore::StringFormat("   {} tears free of the nightmare.", Who(u)));
            }
            else
            {
                std::string detail;
                DamageCtx d;
                d.attacker = FightUnit(e, c.killerBy);
                d.victim = u;
                d.amount = Dice{ 4, 10, 0 }.Roll(false, detail);
                d.type = DMG_PSYCHIC;
                Narrate(u, nullptr, Acore::StringFormat("   The nightmare claws at {}: {} = |cffffffff{}|r Psychic", Who(u), detail, d.amount));
                ApplyDamage(d);
                if (!u->IsAlive() || e.phase == Encounter::PHASE_DONE)
                    return true;
            }
        }
        if (c.lethargic)
        {
            c.lethargic = false;
            Narrate(u, nullptr, Acore::StringFormat("{} is |cffaaaaaalethargic|r as the haste drains away, and loses the turn.", Who(u)));
            return true;
        }
        if (c.commanded)
        {
            c.commanded = false;
            Narrate(u, nullptr, Acore::StringFormat("{} obeys the command - \"|cffffd100Halt!|r\" - and loses the turn.", Who(u)));
            return true;
        }
        if (!c.laughingBy.IsEmpty())
        {
            if (!Held(c.laughingBy, SPELL_HIDEOUS_LAUGHTER))
                c.laughingBy.Clear();
            else if (save(WIS, c.laughingBy, "Hideous Laughter"))
            {
                c.laughingBy.Clear();
                c.prone = false;
                u->SetStandState(UNIT_STAND_STATE_STAND);
                Narrate(u, nullptr, Acore::StringFormat("   {} wheezes to a stop and gets up.", Who(u)));
            }
            else
            {
                Narrate(u, nullptr, Acore::StringFormat("{} is still |cffffd100helpless with laughter|r and loses the turn.", Who(u)));
                return true;
            }
        }
        return false;
    }

    // a creature about to attack someone under Sanctuary: a WIS save, or it can't (true: the ward holds)
    bool SanctuaryHolds(Creature* cr, Unit* ward)
    {
        Combatant* wc = ward ? CombatantOf(ward->GetGUID()) : nullptr;
        if (!cr || !wc || wc->sanctuaryBy.IsEmpty())
            return false;
        Player* by = ObjectAccessor::FindPlayer(wc->sanctuaryBy);
        bool saved = SavingThrow(by ? static_cast<Unit*>(by) : ward, cr, WIS, ConditionDC(wc->sanctuaryBy), true, "Sanctuary");
        if (!saved)
            Narrate(cr, ward, Acore::StringFormat("   {} can't bring itself to attack {}.", Who(cr), Who(ward)));
        return !saved;
    }

    int ConditionDC(ObjectGuid by)
    {
        if (by.IsEmpty())
            return 13;
        if (Player* p = ObjectAccessor::FindPlayer(by))
            return SpellSaveDC(p);
        if (Encounter* e = EncounterOf(by))
            if (Unit* u = FightUnit(*e, by))
                if (Creature* cr = u->ToCreature())
                    return CreatureSpellDC(cr);
        return 13;
    }

    // ------------------------------------------------------------------ the casting creatures
    // A creature's spells (its stat block's, tools/casters.py) are the players' spells, resolved here with its own
    // numbers: DC 8 + proficiency + its best mental modifier, attack the same less 8. Cantrips are at will (two dice
    // from CR 5); leveled spells a few times a fight, at their own level. CreaturePlanCast decides when.
    enum CastShape : uint8 { SHP_ONE, SHP_SPOT, SHP_AROUND, SHP_CONE, SHP_LINE, SHP_ALLY, SHP_SELF };
    enum CastRider : uint8 { RID_NONE, RID_SLOWED, RID_MOCKED, RID_SLIVER, RID_SICKEN, RID_GUIDED, RID_FRIGHT, RID_PRONE, RID_PUSH,
        RID_COMMAND, RID_LAUGH, RID_HOLD, RID_RESTRAIN, RID_BLIND, RID_ENFEEBLE, RID_AFRAID, RID_ENTRANCE, RID_OUTLINE, RID_NOREACT,
        RID_BANISH, RID_KILLER, RID_SPECIAL };
    struct CastDef
    {
        uint32 id;
        uint8 level;
        CastShape shape;
        float range, radius;
        int8 save;                           // -1: a spell attack
        bool melee;
        uint8 n, sides;                      // the damage dice (0: none)
        DmgType type;
        bool half;                           // half on a save
        CastRider rider;
        bool conc;
    };
    static CastDef const sCasts[] =
    {
        //  spell                   lvl shape      range  radius save  melee  n  d   type             half   rider         conc
        { SPELL_FIRE_BOLT,           0, SHP_ONE,   27.f, 0.f,  -1,   false, 1, 10, DMG_FIRE,        false, RID_NONE,     false },
        { SPELL_RAY_OF_FROST,        0, SHP_ONE,   18.f, 0.f,  -1,   false, 1, 8,  DMG_COLD,        false, RID_SLOWED,   false },
        { SPELL_CHILL_TOUCH,         0, SHP_ONE,   27.f, 0.f,  -1,   false, 1, 8,  DMG_NECROTIC,    false, RID_NONE,     false },
        { SPELL_PRODUCE_FLAME,       0, SHP_ONE,   18.f, 0.f,  -1,   false, 1, 8,  DMG_FIRE,        false, RID_NONE,     false },
        { SPELL_ELDRITCH_BLAST,      0, SHP_ONE,   27.f, 0.f,  -1,   false, 1, 10, DMG_FORCE,       false, RID_NONE,     false },
        { SPELL_SACRED_FLAME,        0, SHP_ONE,   18.f, 0.f,  DEX,  false, 1, 8,  DMG_RADIANT,     false, RID_NONE,     false },
        { SPELL_TOLL_THE_DEAD,       0, SHP_ONE,   18.f, 0.f,  WIS,  false, 1, 8,  DMG_NECROTIC,    false, RID_SPECIAL,  false },
        { SPELL_VICIOUS_MOCKERY,     0, SHP_ONE,   18.f, 0.f,  WIS,  false, 1, 4,  DMG_PSYCHIC,     false, RID_MOCKED,   false },
        { SPELL_FROSTBITE,           0, SHP_ONE,   18.f, 0.f,  CON,  false, 1, 6,  DMG_COLD,        false, RID_MOCKED,   false },
        { SPELL_MIND_SLIVER,         0, SHP_ONE,   18.f, 0.f,  INT,  false, 1, 6,  DMG_PSYCHIC,     false, RID_SLIVER,   false },
        { SPELL_POISON_SPRAY,        0, SHP_ONE,    3.f, 0.f,  CON,  false, 1, 12, DMG_POISON,      false, RID_NONE,     false },
        { SPELL_INFESTATION,         0, SHP_ONE,    9.f, 0.f,  CON,  false, 1, 6,  DMG_POISON,      false, RID_NONE,     false },
        { SPELL_ACID_SPLASH,         0, SHP_ONE,   18.f, 0.f,  DEX,  false, 1, 6,  DMG_ACID,        false, RID_NONE,     false },
        { SPELL_THUNDERCLAP,         0, SHP_AROUND, 0.f, 2.f,  CON,  false, 1, 6,  DMG_THUNDER,     false, RID_NONE,     false },
        { SPELL_WORD_OF_RADIANCE,    0, SHP_AROUND, 0.f, 2.f,  CON,  false, 1, 6,  DMG_RADIANT,     false, RID_NONE,     false },
        { SPELL_MAGIC_MISSILE,       1, SHP_ONE,   18.f, 0.f,  -1,   false, 3, 4,  DMG_FORCE,       false, RID_SPECIAL,  false },
        { SPELL_BURNING_HANDS,       1, SHP_CONE,   0.f, 5.f,  DEX,  false, 3, 6,  DMG_FIRE,        true,  RID_NONE,     false },
        { SPELL_THUNDERWAVE,         1, SHP_AROUND, 0.f, 4.5f, CON,  false, 2, 8,  DMG_THUNDER,     true,  RID_PUSH,     false },
        { SPELL_EARTH_TREMOR,        1, SHP_AROUND, 0.f, 3.f,  DEX,  false, 1, 6,  DMG_BLUDGEONING, false, RID_PRONE,    false },
        { SPELL_ARMS_OF_HADAR,       1, SHP_AROUND, 0.f, 3.f,  STR,  false, 2, 6,  DMG_NECROTIC,    true,  RID_NOREACT,  false },
        { SPELL_RAY_OF_SICKNESS,     1, SHP_ONE,   18.f, 0.f,  -1,   false, 2, 8,  DMG_POISON,      false, RID_SICKEN,   false },
        { SPELL_GUIDING_BOLT,        1, SHP_ONE,   27.f, 0.f,  -1,   false, 4, 6,  DMG_RADIANT,     false, RID_GUIDED,   false },
        { SPELL_INFLICT_WOUNDS,      1, SHP_ONE,    2.f, 0.f,  -1,   true,  3, 10, DMG_NECROTIC,    false, RID_NONE,     false },
        { SPELL_CATAPULT,            1, SHP_ONE,   18.f, 0.f,  DEX,  false, 3, 8,  DMG_BLUDGEONING, false, RID_NONE,     false },
        { SPELL_DISSONANT_WHISPERS,  1, SHP_ONE,   18.f, 0.f,  WIS,  false, 3, 6,  DMG_PSYCHIC,     true,  RID_FRIGHT,   false },
        { SPELL_COMMAND,             1, SHP_ONE,   18.f, 0.f,  WIS,  false, 0, 0,  DMG_FORCE,       false, RID_COMMAND,  false },
        { SPELL_HIDEOUS_LAUGHTER,    1, SHP_ONE,   18.f, 0.f,  WIS,  false, 0, 0,  DMG_FORCE,       false, RID_LAUGH,    true  },
        { SPELL_BANE,                1, SHP_ONE,   18.f, 9.f,  CHA,  false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  true  },
        { SPELL_FAERIE_FIRE,         1, SHP_ONE,   18.f, 0.f,  DEX,  false, 0, 0,  DMG_FORCE,       false, RID_OUTLINE,  true  },
        { SPELL_SLEEP,               1, SHP_SPOT,  27.f, 6.f,  -1,   false, 5, 8,  DMG_FORCE,       false, RID_SPECIAL,  false },
        { SPELL_ENTANGLE,            1, SHP_SPOT,  18.f, 6.f,  STR,  false, 0, 0,  DMG_FORCE,       false, RID_RESTRAIN, true  },
        { SPELL_HEALING_WORD,        1, SHP_ALLY,  18.f, 0.f,  -1,   false, 1, 4,  DMG_FORCE,       false, RID_SPECIAL,  false },
        { SPELL_CURE_WOUNDS,         1, SHP_ALLY,   2.f, 0.f,  -1,   false, 1, 8,  DMG_FORCE,       false, RID_SPECIAL,  false },
        { SPELL_SHIELD_OF_FAITH,     1, SHP_ALLY,  18.f, 0.f,  -1,   false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  true  },
        { SPELL_SCORCHING_RAY,       2, SHP_ONE,   18.f, 0.f,  -1,   false, 2, 6,  DMG_FIRE,        false, RID_SPECIAL,  false },
        { SPELL_SHATTER,             2, SHP_SPOT,  18.f, 3.f,  CON,  false, 3, 8,  DMG_THUNDER,     true,  RID_NONE,     false },
        { SPELL_SNOWBALL_SWARM,      2, SHP_SPOT,  18.f, 3.f,  DEX,  false, 3, 6,  DMG_COLD,        true,  RID_NONE,     false },
        { SPELL_WEB,                 2, SHP_SPOT,  18.f, 3.f,  DEX,  false, 0, 0,  DMG_FORCE,       false, RID_RESTRAIN, true  },
        { SPELL_HOLD_PERSON,         2, SHP_ONE,   18.f, 0.f,  WIS,  false, 0, 0,  DMG_FORCE,       false, RID_HOLD,     true  },
        { SPELL_BLINDNESS,           2, SHP_ONE,   18.f, 0.f,  CON,  false, 0, 0,  DMG_FORCE,       false, RID_BLIND,    false },
        { SPELL_MIND_SPIKE,          2, SHP_ONE,   18.f, 0.f,  WIS,  false, 3, 8,  DMG_PSYCHIC,     true,  RID_NONE,     false },
        { SPELL_ACID_ARROW,          2, SHP_ONE,   27.f, 0.f,  -1,   false, 4, 4,  DMG_ACID,        false, RID_SPECIAL,  false },
        { SPELL_RAY_OF_ENFEEBLEMENT, 2, SHP_ONE,   18.f, 0.f,  -1,   false, 0, 0,  DMG_FORCE,       false, RID_ENFEEBLE, true  },
        { SPELL_MIRROR_IMAGE,        2, SHP_SELF,   0.f, 0.f,  -1,   false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  false },
        { SPELL_BLUR,                2, SHP_SELF,   0.f, 0.f,  -1,   false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  true  },
        { SPELL_FIREBALL,            3, SHP_SPOT,  27.f, 6.f,  DEX,  false, 8, 6,  DMG_FIRE,        true,  RID_NONE,     false },
        { SPELL_LIGHTNING_BOLT,      3, SHP_LINE,  30.f, 1.5f, DEX,  false, 8, 6,  DMG_LIGHTNING,   true,  RID_NONE,     false },
        { SPELL_CALL_LIGHTNING,      3, SHP_SPOT,  27.f, 1.5f, DEX,  false, 3, 10, DMG_LIGHTNING,   true,  RID_NONE,     false },
        { SPELL_TIDAL_WAVE,          3, SHP_SPOT,  18.f, 4.5f, DEX,  false, 4, 8,  DMG_BLUDGEONING, true,  RID_PRONE,    false },
        { SPELL_HYPNOTIC_PATTERN,    3, SHP_SPOT,  18.f, 4.5f, WIS,  false, 0, 0,  DMG_FORCE,       false, RID_ENTRANCE, true  },
        { SPELL_FEAR,                3, SHP_CONE,   0.f, 9.f,  WIS,  false, 0, 0,  DMG_FORCE,       false, RID_AFRAID,   true  },
        { SPELL_SLOW,                3, SHP_ONE,   18.f, 6.f,  WIS,  false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  true  },
        { SPELL_VAMPIRIC_TOUCH,      3, SHP_ONE,    2.f, 0.f,  -1,   true,  3, 6,  DMG_NECROTIC,    false, RID_SPECIAL,  false },
        { SPELL_ICE_STORM,           4, SHP_SPOT,  27.f, 6.f,  DEX,  false, 4, 6,  DMG_COLD,        true,  RID_SPECIAL,  false },
        { SPELL_BLIGHT,              4, SHP_ONE,   18.f, 0.f,  CON,  false, 8, 8,  DMG_NECROTIC,    true,  RID_NONE,     false },
        { SPELL_VITRIOLIC_SPHERE,    4, SHP_SPOT,  27.f, 6.f,  DEX,  false, 10, 4, DMG_ACID,        true,  RID_SPECIAL,  false },
        { SPELL_BANISHMENT,          4, SHP_ONE,   18.f, 0.f,  CHA,  false, 0, 0,  DMG_FORCE,       false, RID_BANISH,   true  },
        { SPELL_PHANTASMAL_KILLER,   4, SHP_ONE,   18.f, 0.f,  WIS,  false, 0, 0,  DMG_FORCE,       false, RID_KILLER,   true  },
        { SPELL_BLACK_TENTACLES,     4, SHP_SPOT,  18.f, 6.f,  DEX,  false, 3, 6,  DMG_BLUDGEONING, false, RID_RESTRAIN, true  },
        { SPELL_GREATER_INVISIBILITY, 4, SHP_SELF,  0.f, 0.f,  -1,   false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  true  },
        { SPELL_STONESKIN,           4, SHP_SELF,   0.f, 0.f,  -1,   false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  true  },
        { SPELL_FIRE_SHIELD,         4, SHP_SELF,   0.f, 0.f,  -1,   false, 0, 0,  DMG_FORCE,       false, RID_SPECIAL,  false },
    };

    // a potion a creature can drink (the shops' potions, tools/shops.py): its healing (count 0: not a potion)
    static Dice PotionDice(uint32 item)
    {
        switch (item)
        {
            case 118:   return Dice{ 2, 4, 2 };      // Potion of Healing
            case 858:   return Dice{ 4, 4, 4 };      // Greater
            case 1710:  return Dice{ 8, 4, 8 };      // Superior
            default:    return Dice{};
        }
    }

    void RollCarried(Combatant& c, Creature* cr)
    {
        c.carrying.clear();
        for (auto const& [item, chance] : StatsOrDefault(cr).carries)
            if (roll_chance_i(chance))           // (not the d20s: a test's rigged dice stay on the rolls they were meant for)
                c.carrying.push_back(item);
    }

    // What the fallen leave (tools/loot.py), with the potions and scrolls they carried and didn't use: rolled for the
    // players clearing the encounter for the first time, and left on the body - right-click it, the loot window. The
    // bodies take turns among those players (a group shares each one by its loot rules), and a laden body lingers.
    // One still standing (it gave up) or gone already hands its things over instead.
    static constexpr uint32 LOOT_CORPSE_SECONDS = 300;

    void CreatureDrops(Encounter& e, std::vector<Player*> const& takers)
    {
        if (takers.empty())
            return;
        std::size_t turn = 0;
        for (Combatant& c : e.order)
        {
            if (c.player || c.extra)
                continue;
            std::vector<std::pair<uint32, uint32>> items;        // item, count
            for (uint32 item : c.carrying)
                items.emplace_back(item, 1);
            c.carrying.clear();
            uint32 coin = 0;
            Creature* cr = ObjectAccessor::GetCreature(*takers.front(), c.guid);
            if (cr)
            {
                CreatureStats const& st = StatsOrDefault(cr);
                if (st.coinMax && roll_chance_f(st.coinChance))  // (not the d20s: a test's rigged dice stay where they belong)
                    coin = urand(st.coinMin, st.coinMax);
                for (CreatureDrop const& d : st.drops)
                    if (roll_chance_f(d.chance))
                        items.emplace_back(Acore::Containers::SelectRandomContainerElement(d.items), urand(d.minCount, d.maxCount));
            }
            if (items.empty() && !coin)
                continue;
            Player* p = takers[turn++ % takers.size()];
            if (cr && cr->isDead() && cr->IsInWorld())
            {
                cr->loot.clear();
                cr->loot.lootOwnerGUID = p->GetGUID();
                cr->loot.sourceWorldObjectGUID = cr->GetGUID();
                for (auto const& [item, count] : items)
                    cr->loot.AddItem(LootStoreItem(item, 0, 100.f, false, LOOT_MODE_DEFAULT, 0, int32(count), uint8(count)));
                cr->loot.gold = coin;
                cr->SetLootRecipient(p, true);
                cr->SetDynamicFlag(UNIT_DYNFLAG_LOOTABLE);
                cr->SetCorpseRemoveTime(LOOT_CORPSE_SECONDS);
                Narrate(p, nullptr, Acore::StringFormat("|cffffd100{} has something on it - right-click the body to look.|r", c.name));
                continue;
            }
            if (coin)
            {
                p->ModifyMoney(int32(coin));
                Log(p, Acore::StringFormat("|cffffd100{} had {} copper on it.|r", c.name, coin));
            }
            for (auto const& [item, count] : items)
            {
                ItemTemplate const* t = sObjectMgr->GetItemTemplate(item);
                std::string name = t ? t->Name1 : "something";
                Narrate(p, nullptr, Acore::StringFormat("|cffffd100{} carried {} - {} takes it.|r", c.name, name, p->GetName()));
                GiveOrMail(p, item, count);
            }
        }
    }

    static CastDef const* FindCast(uint32 id)
    {
        for (CastDef const& d : sCasts)
            if (d.id == id)
                return &d;
        return nullptr;
    }

    bool CanCreatureCast(uint32 spellId) { return FindCast(spellId) != nullptr; }

    static int CreatureProf(Creature* c) { return StatsOrDefault(c).xp >= 1800 ? 3 : 2; }
    static int CreatureCastMod(Creature* c)
    {
        return std::max(AbilityMod(c, INT), std::max(AbilityMod(c, WIS), AbilityMod(c, CHA)));
    }
    int CreatureSpellDC(Creature* c) { return 8 + CreatureProf(c) + CreatureCastMod(c); }
    int CreatureSpellAttack(Creature* c) { return CreatureProf(c) + CreatureCastMod(c); }

    // out of the fight already: held, asleep, entranced, stunned, laughing, commanded
    static bool Helpless(Combatant const& t)
    {
        return t.held || t.asleep || t.entranced || t.stunned || !t.laughingBy.IsEmpty() || t.commanded || t.turned;
    }

    static bool Under(Combatant const& t, CastRider r)
    {
        switch (r)
        {
            case RID_HOLD:      return t.held;
            case RID_COMMAND:   return t.commanded;
            case RID_LAUGH:     return !t.laughingBy.IsEmpty();
            case RID_BLIND:     return t.blinded;
            case RID_RESTRAIN:  return t.restrained;
            case RID_AFRAID:    return t.afraid;
            case RID_ENTRANCE:  return t.entranced;
            case RID_ENFEEBLE:  return !t.enfeebledBy.IsEmpty();
            case RID_OUTLINE:   return t.outlined;
            case RID_PRONE:     return t.prone;
            case RID_BANISH:    return !t.banishedBy.IsEmpty();
            case RID_KILLER:    return !t.killerBy.IsEmpty();
            default:            return false;
        }
    }

    // what a rider is worth to the caster, in damage-like points (a lost turn is worth a lot)
    static float RiderValue(CastRider r)
    {
        switch (r)
        {
            case RID_HOLD: case RID_LAUGH: case RID_ENTRANCE: case RID_BANISH:      return 9.f;
            case RID_KILLER:                                                        return 12.f;
            case RID_COMMAND:                                                       return 6.f;
            case RID_RESTRAIN: case RID_BLIND: case RID_AFRAID: case RID_ENFEEBLE:  return 5.f;
            case RID_OUTLINE: case RID_SICKEN: case RID_PRONE:                      return 3.f;
            case RID_SLOWED: case RID_MOCKED: case RID_SLIVER: case RID_GUIDED: case RID_FRIGHT: case RID_PUSH: case RID_NOREACT:
                return 1.5f;
            default:                                                                return 0.f;
        }
    }

    static float AvgDice(Dice const& d) { return d.count * (d.sides + 1) / 2.f + d.bonus; }

    bool CreaturePlanCast(Encounter& e, Creature* cr, bool beforeMove)
    {
        e.aiCast = -1;
        Combatant* me = e.Find(cr->GetGUID());
        CreatureStats const& s = StatsOrDefault(cr);
        if (!me || (s.spells.empty() && me->carrying.empty()) || me->actionUsed)
            return false;   // (a creature with no spells may still carry a potion or a scroll)
        std::vector<Unit*> foes, friends;
        std::vector<Combatant*> foeC;
        for (Combatant& o : e.order)
        {
            if (o.gone || !o.alive)
                continue;
            Unit* u = e.GetUnit(o);
            if (!u || !u->IsAlive())
                continue;
            if (o.player && !o.downed)
            {
                foes.push_back(u);
                foeC.push_back(&o);
            }
            else if (!o.player)
                friends.push_back(u);
        }
        if (foes.empty())
            return false;
        int cd = s.xp >= 1800 ? 2 : 1;
        // its plain attack this turn (before it moves: from anywhere it could walk to) - a spell has to beat it
        float basic = 0.f;
        float walk = beforeMove ? me->moveMax : 0.f;
        for (Unit* f : foes)
        {
            float d = cr->GetExactDist(f);
            if (s.melee.valid() && d <= MeleeRange(cr, f) + walk)
                basic = std::max(basic, 0.65f * AvgDice(s.melee.dice));
            if (s.ranged.valid() && d <= s.ranged.range + walk && cr->IsWithinLOSInMap(f))
                basic = std::max(basic, 0.65f * AvgDice(s.ranged.dice));
        }
        float bestScore = basic * 1.1f + 0.5f;
        int best = -1;
        ObjectGuid bestT;
        Position bestAt = cr->GetPosition();
        auto see = [&](Unit* t, float range) { return cr->GetExactDist(t) <= range + t->GetCombatReach() && cr->IsWithinLOSInMap(t); };
        // its spells (with uses left), and a scroll it carries (a spell, once: index 100 + where it is in what it carries)
        std::vector<std::pair<CastDef const*, int>> cands;
        for (std::size_t i = 0; i < s.spells.size() && i < me->castUsed.size(); ++i)
            if (CastDef const* sd = FindCast(s.spells[i].id); sd &&
                !(s.spells[i].uses && me->castUsed[i] >= s.spells[i].uses + me->castBonus))   // (a bigger party: more uses)
                cands.emplace_back(sd, int(i));
        for (std::size_t k = 0; k < me->carrying.size(); ++k)
            if (ItemTemplate const* t = sObjectMgr->GetItemTemplate(me->carrying[k]))
                if (CastDef const* sd = FindCast(t->Spells[0].SpellId))
                    cands.emplace_back(sd, 100 + int(k));
        for (auto const& cand : cands)
        {
            CastDef const* d = cand.first;
            int idx = cand.second;
            if (d->conc && me->concentration && ConcentrationLive(e, *me))
                continue;                        // it won't drop the spell it holds
            float dmg = d->n * (d->sides + 1) / 2.f * (d->level ? 1 : cd) * (d->save < 0 ? 0.65f : (d->half ? 0.75f : 0.55f));
            float rider = RiderValue(d->rider);
            float lvl = d->level ? 2.f : 0.f;    // a leveled spell is what it carries them for: use it
            auto consider = [&](float score, Unit* t, Position const& at)
            {
                if (score > bestScore)
                {
                    bestScore = score;
                    best = idx;
                    bestT = t ? t->GetGUID() : cr->GetGUID();
                    bestAt = at;
                }
            };
            // a foe's worth to this spell: its damage, and the rider if it isn't already under it (or helpless)
            auto worth = [&](Combatant const& fc) -> float
            {
                float v = dmg;
                if (d->rider != RID_NONE && d->rider != RID_SPECIAL && !Helpless(fc) && !Under(fc, d->rider))
                    v += rider;
                return v;
            };
            switch (d->shape)
            {
                case SHP_ONE:
                    for (std::size_t k = 0; k < foes.size(); ++k)
                    {
                        Unit* f = foes[k];
                        Combatant const& fc = *foeC[k];
                        if (!see(f, d->range) || !fc.sanctuaryBy.IsEmpty())
                            continue;
                        float v = worth(fc);
                        if (d->n == 0 && d->rider != RID_SPECIAL && v <= 0.f)
                            continue;                // nothing to do to this one
                        switch (d->id)
                        {
                            case SPELL_MAGIC_MISSILE:   v = 3 * 3.5f; break;
                            case SPELL_SCORCHING_RAY:   v = 3 * 7.f * 0.65f; break;
                            case SPELL_ACID_ARROW:      v = dmg + 3.f; break;
                            case SPELL_TOLL_THE_DEAD:   v = (f->GetHealth() < f->GetMaxHealth() ? 6.5f : 4.5f) * cd * 0.55f; break;
                            case SPELL_VAMPIRIC_TOUCH:  v = dmg + (cr->GetHealthPct() < 70.f ? dmg * 0.5f : 0.f); break;
                            case SPELL_BANE:
                            case SPELL_SLOW:
                            {
                                v = 0.f;
                                float r = d->radius;
                                int most = d->id == SPELL_BANE ? 3 : 6;
                                int n = 0;
                                for (std::size_t j = 0; j < foes.size() && n < most; ++j)
                                    if (foes[j]->GetExactDist(f) <= r && (d->id == SPELL_BANE ? foeC[j]->banedBy.IsEmpty() : foeC[j]->slowBy.IsEmpty()) &&
                                        !Helpless(*foeC[j]))
                                    {
                                        ++n;
                                        v += d->id == SPELL_BANE ? 2.5f : 4.f;
                                    }
                                break;
                            }
                            default: break;
                        }
                        if (v <= 0.f)
                            continue;
                        consider(v + lvl - cr->GetExactDist(f) * 0.02f, f, f->GetPosition());
                    }
                    break;
                case SHP_SPOT:
                    for (Unit* f : foes)
                    {
                        if (!see(f, d->range))
                            continue;
                        Position at = f->GetPosition();
                        float v = 0.f;
                        int n = 0;
                        for (std::size_t k = 0; k < foes.size(); ++k)
                        {
                            if (foes[k]->GetExactDist2d(&at) > d->radius + AreaEdge(foes[k]))
                                continue;
                            ++n;
                            if (d->id == SPELL_SLEEP)
                                v += foes[k]->GetHealth() <= 20 && !Helpless(*foeC[k]) ? 9.f : 0.f;
                            else
                                v += worth(*foeC[k]);
                        }
                        if (n && v > 0.f)
                            consider(v + lvl, f, at);
                    }
                    break;
                case SHP_AROUND:
                {
                    float v = 0.f;
                    Unit* closest = nullptr;
                    for (std::size_t k = 0; k < foes.size(); ++k)
                        if (cr->GetExactDist(foes[k]) <= d->radius + AreaEdge(foes[k]))
                        {
                            v += worth(*foeC[k]);
                            if (!closest)
                                closest = foes[k];
                        }
                    if (closest && v > 0.f)
                        consider(v + lvl, closest, cr->GetPosition());
                    break;
                }
                case SHP_CONE:
                case SHP_LINE:
                    for (Unit* f : foes)
                    {
                        if (!see(f, d->shape == SHP_LINE ? d->range : d->radius))
                            continue;
                        float ang = cr->GetAngle(f);
                        float v = 0.f;
                        for (std::size_t k = 0; k < foes.size(); ++k)
                        {
                            Unit* g = foes[k];
                            float dx = g->GetPositionX() - cr->GetPositionX(), dy = g->GetPositionY() - cr->GetPositionY();
                            float along = dx * std::cos(ang) + dy * std::sin(ang);
                            float off = std::fabs(-dx * std::sin(ang) + dy * std::cos(ang));
                            bool in = d->shape == SHP_LINE ? (along >= 0.f && along <= d->range && off <= d->radius + AreaEdge(g))
                                : (cr->GetExactDist(g) <= d->radius + AreaEdge(g) && along > 0.f && off <= along * 0.58f + AreaEdge(g));
                            if (in)
                                v += worth(*foeC[k]);
                        }
                        if (v > 0.f)
                            consider(v + lvl, f, f->GetPosition());
                    }
                    break;
                case SHP_ALLY:
                    for (Unit* a : friends)
                    {
                        if (a != cr && !see(a, d->range))
                            continue;
                        if (d->id == SPELL_SHIELD_OF_FAITH)
                        {
                            Combatant* ac = e.Find(a->GetGUID());
                            if (ac && ac->faithBy.IsEmpty() && e.round <= 3)
                                consider(4.f, a, a->GetPosition());
                            continue;
                        }
                        float missing = float(a->GetMaxHealth() - a->GetHealth());
                        if (a->GetHealthPct() >= 50.f)
                            continue;
                        float heal = d->n * (d->sides + 1) / 2.f + CreatureCastMod(cr);
                        consider(std::min(missing, heal) * 1.2f + 2.f, a, a->GetPosition());
                    }
                    break;
                case SHP_SELF:
                {
                    bool foeClose = false;
                    for (Unit* f : foes)
                        if (cr->GetExactDist(f) <= 18.f)
                            foeClose = true;
                    if (!foeClose)
                        break;
                    if (d->id == SPELL_MIRROR_IMAGE && me->images == 0)
                        consider(7.f, cr, cr->GetPosition());
                    else if (d->id == SPELL_BLUR && me->concentration != SPELL_BLUR)
                        consider(6.f, cr, cr->GetPosition());
                    else if (d->id == SPELL_GREATER_INVISIBILITY && me->invisibleBy.IsEmpty())
                        consider(9.f, cr, cr->GetPosition());
                    else if (d->id == SPELL_STONESKIN && me->stoneskinBy.IsEmpty())
                        consider(8.f, cr, cr->GetPosition());
                    else if (d->id == SPELL_FIRE_SHIELD && !me->fireShield)
                        consider(7.f, cr, cr->GetPosition());
                    break;
                }
            }
        }
        // a potion, when it's badly hurt
        if (cr->GetHealthPct() < 35.f)
            for (std::size_t k = 0; k < me->carrying.size(); ++k)
                if (Dice pd = PotionDice(me->carrying[k]); pd.count)
                {
                    float v = std::min(float(cr->GetMaxHealth() - cr->GetHealth()), AvgDice(pd)) * 1.5f + 3.f;
                    if (v > bestScore)
                    {
                        bestScore = v;
                        best = 100 + int(k);
                        bestT = cr->GetGUID();
                        bestAt = cr->GetPosition();
                    }
                }
        if (best < 0)
            return false;
        e.aiCast = best;
        e.aiTarget = bestT;
        e.aiCastAt = bestAt;
        return true;
    }

    static CastDef const* PlannedCast(Encounter& e, Creature* cr)
    {
        if (e.aiCast >= 100)                     // something it carries: a scroll's spell (a potion has none)
        {
            Combatant* me = e.Find(cr->GetGUID());
            std::size_t k = std::size_t(e.aiCast - 100);
            ItemTemplate const* t = me && k < me->carrying.size() ? sObjectMgr->GetItemTemplate(me->carrying[k]) : nullptr;
            return t ? FindCast(t->Spells[0].SpellId) : nullptr;
        }
        CreatureStats const& s = StatsOrDefault(cr);
        if (e.aiCast < 0 || e.aiCast >= int(s.spells.size()))
            return nullptr;
        return FindCast(s.spells[e.aiCast].id);
    }

    void CreatureCastVisual(Encounter& e, Creature* cr)
    {
        CastDef const* d = PlannedCast(e, cr);
        if (!d)
        {
            if (e.aiCast >= 100)
                cr->HandleEmoteCommand(EMOTE_ONESHOT_EAT);   // a potion
            return;
        }
        Unit* t = FightUnit(e, e.aiTarget);
        if (t && t != cr)
            cr->SetFacingToObject(t);
        cr->HandleEmoteCommand(EMOTE_ONESHOT_SPELL_CAST);
        // the players' spell, for its look only (spell_dnd_generic resolves nothing for a creature caster)
        switch (d->shape)
        {
            case SHP_SPOT:
                cr->CastSpell(e.aiCastAt.GetPositionX(), e.aiCastAt.GetPositionY(), e.aiCastAt.GetPositionZ(), d->id, true);
                break;
            case SHP_SELF:
            case SHP_AROUND:
            case SHP_CONE:
                cr->CastSpell(cr, d->id, true);
                break;
            default:
                if (t)
                    cr->CastSpell(t, d->id, true);
                break;
        }
    }

    // what a creature's spell leaves on someone it reached
    static void CastRiderOn(Unit* by, Unit* u, CastRider r, int dc, std::string const& name)
    {
        Combatant* uc = CombatantOf(u->GetGUID());
        if (!uc || !u->IsAlive())
            return;
        switch (r)
        {
            case RID_SLOWED:
                uc->slowed = true;
                Narrate(by, u, Acore::StringFormat("   {} is |cff80c0ffChilled|r: -3 m movement next turn.", Who(u)));
                break;
            case RID_MOCKED:
                uc->mocked = true;
                Narrate(by, u, Acore::StringFormat("   {} is rattled: disadvantage on their next attack.", Who(u)));
                break;
            case RID_SLIVER:
                uc->sliverBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {}'s thoughts splinter: -1d4 on their next save.", Who(u)));
                break;
            case RID_SICKEN:
                if (!SavingThrow(by, u, CON, dc, true, name, true))
                {
                    if (Player* tp = u->ToPlayer(); tp && ItemImmune(tp, "poisoned"))
                        Narrate(by, u, Acore::StringFormat("   {} shrugs it off (their gear): not Poisoned.", Who(u)));
                    else
                    {
                        uc->poisoned = 2;
                        Narrate(by, u, Acore::StringFormat("   {} is |cff40c040Poisoned|r.", Who(u)));
                    }
                }
                break;
            case RID_GUIDED:
                uc->guided = true;
                Narrate(by, u, Acore::StringFormat("   {} glows: the next attack on them has advantage.", Who(u)));
                break;
            case RID_FRIGHT:
                uc->frightened = true;
                uc->frightenedBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {} is |cffc080ffFrightened|r until {}'s next turn.", Who(u), Who(by)));
                break;
            case RID_PRONE:
                KnockProne(by, u);
                break;
            case RID_PUSH:
                PushAway(by, u, 3.f);
                Narrate(by, u, Acore::StringFormat("   {} is thrown 3 m back.", Who(u)));
                break;
            case RID_COMMAND:
                uc->commanded = true;
                Narrate(by, u, Acore::StringFormat("   \"|cffffd100Halt!|r\" {} must obey: their next turn is lost.", Who(u)));
                break;
            case RID_LAUGH:
                uc->laughingBy = by->GetGUID();
                KnockProne(by, u);
                Narrate(by, u, Acore::StringFormat("   {} collapses in |cffffd100helpless laughter|r: prone, turns lost until they save "
                    "(WIS, each turn).", Who(u)));
                break;
            case RID_HOLD:
                uc->held = true;
                uc->heldBy = by->GetGUID();
                if (u->ToCreature())
                    u->SetUInt32Value(UNIT_NPC_EMOTESTATE, EMOTE_STATE_STUN);
                Narrate(by, u, Acore::StringFormat("   {} is |cffff8000Held|r: paralysed until they shake it off (WIS save each turn). "
                    "Attacks against them have advantage; melee hits from close by are critical.", Who(u)));
                break;
            case RID_RESTRAIN:
                uc->restrained = true;
                uc->restrainedBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {} is |cff60c060restrained|r: going nowhere until they tear free (STR save at "
                    "the start of each turn), easy to hit, and attacking at disadvantage.", Who(u)));
                break;
            case RID_BLIND:
                uc->blinded = true;
                uc->blindedBy = by->GetGUID();
                uc->blindSave = true;
                Narrate(by, u, Acore::StringFormat("   {} is |cffc0c0c0blinded|r: attacking at disadvantage, attacked at advantage "
                    "(a CON save at the start of each turn).", Who(u)));
                break;
            case RID_ENFEEBLE:
                uc->enfeebledBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {} is |cffa0a0a0enfeebled|r: their weapons deal half damage (a CON save each turn).",
                    Who(u)));
                break;
            case RID_AFRAID:
                uc->afraid = true;
                uc->afraidBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {} is |cffc080ffterrified|r: disadvantage on attacks (a WIS save each turn).", Who(u)));
                break;
            case RID_ENTRANCE:
                uc->entranced = true;
                uc->entrancedBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {} is |cffd080ffentranced|r: they do nothing until something hurts them.", Who(u)));
                break;
            case RID_OUTLINE:
                uc->outlined = true;
                uc->outlinedBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {} is outlined in faerie light: attacks against them have advantage.", Who(u)));
                break;
            case RID_NOREACT:
                uc->noReaction = true;
                break;
            case RID_BANISH:
                uc->banishedBy = by->GetGUID();
                uc->banishLeft = 10;
                Narrate(by, u, Acore::StringFormat("   {} |cffd080ffvanishes|r to another plane - no turns, nothing reaches them - while "
                    "{} holds the spell.", Who(u), Who(by)));
                break;
            case RID_KILLER:
                uc->afraid = true;
                uc->afraidBy = by->GetGUID();
                uc->killerBy = by->GetGUID();
                Narrate(by, u, Acore::StringFormat("   {} sees their deepest fear: |cffc080ffterrified|r, and 4d10 Psychic each turn they "
                    "fail a WIS save.", Who(u)));
                break;
            default:
                break;
        }
    }

    void CreatureCastResolve(Encounter& e, Creature* cr)
    {
        CastDef const* d = PlannedCast(e, cr);
        int i = e.aiCast;
        e.aiCast = -1;
        Combatant* me = e.Find(cr->GetGUID());
        if (!me || !cr->IsAlive() || i < 0)
            return;
        CreatureStats const& s = StatsOrDefault(cr);
        bool carried = i >= 100;
        if (carried)
        {
            std::size_t k = std::size_t(i - 100);
            if (k >= me->carrying.size())
                return;
            uint32 item = me->carrying[k];
            me->carrying.erase(me->carrying.begin() + std::ptrdiff_t(k));      // used up
            ItemTemplate const* it = sObjectMgr->GetItemTemplate(item);
            if (Dice pd = PotionDice(item); pd.count)
            {
                std::string detail;
                int amount = pd.Roll(false, detail);
                Narrate(cr, nullptr, Acore::StringFormat("{} gulps down a {}: {} = |cff80ff80{}|r hit points.", Who(cr),
                    it ? it->Name1 : "potion", detail, amount));
                ApplyHeal(cr, cr, amount, nullptr);
                PushOrder(e);
                return;
            }
            Narrate(cr, nullptr, Acore::StringFormat("{} unrolls a {} and reads it aloud!", Who(cr), it ? it->Name1 : "scroll"));
        }
        if (!d)
            return;
        if (!carried && s.spells[i].uses)
            ++me->castUsed[i];
        struct ScrollDc { ScrollDc(int dc) { sCreatureScrollDc = dc; } ~ScrollDc() { sCreatureScrollDc = 0; } } scrollDc(carried ?
            (d->level >= 3 ? 15 : 13) : 0);      // a scroll's numbers: DC 13 / +5, DC 15 / +7 from 3rd level
        SpellInfo const* info = sSpellMgr->GetSpellInfo(d->id);
        std::string name = info && info->SpellName[0] ? info->SpellName[0] : "a spell";
        Unit* t = FightUnit(e, e.aiTarget);
        if (d->conc)
        {
            if (me->concentration)
                EndConcentration(cr, Acore::StringFormat(" - {} casts {}", me->name, name));
            me->concentration = d->id;
        }
        int dc = carried ? sCreatureScrollDc : CreatureSpellDC(cr), atk = carried ? dc - 8 : CreatureSpellAttack(cr);
        int cd = s.xp >= 1800 ? 2 : 1;
        Dice dice{ d->n * (d->level ? 1 : cd), d->sides, 0 };
        sCurSpell = 0;
        std::string left = carried ? " (from the scroll)" : s.spells[i].uses ?
            Acore::StringFormat(" ({} left)", int(s.spells[i].uses) + int(me->castBonus) - int(me->castUsed[i])) : "";
        Narrate(cr, t, Acore::StringFormat("{} casts |cffd080ff{}|r{} (save DC {}, +{} to hit).", Who(cr), name, left, dc, atk));
        // who it reaches
        std::vector<Unit*> caught;
        switch (d->shape)
        {
            case SHP_ONE:
            case SHP_ALLY:
                if (t && t->IsAlive())
                    caught.push_back(t);
                break;
            case SHP_SELF:
                caught.push_back(cr);
                break;
            case SHP_SPOT:
                caught = FoesAt(cr, e.aiCastAt, d->radius);
                break;
            case SHP_AROUND:
                caught = FoesAt(cr, cr->GetPosition(), d->radius);
                break;
            case SHP_CONE:
            case SHP_LINE:
            {
                float ang = t ? cr->GetAngle(t) : cr->GetOrientation();
                for (Unit* g : FoesAt(cr, cr->GetPosition(), d->shape == SHP_LINE ? d->range : d->radius))
                {
                    float dx = g->GetPositionX() - cr->GetPositionX(), dy = g->GetPositionY() - cr->GetPositionY();
                    float along = dx * std::cos(ang) + dy * std::sin(ang);
                    float off = std::fabs(-dx * std::sin(ang) + dy * std::cos(ang));
                    if (d->shape == SHP_LINE ? (along >= 0.f && off <= d->radius + AreaEdge(g))
                        : (along > 0.f && off <= along * 0.58f + AreaEdge(g)))
                        caught.push_back(g);
                }
                break;
            }
        }
        switch (d->id)
        {
            case SPELL_MAGIC_MISSILE:
                for (int k = 0; k < 3 && t && t->IsAlive(); ++k)
                {
                    std::string detail;
                    DamageCtx dm;
                    dm.attacker = cr;
                    dm.victim = t;
                    dm.amount = Dice{ 1, 4, 1 }.Roll(false, detail);
                    dm.type = DMG_FORCE;
                    dm.spell = info;
                    Narrate(cr, t, Acore::StringFormat("   dart {}: {} = |cffffffff{}|r Force", k + 1, detail, dm.amount));
                    ApplyDamage(dm);
                }
                return;
            case SPELL_SCORCHING_RAY:
                for (int k = 0; k < 3 && t && t->IsAlive(); ++k)
                    AttackRoll(cr, t, Acore::StringFormat("Scorching Ray ({})", k + 1), atk, dice, DMG_FIRE, info, false, false);
                return;
            case SPELL_SLEEP:
            {
                std::string detail;
                int pool = dice.Roll(false, detail);
                std::sort(caught.begin(), caught.end(), [](Unit* x, Unit* y) { return x->GetHealth() < y->GetHealth(); });
                Narrate(cr, nullptr, Acore::StringFormat("   {} = {} hit points' worth of drowsiness.", detail, pool));
                for (Unit* u : caught)
                {
                    if (Player* ep = u->ToPlayer(); ep && ep->getRace() == RACE_NIGHTELF)
                    {
                        Narrate(cr, u, Acore::StringFormat("   {} shrugs it off: magic can't put an elf to sleep.", Who(u)));
                        continue;
                    }
                    if (int(u->GetHealth()) > pool)
                        break;
                    pool -= int(u->GetHealth());
                    if (Combatant* uc = CombatantOf(u->GetGUID()))
                    {
                        uc->asleep = true;
                        u->SetStandState(UNIT_STAND_STATE_SLEEP);
                        Narrate(cr, u, Acore::StringFormat("   {} falls |cff9ad0ffasleep|r - until something hurts them.", Who(u)));
                    }
                }
                PushOrder(e);
                return;
            }
            case SPELL_HEALING_WORD:
            case SPELL_CURE_WOUNDS:
                if (t && t->IsAlive())
                {
                    std::string detail;
                    int amount = std::max(1, Dice{ dice.count, dice.sides, CreatureCastMod(cr) }.Roll(false, detail));
                    Narrate(cr, t, Acore::StringFormat("   {} regains {} = |cff80ff80{}|r hit points.", Who(t), detail, amount));
                    ApplyHeal(cr, t, amount, info);
                }
                return;
            case SPELL_SHIELD_OF_FAITH:
                if (Combatant* tc = t ? CombatantOf(t->GetGUID()) : nullptr)
                {
                    tc->faithBy = cr->GetGUID();
                    Narrate(cr, t, Acore::StringFormat("   A shimmering field surrounds {}: +2 Armour Class.", Who(t)));
                    PushOrder(e);
                }
                return;
            case SPELL_MIRROR_IMAGE:
                me->images = 3;
                Narrate(cr, nullptr, Acore::StringFormat("   Three illusory doubles of {} appear.", Who(cr)));
                PushOrder(e);
                return;
            case SPELL_GREATER_INVISIBILITY:
                me->invisibleBy = cr->GetGUID();
                Narrate(cr, nullptr, Acore::StringFormat("   {} fades from sight: its attacks have advantage, attacks on it disadvantage.",
                    Who(cr)));
                PushOrder(e);
                return;
            case SPELL_STONESKIN:
                me->stoneskinBy = cr->GetGUID();
                Narrate(cr, nullptr, Acore::StringFormat("   {}'s skin turns to stone: weapon damage halved.", Who(cr)));
                PushOrder(e);
                return;
            case SPELL_FIRE_SHIELD:
                me->fireShield = true;
                Narrate(cr, nullptr, Acore::StringFormat("   Flames wreathe {}: whoever strikes it in melee burns.", Who(cr)));
                PushOrder(e);
                return;
            case SPELL_ICE_STORM:
                for (Unit* u : caught)
                    if (u->IsAlive())
                        SaveTwoDamages(cr, u, info, DEX, Dice{ 2, 8, 0 }, DMG_BLUDGEONING, Dice{ 4, 6, 0 }, DMG_COLD, name);
                PushOrder(e);
                return;
            case SPELL_VITRIOLIC_SPHERE:
                for (Unit* u : caught)
                    if (u->IsAlive() && !SaveForDamage(cr, u, info, DEX, dice, DMG_ACID, true, name) && u->IsAlive())
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                        {
                            uc->acidDice = 5;
                            uc->acidBy = cr->GetGUID();
                            Narrate(cr, u, "   The acid clings: 5d4 more at the start of their next turn.");
                        }
                PushOrder(e);
                return;
            case SPELL_BLUR:
                Narrate(cr, nullptr, Acore::StringFormat("   {}'s outline blurs: attacks on it have disadvantage.", Who(cr)));
                return;
            case SPELL_BANE:
            case SPELL_SLOW:
            {
                if (!t)
                    return;
                bool bane = d->id == SPELL_BANE;
                std::vector<Unit*> who{ t };
                std::vector<Unit*> others = FoesAt(cr, t->GetPosition(), d->radius);
                std::sort(others.begin(), others.end(), [t](Unit* x, Unit* y) { return x->GetExactDist(t) < y->GetExactDist(t); });
                for (Unit* o : others)
                    if (o != t && who.size() < (bane ? 3u : 6u))
                        who.push_back(o);
                for (Unit* u : who)
                    if (!SavingThrow(cr, u, bane ? CHA : WIS, dc, true, name))
                        if (Combatant* uc = CombatantOf(u->GetGUID()))
                        {
                            if (bane)
                            {
                                uc->banedBy = cr->GetGUID();
                                Narrate(cr, u, Acore::StringFormat("   {} is |cffa080ffbaned|r: -1d4 on attacks and saves.", Who(u)));
                            }
                            else
                            {
                                uc->slowBy = cr->GetGUID();
                                uc->noReaction = true;
                                Narrate(cr, u, Acore::StringFormat("   {} is |cff8080ffslowed|r: -2 AC, half speed, no reactions, -2 on DEX "
                                    "saves (a WIS save each turn).", Who(u)));
                            }
                        }
                PushOrder(e);
                return;
            }
            case SPELL_VAMPIRIC_TOUCH:
            {
                int dealt = 0;
                if (t && AttackRoll(cr, t, name, atk, dice, DMG_NECROTIC, info, true, false, &dealt) && dealt > 1)
                {
                    ApplyHeal(cr, cr, dealt / 2, info);
                    Narrate(cr, nullptr, Acore::StringFormat("   {} drinks the life: |cff80ff80{}|r hit points.", Who(cr), dealt / 2));
                }
                return;
            }
            case SPELL_ACID_ARROW:
                if (!t)
                    return;
                if (AttackRoll(cr, t, name, atk, dice, DMG_ACID, info, false, false))
                {
                    if (Combatant* tc = CombatantOf(t->GetGUID()); tc && t->IsAlive())
                    {
                        tc->acidDice = 2;
                        tc->acidBy = cr->GetGUID();
                        Narrate(cr, t, "   The acid keeps eating: 2d4 more at the start of their next turn.");
                    }
                }
                else if (t->IsAlive())
                {
                    std::string detail;
                    DamageCtx dm;
                    dm.attacker = cr;
                    dm.victim = t;
                    dm.amount = dice.Roll(false, detail) / 2;
                    dm.type = DMG_ACID;
                    dm.spell = info;
                    Narrate(cr, t, Acore::StringFormat("   The acid splashes {} anyway: {} halved = |cffffffff{}|r Acid", Who(t), detail, dm.amount));
                    ApplyDamage(dm);
                }
                return;
            case SPELL_TOLL_THE_DEAD:
                if (t)
                    SaveForDamage(cr, t, info, WIS, Dice{ cd, t->GetHealth() < t->GetMaxHealth() ? 12 : 8, 0 }, DMG_NECROTIC, false, name);
                return;
            default:
                break;
        }
        if (caught.empty())
            Narrate(cr, nullptr, "   It catches nobody.");
        for (Unit* u : caught)
        {
            if (!u->IsAlive())
                continue;
            bool landed;
            if (d->save < 0)
                landed = d->n ? AttackRoll(cr, u, name, atk, dice, d->type, info, d->melee, false) : SpellAttackHits(cr, u, name, atk);
            else if (d->n)
                landed = !SaveForDamage(cr, u, info, Ability(d->save), dice, d->type, d->half, name);
            else
                landed = !SavingThrow(cr, u, Ability(d->save), dc, true, name);
            if (landed)
                CastRiderOn(cr, u, d->rider, dc, name);
        }
        PushOrder(e);
    }

    // ------------------------------------------------------------------ rests
    // a wand (tools/premium.py): an item that casts one of our spells and keeps its charges (a scroll's are -1: used up)
    static bool IsWand(ItemTemplate const* t)
    {
        return t && t->Spells[0].SpellId && GetAction(t->Spells[0].SpellId) && t->Spells[0].SpellCharges > 0;
    }

    // every wand in the pack (and the bags in it) gets its charges back; how many were recharged
    static int RechargeWands(Player* p)
    {
        int n = 0;
        auto top = [&](Item* it)
        {
            if (!it || !IsWand(it->GetTemplate()))
                return;
            int full = it->GetTemplate()->Spells[0].SpellCharges;
            if (it->GetSpellCharges(0) < full)
            {
                it->SetSpellCharges(0, full);
                it->SetState(ITEM_CHANGED, p);
                ++n;
            }
        };
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            top(p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
        for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
            if (Bag* b = p->GetBagByPos(bag))
                for (uint32 i = 0; i < b->GetBagSize(); ++i)
                    top(b->GetItemByPos(uint8(i)));
        return n;
    }

    void LongRest(Player* p)
    {
        Sheet& s = GetSheet(p);
        if (RechargeWands(p))
            Log(p, "|cffb48cffYour wands hum: every charge is back.|r");
        s.slotsUsed.fill(0);
        s.shortRestsUsed = 0;
        s.arcaneRecoveryUsed = false;
        s.tempHp = 0;
        s.wardHp = 0;                        // the Arcane Ward fades; the next abjuration cast raises it anew
        s.wardMade = false;
        s.secondWindUsed = s.actionSurgeUsed = s.supUsed = 0;
        s.rageUsed = s.kiUsed = s.spUsed = s.tidesUsed = s.wholenessUsed = 0;
        s.patronUsed = s.patron6Used = s.agathys = 0;
        s.inspirationUsed = s.wildShapeUsed = s.naturalRecoveryUsed = s.channelUsed = s.wrathUsed = 0;
        EndWildShape(p, "");
        ForgetBuffs(p);                      // Bless, Haste... cast to last some fights end
        p->RemoveAurasDueToSpell(SPELL_AGATHYS_AURA);
        p->RemoveAurasDueToSpell(SPELL_MAGE_ARMOR);
        p->RemoveAurasDueToSpell(SPELL_FALSE_LIFE);
        p->RemoveAurasDueToSpell(SPELL_ENHANCED_LEAP);
        p->SetFullHealth();
        SaveSheet(p);
        Log(p, IsFighter(p) ? "|cff80ff80Long Rest: hit points, short rests and your fighter's resources restored.|r"
            : "|cff80ff80Long Rest: hit points, spell slots and short rests restored.|r");
        PushSheet(p);
    }

    void ShortRest(Player* p)
    {
        Sheet& s = GetSheet(p);
        if (s.shortRestsUsed >= 2)
        {
            Error(p, "No short rests left. Take a long rest (Hearthstone).");
            return;
        }
        ++s.shortRestsUsed;
        // Durable: a short rest brings you back to full
        int heal = HasFeat(p, "Durable") ? int(p->GetMaxHealth() - p->GetHealth()) : std::max<int>(1, p->GetMaxHealth() / 2);
        p->SetHealth(std::min<uint32>(p->GetMaxHealth(), p->GetHealth() + heal));
        std::string extra;
        if (IsClass(p, CLASS_WIZARD) && !s.arcaneRecoveryUsed)
        {
            // Arcane Recovery: recover spell slot levels up to half the wizard level (rounded up)
            int budget = (ClassLevel(p, CLASS_WIZARD) + 1) / 2;
            for (int lvl = std::min(5, budget); lvl >= 1 && budget > 0; --lvl)
                while (lvl <= budget && s.slotsUsed[lvl] > 0)
                {
                    --s.slotsUsed[lvl];
                    budget -= lvl;
                    s.arcaneRecoveryUsed = true;
                }
            if (s.arcaneRecoveryUsed)
                extra = " Arcane Recovery restores spell slots.";
        }
        if (IsClass(p, CLASS_FIGHTER) && (s.secondWindUsed || s.actionSurgeUsed || s.supUsed))
        {
            s.secondWindUsed = s.actionSurgeUsed = s.supUsed = 0;
            extra += ClassLevel(p, CLASS_FIGHTER) >= 2 ? " Second Wind and Action Surge are ready again." : " Second Wind is ready again.";
            if (SuperiorityMax(p) > 0)
                extra += " Superiority dice restored.";
        }
        else if (s.supUsed)
        {
            s.supUsed = 0;                   // Martial Adept on a wizard
            extra += " Superiority dice restored.";
        }
        if (s.kiUsed)
        {
            s.kiUsed = 0;                    // a monk's ki
            extra += " Your ki returns.";
        }
        if (IsClass(p, CLASS_DND_WARLOCK) && CasterLevel(p) > 0)
        {
            // Pact Magic beside a full caster's slots: the pact's own come back (at the pact level)
            int pl = PactLevel(p);
            s.slotsUsed[pl] = std::max(0, s.slotsUsed[pl] - PactSlots(p));
            s.patronUsed = s.patron6Used = 0;
            extra += " Your patron restores your Pact Magic.";
        }
        else if (IsClass(p, CLASS_DND_WARLOCK))
        {
            s.slotsUsed.fill(0);             // Pact Magic comes back on a short rest
            s.patronUsed = s.patron6Used = 0;
            extra += " Your patron restores your Pact Magic.";
        }
        if (ClassLevel(p, CLASS_BARD) >= 5 && s.inspirationUsed)
        {
            s.inspirationUsed = 0;           // Font of Inspiration
            extra += " Your Bardic Inspiration returns.";
        }
        if (IsClass(p, CLASS_CLERIC) && s.channelUsed)
        {
            s.channelUsed = 0;
            extra += " Channel Divinity is ready again.";
        }
        if (IsClass(p, CLASS_DND_DRUID) && s.wildShapeUsed)
        {
            s.wildShapeUsed = 0;
            extra += " Wild Shape is ready again.";
        }
        if (IsSubclass(p, "Land") && ClassLevel(p, CLASS_DND_DRUID) >= 2 && !s.naturalRecoveryUsed)
        {
            // Natural Recovery: spell slot levels back up to half the druid level (rounded up), once a long rest
            int budget = (ClassLevel(p, CLASS_DND_DRUID) + 1) / 2;
            for (int lvl = std::min(5, budget); lvl >= 1 && budget > 0; --lvl)
                while (lvl <= budget && s.slotsUsed[lvl] > 0)
                {
                    --s.slotsUsed[lvl];
                    budget -= lvl;
                    s.naturalRecoveryUsed = 1;
                }
            if (s.naturalRecoveryUsed)
                extra += " Natural Recovery restores spell slots.";
        }
        // Song of Rest: a bard (level 2+) in the party - this one or another within 30 m - adds 1d6
        {
            bool song = ClassLevel(p, CLASS_BARD) >= 2;
            p->GetMap()->DoForAllPlayers([&](Player* o)
            {
                if (o != p && ClassLevel(o, CLASS_BARD) >= 2 && o->GetExactDist(p) <= 30.f)
                    song = true;
            });
            if (song)
            {
                int tune = D(6);
                p->SetHealth(std::min<uint32>(p->GetMaxHealth(), p->GetHealth() + tune));
                heal += tune;
                extra += Acore::StringFormat(" Song of Rest: +{}.", tune);
            }
        }
        if (IsSubclass(p, "Abjuration") && ClassLevel(p, CLASS_WIZARD) >= 6 && s.wardMade)
        {
            s.wardHp = 2 * ClassLevel(p, CLASS_WIZARD) + Mod(s.abil[INT]);      // Warded Rest
            extra += " Your Arcane Ward is restored.";
        }
        SaveSheet(p);
        PushSheet(p);
        Log(p, Acore::StringFormat("|cff80ff80Short Rest ({}/2): healed {} HP.{}|r", s.shortRestsUsed, heal, extra));
        PushSheet(p);
    }

    // ------------------------------------------------------------------ new characters
    static bool AllowedSpell(uint32 id)
    {
        if (GetAction(id))
            return true;
        SpellInfo const* info = sSpellMgr->GetSpellInfo(id);
        if (!info)
            return true;
        // class spells (any SpellFamily) go; skills, languages, professions and passives without a family stay
        if (info->SpellFamilyName != SPELLFAMILY_GENERIC)
            return false;
        static uint32 const racials[] = { 20589, 20549, 7744, 20594, 58984, 59752, 28880, 59542, 59543, 59544, 59545, 59547, 59548,
            26297, 20572, 33697, 33702, 28730, 25046, 50613, 20577, 20555, 20557, 20550, 20551, 20552, 20591, 20592, 20593, 20596,
            20579, 21009, 20582, 20583, 20585, 20573, 20574, 6562, 28875, 5227, 7744, 20598, 20599, 20864, 58943, 822, 20599, 20600,
            2481, 20595, 59224, 20597, 58985, 3018, 2764, 5019, 75 };
        for (uint32 r : racials)
            if (r == id)
                return false;
        return true;
    }

    // a spell learned on level-up goes on the first free button of the lower bars (bottom left, then bottom right)
    static void PutOnBar(Player* p, uint32 spellId)
    {
        for (uint8 b = 0; b < MAX_ACTION_BUTTONS; ++b)
            if (ActionButton const* ab = p->GetActionButton(b))
                if (ab->GetType() == ACTION_BUTTON_SPELL && ab->GetAction() == spellId)
                    return;
        for (uint8 first : { 60, 48 })           // bottom left, then bottom right (72+ is a stance bar: not drawn)
            for (uint8 b = first; b < first + 12; ++b)
                if (!p->GetActionButton(b))
                {
                    p->addActionButton(b, spellId, ACTION_BUTTON_SPELL);
                    p->SendActionButtons(1);
                    return;
                }
    }

    // every class action, and whether this character has it now (by class, level, subclass and picks)
    std::vector<uint32> const& ClassActions()
    {
        static std::vector<uint32> const v = { SPELL_RANGED_ATTACK, SPELL_SECOND_WIND, SPELL_ACTION_SURGE, SPELL_TRIP_ATTACK,
            SPELL_PUSHING_ATTACK, SPELL_MENACING_ATTACK, SPELL_RAGE, SPELL_RECKLESS_ATTACK, SPELL_FRENZIED_STRIKE, SPELL_HIDE,
            SPELL_CUNNING_DASH, SPELL_CUNNING_DISENGAGE, SPELL_UNARMED_STRIKE, SPELL_FLURRY, SPELL_PATIENT_DEFENSE,
            SPELL_STEP_OF_THE_WIND, SPELL_STUNNING_STRIKE, SPELL_WHOLENESS, SPELL_CLOAK_OF_SHADOWS, SPELL_SHADOW_STEP,
            SPELL_QUICKENED, SPELL_TWINNED, SPELL_HEIGHTENED, SPELL_EMPOWERED, SPELL_CREATE_SLOT, SPELL_CONVERT_SLOT,
            SPELL_TIDES_OF_CHAOS, SPELL_BEND_LUCK, SPELL_ELDRITCH_BLAST, SPELL_HEX, SPELL_ARMOR_OF_AGATHYS, SPELL_HELLISH_REBUKE,
            SPELL_ARMS_OF_HADAR, SPELL_DISSONANT_WHISPERS, SPELL_FAERIE_FIRE, SPELL_VAMPIRIC_TOUCH, SPELL_FEY_PRESENCE,
            SPELL_DARK_ONES_LUCK, SPELL_OFFHAND_ATTACK, SPELL_VICIOUS_MOCKERY, SPELL_BARDIC_INSPIRATION, SPELL_HEALING_WORD,
            SPELL_CURE_WOUNDS, SPELL_THUNDERWAVE, SPELL_HYPNOTIC_PATTERN, SPELL_PRODUCE_FLAME, SPELL_SHILLELAGH, SPELL_ENTANGLE,
            SPELL_MOONBEAM, SPELL_CALL_LIGHTNING, SPELL_BARKSKIN, SPELL_SHAPE_WOLF, SPELL_SHAPE_BEAR, SPELL_SHAPE_DIRE_WOLF,
            SPELL_SHAPE_SABRETOOTH, SPELL_REVERT_SHAPE, SPELL_CHILL_TOUCH, SPELL_ACID_SPLASH, SPELL_POISON_SPRAY,
            SPELL_RAY_OF_SICKNESS, SPELL_WITCH_BOLT, SPELL_SLEEP, SPELL_HEROISM, SPELL_CLOUD_OF_DAGGERS, SPELL_WEB, SPELL_BLUR,
            SPELL_FEAR, SPELL_STINKING_CLOUD, SPELL_HUNGER_OF_HADAR, SPELL_SLEET_STORM, SPELL_SACRED_FLAME, SPELL_TOLL_THE_DEAD,
            SPELL_BLESS, SPELL_GUIDING_BOLT, SPELL_INFLICT_WOUNDS, SPELL_SHIELD_OF_FAITH, SPELL_AID, SPELL_LESSER_RESTORATION,
            SPELL_PRAYER_OF_HEALING, SPELL_SPIRIT_GUARDIANS, SPELL_MASS_HEALING_WORD, SPELL_TURN_UNDEAD, SPELL_PRESERVE_LIFE,
            SPELL_DESTRUCTIVE_WRATH, SPELL_THORN_WHIP, SPELL_FROSTBITE, SPELL_MIND_SLIVER, SPELL_WORD_OF_RADIANCE, SPELL_THUNDERCLAP,
            SPELL_INFESTATION, SPELL_PRIMAL_SAVAGERY, SPELL_BLADE_WARD, SPELL_CREATE_BONFIRE, SPELL_COMMAND, SPELL_HIDEOUS_LAUGHTER,
            SPELL_BANE, SPELL_EARTH_TREMOR, SPELL_CATAPULT, SPELL_CHAOS_BOLT, SPELL_SANCTUARY, SPELL_COLOR_SPRAY,
            SPELL_SPIRITUAL_WEAPON, SPELL_ACID_ARROW, SPELL_BLINDNESS, SPELL_MIRROR_IMAGE, SPELL_MIND_SPIKE, SPELL_SNOWBALL_SWARM,
            SPELL_FLAMING_SPHERE, SPELL_RAY_OF_ENFEEBLEMENT, SPELL_HASTE, SPELL_SLOW, SPELL_DISPEL_MAGIC, SPELL_THUNDER_STEP,
            SPELL_TIDAL_WAVE, SPELL_AURA_OF_VITALITY, SPELL_REVIVIFY, SPELL_ICE_STORM, SPELL_BLIGHT, SPELL_VITRIOLIC_SPHERE, SPELL_BANISHMENT,
            SPELL_GREATER_INVISIBILITY, SPELL_STONESKIN, SPELL_DEATH_WARD, SPELL_DIMENSION_DOOR, SPELL_BLACK_TENTACLES,
            SPELL_PHANTASMAL_KILLER, SPELL_FIRE_SHIELD };
        return v;
    }

    // one class's actions and spells, by its own level: a cleric 1 / wizard 4 has no 2nd-level cleric spells (5e's rule
    // for multiclass spellcasters: what each class knows goes by that class's level; the slots are shared)
    static bool ClassKit(Player* p, uint8 cls, uint32 id)
    {
        int lvl = ClassLevel(p, cls);
        bool barb = cls == CLASS_BARBARIAN, rogue = cls == CLASS_DND_ROGUE, monk = cls == CLASS_MONK, sorc = cls == CLASS_SORCERER;
        bool lock = cls == CLASS_DND_WARLOCK, bard = cls == CLASS_BARD, druid = cls == CLASS_DND_DRUID;
        bool arcane = cls == CLASS_WIZARD || cls == CLASS_SORCERER;
        bool cleric = cls == CLASS_CLERIC, tempest = cleric && IsSubclass(p, "Tempest");
        bool wiz = cls == CLASS_WIZARD;
        int pl = lock ? PactLevel(p) : 0;
        auto slot = [p, cls](int l) { return ClassSlotsMax(p, cls, l) > 0; };
        switch (id)
        {
            case SPELL_VICIOUS_MOCKERY:
            case SPELL_BARDIC_INSPIRATION:  return bard;
            case SPELL_HEALING_WORD:
            case SPELL_CURE_WOUNDS:         return bard || druid || cleric;
            case SPELL_THUNDERWAVE:         return bard || druid || arcane || tempest;
            case SPELL_SACRED_FLAME:
            case SPELL_TOLL_THE_DEAD:
            case SPELL_BLESS:
            case SPELL_GUIDING_BOLT:
            case SPELL_INFLICT_WOUNDS:
            case SPELL_SHIELD_OF_FAITH:     return cleric;
            case SPELL_AID:
            case SPELL_LESSER_RESTORATION:
            case SPELL_PRAYER_OF_HEALING:   return cleric && slot(2);
            case SPELL_SPIRIT_GUARDIANS:
            case SPELL_MASS_HEALING_WORD:   return cleric && slot(3);
            case SPELL_TURN_UNDEAD:         return cleric && lvl >= 2;
            case SPELL_PRESERVE_LIFE:       return cleric && lvl >= 2 && IsSubclass(p, "Life");
            case SPELL_DESTRUCTIVE_WRATH:   return tempest && lvl >= 2;
            case SPELL_HYPNOTIC_PATTERN:    return (bard || arcane) && slot(3);
            case SPELL_CHILL_TOUCH:         return arcane || lock;
            case SPELL_ACID_SPLASH:         return arcane;
            case SPELL_POISON_SPRAY:        return arcane || lock || druid;
            case SPELL_RAY_OF_SICKNESS:     return arcane;
            case SPELL_WITCH_BOLT:          return arcane || lock;
            case SPELL_SLEEP:               return arcane || bard;
            case SPELL_HEROISM:             return bard;
            case SPELL_CLOUD_OF_DAGGERS:    return ((arcane || bard) && slot(2)) || pl >= 2;
            case SPELL_WEB:
            case SPELL_BLUR:                return arcane && slot(2);
            case SPELL_FEAR:                return ((arcane || bard) && slot(3)) || pl >= 3;
            case SPELL_STINKING_CLOUD:      return (arcane || bard) && slot(3);
            case SPELL_HUNGER_OF_HADAR:     return pl >= 3;
            case SPELL_SLEET_STORM:         return (arcane || druid || tempest) && slot(3);
            case SPELL_PRODUCE_FLAME:
            case SPELL_SHILLELAGH:
            case SPELL_ENTANGLE:            return druid;
            case SPELL_MOONBEAM:            return druid && slot(2);
            case SPELL_CALL_LIGHTNING:      return (druid || tempest) && slot(3);
            case SPELL_BARKSKIN:            return druid && lvl >= 3 && IsSubclass(p, "Land");
            case SPELL_SHAPE_WOLF:
            case SPELL_REVERT_SHAPE:        return druid && lvl >= 2;
            case SPELL_SHAPE_BEAR:
            case SPELL_SHAPE_DIRE_WOLF:     return druid && lvl >= 2 && IsSubclass(p, "Moon");
            case SPELL_SHAPE_SABRETOOTH:    return druid && lvl >= 6 && IsSubclass(p, "Moon");
            case SPELL_RANGED_ATTACK:       return true;     // anyone can shoot what's in the ranged slot (a cleric's light
                                                             // crossbow is a simple weapon; the unproficient just lack the bonus)
            case SPELL_OFFHAND_ATTACK:      return true;     // anyone can fight with a light weapon in each hand (5e two-
                                                             // weapon fighting: no class needed; playtest 2026-12-05, a bard)
            case SPELL_SECOND_WIND:         return cls == CLASS_FIGHTER;
            case SPELL_ACTION_SURGE:        return cls == CLASS_FIGHTER && lvl >= 2;
            case SPELL_TRIP_ATTACK:
            case SPELL_PUSHING_ATTACK:
            case SPELL_MENACING_ATTACK:     return SuperiorityMax(p) > 0;
            case SPELL_RAGE:                return barb;
            case SPELL_RECKLESS_ATTACK:     return barb && lvl >= 2;
            case SPELL_FRENZIED_STRIKE:     return barb && lvl >= 3 && IsSubclass(p, "Berserker");
            case SPELL_HIDE:                return rogue;
            case SPELL_CUNNING_DASH:
            case SPELL_CUNNING_DISENGAGE:   return rogue && lvl >= 2;
            case SPELL_UNARMED_STRIKE:      return monk;
            case SPELL_FLURRY:
            case SPELL_PATIENT_DEFENSE:
            case SPELL_STEP_OF_THE_WIND:    return monk && lvl >= 2;
            case SPELL_STUNNING_STRIKE:     return monk && lvl >= 5;
            case SPELL_CLOAK_OF_SHADOWS:    return monk && lvl >= 3 && IsSubclass(p, "Shadow");
            case SPELL_SHADOW_STEP:         return monk && lvl >= 6 && IsSubclass(p, "Shadow");
            case SPELL_WHOLENESS:           return monk && lvl >= 6 && IsSubclass(p, "Open Hand");
            case SPELL_QUICKENED:           return sorc && HasMetamagic(p, "Quickened");
            case SPELL_TWINNED:             return sorc && HasMetamagic(p, "Twinned");
            case SPELL_HEIGHTENED:          return sorc && HasMetamagic(p, "Heightened");
            case SPELL_EMPOWERED:           return sorc && HasMetamagic(p, "Empowered");
            case SPELL_CREATE_SLOT:
            case SPELL_CONVERT_SLOT:        return sorc && lvl >= 2;
            case SPELL_TIDES_OF_CHAOS:      return sorc && IsSubclass(p, "Wild Magic");
            case SPELL_BEND_LUCK:           return sorc && lvl >= 6 && IsSubclass(p, "Wild Magic");
            case SPELL_ELDRITCH_BLAST:
            case SPELL_HEX:
            case SPELL_ARMOR_OF_AGATHYS:
            case SPELL_HELLISH_REBUKE:
            case SPELL_ARMS_OF_HADAR:       return lock;
            case SPELL_VAMPIRIC_TOUCH:      return pl >= 3;
            case SPELL_DISSONANT_WHISPERS:  return (lock && IsSubclass(p, "Great Old One")) || bard;
            case SPELL_FAERIE_FIRE:         return (lock && IsSubclass(p, "Archfey")) || bard || druid;
            case SPELL_FEY_PRESENCE:        return lock && IsSubclass(p, "Archfey");
            case SPELL_DARK_ONES_LUCK:      return lock && lvl >= 6 && IsSubclass(p, "Fiend");
            // the third batch (5e lists)
            case SPELL_THORN_WHIP:
            case SPELL_PRIMAL_SAVAGERY:     return druid;
            case SPELL_FROSTBITE:
            case SPELL_INFESTATION:
            case SPELL_CREATE_BONFIRE:      return druid || arcane || lock;
            case SPELL_MIND_SLIVER:         return arcane || lock;
            case SPELL_WORD_OF_RADIANCE:    return cleric;
            case SPELL_THUNDERCLAP:         return bard || druid || arcane || lock;
            case SPELL_BLADE_WARD:          return bard || arcane || lock;
            case SPELL_COMMAND:
            case SPELL_BANE:                return bard || cleric;
            case SPELL_HIDEOUS_LAUGHTER:    return bard || wiz;
            case SPELL_EARTH_TREMOR:        return bard || druid || arcane;
            case SPELL_CATAPULT:
            case SPELL_COLOR_SPRAY:         return arcane;
            case SPELL_CHAOS_BOLT:          return sorc;
            case SPELL_SANCTUARY:           return cleric;
            case SPELL_SPIRITUAL_WEAPON:    return cleric && slot(2);
            case SPELL_ACID_ARROW:          return wiz && slot(2);
            case SPELL_BLINDNESS:           return (bard || cleric || arcane) && slot(2);
            case SPELL_MIRROR_IMAGE:
            case SPELL_MIND_SPIKE:          return (arcane && slot(2)) || pl >= 2;
            case SPELL_SNOWBALL_SWARM:      return arcane && slot(2);
            case SPELL_FLAMING_SPHERE:      return (druid || wiz) && slot(2);
            case SPELL_RAY_OF_ENFEEBLEMENT: return (wiz && slot(2)) || pl >= 2;
            case SPELL_HASTE:
            case SPELL_SLOW:                return arcane && slot(3);
            case SPELL_DISPEL_MAGIC:        return ((bard || cleric || druid || arcane) && slot(3)) || pl >= 3;
            case SPELL_THUNDER_STEP:        return (arcane && slot(3)) || pl >= 3;
            case SPELL_TIDAL_WAVE:          return (druid || wiz) && slot(3);
            case SPELL_AURA_OF_VITALITY:
            case SPELL_REVIVIFY:            return (druid || cleric) && slot(3);
            // 4th level: no slot for it before level 7 - scrolls until then
            case SPELL_ICE_STORM:
            case SPELL_STONESKIN:           return (druid || arcane) && slot(4);
            case SPELL_BLIGHT:              return ((druid || arcane) && slot(4)) || pl >= 4;
            case SPELL_VITRIOLIC_SPHERE:    return arcane && slot(4);
            case SPELL_BANISHMENT:          return ((cleric || arcane) && slot(4)) || pl >= 4;
            case SPELL_GREATER_INVISIBILITY:
            case SPELL_PHANTASMAL_KILLER:   return (bard || arcane) && slot(4);
            case SPELL_DEATH_WARD:          return cleric && slot(4);
            case SPELL_DIMENSION_DOOR:      return ((bard || arcane) && slot(4)) || pl >= 4;
            case SPELL_BLACK_TENTACLES:     return (wiz && slot(4)) || pl >= 4;
            case SPELL_FIRE_SHIELD:         return wiz && slot(4);
            default:                        return false;
        }
    }

    bool KitHas(Player* p, uint32 id)
    {
        for (auto const& [c, lvl] : ClassLevels(p))
            if (ClassKit(p, c, id))
                return true;
        return false;
    }

    // the casters' spells: a wizard knows them all, a sorcerer all but Grease (not on the sorcerer's list); leveled
    // spells once there's a slot for them
    static bool ClassSpellKnown(Player* p, uint8 cls, uint32 id)
    {
        if (cls == CLASS_DND_WARLOCK)
        {
            // a warlock's borrowings: the Tome's cantrips, the Fiend's fire, the invocations' at-will spells, and the
            // 2nd-level spells on the warlock list once the pact slots reach 2nd level
            int pl = PactLevel(p);
            switch (id)
            {
                case SPELL_FIRE_BOLT: case SPELL_RAY_OF_FROST: case SPELL_SHOCKING_GRASP: return HasPact(p, "Tome");
                case SPELL_BURNING_HANDS:   return IsSubclass(p, "Fiend");
                case SPELL_SCORCHING_RAY:   return IsSubclass(p, "Fiend") && pl >= 2;
                case SPELL_FIREBALL:        return IsSubclass(p, "Fiend") && pl >= 3;
                case SPELL_MAGE_ARMOR:      return HasInvocation(p, "Armor of Shadows");
                case SPELL_FALSE_LIFE:      return HasInvocation(p, "Fiendish Vigour");
                case SPELL_MISTY_STEP: case SPELL_SHATTER: case SPELL_HOLD_PERSON: return pl >= 2;
                default:                    return false;
            }
        }
        if (cls == CLASS_BARD)
            switch (id)
            {
                case SPELL_SHATTER: case SPELL_HOLD_PERSON: return ClassSlotsMax(p, cls, 2) > 0;
                case SPELL_FIREBALL: case SPELL_MISTY_STEP: return ClassLevel(p, cls) >= 6 && IsSubclass(p, "Lore");   // Magical Secrets
                default: return false;
            }
        if (cls == CLASS_DND_DRUID)
            return (id == SPELL_HOLD_PERSON && ClassSlotsMax(p, cls, 2) > 0) || id == SPELL_ICE_KNIFE;
        if (cls == CLASS_CLERIC)
            return (id == SPELL_HOLD_PERSON && ClassSlotsMax(p, cls, 2) > 0) ||
                (id == SPELL_SHATTER && ClassSlotsMax(p, cls, 2) > 0 && IsSubclass(p, "Tempest"));   // a Tempest domain spell
        if (ClassInfo(cls)->cast == ABILITY_COUNT || (cls == CLASS_SORCERER && id == SPELL_GREASE))
            return false;
        // the wizard (and the old sorcerer): the whole arcane list, leveled spells once that class has a slot for them
        ActionInfo const* a = GetAction(id);
        return !a || a->slotLevel < 1 || ClassSlotsMax(p, cls, a->slotLevel) > 0;
    }

    static bool SpellKnown(Player* p, uint32 id)
    {
        for (auto const& [c, lvl] : ClassLevels(p))
            if (ClassSpellKnown(p, c, id))
                return true;
        return false;
    }

    bool ClassGivesSpell(Player* p, uint8 cls, uint32 id)
    {
        if (ClassLevel(p, cls) <= 0)
            return false;
        std::vector<uint32> const& book = WizardKit();     // (ClassSpellKnown answers for the spellbook's spells only)
        return ClassKit(p, cls, id) || (std::find(book.begin(), book.end(), id) != book.end() && ClassSpellKnown(p, cls, id));
    }

    // ---------------------------------------------------------------- mounts
    // Everyone rides their people's beast (WoW's own mount spells, +60%): between fights only. A fight taking you in puts
    // you on your feet (MakeCombatant), and nobody mounts in one, down, in beast form or mid-conversation (CanMount, from
    // the spell hook in dnd_loader.cpp). Casting while mounted dismounts first (the client's own doing).
    uint32 MountSpellOf(Player* p)
    {
        switch (p->getRace())
        {
            case RACE_HUMAN:         return 458;     // Brown Horse
            case RACE_DWARF:         return 6899;    // Brown Ram
            case RACE_NIGHTELF:      return 10793;   // Striped Nightsaber
            case RACE_GNOME:         return 10873;   // Red Mechanostrider
            case RACE_DRAENEI:       return 34406;   // Brown Elekk
            case RACE_ORC:           return 6654;    // Brown Wolf
            case RACE_UNDEAD_PLAYER: return 17462;   // Red Skeletal Horse
            case RACE_TAUREN:        return 18990;   // Brown Kodo
            case RACE_TROLL:         return 8395;    // Emerald Raptor
            case RACE_BLOODELF:      return 35022;   // Black Hawkstrider
            default:                 return 458;
        }
    }

    void DismountPlayer(Player* p)
    {
        if (!p->IsMounted() && !p->HasAuraType(SPELL_AURA_MOUNTED))
            return;
        p->RemoveAurasByType(SPELL_AURA_MOUNTED);
        if (p->IsMounted())
            p->Dismount();
    }

    bool CanMount(Player* p, std::string& why)
    {
        if (InCombat(p))
            why = "You can't mount up in a fight.";
        else if (IsDowned(p))
            why = "You're down.";
        else if (WildShapeOf(p))
            why = "Not in beast form. Revert first.";
        else if (InDialogue(p))
            why = "Finish the conversation first.";
        return why.empty();
    }

    // what older versions put on the first stance's bar, which a class without stances never sees: back where it shows
    static void RescueHiddenButtons(Player* p)
    {
        switch (p->getClass())
        {
            case CLASS_WARRIOR:
            case CLASS_ROGUE:
            case CLASS_DRUID:
            case CLASS_PRIEST:
                return;                          // (their stance bars are real ones)
            default:
                break;
        }
        for (uint8 b = 72; b < 84; ++b)
            if (ActionButton const* ab = p->GetActionButton(b))
            {
                uint32 spell = ab->GetType() == ACTION_BUTTON_SPELL ? ab->GetAction() : 0;
                p->removeActionButton(b);
                if (spell && p->HasSpell(spell))
                    PutOnBar(p, spell);
                p->SendActionButtons(1);
            }
    }

    void EnsureKit(Player* p)
    {
        RescueHiddenButtons(p);
        if (uint32 mount = MountSpellOf(p); !p->HasSpell(mount))
        {
            p->learnSpell(mount);
            PutOnBar(p, mount);
        }
        std::vector<uint32> remove;
        for (auto const& [id, spell] : p->GetSpellMap())
            if (spell->State != PLAYERSPELL_REMOVED && !AllowedSpell(id))
                remove.push_back(id);
        for (uint32 id : remove)
            p->removeSpell(id, SPEC_MASK_ALL, false);
        for (uint32 id : CommonActions())
            if (!p->HasSpell(id))
            {
                p->learnSpell(id);
                if (id == SPELL_HELP || id == SPELL_FLEE || id == SPELL_THROW)
                    PutOnBar(p, id);             // (added after characters were made: theirs too)
            }
        // WoW's weapon and armour skills, for everyone: who may wear and wield what is the D&D engine's business
        for (uint32 skill : { 196u, 197u, 198u, 199u, 200u, 201u, 202u, 227u, 1180u, 15590u, 264u, 5011u, 266u, 2567u, 9077u,
                              8737u, 750u, 9116u, 674u })
            if (!p->HasSpell(skill))
                p->learnSpell(skill);
        // ...and the skill lines themselves: equipping checks the skill, not the spell, and WoW only grants (and at every
        // login keeps - Player::_LoadSkills deletes the rest) the ones the WoW class could have. A priest's cleric
        // couldn't hold a sword, Tempest or not. So they're set here each time.
        uint16 const weaponMax = p->GetMaxSkillValueForLevel();
        for (uint16 sk : { SKILL_SWORDS, SKILL_2H_SWORDS, SKILL_AXES, SKILL_2H_AXES, SKILL_MACES, SKILL_2H_MACES, SKILL_POLEARMS,
                           SKILL_STAVES, SKILL_DAGGERS, SKILL_FIST_WEAPONS, SKILL_BOWS, SKILL_CROSSBOWS, SKILL_GUNS, SKILL_THROWN })
            if (!p->HasSkill(sk))
                p->SetSkill(sk, 0, 1, weaponMax);
        for (uint16 sk : { SKILL_LEATHER, SKILL_MAIL, SKILL_PLATE_MAIL, SKILL_SHIELD })
            if (!p->HasSkill(sk))
                p->SetSkill(sk, 0, 1, 1);
        auto keep = [p](uint32 id, bool has)
        {
            if (has && !p->HasSpell(id))
            {
                p->learnSpell(id);
                PutOnBar(p, id);
            }
            else if (!has && p->HasSpell(id))
                p->removeSpell(id, SPEC_MASK_ALL, false);
        };
        for (uint32 id : WizardKit())
            keep(id, SpellKnown(p, id));
        for (uint32 id : ClassActions())
            keep(id, KitHas(p, id));
        if (!p->HasItemCount(6948, 1, true))
            p->StoreNewItemInBestSlots(6948, 1);
    }

    uint32 const STARTER_BAG = 1725;             // Large Knapsack: 12 slots - a new hero starts with four

    static void EquipItem(Player* p, uint8 slot, uint32 item)
    {
        if (p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            p->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
        p->EquipNewItem((uint16(INVENTORY_SLOT_BAG_0) << 8) | slot, item, true);
    }

    // each class's kit: what they wear and carry, and their first bar
    void SetupNewCharacter(Player* p)
    {
        EnsureKit(p);
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)   // the stock starter food goes
            if (Item* item = p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (item->GetTemplate()->Class == ITEM_CLASS_CONSUMABLE)
                    p->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
        for (uint8 slot = INVENTORY_SLOT_BAG_START; slot < INVENTORY_SLOT_BAG_END; ++slot)   // four 12-slot bags
        {
            uint16 dest = 0;
            if (!p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot) &&
                p->CanEquipNewItem(slot, dest, STARTER_BAG, false) == EQUIP_ERR_OK)
                p->EquipNewItem(dest, STARTER_BAG, true);
        }
        uint8 cls = GetSheet(p).cls;
        std::vector<uint32> bar1, bar2;
        std::string welcome;
        switch (cls)
        {
            case CLASS_FIGHTER:
                EquipItem(p, EQUIPMENT_SLOT_CHEST, 285);                         // scale mail
                for (uint32 item : { 2488u, 2362u, 15807u })                      // longsword, shield, light crossbow
                    if (!p->HasItemCount(item, 1, true))
                        p->StoreNewItemInBestSlots(item, 1);
                bar1 = { SPELL_ATTACK, SPELL_RANGED_ATTACK, SPELL_SECOND_WIND, SPELL_SHOVE, SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_HELP };
                welcome = "Welcome, Fighter. Your actions are on your bar; a longsword and shield are in your pack if you'd "
                    "rather fight sword-and-board. Choose a Fighting Style to begin.";
                break;
            case CLASS_BARBARIAN:
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 12282);                     // greataxe
                EquipItem(p, EQUIPMENT_SLOT_RANGED, 15807);                       // light crossbow
                p->StoreNewItemInBestSlots(2134, 1);                              // a spare handaxe
                bar1 = { SPELL_ATTACK, SPELL_RAGE, SPELL_RANGED_ATTACK, SPELL_SHOVE, SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_HELP };
                welcome = "Welcome, Barbarian. Rage is your Bonus Action: hit harder, shrug off blows. No armour needed - your "
                    "hide is Constitution.";
                break;
            case CLASS_DND_ROGUE:
                EquipItem(p, EQUIPMENT_SLOT_CHEST, 799);                          // leather
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 2139);                      // dagger
                EquipItem(p, EQUIPMENT_SLOT_OFFHAND, 2139);                       // a second dagger: the off-hand strike
                EquipItem(p, EQUIPMENT_SLOT_RANGED, 2504);                        // shortbow
                bar1 = { SPELL_ATTACK, SPELL_OFFHAND_ATTACK, SPELL_RANGED_ATTACK, SPELL_HIDE, SPELL_SHOVE, SPELL_DASH, SPELL_DISENGAGE,
                    SPELL_JUMP, SPELL_HELP };
                welcome = "Welcome, Rogue. Strike with advantage - hidden, or at a foe who's down - and Sneak Attack adds its "
                    "dice. A dagger or a bow; never a big axe.";
                break;
            case CLASS_MONK:
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 35);                        // quarterstaff
                EquipItem(p, EQUIPMENT_SLOT_RANGED, 2504);                        // shortbow
                bar1 = { SPELL_ATTACK, SPELL_UNARMED_STRIKE, SPELL_RANGED_ATTACK, SPELL_SHOVE, SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_HELP };
                welcome = "Welcome, Monk. Attack, then strike again with your fists as a Bonus Action (Martial Arts). No armour: "
                    "your Wisdom guards you.";
                break;
            case CLASS_SORCERER:
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 2139);                      // dagger
                bar1 = { SPELL_ATTACK, SPELL_FIRE_BOLT, SPELL_RAY_OF_FROST, SPELL_SHOCKING_GRASP, SPELL_MAGIC_MISSILE,
                    SPELL_CHROMATIC_FIRE, SPELL_BURNING_HANDS, SPELL_ICE_KNIFE, SPELL_MAGE_ARMOR, SPELL_FALSE_LIFE };
                bar2 = { SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_SHOVE, SPELL_CHROMATIC_COLD, SPELL_CHROMATIC_LIGHT,
                    SPELL_ENHANCED_LEAP, SPELL_SHORT_REST, SPELL_HELP };
                welcome = "Welcome, Sorcerer. Magic is in your blood - Charisma drives it. Choose your bloodline to begin.";
                break;
            case CLASS_DND_WARLOCK:
                EquipItem(p, EQUIPMENT_SLOT_CHEST, 799);                          // leather
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 2139);                      // dagger
                bar1 = { SPELL_ATTACK, SPELL_ELDRITCH_BLAST, SPELL_HEX, SPELL_ARMOR_OF_AGATHYS, SPELL_ARMS_OF_HADAR,
                    SPELL_HELLISH_REBUKE };
                bar2 = { SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_SHOVE, SPELL_SHORT_REST, SPELL_HELP };
                welcome = "Welcome, Warlock. Your patron gave you Eldritch Blast and a little Pact Magic - few slots, but a short rest "
                    "brings them back. Choose your patron to begin.";
                break;
            case CLASS_BARD:
                EquipItem(p, EQUIPMENT_SLOT_CHEST, 799);                          // leather
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 3455);                      // shortsword (finesse)
                bar1 = { SPELL_ATTACK, SPELL_VICIOUS_MOCKERY, SPELL_BARDIC_INSPIRATION, SPELL_HEALING_WORD, SPELL_CURE_WOUNDS,
                    SPELL_DISSONANT_WHISPERS, SPELL_FAERIE_FIRE, SPELL_THUNDERWAVE };
                bar2 = { SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_SHOVE, SPELL_SHORT_REST, SPELL_HELP };
                welcome = "Welcome, Bard. Inspire your friends (a Bonus Action: a die for their next roll that would fall short), "
                    "mock your foes, heal the fallen. Charisma drives your magic.";
                break;
            case CLASS_CLERIC:
                // (the WoW class's own starting clothes and weapon go - stock armour's numbers aren't D&D's)
                for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
                    if (p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                        p->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
                for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
                    if (Item* item = p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                        if (item->GetTemplate()->Class == ITEM_CLASS_ARMOR || item->GetTemplate()->Class == ITEM_CLASS_WEAPON)
                            p->DestroyItem(INVENTORY_SLOT_BAG_0, slot, true);
                EquipItem(p, EQUIPMENT_SLOT_CHEST, 285);                          // scale mail
                EquipItem(p, EQUIPMENT_SLOT_OFFHAND, 2362);                       // shield
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 2130);                      // mace
                bar1 = { SPELL_ATTACK, SPELL_SACRED_FLAME, SPELL_TOLL_THE_DEAD, SPELL_BLESS, SPELL_CURE_WOUNDS, SPELL_HEALING_WORD,
                    SPELL_GUIDING_BOLT, SPELL_INFLICT_WOUNDS, SPELL_SHIELD_OF_FAITH };
                bar2 = { SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_SHOVE, SPELL_SHORT_REST, SPELL_HELP };
                welcome = "Welcome, Cleric. Your god answers through you: heal the fallen, bless your friends, burn your foes. Wisdom "
                    "drives your magic. Choose your domain to begin.";
                break;
            case CLASS_DND_DRUID:
                EquipItem(p, EQUIPMENT_SLOT_CHEST, 799);                          // leather
                EquipItem(p, EQUIPMENT_SLOT_MAINHAND, 35);                        // quarterstaff
                bar1 = { SPELL_ATTACK, SPELL_PRODUCE_FLAME, SPELL_SHILLELAGH, SPELL_ENTANGLE, SPELL_HEALING_WORD, SPELL_CURE_WOUNDS,
                    SPELL_THUNDERWAVE, SPELL_FAERIE_FIRE };
                bar2 = { SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_SHOVE, SPELL_SHORT_REST, SPELL_HELP };
                welcome = "Welcome, Druid. Fire from your hand, vines from the ground, healing for your friends - and from level 2, "
                    "Wild Shape. Wisdom drives your magic.";
                break;
            default:
                bar1 = { SPELL_ATTACK, SPELL_FIRE_BOLT, SPELL_RAY_OF_FROST, SPELL_SHOCKING_GRASP, SPELL_MAGIC_MISSILE,
                    SPELL_CHROMATIC_FIRE, SPELL_BURNING_HANDS, SPELL_ICE_KNIFE, SPELL_GREASE, SPELL_MAGE_ARMOR, SPELL_FALSE_LIFE };
                bar2 = { SPELL_DASH, SPELL_DISENGAGE, SPELL_JUMP, SPELL_SHOVE, SPELL_CHROMATIC_COLD, SPELL_CHROMATIC_LIGHT,
                    SPELL_ENHANCED_LEAP, SPELL_SHORT_REST, SPELL_HELP };
                welcome = "Welcome, Wizard. Your spells and actions are on your bars; the dice log is the window on the right.";
                break;
        }
        if (bar2.empty())
            bar1.resize(10, 0), bar1.push_back(SPELL_SHORT_REST);
        for (uint8 i = 0; i < 12; ++i)
        {
            p->removeActionButton(i);
            uint32 id = i == 11 ? SPELL_END_TURN : (i < bar1.size() ? bar1[i] : 0);
            if (id)
                p->addActionButton(i, id, ACTION_BUTTON_SPELL);
            p->removeActionButton(60 + i);
            if (i < bar2.size() && bar2[i])
                p->addActionButton(60 + i, bar2[i], ACTION_BUTTON_SPELL);
            p->removeActionButton(72 + i);     // (the kit's auto-placement may have used it; level-ups fill it later)
        }
        PutOnBar(p, SPELL_FLEE);                 // (wherever there's room, every class)
        p->UpdateMaxHealth();
        p->SetFullHealth();
        SaveSheet(p);
        if (CinemaHolds(p))
            HoldForPrologue(p, "|cffffd100" + welcome + "|r");     // (the prologue plays first)
        else
            Log(p, "|cffffd100" + welcome + "|r");
        PushPendingChoices(p);
    }

    // ------------------------------------------------------------------ the warlock's answers to damage (ApplyDamage calls this)
    void AfterDamage(DamageCtx const& d, int amount, int absorbed)
    {
        static int depth = 0;                // the answers deal damage too: one level of reply, no ping-pong
        if (depth > 0 || !d.victim)
            return;
        struct Guard { Guard() { ++depth; } ~Guard() { --depth; } } guard;
        Player* by = d.attacker ? d.attacker->ToPlayer() : nullptr;
        // Wrath of the Storm (Tempest): a creature that hits the cleric from close by takes the storm back - automatic, the
        // cleric's reaction, WIS-modifier times a long rest
        if (Player* tp = d.victim->ToPlayer(); tp && amount + absorbed > 0 && d.attacker && d.attacker->ToCreature() &&
            d.attacker->IsAlive() && d.attacker->GetExactDist(tp) <= MeleeRange(d.attacker, tp) + 0.5f &&
            GetSheet(tp).wrathUsed < WrathMax(tp))
            if (Combatant* tc = CombatantOf(tp->GetGUID()); tc && !tc->reactionUsed && !tc->downed)
            {
                tc->reactionUsed = true;
                ++GetSheet(tp).wrathUsed;
                SaveSheet(tp);
                Narrate(tp, d.attacker, Acore::StringFormat("{} answers with the Wrath of the Storm!", Who(tp)));
                SaveForDamage(tp, d.attacker, nullptr, DEX, Dice{ 2, 8, 0 }, DMG_LIGHTNING, true, "Wrath of the Storm");
            }
        // Thunderbolt Strike (Tempest 6): lightning from the cleric throws a creature 3 m back
        if (by && d.type == DMG_LIGHTNING && amount > 0 && IsSubclass(by, "Tempest") && Level(by) >= 6 && d.victim->ToCreature() &&
            d.victim->IsAlive())
            PushAway(by, d.victim, 3.f);
        if (!d.victim->IsAlive() && d.victim->ToCreature())
        {
            // Dark One's Blessing (Fiend): a kill gives temporary hit points
            if (by && IsClass(by, CLASS_DND_WARLOCK) && IsSubclass(by, "Fiend"))
            {
                Sheet& s = GetSheet(by);
                int t = std::max(1, AbilityMod(by, CHA) + Level(by));
                if (t > s.tempHp)
                {
                    s.tempHp = t;
                    Narrate(by, nullptr, Acore::StringFormat("   |cffff6020Dark One's Blessing|r: {} temporary HP.", t));
                    SaveSheet(by);
                    PushSheet(by);
                }
            }
            // Hex: the cursed creature died - the warlock may move it without a slot
            if (Combatant* vc = CombatantOf(d.victim->GetGUID()); vc && !vc->hexedBy.IsEmpty())
            {
                if (Combatant* wc = CombatantOf(vc->hexedBy))
                {
                    wc->hexFree = true;
                    if (Player* w = ObjectAccessor::FindPlayer(vc->hexedBy))
                        Log(w, "|cffa040ffHex|r: your cursed foe is dead - cast Hex again (Bonus Action) to move it, no slot needed.");
                }
                vc->hexedBy.Clear();
            }
            return;
        }
        Player* p = d.victim->ToPlayer();
        Creature* foe = d.attacker ? d.attacker->ToCreature() : nullptr;
        if (!p || !foe || !IsClass(p, CLASS_DND_WARLOCK) || amount + absorbed <= 0)
            return;
        Sheet& s = GetSheet(p);
        // Armor of Agathys: a melee hit while its temporary hit points last costs the attacker cold
        if (s.agathys > 0 && d.melee && absorbed > 0 && foe->IsAlive())
        {
            Narrate(p, foe, Acore::StringFormat("   The frost of Agathys bites back: |cffffffff{}|r Cold.", s.agathys));
            DamageCtx cold;
            cold.attacker = p;
            cold.victim = foe;
            cold.amount = s.agathys;
            cold.type = DMG_COLD;
            ApplyDamage(cold);
        }
        if (s.agathys > 0 && s.tempHp <= 0)
        {
            s.agathys = 0;                       // the armour is gone with its hit points
            p->RemoveAurasDueToSpell(SPELL_AGATHYS_AURA);
            SaveSheet(p);
        }
        Combatant* me = CombatantOf(p->GetGUID());
        if (!me || me->reactionUsed)
            return;
        // Hellish Rebuke, readied: the attacker makes a DEX save against (pact level + 1)d10 Fire, half on a success
        int pl = PactLevel(p);
        if (me->rebukeReady && foe->IsAlive() && SlotsLeft(p, pl) > 0)
        {
            me->rebukeReady = false;
            me->reactionUsed = true;
            ++s.slotsUsed[pl];
            p->RemoveAurasDueToSpell(SPELL_REBUKE_AURA);
            SaveSheet(p);
            PushSheet(p);
            Narrate(p, foe, Acore::StringFormat("{} answers with a |cffff6020Hellish Rebuke|r!", Who(p)));
            SaveForDamage(p, foe, sSpellMgr->GetSpellInfo(SPELL_HELLISH_REBUKE), DEX, Dice{ pl + 1, 10, 0 }, DMG_FIRE, true,
                "Hellish Rebuke");
            return;
        }
        // Misty Escape (Archfey 6): hurt, the warlock vanishes - hidden - once a short rest
        if (p->IsAlive() && ClassLevel(p, CLASS_DND_WARLOCK) >= 6 && IsSubclass(p, "Archfey") && !s.patron6Used && amount > 0)
        {
            s.patron6Used = 1;
            me->reactionUsed = true;
            me->hidden = true;
            p->AddAura(SPELL_HIDDEN_AURA, p);
            SaveSheet(p);
            PushSheet(p);
            Narrate(p, foe, Acore::StringFormat("{} fades into the Feywild's mist (|cffc0a0ffMisty Escape|r): hidden.", Who(p)));
        }
    }
}

using namespace Dnd;

// One script for every mod-dnd spell (spell_script_names maps all of them here).
class spell_dnd_generic : public SpellScript
{
    PrepareSpellScript(spell_dnd_generic);

    bool fromScroll = false;                 // read from a scroll: no slot spent (the scroll is gone by AfterCast)
    int slotBefore = -1;                     // the slot this cast costs, decided before it takes up concentration
    bool freeDart = false;                   // Magic Missile / Scorching Ray: one more of a cast already paid for
    bool sphereRoll = false;                 // Flaming Sphere cast on its own turn: it rolls, nothing is paid
    int dartLooks = 2;                       // Magic Missile / Scorching Ray: the extra ones the client is shown (Volley)

    SpellCastResult CheckCast()
    {
        Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!p)
            return SPELL_CAST_OK;
        ActionInfo const* a = GetAction(GetSpellInfo()->Id);
        if (!a)
            return SPELL_CAST_OK;
        NoteCastingClass(p, GetSpellInfo()->Id);  // (a multiclass caster: whose ability and slots it uses)
        bool fighting = InCombat(p);
        std::string why;
        uint32 id = GetSpellInfo()->Id;
        if (IsDowned(p))
        {
            Error(p, "You're down - you can't act. Death saves come on your turn.");
            return SPELL_FAILED_DONT_REPORT;
        }
        {
            std::string bdWhy;
            Unit* bt = GetExplTargetUnit();
            if (WildShapeOf(p) && IsSpellAction(id))
                bdWhy = "You can't cast spells in beast form. Revert first (a Bonus Action).";
            else if (id == SPELL_BARDIC_INSPIRATION && GetSheet(p).inspirationUsed >= InspirationMax(p))
                bdWhy = ClassLevel(p, CLASS_BARD) >= 5 ? "No Bardic Inspiration left. A short rest restores it."
                    : "No Bardic Inspiration left. A long rest restores it.";
            else if (id == SPELL_BARDIC_INSPIRATION && (!bt || bt == p || !bt->IsPlayer()))
                bdWhy = "Bardic Inspiration: another player, within 18 m.";
            else if (GetBeastForm(id) && GetSheet(p).wildShapeUsed >= WildShapeMax(p))
                bdWhy = "No Wild Shape left. A short rest restores it.";
            else if (id == SPELL_REVERT_SHAPE && !WildShapeOf(p))
                bdWhy = "You're already in your own shape.";
            else if ((id == SPELL_TURN_UNDEAD || id == SPELL_PRESERVE_LIFE || id == SPELL_DESTRUCTIVE_WRATH) &&
                GetSheet(p).channelUsed >= ChannelMax(p))
                bdWhy = "No Channel Divinity left. A short rest restores it.";
            else if (id == SPELL_DESTRUCTIVE_WRATH && !CombatantOf(p->GetGUID()))
                bdWhy = "Destructive Wrath: only in a fight.";
            else if (IsArrow(id) && !HoldsBow(p))
                bdWhy = "Arrows need a bow or crossbow in your ranged slot.";
            else if (id == SPELL_REVIVIFY && !RevivifyTarget(p, bt))
                bdWhy = "Revivify: a friend who fell in this fight (their spirit still with them), next to you.";
            else if ((id == SPELL_HASTE || id == SPELL_SANCTUARY || id == SPELL_GREATER_INVISIBILITY || id == SPELL_STONESKIN ||
                id == SPELL_DEATH_WARD) && (!bt || !bt->IsPlayer()))
                bdWhy = Acore::StringFormat("{}: yourself or another player.", GetSpellInfo()->SpellName[0]);
            else if (id == SPELL_DISPEL_MAGIC && (!bt || !CombatantOf(bt->GetGUID())))
                bdWhy = "Dispel Magic: someone in the fight - a friend, to end what's on them, or a foe, to end its spells.";
            if (!bdWhy.empty())
            {
                Error(p, bdWhy);
                return SPELL_FAILED_DONT_REPORT;
            }
        }
        if (id == SPELL_HELP)
        {
            Unit* ht = GetExplTargetUnit();
            if (!ht || ht == p || !ht->IsPlayer() || !IsDowned(ht))
            {
                Error(p, "Help: an ally who is down, next to you.");
                return SPELL_FAILED_DONT_REPORT;
            }
            if (Combatant* hc = CombatantOf(ht->GetGUID()); hc && hc->stable)
            {
                Error(p, "They're stable already - healing or a potion gets them up.");
                return SPELL_FAILED_DONT_REPORT;
            }
        }
        if (Combatant* sc = CombatantOf(p->GetGUID()); sc && sc->sphereTurn && IsTurnOf(p) && id != SPELL_END_TURN)
        {
            if (id != SPELL_FLAMING_SPHERE || GetCastItem())
                Error(p, "Your Flaming Sphere's turn: cast Flaming Sphere at a spot to roll it there (free), or End Turn.");
            else if (sc->sphereMoved >= SPHERE_ROLL - 0.05f)
                Error(p, "The sphere has rolled as far as it goes this turn. End Turn.");
            else
                return SPELL_CAST_OK;
            return SPELL_FAILED_DONT_REPORT;
        }
        if (id == SPELL_FLEE && fighting && IsTurnOf(p))
        {
            std::string fleeWhy;
            if (!CanFlee(p, fleeWhy))
            {
                Error(p, fleeWhy);
                return SPELL_FAILED_DONT_REPORT;
            }
        }
        // outside any fight, aimed at someone in one (a shot at its monsters, a spell on a friend fighting it, a blast
        // landing in it): you join that fight - your initiative is rolled and you act when your turn comes
        if (!fighting && a->cost != COST_NONE && !a->outOfCombatOnly)
        {
            Unit* t = GetExplTargetUnit();
            WorldLocation const* dest = GetExplTargetDest();
            float radius = std::max(2.f, GetSpellInfo()->Effects[EFFECT_0].CalcRadius(p));
            if ((t && t != p && JoinFightOf(p, t)) || (!t && dest && JoinFightAt(p, *dest, radius)))
            {
                Error(p, "You join the fight. Wait for your turn.");
                return SPELL_FAILED_DONT_REPORT;
            }
        }
        Combatant* me = CombatantOf(p->GetGUID());
        bool extra = IsAttackAction(id) && me && IsTurnOf(p) && me->actionUsed && me->extraAttacks > 0;
        bool gwm = id == SPELL_ATTACK && !extra && me && IsTurnOf(p) && me->actionUsed && me->gwmReady && !me->bonusUsed;
        Sheet& sh = GetSheet(p);
        if (id == SPELL_SECOND_WIND && sh.secondWindUsed >= 1)
            why = "Second Wind is spent. A short or long rest restores it.";
        else if (id == SPELL_ACTION_SURGE && sh.actionSurgeUsed >= 1)
            why = "Action Surge is spent. A short or long rest restores it.";
        else if (id == SPELL_ACTION_SURGE && me && !me->actionUsed)
            why = "You still have your Action - use it first.";
        else if (IsManeuver(id) && sh.supUsed >= SuperiorityMax(p))
            why = "No superiority dice left. A short or long rest restores them.";
        else if (id == SPELL_RAGE && me && me->raging)
            why = "You're already raging.";
        else if (id == SPELL_RAGE && sh.rageUsed >= RageMax(p))
            why = "No rage left. A long rest restores it.";
        else if (id == SPELL_FRENZIED_STRIKE && !(me && me->raging))
            why = "Frenzy: only while you rage.";
        else if ((id == SPELL_UNARMED_STRIKE || id == SPELL_FLURRY) && !(me && me->attackedUnarmed))
            why = "Martial Arts: take the Attack action with your fists or a monk weapon first.";
        else if ((id == SPELL_FLURRY || id == SPELL_PATIENT_DEFENSE || id == SPELL_STEP_OF_THE_WIND || id == SPELL_STUNNING_STRIKE) &&
            KiMax(p) - sh.kiUsed < 1)
            why = "No ki left. A short or long rest restores it.";
        else if (id == SPELL_CLOAK_OF_SHADOWS && KiMax(p) - sh.kiUsed < 2)
            why = "Cloak of Shadows takes 2 ki.";
        else if (id == SPELL_WHOLENESS && sh.wholenessUsed)
            why = "Wholeness of Body is spent. A long rest restores it.";
        else if (id == SPELL_HIDE && HostileAdjacent(p))
            why = "You can't hide with an enemy right next to you.";
        else if ((id == SPELL_QUICKENED || id == SPELL_TWINNED || id == SPELL_HEIGHTENED || id == SPELL_EMPOWERED || id == SPELL_BEND_LUCK) &&
            !MetaArmed(p, MetaKey(id)) && SorceryMax(p) - sh.spUsed < MetaCost(id))
            why = Acore::StringFormat("Not enough sorcery points ({} needed).", MetaCost(id));
        else if (id == SPELL_FEY_PRESENCE && sh.patronUsed)
            why = "Fey Presence is spent until a short rest.";
        else if (id == SPELL_DARK_ONES_LUCK && sh.patron6Used)
            why = "Dark One's Own Luck is spent until a short rest.";
        else if (id == SPELL_DARK_ONES_LUCK && me && me->luckArmed)
            why = "The Dark One's luck is already with you.";
        else if (id == SPELL_HELLISH_REBUKE && me && me->rebukeReady)
            why = "Hellish Rebuke is already readied.";
        else if (id == SPELL_TIDES_OF_CHAOS && sh.tidesUsed)
            why = "Tides of Chaos is spent until a long rest - or a wild surge.";
        else if (id == SPELL_CREATE_SLOT && [&] { static int const price[4] = { 0, 2, 3, 5 };
            for (int l = 1; l <= 3; ++l) if (sh.slotsUsed[l] > 0 && SorceryMax(p) - sh.spUsed >= price[l]) return false; return true; }())
            why = "No spent slot you have the sorcery points for (level 1: 2, level 2: 3, level 3: 5).";
        else if (id == SPELL_CONVERT_SLOT && SlotsLeft(p, 1) + SlotsLeft(p, 2) + SlotsLeft(p, 3) == 0)
            why = "No spell slot left to convert.";
        else if (id == SPELL_OFFHAND_ATTACK && !HasOffhandWeapon(p))
            why = "Off-hand attack: hold a one-handed weapon in each hand.";
        else if (id == SPELL_OFFHAND_ATTACK && !(me && me->attackedLight))
            why = "Off-hand attack: take the Attack action with your main-hand weapon first.";
        else if (id == SPELL_THROW && !ThrowableWeapon(p) && (Send(p, "TO"), PushThrowables(p), true))
            why = "Throw: hold a weapon made for throwing in your main hand (dagger, handaxe, spear, light hammer or javelin) - "
                "or open the throw bar (/bg3 throw) for what's in your bags.";
        else if (id == SPELL_RANGED_ATTACK && !p->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
            why = "You have no ranged weapon equipped (bow, crossbow, gun or thrown weapon in the ranged slot).";
        else if (a->combatOnly && !fighting)
            why = "You can only do that in combat.";
        else if (a->outOfCombatOnly && fighting)
            why = "You can't do that in combat.";
        else if (!extra && !gwm && !CanPay(p, FreeVolley(p, id, GetCastItem() != nullptr) ? COST_NONE : CostFor(p, id, a->cost), why))
            ;
        else if (int sl = SlotToSpend(p, id, a->slotLevel); sl >= 1 && SlotsLeft(p, sl) <= 0 && !GetCastItem() &&
            !FreeVolley(p, id, false))
            why = IsClass(p, CLASS_DND_WARLOCK) ? std::string("No Pact Magic slots left. A short rest restores them.")
                : Acore::StringFormat("No level {} spell slots left. Rest to recover them{}.", sl, [&]
                    {
                        for (int l = sl + 1; l <= 6; ++l)
                            if (SlotsLeft(p, l) > 0)
                                return ", or hold the mouse over the spell to cast it with a higher slot";
                        return "";
                    }());
        if (why.empty())
            return SPELL_CAST_OK;
        Error(p, why);
        return SPELL_FAILED_DONT_REPORT;
    }

    // Magic Missile's darts and Scorching Ray's bolts fly three at a time: the spell's own, then two more a moment apart
    // (looks only - the spell resolved all three; tools/make_patch.py build_visuals has their look)
    static void Volley(Unit* caster, Unit* target, uint32 spellId, int extra)
    {
        if (!target || !IsVolley(spellId))
            return;
        uint32 look = spellId == SPELL_MAGIC_MISSILE ? SPELL_VIS_DART : spellId == SPELL_ELDRITCH_BLAST ? SPELL_VIS_EB_BEAM : SPELL_VIS_RAY;
        ObjectGuid at = target->GetGUID();
        for (int k = 1; k <= extra; ++k)
            caster->m_Events.AddEventAtOffset([caster, at, look]()
            {
                if (Unit* u = ObjectAccessor::GetUnit(*caster, at))
                    caster->CastSpell(u, look, true);
            }, Milliseconds(k * 170));
    }

    // the core finds an area's creatures by 3D distance plus their combat reach (1.5 m past the drawn circle, and a
    // creature on a slope above or below missed); ours is the circle on the ground (InArea): a creature is in it when its
    // body touches it. A cone keeps the core's angle and takes this rule's reach
    void FilterArea(std::list<WorldObject*>& targets)
    {
        Unit* caster = GetCaster();
        SpellInfo const* info = GetSpellInfo();
        if (!caster)
            return;
        float r = 0.f;
        bool cone = false;
        for (SpellEffectInfo const& fx : info->GetEffects())
        {
            if (fx.IsAreaAuraEffect() || fx.HasRadius())
                r = std::max(r, fx.CalcRadius(caster));
            uint32 a = fx.TargetA.GetTarget();
            cone = cone || a == TARGET_UNIT_CONE_ENEMY_24 || a == TARGET_UNIT_CONE_ENEMY_104;
        }
        if (r <= 0.f)
            return;
        WorldLocation const* d = GetExplTargetDest();
        Position centre = cone || !d ? caster->GetPosition() : Position(*d);
        targets.remove_if([&](WorldObject* o)
        {
            Unit* u = o->ToUnit();
            return u && !InArea(u, centre, r);
        });
    }

    void AfterCastHandler()
    {
        Unit* caster = GetCaster();
        if (!caster)
            return;
        SpellInfo const* info = GetSpellInfo();
        Volley(caster, GetExplTargetUnit(), info->Id, dartLooks);
        if (info->Id == SPELL_TIDAL_WAVE)        // a crest rolls in either side of the main wave: a wall of water (looks only)
        {
            if (WorldLocation const* d = GetExplTargetDest())
            {
                float side = caster->GetAngle(d) + float(M_PI) / 2.f;
                for (float off : { 3.f, -3.f })
                    caster->CastSpell(d->GetPositionX() + off * std::cos(side), d->GetPositionY() + off * std::sin(side), d->GetPositionZ(),
                        SPELL_VIS_TIDAL_CREST, true);
            }
        }
        if (info->Id == SPELL_FIREBALL)          // its molten heart flies inside it, on the same arc (looks only)
        {
            WorldLocation const* d = GetExplTargetDest();
            Unit* t = GetExplTargetUnit();
            if (d)
                caster->CastSpell(d->GetPositionX(), d->GetPositionY(), d->GetPositionZ(), SPELL_VIS_FIREBALL_CORE, true);
            else if (t)
                caster->CastSpell(t->GetPositionX(), t->GetPositionY(), t->GetPositionZ(), SPELL_VIS_FIREBALL_CORE, true);
        }
        if (Player* p = caster->ToPlayer())
        {
            ActionInfo const* a = GetAction(info->Id);
            Combatant* me = CombatantOf(p->GetGUID());
            if (a && IsAttackAction(info->Id) && me && me->actionUsed && me->extraAttacks > 0)
            {
                --me->extraAttacks;              // the second swing of an Attack action already taken
                PushEconomy(p);
            }
            else if (a && (freeDart || sphereRoll))
                PushEconomy(p);                  // (one more dart, or the sphere's roll: nothing to pay)
            else if (a && info->Id == SPELL_ATTACK && me && me->actionUsed && me->gwmReady && !me->bonusUsed)
            {
                me->bonusUsed = true;            // Great Weapon Master's attack
                me->gwmReady = false;
                PushEconomy(p);
            }
            else if (a)
            {
                Pay(p, CostFor(p, info->Id, a->cost));
                UseCastMeta(p, "quicken");
                BeastForm const* bf = WildShapeOf(p);
                if (bf && bf->attack2 && IsAttackAction(info->Id) && me && a->cost == COST_ACTION)
                    me->extraAttacks = 1;            // the beast's second attack (claws, then the bite)
                else if (IsAttackAction(info->Id) && me && ExtraAttacks(p) && a->cost == COST_ACTION)
                {
                    me->extraAttacks = 1;
                    Dnd::Log(p, "|cffffd100Extra Attack:|r you can attack once more this action.");
                    PushEconomy(p);
                }
                if (IsAttackAction(info->Id) && me && a->cost == COST_ACTION && Held(me->hastedBy, SPELL_HASTE))
                {
                    ++me->extraAttacks;              // Haste: one more weapon attack
                    Dnd::Log(p, "|cffffd100Haste:|r one more swing this action.");
                    PushEconomy(p);
                }
                if (int sl = slotBefore >= 0 ? slotBefore : SlotToSpend(p, info->Id, a->slotLevel);
                    sl >= 1 && info->Id != SPELL_HELLISH_REBUKE && !fromScroll)
                {
                    ++GetSheet(p).slotsUsed[sl];
                    SaveSheet(p);
                    PushSheet(p);
                    SpendUpcast(p, info->Id);
                }
                if (info->Id == SPELL_HEX && me)
                    me->hexFree = false;

            }
            if (WorldLocation const* dest = GetExplTargetDest())
                if (info->Id == SPELL_JUMP || info->Id == SPELL_GREASE || info->Id == SPELL_MISTY_STEP || info->Id == SPELL_SHADOW_STEP ||
                    info->Id == SPELL_HYPNOTIC_PATTERN || info->Id == SPELL_ENTANGLE || info->Id == SPELL_MOONBEAM ||
                    info->Id == SPELL_CALL_LIGHTNING || info->Id == SPELL_SLEEP || info->Id == SPELL_CLOUD_OF_DAGGERS ||
                    info->Id == SPELL_WEB || info->Id == SPELL_STINKING_CLOUD || info->Id == SPELL_HUNGER_OF_HADAR ||
                    info->Id == SPELL_SLEET_STORM || info->Id == SPELL_CREATE_BONFIRE || info->Id == SPELL_FLAMING_SPHERE ||
                    info->Id == SPELL_THUNDER_STEP || info->Id == SPELL_BLACK_TENTACLES || info->Id == SPELL_DIMENSION_DOOR ||
                    info->Id == SPELL_LIGHTNING_BOLT || info->Id == SPELL_BURNING_HANDS || info->Id == SPELL_FEAR ||
                    info->Id == SPELL_COLOR_SPRAY)
                    ResolveDest(p, *dest, info);
            if (a && a->slotLevel >= 1 && !freeDart && !sphereRoll)
                WildSurge(p);                    // a wild sorcerer's magic may surge
            if (IsVolley(info->Id) && me && me->dartsLeft > 0 && me->dartSpell == info->Id)
            {
                char const* one = info->Id == SPELL_SCORCHING_RAY ? "ray" : info->Id == SPELL_ELDRITCH_BLAST ? "beam" : "dart";
                Dnd::Log(p, Acore::StringFormat("|cffb48cff{} {}{} left:|r cast {} again at any target (free), or End Turn sends "
                    "{} at the same one.", me->dartsLeft, one, me->dartsLeft == 1 ? "" : "s", info->SpellName[0],
                    me->dartsLeft == 1 ? "it" : "them"));
            }
        }
        ResolveCast(caster, info);
        if (Player* p = caster->ToPlayer())
            if (Combatant* wc = CombatantOf(p->GetGUID()); wc && wc->wrathFired)
            {
                wc->wrathArmed = wc->wrathFired = false;
                Dnd::Log(p, "|cffffd100Destructive Wrath: the storm's full fury, spent.|r");
            }
    }

    // before the effects: a spell takes the armed metamagic with it (an instant spell's hits come before AfterCast)
    void BeforeCastHandler()
    {
        if (Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
        {
            if (ActionInfo const* sa = GetAction(GetSpellInfo()->Id))
            {
                NoteCastingClass(p, GetSpellInfo()->Id);
                slotBefore = SlotToSpend(p, GetSpellInfo()->Id, sa->slotLevel);
                // the level it goes off at: the slot's; a scroll's or a wand's, and an invocation's, the spell's own; a free
                // repeat (the storm overhead, the spectral weapon) keeps the level it was first cast at
                if (sa->slotLevel >= 1)
                {
                    if (GetCastItem() || (!slotBefore && (GetSpellInfo()->Id == SPELL_FALSE_LIFE || GetSpellInfo()->Id == SPELL_MAGE_ARMOR)))
                        NoteCastLevel(p, GetSpellInfo()->Id, sa->slotLevel);
                    else if (slotBefore >= 1)
                        NoteCastLevel(p, GetSpellInfo()->Id, slotBefore);
                    if (slotBefore > sa->slotLevel && !GetCastItem() && CastingClass(p) != CLASS_DND_WARLOCK)
                        Narrate(p, nullptr, Acore::StringFormat("{} casts {} with a |cff80c0fflevel {} slot|r.", Who(p),
                            GetSpellInfo()->SpellName[0], slotBefore));
                }
            }
            // a volley under way and something else done: the rest fly first, at the last one's target
            if (Combatant* vc = CombatantOf(p->GetGUID()); vc && vc->dartsLeft > 0 && vc->dartSpell != GetSpellInfo()->Id &&
                GetAction(GetSpellInfo()->Id))
                FlushDarts(p);
            if (IsVolley(GetSpellInfo()->Id))
                freeDart = TakeDart(p, GetSpellInfo()->Id, GetExplTargetUnit(), GetCastItem() != nullptr, dartLooks);
            if (GetSpellInfo()->Id == SPELL_FLAMING_SPHERE)
                if (Combatant* sc = CombatantOf(p->GetGUID()); sc && sc->sphereTurn)
                    sphereRoll = true;
            if (IsSpellAction(GetSpellInfo()->Id) && !freeDart && !sphereRoll)
                TakeMeta(p, GetSpellInfo()->Id);
            if (GetCastItem() && IsSpellAction(GetSpellInfo()->Id))
                if (ActionInfo const* sa = GetAction(GetSpellInfo()->Id))
                {
                    fromScroll = true;
                    ReadScroll(p, std::max(1, int(sa->slotLevel)));
                    if (IsWand(GetCastItem()->GetTemplate()))
                    {
                        int left = std::max(0, int(GetCastItem()->GetSpellCharges(0)) - 1);     // (this cast's charge comes off after)
                        Dnd::Log(p, Acore::StringFormat("|cffb48cffYou raise the wand: {} (save DC {}, +{} to hit; {} charge{} left).|r",
                            GetSpellInfo()->SpellName[0], SpellSaveDC(p), SpellAttackBonus(p), left, left == 1 ? "" : "s"));
                    }
                    else
                        Dnd::Log(p, Acore::StringFormat("|cffb48cffYou read the scroll aloud: {} (save DC {}, +{} to hit).|r",
                            GetSpellInfo()->SpellName[0], SpellSaveDC(p), SpellAttackBonus(p)));
                }
            // a concentration spell: the one you held ends, this one begins
            if (IsConcentrationSpell(GetSpellInfo()->Id) && !CombatantOf(p->GetGUID()))
                NotePreConcentration(p, GetSpellInfo()->Id);  // (outside a fight: what a buff cast before one checks)
            if (IsConcentrationSpell(GetSpellInfo()->Id) && !sphereRoll)
                if (Combatant* me = CombatantOf(p->GetGUID()))
                {
                    // (Hex cast again moves the hex: the same concentration, and a free move stays free)
                    if (!(me->concentration == GetSpellInfo()->Id && (GetSpellInfo()->Id == SPELL_HEX ||
                        GetSpellInfo()->Id == SPELL_CALL_LIGHTNING || GetSpellInfo()->Id == SPELL_WITCH_BOLT ||
                        GetSpellInfo()->Id == SPELL_MOONBEAM ||
                        GetSpellInfo()->Id == SPELL_AURA_OF_VITALITY)))
                        EndConcentration(p, Acore::StringFormat(" - {} casts {}", me->name, SpellName(GetSpellInfo()->Id)));
                    me->concentration = GetSpellInfo()->Id;
                }
            // an attack from hiding is under way: WoW engages the target as the blow lands, before the dice - the fight
            // waits for ResolveAmbush at the end of the hit
            if (Unit* t = GetExplTargetUnit(); t && t != p && IsSneaking(p) && !InCombat(p))
                MarkSneakStruck(p);
        }
    }

    void HandleHit(SpellEffIndex /*effIndex*/)
    {
        if (GetSpellInfo()->Effects[EFFECT_0].Effect != SPELL_EFFECT_DUMMY)
            return;
        ResolveHit(GetCaster(), GetHitUnit(), GetSpellInfo());
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_dnd_generic::CheckCast);
        BeforeCast += SpellCastFn(spell_dnd_generic::BeforeCastHandler);
        AfterCast += SpellCastFn(spell_dnd_generic::AfterCastHandler);
        OnEffectHitTarget += SpellEffectFn(spell_dnd_generic::HandleHit, EFFECT_0, SPELL_EFFECT_ANY);
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_dnd_generic::FilterArea, EFFECT_ALL, TARGET_UNIT_DEST_AREA_ENEMY);
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_dnd_generic::FilterArea, EFFECT_ALL, TARGET_UNIT_SRC_AREA_ENEMY);
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_dnd_generic::FilterArea, EFFECT_ALL, TARGET_UNIT_CONE_ENEMY_24);
        OnObjectAreaTargetSelect += SpellObjectAreaTargetSelectFn(spell_dnd_generic::FilterArea, EFFECT_ALL, TARGET_UNIT_CONE_ENEMY_104);
    }
};

// Hearthstone = long rest, no cooldown - and never a way out of a fight (refused in one, and its teleport cancelled if a
// fight starts while it's being cast).
class spell_dnd_hearthstone : public SpellScript
{
    PrepareSpellScript(spell_dnd_hearthstone);

    void AfterCastHandler()
    {
        if (Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr)
        {
            if (InCombat(p))
                return;
            LongRest(p);
        }
    }

    SpellCastResult CheckCast()
    {
        Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (p && InCombat(p))
        {
            Error(p, "You can't hearth out of a fight.");
            return SPELL_FAILED_DONT_REPORT;
        }
        if (p && IsDowned(p))
        {
            Error(p, "You can't hearth while you're down.");
            return SPELL_FAILED_DONT_REPORT;
        }
        return SPELL_CAST_OK;
    }

    // the ten-second cast began before a fight did (or before a fall): no teleport out of it
    void HandleTeleport(SpellEffIndex effIndex)
    {
        Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (p && (InCombat(p) || IsDowned(p)))
        {
            PreventHitDefaultEffect(effIndex);
            Error(p, "The fight's still on - the hearthstone's pull fades.");
        }
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_dnd_hearthstone::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_dnd_hearthstone::HandleTeleport, EFFECT_0, SPELL_EFFECT_TELEPORT_UNITS);
        AfterCast += SpellCastFn(spell_dnd_hearthstone::AfterCastHandler);
    }
};

// Drinking a potion takes a Bonus Action in combat (BG3), and only on your turn
class spell_dnd_potion : public SpellScript
{
    PrepareSpellScript(spell_dnd_potion);

    bool thrown = false;

    // the friend you have targeted (not yourself, not a foe): the potion is thrown to them instead of drunk
    static Player* ThrowTarget(Player* p)
    {
        Player* t = p->GetSelectedPlayer();
        return t && t != p && t->IsAlive() && !t->IsHostileTo(p) ? t : nullptr;
    }

    SpellCastResult CheckCast()
    {
        Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        std::string why;
        if (p && IsDowned(p))
            why = "You're down - you can't act.";
        else if (Player* t = p ? ThrowTarget(p) : nullptr; t && p->GetExactDist(t) > 18.f)
            why = "Too far to throw the potion (18 m).";
        else if (t && !p->IsWithinLOSInMap(t))
            why = "You can't see them to throw it.";
        if (why.empty() && (!p || CanPay(p, COST_BONUS, why)))
            return SPELL_CAST_OK;
        Error(p, why);
        return SPELL_FAILED_DONT_REPORT;
    }

    void HandleHeal(SpellEffIndex /*effIndex*/)
    {
        Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        Player* t = p ? ThrowTarget(p) : nullptr;
        if (!t || p->GetExactDist(t) > 18.f)
            return;
        int amount = GetHitHeal();
        PreventHitHeal();                        // not into the thrower: into the friend it lands on
        thrown = true;
        p->SetFacingToObject(t);
        p->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK_THROWN);
        // it has to reach them: a Dexterity roll against 10 (a 1 always misses, a 20 always lands)
        int dex = AbilityMod(p, DEX);
        D20Result r = RollD20(dex, 0);
        bool hit = r.natural == 20 || (r.natural != 1 && r.total >= 10);
        std::string roll = Acore::StringFormat("Dexterity {} vs 10 - {}", r.text, hit ? "|cff40ff40caught|r" : "|cffff4040missed|r");
        Dnd::Narrate(p, t, Acore::StringFormat("{} throws a healing potion to {}: {}", Who(p), Who(t), roll));
        if (!EncounterOf(t->GetGUID()))
            Dnd::Log(t, Acore::StringFormat("{} throws you a healing potion: {}", p->GetName(), hit ? "you catch it." : "it smashes at your feet."));
        if (!hit)
        {
            Dnd::Narrate(p, t, "   It smashes at their feet. The potion is lost.");
            return;
        }
        ApplyHeal(p, t, amount, GetSpellInfo());
    }

    void AfterCastHandler()
    {
        Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!p)
            return;
        if (InCombat(p))
        {
            Pay(p, COST_BONUS);
            if (!thrown)
                Dnd::Log(p, "You drink a healing potion (Bonus Action).");
            PushEconomy(p);
        }
        PushSheet(p);
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_dnd_potion::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_dnd_potion::HandleHeal, EFFECT_0, SPELL_EFFECT_HEAL);
        AfterCast += SpellCastFn(spell_dnd_potion::AfterCastHandler);
    }
};

// Food (spell_script_names: every food spell with a regen aura, 2026_11_11_01_dnd_food.sql): not in a fight, and
// instead of WoW's big regen it heals 10 HP over 30 s (UpdateFood) - healing between fights that needs no rest.
class spell_dnd_food : public SpellScript
{
    PrepareSpellScript(spell_dnd_food);

    SpellCastResult CheckCast()
    {
        Player* p = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (p && InCombat(p))
        {
            Error(p, "You can't eat in the middle of a fight.");
            return SPELL_FAILED_DONT_REPORT;
        }
        return SPELL_CAST_OK;
    }

    void Register() override { OnCheckCast += SpellCheckCastFn(spell_dnd_food::CheckCast); }
};

class spell_dnd_food_aura : public AuraScript
{
    PrepareAuraScript(spell_dnd_food_aura);

    void CalcAmount(AuraEffect const* /*eff*/, int32& amount, bool& /*canBeRecalculated*/) { amount = 0; }   // no WoW regen

    void AfterApply(AuraEffect const* /*eff*/, AuraEffectHandleModes /*mode*/)
    {
        GetAura()->SetMaxDuration(30000);
        GetAura()->SetDuration(30000);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_dnd_food_aura::CalcAmount, EFFECT_ALL, SPELL_AURA_MOD_REGEN);
        AfterEffectApply += AuraEffectApplyFn(spell_dnd_food_aura::AfterApply, EFFECT_ALL, SPELL_AURA_MOD_REGEN,
            AURA_EFFECT_HANDLE_REAL);
    }
};

namespace Dnd
{
    // 1 HP every 3 s while a food aura lasts (30 s: 10 HP), never in a fight
    void UpdateFood(Player* p, uint32 diff)
    {
        static std::unordered_map<ObjectGuid, uint32> timers;
        uint32& t = timers[p->GetGUID()];
        t += diff;
        if (t < 3000)
            return;
        t = 0;
        if (InCombat(p) || !p->IsAlive() || p->GetAuraEffectsByType(SPELL_AURA_MOD_REGEN).empty() || p->IsFullHealth())
            return;
        ApplyHeal(p, p, 1, nullptr);
    }
}

// a glint where something thrown came down: a click picks it up (DndSpells.cpp ThrowFromBag)
class go_dnd_thrown : public GameObjectScript
{
public:
    go_dnd_thrown() : GameObjectScript("go_dnd_thrown") { }

    bool OnGossipHello(Player* player, GameObject* go) override
    {
        if (player && go)
            Dnd::PickUpThrown(player, go);
        return true;
    }
};

void AddSC_dnd_spells()
{
    new go_dnd_thrown();
    RegisterSpellScript(spell_dnd_food);
    RegisterSpellScript(spell_dnd_food_aura);
    RegisterSpellScript(spell_dnd_generic);
    RegisterSpellScript(spell_dnd_hearthstone);
    RegisterSpellScript(spell_dnd_potion);
}
