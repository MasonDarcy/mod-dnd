/*
 * mod-dnd: turn-based, D&D 5e / BG3-style rules on top of AzerothCore 3.3.5a.
 *
 * Everything that decides a fight lives here: dice, ability scores, AC, saves, the action economy,
 * initiative and turns. WoW's own combat maths is switched off (UnitScript::DealDamage zeroes any
 * damage we did not deal ourselves), so the only way to hurt anything is through this engine.
 */
#ifndef MOD_DND_H
#define MOD_DND_H

#include "Define.h"
#include "ObjectGuid.h"
#include "Position.h"
#include <array>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

class ChatHandler;
class Creature;
class CreatureAI;
class GameObject;
class Item;
class Player;
class Unit;
class SpellInfo;
class WorldObject;
class Map;
struct MovementInfo;

namespace Dnd
{
    // ---------------------------------------------------------------- spell ids (client patch + server DBC)
    enum Spells : uint32
    {
        SPELL_END_TURN          = 200001,
        SPELL_ATTACK            = 200002,
        SPELL_DASH              = 200003,
        SPELL_DISENGAGE         = 200004,
        SPELL_JUMP              = 200005,
        SPELL_SHOVE             = 200006,
        SPELL_HELP              = 200010,   // an ally who is down gets back up with 1 HP
        SPELL_FLEE              = 200011,   // leave the fight: nobody within 20 m of you
        SPELL_THROW             = 200012,   // the main-hand weapon, if it's made to be thrown (dagger, handaxe, spear...)
        // the bard (WoW Paladin)
        SPELL_VICIOUS_MOCKERY   = 201001,   // cantrip: WIS save, psychic, disadvantage on its next attack
        SPELL_BARDIC_INSPIRATION = 201002,  // an ally holds a die for their next roll
        SPELL_HEALING_WORD      = 201003,   // 1st level, bonus action, an ally within 18 m
        SPELL_CURE_WOUNDS       = 201004,   // 1st level, touch
        SPELL_THUNDERWAVE       = 201005,   // 1st level, everything within 4.5 m of you: CON save, thunder, pushed
        SPELL_HYPNOTIC_PATTERN  = 201006,   // 3rd level, a 4.5 m radius: WIS save or entranced until hurt (concentration)
        // the druid (WoW Hunter)
        SPELL_PRODUCE_FLAME     = 201101,   // cantrip: a ranged spell attack, fire
        SPELL_SHILLELAGH        = 201102,   // cantrip, bonus action: a staff or club strikes with WIS and a d8
        SPELL_ENTANGLE          = 201103,   // 1st level, a 6 m radius: STR save or restrained (concentration)
        SPELL_MOONBEAM          = 201104,   // 2nd level: radiant light that burns whoever starts a turn in it (concentration)
        SPELL_CALL_LIGHTNING    = 201105,   // 3rd level: a bolt; again each turn, no slot, while you concentrate
        SPELL_BARKSKIN          = 201106,   // 2nd level (Circle of the Land): AC at least 16 (concentration)
        SPELL_SHAPE_WOLF        = 201110,   // Wild Shape forms
        SPELL_SHAPE_BEAR        = 201111,
        SPELL_SHAPE_DIRE_WOLF   = 201112,
        SPELL_SHAPE_SABRETOOTH  = 201113,
        SPELL_REVERT_SHAPE      = 201114,
        // more spells for the casters (5e lists), built on mechanics already here
        SPELL_CHILL_TOUCH       = 201201,   // cantrip: spell attack, necrotic
        SPELL_ACID_SPLASH       = 201202,   // cantrip: DEX save, acid - the target and one creature next to it
        SPELL_POISON_SPRAY      = 201203,   // cantrip: CON save, poison, 3 m
        SPELL_RAY_OF_SICKNESS   = 201211,   // 1st: spell attack, poison; CON save or Poisoned
        SPELL_WITCH_BOLT        = 201212,   // 1st: spell attack, lightning; while concentrating, again with no slot (auto on the same target)
        SPELL_SLEEP             = 201213,   // 1st: a pool of hit points' worth of creatures fall asleep until hurt
        SPELL_HEROISM           = 201214,   // 1st (bard): temporary hit points every turn while concentrating
        SPELL_CLOUD_OF_DAGGERS  = 201221,   // 2nd: blades in a small spot, 4d4 to whoever is in it or starts a turn there
        SPELL_WEB               = 201222,   // 2nd: DEX save or restrained
        SPELL_BLUR              = 201223,   // 2nd: attacks on you have disadvantage (concentration)
        SPELL_FEAR              = 201231,   // 3rd: a cone, WIS save or frightened (concentration)
        SPELL_STINKING_CLOUD    = 201232,   // 3rd: CON save at the start of a turn in it, or the turn is lost
        SPELL_HUNGER_OF_HADAR   = 201233,   // 3rd (warlock): cold at the start of a turn in it; difficult terrain
        SPELL_SLEET_STORM       = 201234,   // 3rd: DEX save at the start of a turn in it, or prone; difficult terrain
        // the third batch of 5e spells (no reactions), and what the creatures cast (CreatureCast)
        SPELL_THORN_WHIP        = 201701,   // cantrip: spell attack, piercing; pulled 3 m closer
        SPELL_FROSTBITE         = 201702,   // cantrip: CON save, cold; disadvantage on its next attack
        SPELL_MIND_SLIVER       = 201703,   // cantrip: INT save, psychic; -1d4 on its next save
        SPELL_WORD_OF_RADIANCE  = 201704,   // cantrip: foes within 1.5 m, CON save, radiant
        SPELL_THUNDERCLAP       = 201705,   // cantrip: foes within 1.5 m, CON save, thunder
        SPELL_INFESTATION       = 201706,   // cantrip: CON save, poison; mites drive it 1.5 m
        SPELL_PRIMAL_SAVAGERY   = 201707,   // cantrip: melee spell attack, acid
        SPELL_BLADE_WARD        = 201708,   // cantrip: weapon damage halved until your next turn
        SPELL_CREATE_BONFIRE    = 201709,   // cantrip (concentration): a fire on the ground, DEX save at a turn start in it
        SPELL_COMMAND           = 201711,   // 1st: WIS save or it loses its next turn
        SPELL_HIDEOUS_LAUGHTER  = 201712,   // 1st (concentration): WIS save or prone and helpless with laughter
        SPELL_BANE              = 201713,   // 1st (concentration): three foes, CHA save or -1d4 on attacks and saves
        SPELL_EARTH_TREMOR      = 201714,   // 1st: foes within 3 m, DEX save, bludgeoning and prone
        SPELL_CATAPULT          = 201715,   // 1st: DEX save, bludgeoning
        SPELL_CHAOS_BOLT        = 201716,   // 1st (sorcerer): spell attack, a random type; doubles leap on
        SPELL_SANCTUARY         = 201717,   // 1st, bonus: a foe that would attack the ward makes a WIS save or turns elsewhere
        SPELL_COLOR_SPRAY       = 201718,   // 1st: a pool of hit points' worth, weakest first, blinded to your next turn
        SPELL_SPIRITUAL_WEAPON  = 201721,   // 2nd, bonus: a floating weapon strikes; again each turn with no slot
        SPELL_ACID_ARROW        = 201722,   // 2nd: spell attack, acid now and more at its next turn
        SPELL_BLINDNESS         = 201723,   // 2nd: CON save or blinded (a save each turn)
        SPELL_MIRROR_IMAGE      = 201724,   // 2nd: three illusory doubles take attacks meant for you
        SPELL_MIND_SPIKE        = 201725,   // 2nd: WIS save, psychic
        SPELL_SNOWBALL_SWARM    = 201726,   // 2nd: a 3 m burst, DEX save, cold
        SPELL_FLAMING_SPHERE    = 201727,   // 2nd (concentration): a ball of fire, DEX save at a turn start beside it
        SPELL_RAY_OF_ENFEEBLEMENT = 201728, // 2nd (concentration): spell attack; its weapons deal half damage
        SPELL_HASTE             = 201731,   // 3rd (concentration): +2 AC, double speed, one more swing; lethargy after
        SPELL_SLOW              = 201732,   // 3rd (concentration): up to six foes, WIS save: -2 AC, half speed, no reactions
        SPELL_DISPEL_MAGIC      = 201733,   // 3rd: an ally's spell conditions end, or a foe's spells on itself
        SPELL_THUNDER_STEP      = 201734,   // 3rd: teleport; thunder where you stood
        SPELL_TIDAL_WAVE        = 201735,   // 3rd: a 4.5 m wave, DEX save, bludgeoning and prone
        SPELL_AURA_OF_VITALITY  = 201736,   // 3rd (concentration), bonus: 2d6 healing; again each turn with no slot
        SPELL_REVIVIFY          = 201737,   // 3rd: a friend who fell in this fight comes back with 1 hit point
        // 4th level: past the slots of levels 1 - 6 - read from scrolls, and cast by the strongest creatures
        SPELL_ICE_STORM         = 201741,   // a 6 m storm: DEX save, 2d8 Bludgeoning and 4d6 Cold
        SPELL_BLIGHT            = 201742,   // CON save, 8d8 Necrotic
        SPELL_VITRIOLIC_SPHERE  = 201743,   // a 6 m burst: DEX save, 10d4 Acid; a failure burns 5d4 more next turn
        SPELL_BANISHMENT        = 201744,   // (concentration) CHA save or gone for up to ten turns
        SPELL_GREATER_INVISIBILITY = 201745, // (concentration) unseen: attacks by it advantage, on it disadvantage
        SPELL_STONESKIN         = 201746,   // (concentration) bludgeoning, piercing and slashing halved
        SPELL_DEATH_WARD        = 201747,   // the first blow that would drop them leaves them at 1 hit point
        SPELL_DIMENSION_DOOR    = 201748,   // teleport up to 45 m
        SPELL_BLACK_TENTACLES   = 201749,   // (concentration) a 6 m patch: DEX save or 3d6 and restrained, each turn
        SPELL_PHANTASMAL_KILLER = 201750,   // (concentration) WIS save or terrified, 4d10 Psychic each turn it fails again
        SPELL_FIRE_SHIELD       = 201751,   // cold halved, 2d8 Fire to whoever hits you in melee
        // the cleric (WoW Death Knight)
        SPELL_SACRED_FLAME      = 201301,   // cantrip: DEX save, radiant
        SPELL_TOLL_THE_DEAD     = 201302,   // cantrip: WIS save, necrotic - a d12 against the wounded
        SPELL_BLESS             = 201311,   // 1st: three allies add a d4 to attacks and saves (concentration)
        SPELL_GUIDING_BOLT      = 201312,   // 1st: spell attack, radiant; the next attack on it has advantage
        SPELL_INFLICT_WOUNDS    = 201313,   // 1st: melee spell attack, necrotic
        SPELL_SHIELD_OF_FAITH   = 201314,   // 1st: +2 AC to an ally (concentration)
        SPELL_AID               = 201321,   // 2nd: three allies heal 5 and gain 5 temporary hit points
        SPELL_LESSER_RESTORATION = 201322,  // 2nd: ends Poisoned
        SPELL_PRAYER_OF_HEALING = 201323,   // 2nd, out of a fight: six allies heal 2d8 + modifier
        SPELL_SPIRIT_GUARDIANS  = 201331,   // 3rd: spirits around you; WIS save at the start of a creature's turn near you
        SPELL_MASS_HEALING_WORD = 201332,   // 3rd, bonus action: six allies heal 1d4 + modifier
        SPELL_TURN_UNDEAD       = 201341,   // Channel Divinity: undead within 9 m, WIS save or turned (destroyed from 5)
        SPELL_PRESERVE_LIFE     = 201342,   // Channel Divinity (Life): 5 x level healing shared out, up to half health
        SPELL_DESTRUCTIVE_WRATH = 201343,
        // special arrows (bag items; a bow or crossbow shot, the arrow's rider on a hit) and grenades (anyone throws one:
        // a 3 m burst, Dexterity save DC 13) - tools/shops.py sells them, make_patch.py has their tooltips
        SPELL_ARROW_FIRE        = 201401,   // +1d6 Fire, and it catches fire
        SPELL_ARROW_ICE         = 201402,   // +1d6 Cold, and slowed
        SPELL_ARROW_ACID        = 201403,   // +1d6 Acid, and -2 AC for two rounds
        SPELL_ARROW_LIGHTNING   = 201404,   // +1d6 Lightning, and 1d6 arcs to the nearest foe within 3 m (DEX save, half)
        SPELL_ARROW_SLAYING     = 201405,   // +2d8 against anything that isn't a humanoid
        SPELL_ALCHEMISTS_FIRE   = 201411,   // 2d4 Fire; a failed save catches fire
        SPELL_ACID_VIAL         = 201412,   // 2d6 Acid; a failed save loses 2 AC for two rounds
        SPELL_SMOKEPOWDER       = 201413,   // 3d6 Fire
        SPELL_HOLY_WATER        = 201414,   // 2d6 Radiant, undead and demons only
        SPELL_FROST_BOMB        = 201415,   // 2d4 Cold; a failed save knocks it prone   // Channel Divinity (Tempest): the next lightning or thunder damage is maximised
        SPELL_SHORT_REST        = 200007,
        SPELL_RANGED_ATTACK     = 200008,   // the ranged-slot weapon (bow, crossbow, gun, thrown)
        SPELL_OFFHAND_ATTACK    = 200009,   // two-weapon fighting: the off-hand weapon, as a Bonus Action

        SPELL_FIRE_BOLT         = 200101,
        SPELL_RAY_OF_FROST      = 200102,
        SPELL_SHOCKING_GRASP    = 200103,

        SPELL_MAGIC_MISSILE     = 200111,
        SPELL_BURNING_HANDS     = 200112,
        SPELL_CHROMATIC_FIRE    = 200113,
        SPELL_CHROMATIC_COLD    = 200114,
        SPELL_CHROMATIC_LIGHT   = 200115,
        SPELL_ICE_KNIFE         = 200116,
        SPELL_MAGE_ARMOR        = 200117,
        SPELL_FALSE_LIFE        = 200118,
        SPELL_GREASE            = 200119,
        SPELL_ENHANCED_LEAP     = 200120,

        SPELL_SCORCHING_RAY     = 200121,   // 2nd level
        SPELL_MISTY_STEP        = 200122,
        SPELL_SHATTER           = 200123,
        SPELL_HOLD_PERSON       = 200124,
        SPELL_FIREBALL          = 200131,   // 3rd level
        SPELL_LIGHTNING_BOLT    = 200132,
        SPELL_VIS_DART          = 201610,   // looks only: Magic Missile's 2nd and 3rd darts (Volley)
        SPELL_VIS_RAY           = 201611,   // and Scorching Ray's 2nd and 3rd bolts
        SPELL_VIS_FIREBALL_CORE = 201612,   // looks only: the molten core tumbling inside a Fireball, on its arc
        SPELL_VIS_SKY_BOLT      = 201613,   // looks only: Call Lightning's strike out of the sky, at the point
        SPELL_VIS_BOLT_BEAM     = 201614,   // looks only: Lightning Bolt's beam, the whole line (to NPC_BOLT_END)
        SPELL_VIS_BOLT_HIT      = 201615,   // looks only: the blast on each creature the beam catches
        SPELL_VIS_TIDAL_CREST   = 201616,   // looks only: a crest of Tidal Wave's wall, either side of the main wave
        SPELL_VIS_GUARDIAN_SMITE = 201617,  // looks only: a spirit guardian strikes a creature among them
        SPELL_VIS_DEATH_BASE    = 201800,   // looks only: a death by damage type (tools/gore_looks.py) - + style * 3 + size
        SPELL_LOOK_SMOULDER     = 201840,   // looks only, auras on the remains (gore_looks.py): embers and smoke,
        SPELL_LOOK_SPARKS       = 201841,   //   crackling, smoking
        SPELL_LOOK_ICE_BLOCK    = 201842,   //   frozen solid (before it shatters)
        SPELL_LOOK_FROST        = 201843,   //   rimed with frost
        SPELL_LOOK_MELTING      = 201844,   //   bubbling, dripping (before it's a puddle)
        SPELL_LOOK_PUDDLE       = 201845,   //   a hissing green puddle
        SPELL_LOOK_HAZE         = 201846,   //   a green haze
        SPELL_LOOK_DUST         = 201847,   //   grey dust drifting off
        SPELL_LOOK_WISPS        = 201848,   //   dark wisps
        SPELL_LOOK_EMBERS       = 201849,   //   a last holy glow
        SPELL_VIS_EB_BEAM       = 201640,   // looks only: Eldritch Blast's second beam (Volley; tools/spell_looks.py)
        SPELL_VIS_GORE_BURST    = 201618,   // looks only: a creature killed by a spell bursts apart (SpellKillGore)
        SPELL_VIS_BONE_BURST    = 201619,   // looks only: the same for the undead - a shower of bones
        SPELL_VIS_GORE_FIRE     = 201620,   // looks only: and the killing spell's own mark on it: fire,
        SPELL_VIS_GORE_SHOCK    = 201621,   //   lightning and thunder,
        SPELL_VIS_GORE_FROST    = 201622,   //   cold (it shatters),
        SPELL_VIS_GORE_ACID     = 201623,   //   acid and poison (these six for a large creature; a small one's are
                                            //   6 on, 201624-201629, a medium one's 12 on, 201630-201635)

        SPELL_SECOND_WIND       = 200201,   // fighter
        SPELL_ACTION_SURGE      = 200202,
        SPELL_TRIP_ATTACK       = 200203,   // Battle Master maneuvers
        SPELL_PUSHING_ATTACK    = 200204,
        SPELL_MENACING_ATTACK   = 200205,

        SPELL_RAGE              = 200401,   // barbarian
        SPELL_RECKLESS_ATTACK   = 200402,
        SPELL_FRENZIED_STRIKE   = 200403,   //   Berserker
        SPELL_RAGE_AURA         = 200409,   //   (the buff shown while raging)
        SPELL_HIDE              = 200501,   // rogue
        SPELL_CUNNING_DASH      = 200502,
        SPELL_CUNNING_DISENGAGE = 200503,
        SPELL_HIDDEN_AURA       = 200509,   //   (the buff shown while hidden)
        SPELL_SNEAK_AURA        = 200510,   //   sneaking out of combat: WoW's stealth look (MOD_STEALTH)
        SPELL_UNARMED_STRIKE    = 200601,   // monk: Martial Arts' bonus strike
        SPELL_FLURRY            = 200602,
        SPELL_PATIENT_DEFENSE   = 200603,
        SPELL_STEP_OF_THE_WIND  = 200604,
        SPELL_STUNNING_STRIKE   = 200605,
        SPELL_WHOLENESS         = 200606,   //   Open Hand, level 6
        SPELL_CLOAK_OF_SHADOWS  = 200607,   //   Shadow, level 3
        SPELL_SHADOW_STEP       = 200608,   //   Shadow, level 6
        SPELL_DODGE_AURA        = 200609,   //   (Patient Defense's buff)
        SPELL_QUICKENED         = 200701,   // sorcerer: metamagic
        SPELL_TWINNED           = 200702,
        SPELL_HEIGHTENED        = 200703,
        SPELL_EMPOWERED         = 200704,
        SPELL_CREATE_SLOT       = 200705,   //   Font of Magic
        SPELL_CONVERT_SLOT      = 200706,
        SPELL_TIDES_OF_CHAOS    = 200707,   //   Wild Magic
        SPELL_BEND_LUCK         = 200708,   //   Wild Magic, level 6
        SPELL_ELDRITCH_BLAST    = 200801,   // warlock
        SPELL_HEX               = 200802,
        SPELL_ARMOR_OF_AGATHYS  = 200803,
        SPELL_HELLISH_REBUKE    = 200804,   //   readied: it answers the next creature that hurts you (your reaction)
        SPELL_ARMS_OF_HADAR     = 200805,
        SPELL_DISSONANT_WHISPERS = 200806,  //   Great Old One
        SPELL_FAERIE_FIRE       = 200807,   //   Archfey
        SPELL_VAMPIRIC_TOUCH    = 200808,   //   3rd level
        SPELL_FEY_PRESENCE      = 200809,   //   Archfey
        SPELL_DARK_ONES_LUCK    = 200810,   //   Fiend, level 6
        SPELL_HEX_AURA          = 200811,   //   (shown on the hexed creature)
        SPELL_REBUKE_AURA       = 200812,   //   (Hellish Rebuke readied)
        SPELL_AGATHYS_AURA      = 200813,   //   (Armor of Agathys up)

        SPELL_CREATURE_THROW    = 200901,   // enemy missiles, by what they throw (CreatureMissile)
        SPELL_CREATURE_SPARK    = 200902,   //   lightning
        SPELL_CREATURE_FROST    = 200903,   //   cold
        SPELL_CREATURE_FIRE     = 200904,   //   fire
        SPELL_CREATURE_SHOOT    = 200905,   //   a bow / crossbow in the ranged slot (an arrow)
        SPELL_CREATURE_SPEAR    = 200906,   //   a piercing throw (a spear)
        SPELL_CREATURE_AXE      = 200907,   //   a slashing throw (a hand axe)
        SPELL_CREATURE_GUN      = 200908,   //   a gun in the ranged slot (a bullet)
        SPELL_FALLEN            = 200950,   // dead in a fight with others about: no releasing, wait for Brother Marrow

        SPELL_HEARTHSTONE       = 8690,
    };

    enum Ability : uint8 { STR, DEX, CON, INT, WIS, CHA, ABILITY_COUNT };
    extern char const* const AbilityNames[ABILITY_COUNT];

    enum DmgType : uint8
    {
        DMG_BLUDGEONING, DMG_PIERCING, DMG_SLASHING, DMG_FIRE, DMG_COLD, DMG_LIGHTNING, DMG_THUNDER,
        DMG_ACID, DMG_POISON, DMG_FORCE, DMG_NECROTIC, DMG_RADIANT, DMG_PSYCHIC, DMG_TYPE_COUNT
    };
    extern char const* const DmgTypeNames[DMG_TYPE_COUNT];
    uint32 SchoolMaskFor(DmgType t);
    DmgType ParseDmgType(std::string const& s);

    enum Cost : uint8 { COST_NONE, COST_ACTION, COST_BONUS };

    // ---------------------------------------------------------------- dice
    int D(int sides);
    int Mod(int score);

    struct Dice
    {
        int count = 0, sides = 0, bonus = 0;
        bool rerollLow = false;              // Great Weapon Fighting: 1s and 2s are rolled again (once)
        bool minTwo = false;                 // Elemental Adept: a 1 on a damage die counts as a 2
        bool rollTwice = false;              // Savage Attacker: roll the damage dice twice, keep the better set
        bool maximize = false;               // Destructive Wrath: every die at its highest
        static Dice Parse(std::string const& s);  // "2d6+3", "1d4", "5"
        int Roll(bool crit, std::string& detail, std::vector<int>* rolls = nullptr) const;
        std::string Str() const;
    };

    struct D20Result { int total = 0; int natural = 0; std::string text; };
    // adv > 0 advantage, < 0 disadvantage
    D20Result RollD20(int bonus, int adv);

    // ---------------------------------------------------------------- characters
    // from the WoW class picked at creation: Mage, Warrior, Shaman, Rogue, Druid, Warlock (DndClasses.cpp)
    enum DndClass : uint8 { CLASS_NONE = 0, CLASS_WIZARD = 1, CLASS_FIGHTER = 2, CLASS_BARBARIAN = 3, CLASS_DND_ROGUE = 4,
        CLASS_MONK = 5, CLASS_SORCERER = 6, CLASS_DND_WARLOCK = 7, CLASS_BARD = 8, CLASS_DND_DRUID = 9, CLASS_CLERIC = 10 };
    static int const BUILT_DND_LEVEL = 8;     // the levels built so far (spells, features, slots)
    // this realm's campaign and last level (worldserver.conf Dnd.Campaign / Dnd.MaxLevel; DndRazorman.cpp): the main
    // campaign stops at 6, Razorman Christmas runs on to 8
    int MaxLevel();
    std::string const& Campaign();
    bool IsRazorman();

    struct Sheet
    {
        ObjectGuid guid;
        uint8 cls = CLASS_WIZARD;
        std::array<int, ABILITY_COUNT> abil{ {8, 14, 14, 17, 12, 10} };
        std::array<int, 10> slotsUsed{};       // index = spell level (1..9)
        int tempHp = 0;
        int shortRestsUsed = 0;
        bool arcaneRecoveryUsed = false;
        std::string background;              // a 5e background: two skill proficiencies
        std::vector<std::string> skills;     // every proficient skill (background + class picks)
        bool created = false;                // the player has made their build choices
        std::string build;                   // the builder's raw choices, to reopen it pre-filled
        // the subclass of each class with levels (comma-separated, "Evocation,Life"; a class's is missing until chosen)
        std::string subclass;
        // multiclassing (BG3 rules: any class at any level-up): the class each level from 2 up was taken in. Shorter than
        // the level: the levels past it are the first class's (cls) until the player picks (LP^class)
        std::vector<uint8> track;
        std::vector<std::string> picks;      // level-4 choice: "asi:INT" (+2) or "feat:Alert" / "feat:Tough"; level 1: "feat1:Mobile"
        int wardHp = 0;                      // Abjuration's Arcane Ward (0 = down)
        bool wardMade = false;               // the ward has been raised since the last long rest
        // fighter resources, spent since the last rest: Second Wind, Action Surge (short rest), superiority dice
        int secondWindUsed = 0, actionSurgeUsed = 0, supUsed = 0;
        // the other classes': rages (long rest), ki (short), sorcery points (long; converting slots can refill them),
        // Tides of Chaos (long, or a wild surge), Wholeness of Body (long)
        int rageUsed = 0, kiUsed = 0, spUsed = 0, tidesUsed = 0, wholenessUsed = 0;
        // the warlock's: the patron's level 1 feature (Fey Presence) and level 6 one (Dark One's Own Luck, Entropic Ward,
        // Misty Escape), each once a short rest; Armor of Agathys' cold while its temporary hit points last
        int patronUsed = 0, patron6Used = 0, agathys = 0;
        // the bard's Bardic Inspiration (long rest; a short one from level 5), the druid's Wild Shape (short rest) and
        // Natural Recovery (Circle of the Land, once a long rest)
        int inspirationUsed = 0, wildShapeUsed = 0, naturalRecoveryUsed = 0;
        // the cleric's Channel Divinity (short rest) and the Tempest's Wrath of the Storm (long rest)
        int channelUsed = 0, wrathUsed = 0;
        int heroic = 0;                      // Inspiration held (a scene read right): one failed roll rolled again
        bool loaded = false;
    };

    Sheet& GetSheet(Player* p);
    void LoadSheet(Player* p);
    void SaveSheet(Player* p);
    void ForgetSheet(ObjectGuid guid);

    int Level(Player* p);
    int Prof(int level);
    int MaxHp(Player* p);
    int SlotsMax(Player* p, int spellLevel);
    int SlotsMaxAt(int level, int spellLevel);   // the slot table for a given character level
    int SlotsLeft(Player* p, int spellLevel);
    float Speed(Player* p);              // metres (= WoW yards) per turn
    int HeavyArmorStrNeeded(Player* p);  // STR the worn heavy armour asks for (0: none)
    float JumpDistance(Player* p);
    int SpellSaveDC(Player* p);
    int CastingMod(Player* p);               // the spellcasting ability's modifier (0 for a class without one; a scroll's own)
    // a spell read from a scroll: anyone can, no slot - and it goes off with the scroll's numbers (5e: DC 13 and +5 for
    // 1st and 2nd level, DC 15 and +7 for 3rd), for the next few seconds (a missile lands after the cast)
    void ReadScroll(Player* p, int spellLevel);
    int SpellAttackBonus(Player* p);
    bool IsFighter(Player* p);
    char const* ClassName(Player* p);
    int SuperiorityMax(Player* p);           // Battle Master: 4 dice from level 3 (0 otherwise)
    int ManeuverDC(Player* p);               // 8 + proficiency + STR or DEX
    bool HasStyle(Player* p, char const* style);   // Fighting Style: "Defense", "Dueling", "Great Weapon Fighting"

    // ---------------------------------------------------------------- creature stat blocks (world: dnd_creature)
    struct Attack
    {
        std::string name;
        int bonus = 0;
        Dice dice;
        DmgType type = DMG_BLUDGEONING;
        float range = 0.f;               // 0 = melee
        bool valid() const { return dice.sides > 0 || dice.bonus > 0; }
    };

    struct CreatureSpell
    {
        uint32 id = 0;                       // the player spell it casts (its name, look and rules)
        uint8 uses = 0;                      // a fight (0: at will)
    };

    struct CreatureDrop
    {
        float chance = 0.f;                  // percent
        std::vector<uint32> items;           // one of these, equally likely
        uint32 minCount = 1, maxCount = 1;
    };

    // a creature's trick (tools/tricks.py; DndSpells.cpp): "kind[:a[:b[:c[:d]]]]"
    struct CreatureTrick
    {
        std::string kind;
        int dc = 0, n = 0;
        Dice dice;
        DmgType type = DMG_FIRE;
        float radius = 3.f;
    };

    struct CreatureStats
    {
        uint32 entry = 0;
        int ac = 10, hp = 4;
        float speed = 9.f;
        std::array<int, ABILITY_COUNT> abil{ {10, 10, 10, 10, 10, 10} };
        Attack melee, ranged;
        uint32 xp = 10;
        uint32 resist = 0, immune = 0, vuln = 0;   // bit per DmgType
        int venomDc = 0;                     // melee hits: CON save or take 'venom' poison damage and be Poisoned (half on a save)
        Dice venom;
        std::vector<CreatureSpell> spells;   // what it casts (tools/casters.py): DC and attack from its best mental ability
        std::vector<CreatureTrick> tricks;   // its traits and special actions (tools/tricks.py)
        std::vector<std::pair<uint32, uint8>> carries;   // items it may have on it, with the chance (tools/carried.py)
        std::vector<CreatureDrop> drops;     // what it leaves on its body to loot (tools/loot.py)
        float coinChance = 0.f;              // and coin: at this chance, coinMin - coinMax copper
        uint32 coinMin = 0, coinMax = 0;
    };

    CreatureStats const* GetStats(uint32 entry);
    CreatureStats const& StatsOrDefault(Creature* c);

    struct EncounterDef
    {
        uint32 id = 0;
        std::string name;
        float aggroRange = 12.f;
        float joinRange = 30.f;
        uint32 zoneId = 0;                   // dnd_zone.id the encounter counts toward
        uint32 xp = 0;                       // per player, first clear only
        uint32 dialogueNode = 0;             // first dnd_dialogue_node (0: a plain fight)
        int patience = 0;                    // the talker's patience (0: no meter)
        uint32 snapNode = 0;                 // shown when patience runs out
        std::string meterLabel;              // what the meter is called ("Patience", "Restraint", ...)
        uint32 sourNode = 0;                 // a secured talk that goes wrong ends here instead of in a fight
        uint32 minion = 0;                   // a lone creature's underlings against a party (creature entry; 0: legendary actions)
        uint8 legendary = 0;                 // (an endgame boss) legendary actions a round whatever the party, even alone
        std::string afterText;               // shown when a character who already resolved it talks again
        std::vector<uint32> spawns;          // creature.guid
    };
    EncounterDef const* GetEncounterDefBySpawn(uint32 spawnId);
    EncounterDef const* GetEncounterDef(uint32 id);
    std::vector<EncounterDef const*> AllEncounters();   // by id
    void LoadWorldData();
    void CheckSpawns(ChatHandler* handler, bool fix, float reach = 12.f);   // DndPlacement.cpp (reach: how far fix looks)
    void CheckScenery(ChatHandler* handler, uint32 first, uint32 last);    // DndPlacement.cpp (Razorman's snow scenery)
    void ReviewMessage(Player* p, std::string const& msg);   // the placement review (DndPlacement.cpp)
    bool IsReviewing(Player* p);
    void ForgetReview(Player* p);
    void ProbeGate(ChatHandler* handler, uint32 mapId, float x1, float y1, float z1, float x2, float y2, float z2);

    // ---------------------------------------------------------------- zones and progression (DndProgress.cpp)
    constexpr uint8 CLOSED_ZONE_LEVEL = 99;  // a zone not built yet: shut, with a gate and a zone line
    struct ZoneDef
    {
        uint32 id = 0;
        std::string name;
        uint8 minLevel = 1;                  // below this level the zone warns you (CLOSED_ZONE_LEVEL: not built, shut)
        std::vector<uint32> areas;           // AreaTable ids (an area, or a whole zone)
        std::string gateText;
        std::string clearText;
        std::vector<uint32> encounters;      // dnd_encounter ids, in order
    };
    void LoadZones();
    ZoneDef const* GetZone(uint32 id);
    void LoadProgress(Player* p);
    void SyncXp(Player* p);                  // XP a crash lost (clears kept) comes back at login
    void FitGate(ChatHandler* handler, uint32 mapId, float x1, float y1, float z1, float x2, float y2, float z2);
    void ForgetProgress(ObjectGuid guid);
    void ResetProgress(Player* p);
    bool HasCleared(Player* p, uint32 encounterId);
    void OnEncounterWon(Player* p, EncounterDef const& def, bool peaceful = false, bool halfXp = false);
    // a win counts for everyone online: the winners, then every other player (a bot's win: only the other bots)
    void ShareEncounterWon(std::vector<Player*> const& winners, EncounterDef const& def, bool peaceful = false,
                           bool halfXp = false);
    void PushProgress(Player* p);
    void UpdateGate(Player* p, uint32 diff);

    // ---------------------------------------------------------------- dialogue (DndDialogue.cpp)
    void LoadDialogue();
    // clicked: a right-click (watches a busy talk again even after Escape closed it)
    bool StartDialogue(Player* p, Creature* speaker, bool clicked = false);
    ObjectGuid WatchedTalker(Player* p);     // whose conversation this player is watching (Empty: nobody's)
    void PullGroupIntoFight(Creature* c, Player* p);     // a group caught by your spell mid-fight joins it (DndCombat.cpp)
    void DialogueChoose(Player* p, uint32 idx);
    void DialogueHover(Player* p, uint32 idx);   // the talker's mouse over an option: onlookers see it (DH^idx)
    void ListenIn(Player* p, std::string const& talker);   // "Listen in": watch a nearby player's villager chat
    void CloseDialogue(Player* p, bool leave, uint32 cooldownMs = 45000);
    int SkillBonusByName(Player* p, std::string const& skill);
    bool MeetsRequirement(Player* p, std::string const& req);

    // treats (DndTreats.cpp): small discoveries in the world
    void LoadTreats();
    void LoadTreatProgress(Player* p);
    void ResetTreats(Player* p);              // (also gives back the treats this character took)
    uint32 ReturnAllTreats();                 // every treat back for everyone (GM: .dnd treatsback); how many came back
    void ForgetTreats(ObjectGuid guid);
    void UpdateTreats(Player* p, uint32 diff);
    std::vector<std::string> TreatFlags(Player* p);
    bool TreatFlagTaken(std::string const& flag);       // has anyone (not a bot) taken the find with this flag?
    bool TreatTellHiddenFor(Player const* p, GameObject const* go);    // claimed: the tell's gone, for them only
    void UpdateFood(Player* p, uint32 diff);                          // DndSpells.cpp: food's slow heal
    void TreatGameResult(Player* p, std::string const& args);      // the addon's minigame answer
    // a trial (a press-your-luck find): treattrial^id^nonce^roll|stop - roll the next rung or stop and take its reward
    void TreatTrialAction(Player* p, std::string const& args);
    void SetTestTrial(uint32 id, std::string const& trial, std::string const& rewards, std::string const& texts);
    // what a trial's top rung can give for good: +1 to an ability ("boon:WIS"), a resistance ("boon:resist:Poison")
    bool BoonResists(Player* p, DmgType type);
    // tavern games (DndTavern.cpp): dice, cards and drinking contests with villagers, for a wager
    void OpenTavern(Player* p, Creature* npc, std::string const& games);
    void MakeHome(Player* p, Creature* npc);    // an innkeeper's bind: the hearthstone comes back to this inn
    void UpdateTavern(Player* p, uint32 diff);  // a player at a table: offer "Watch the game" to whoever is near
    void TavernWatch(Player* w, std::string const& player);   // "Watch the game" pressed: the table, read-only
    void TavernMessage(Player* p, std::string const& msg);
    void ForgetTavern(ObjectGuid guid);
    void ResetTavern(Player* p);
    void SetTestTemper(int temper);           // self-test: every table's host calm (0) / hot-headed (1); -1 = their own
    std::string MoneyText(uint32 copper);     // "1 gold 20 silver": money as the bag shows it
    // an encounter's wager (a "wager:game:copper" dialogue option): one hand at a table against the talker, whose result
    // the talk picks up (WagerResult: 1 won, 0 push, -1 lost, -2 caught cheating)
    bool OpenWager(Player* p, Creature* npc, std::string const& game, uint32 stake);
    void WagerResult(Player* p, int outcome);
    // tavern brawls (DndCombat.cpp): a villager squares up to a player - a fight where 0 HP is out cold, not dying
    bool StartBrawl(Player* p, Creature* npc);
    void BrawlKnockOut(Unit* u);               // the damage gate: a brawler at 1 HP, out of the fight
    bool IsBrawler(ObjectGuid g);
    CreatureStats const& BrawlerStats();
    void TavernBrawlOver(Player* p, Creature* host, bool won);   // DndTavern.cpp: the brawl's stakes settle
    void AddTestTreat(uint32 id, Player* at, std::string const& game, int dc, uint32 money, bool passive = false);   // self-test jig
    void SetTestTreat(uint32 id, std::string const& flag, std::string const& hint, std::string const& grant, uint32 item);
    int MagicBonus(Player* p, uint8 slot);         // DndSpells.cpp: a +N weapon's bonus to attack and damage
    void RemoveTestTreat(uint32 id);
    void UseTestTreat(Player* p, uint32 id);   // leave: no re-trigger for cooldownMs
    void SendCard(Player* p, std::string const& kind, std::string const& title, std::string const& text,
        std::string const& reward);

    // townsfolk (DndDialogue.cpp): any friendly villager in the open lands has a short talk with one check and a
    // small once-per-character reward for winning it
    void LoadTownsfolk();
    bool IsTownsfolk(Creature* c);
    std::string TownRoleName(Creature* c);           // the villager's role ("guard", "folk"...), "" if none
    std::vector<uint32> TownGiftItems(std::string const& role);   // the items a role may give (its own first; 0: coin only)
    bool StartTownTalk(Player* p, Creature* c);
    void LoadTownProgress(Player* p);
    void ResetTownsfolk(Player* p);
    void UpdateDialogue(Player* p, uint32 diff);
    void ForgetDialogue(ObjectGuid guid);
    bool InDialogue(Player* p);
    bool DialogueDeclined(Player* p, uint32 encounterId);
    // once a talker's group has fought a character, it never talks to them again: it attacks on sight
    void AddGrudge(Player* p, uint32 encounterId);
    bool HasGrudge(Player* p, uint32 encounterId);
    void ClearGrudges(Player* p);
    void ForgetGrudge(Player* p, uint32 encounterId);   // (a wipe: the fight never happened, so they'd talk again)
    bool IsLeaving(ObjectGuid creature);     // walking away after a talk: not part of any fight
    void ClearLeaving(ObjectGuid creature);

    // ---------------------------------------------------------------- generic queries used by both sides
    int AbilityScore(Unit* u, Ability a);
    int AbilityMod(Unit* u, Ability a);
    int ArmorClass(Unit* u);
    int SaveBonus(Unit* u, Ability a);
    bool SaveAdvantage(Unit* u, Ability a, bool magic, bool poison = false);
    float MeleeRange(Unit const* a, Unit const* b);
    // how far past an area's edge a creature can stand and still be caught: its body (bounding radius), so the ring on
    // the ground is the truth - a creature whose feet overlap it is in
    float AreaEdge(Unit const* u);
    // in an area: its body touches the circle drawn on the ground (the flat distance from the centre within the radius
    // and its own size) and it isn't far above or below - one rule for every area, the core's and ours
    bool InArea(Unit const* u, Position const& centre, float radius);
    std::string Name(Unit* u);

    // ---------------------------------------------------------------- damage
    struct DamageCtx
    {
        Unit* attacker = nullptr;
        Unit* victim = nullptr;
        int amount = 0;
        DmgType type = DMG_BLUDGEONING;
        SpellInfo const* spell = nullptr;
        bool crit = false;
        bool melee = false;                  // shown as a white swing instead of a spell hit
    };
    int ApplyDamage(DamageCtx const& d);     // returns damage actually taken (after resistances / temp HP)
    void SpellKillGore(DamageCtx const& d);  // a creature a player's spell has just killed bursts apart (DndSpells.cpp)
    void ApplyHeal(Unit* healer, Unit* target, int amount, SpellInfo const* spell);
    bool IsDealing();                        // true while ApplyDamage runs (the WoW damage gate)

    // ---------------------------------------------------------------- messaging / log
    void Send(Player* p, std::string const& msg);           // addon message, prefix DND
    void Log(Player* p, std::string const& text);           // one player's dice log + file
    // a line in everyone's chat: "[Update] Burter has fallen fighting Old Icebeard in Dun Morogh." (deaths, finds,
    // victories, zones cleared, levels). About a self-test bot: kept by the jig instead
    void Announce(Player* subject, std::string const& text);
    std::string ZoneName(Player* p);                         // the zone the player stands in, as the map names it
    void AnnounceToAll(std::string const& line);             // a system line in every session's chat
    void FileLog(std::string const& text);
    void Error(Player* p, std::string const& text);         // red UI error
    void PushSheet(Player* p);
    void SendSaves(Player* p);                // SV^...: saving throws for the sheet and character screen
    void SendDetails(Player* p);              // DndDialogue.cpp: SX^ skills, SD^ initiative, passives, resistances
    void SendMagicGear(Player* p);            // DndDialogue.cpp: SG^ the magic worn (attuned or not), +N weapons, an elixir
    // DndRules.cpp: what the player can tell about the creature they target (IH^ / IL^ / IE): a passive Perception or
    // lore score against InspectDC decides how much (tier 0-3)
    void Inspect(Player* p);
    int InspectDC(CreatureStats const& st);
    int InspectTier(Player* p, Creature* c, std::string* how);
    int InitiativeBonus(Player* p);           // DndCombat.cpp: DEX, Alert, gear, Jack of All Trades
    void HandleClientMessage(Player* p, std::string const& msg);
    void HandleBuild(Player* p, std::string const& args);   // the character creation screen's choices
    int PickAbilityBonus(Sheet const& s, int i);   // DndLevels.cpp: what feats, ASIs and boons add to ability i
    void PushSkills(Player* p);

    // ---------------------------------------------------------------- combat
    struct Combatant
    {
        ObjectGuid guid;
        bool player = false;
        std::string name;
        int initiative = 0;
        int dexMod = 0;
        bool alive = true;
        bool gone = false;                   // logged out / left the map
        // turn economy
        bool actionUsed = false, bonusUsed = false, reactionUsed = false;
        float moveMax = 0.f, moved = 0.f;
        bool disengaged = false;
        Position lastPos;
        uint32 ignoreMoveUntil = 0;
        // conditions
        bool prone = false;
        bool slowed = false;                 // Ray of Frost: -3 m on its next turn
        bool noReaction = false;             // Shocking Grasp: no reactions until its next turn
        bool surprised = false;              // ambushed: loses its first turn
        bool held = false;                   // Hold Person: paralysed until it makes its save
        bool frightened = false;             // Menacing Attack: disadvantage on its attacks...
        ObjectGuid frightenedBy;             // ...until the start of this combatant's next turn
        uint8 poisoned = 0;                  // venom: disadvantage on attacks and checks; turn starts until it wears off (2 = through its next turn)
        uint8 extraAttacks = 0;              // Extra Attack: swings left in the Attack action already taken
        bool dashed = false;                 // took the Dash action this turn (Mobile: difficult terrain doesn't slow)
        bool gwmReady = false;               // Great Weapon Master: a melee crit or kill this turn - one Bonus Action attack
        std::vector<ObjectGuid> meleeAttacked;   // attacked in melee this turn (Mobile: they get no Opportunity Attack)
        bool raging = false;                 // Rage: +2 melee damage, resistant to weapons (to the end of the fight)
        bool reckless = false;               // Reckless Attack: advantage on STR melee, attacks on you too (to your next turn)
        bool hidden = false;                 // Hide: your next attack has advantage, attacks on you disadvantage
        bool dodging = false;                // Patient Defense: attacks on you have disadvantage (to your next turn)
        uint8 stunned = 0;                   // Stunning Strike: turns lost; attacks on it have advantage
        bool hasActed = false;               // its first turn has begun (Assassinate: advantage before that)
        bool attackedUnarmed = false;        // took the Attack action with a monk weapon (Martial Arts' bonus strike)
        bool sneakUsed = false;              // Sneak Attack: once a turn
        bool divineUsed = false;             // Divine Strike (a cleric from 8): once a turn
        uint8 bonusExtra = 0;                // Fast Hands (Thief): a second Bonus Action
        bool stepJump = false;               // Step of the Wind: jumps doubled this turn
        int dartsLeft = 0;                   // Magic Missile's darts / Scorching Ray's rays still to send this turn (each recast
                                             // is one, free, at any target)
        uint32 dartSpell = 0;                // which of the two they are
        ObjectGuid dartAt;                   // and where the last one went (End Turn, or another action, sends the rest there)
        bool sphereTurn = false;             // Flaming Sphere: its turn, after its caster's (a free recast rolls it)
        float sphereMoved = 0.f;             // and how far it has rolled in it (9 m; a ram stops it)
        bool guardiansHit = false;           // Spirit Guardians struck it this turn (starting among them or coming in): once a turn
        bool attackedLight = false;          // took the Attack action with a one-handed weapon (the off-hand may follow)
        ObjectGuid hexedBy;                  // Hex: the warlock whose attacks add 1d6 necrotic against it
        bool hexFree = false;                // (a warlock) the hexed creature died: Hex moves without a slot
        bool rebukeReady = false;            // Hellish Rebuke readied
        bool outlined = false;               // Faerie Fire: attacks against it have advantage
        bool luckArmed = false;              // Dark One's Own Luck: +1d10 on the next save
        ObjectGuid entropic;                 // Entropic Ward missed: the next attack on this foe has advantage
        uint32 baseHp = 0;                   // (a creature) its stat block's hit points, before scaling for the party
        bool extra = false;                  // (a creature) brought in for a bigger party: gone when the fight ends, no XP
        uint32 concentration = 0;            // the concentration spell this caster keeps up (Hold Person, Hex, Faerie Fire)
        bool downed = false, stable = false; // (a player) at 0 HP: down, rolling death saves until stable, up or dead
        bool mocked = false;                 // Vicious Mockery: disadvantage on its next attack
        bool entranced = false;              // Hypnotic Pattern: does nothing until hurt (or the caster lets go)
        bool restrained = false;             // Entangle: speed 0, attacks on it have advantage, its own disadvantage
        bool shillelagh = false;             // (a druid) Shillelagh on the staff or club for the fight
        ObjectGuid entrancedBy, restrainedBy;
        bool asleep = false;                 // Sleep: out until hurt (attacks on it have advantage)
        bool afraid = false;                 // Fear: disadvantage on its attacks; a WIS save each turn ends it
        ObjectGuid afraidBy, heroismBy;      // whose Fear / Heroism it is
        ObjectGuid witchTarget;              // (a caster) the one Witch Bolt's arc is fixed on
        bool turned = false;                 // Turn Undead: cowers, does nothing until hurt
        bool guided = false;                 // Guiding Bolt: the next attack on it has advantage
        ObjectGuid blessedBy, faithBy;       // whose Bless / Shield of Faith is on it
        bool wrathArmed = false, wrathFired = false;   // (a Tempest cleric) Destructive Wrath ready / spent on this cast
        uint8 saveOk = 0, saveFail = 0;      // death saves so far
        ObjectGuid heldBy, outlinedBy;       // whose Hold Person / Faerie Fire is on it (it ends with their concentration)
        ObjectGuid burningBy;                // on fire (Alchemist's Fire, an Arrow of Fire): 1d4 at its turn start, DC 10 DEX puts it out
        uint8 corroded = 0;                  // acid: -2 AC; turn starts until it wears off
        uint8 legendary = 0, legendaryMax = 0;   // (a lone creature against a party) legendary actions left / a round
        uint8 castBonus = 0;                 // (a creature) extra uses of each of its spells, for a bigger party
        bool lairHeld = false;               // held by a lair action's grip until the next round's top
        uint32 trickSpent = 0;               // (a creature) its tricks used this fight / not yet recharged (a bit each)
        float movedThisTurn = 0.f;           // (a creature) how far it ran this turn (Pounce)
        bool regenBlocked = false;           // (a creature) fire or acid since its last turn: no Regeneration
        // the third batch of spells
        ObjectGuid sliverBy;                 // Mind Sliver: -1d4 on its next save (gone at the caster's next turn)
        bool bladeWard = false;              // Blade Ward: bludgeoning, piercing and slashing halved until its next turn
        bool commanded = false;              // Command: its next turn is lost
        ObjectGuid laughingBy;               // Hideous Laughter: prone and helpless; a WIS save each turn
        ObjectGuid banedBy;                  // Bane: -1d4 on attacks and saves
        ObjectGuid sanctuaryBy;              // Sanctuary: a foe that would attack it makes a WIS save first
        bool blinded = false;                // blinded: its attacks at disadvantage, attacks on it at advantage
        ObjectGuid blindedBy;                // ...whose spell (Color Spray: to that caster's next turn)
        bool blindSave = false;              // ...Blindness: a CON save at the start of each of its turns ends it
        bool spiritWeapon = false;           // (a cleric) the Spiritual Weapon is out: it strikes again with no slot
        uint8 acidDice = 0;                  // Acid Arrow: this many d4 of acid at the start of its next turn
        ObjectGuid acidBy;
        uint8 images = 0;                    // Mirror Image: doubles left
        ObjectGuid enfeebledBy;              // Ray of Enfeeblement: its weapons deal half damage
        ObjectGuid hastedBy;                 // Haste: +2 AC, double speed, one more swing
        bool lethargic = false;              // Haste ended: its next turn is lost
        ObjectGuid slowBy;                   // Slow: -2 AC, half speed, no reactions, -2 DEX saves
        std::array<uint8, 8> castUsed{};     // (a creature) its spells' uses this fight, in stat-block order
        // 4th level
        ObjectGuid banishedBy;               // Banishment: elsewhere - no turns, nothing reaches it...
        uint8 banishLeft = 0;                // ...for this many of its turns at most
        ObjectGuid invisibleBy, stoneskinBy; // Greater Invisibility, Stoneskin (while their casters hold them)
        bool deathWard = false;              // Death Ward: the first blow that would drop it leaves 1 hit point
        ObjectGuid killerBy;                 // Phantasmal Killer: terrified; 4d10 Psychic each turn it fails its save
        bool fireShield = false;             // Fire Shield: cold halved, 2d8 Fire back at a melee attacker
        std::vector<uint32> carrying;        // (a creature) the potions and scrolls it has on it (tools/carried.py)
    };

    struct Area
    {
        uint32 spellId;
        Position pos;
        float radius;
        uint32 expiresMs;
        ObjectGuid owner;                    // whose spell it is (Moonbeam: whose save DC, and whose concentration)
        int untilRound = 0;                  // it ends as this round begins (Lasting: a minute is 10 rounds); 0: expiresMs only
    };

    struct Encounter
    {
        enum Phase : uint8 { PHASE_WAIT_PLAYER, PHASE_AI_START, PHASE_AI_MOVING, PHASE_AI_ACT, PHASE_AI_STRIKE, PHASE_AI_END, PHASE_NEXT,
            PHASE_DONE };

        uint32 id = 0;
        uint32 defId = 0;
        std::string name;
        uint32 mapId = 0, instanceId = 0;
        bool brawl = false;                  // a tavern brawl: nobody dies - 0 HP is out cold (DndTavern.cpp starts them)
        ObjectGuid brawlPlayer;              // who it started with (the stakes are theirs)
        int party = 1;                       // players in the fight: the creatures scale with it (ScaleForParty)
        int extras = 0;                      // creatures brought in for the party so far
        bool legendaryHelp = false;          // a lone creature fights the party with legendary actions
        uint32 legendaryKey = 0;             // the turn whose end a legendary action was last considered at
        std::vector<Combatant> order;
        int cur = -1;
        int round = 0;
        Phase phase = PHASE_NEXT;
        int32 timer = 0;
        uint32 turnStartedMs = 0;
        uint32 lastEconomyPush = 0;
        uint32 lastOrderPush = 0;
        uint32 lastPositionPush = 0;
        uint32 lastVisualSync = 0;           // SyncVisuals: the status auras and the ground areas, last brought up to date
        std::vector<Area> areas;
        ObjectGuid aiTarget;
        bool aiRanged = false;
        uint8 aiStrike = 0;                  // wind-up in progress: 1 melee, 2 ranged
        uint8 aiStrikeStage = 0;             // 0 = rolled, ready stance; 1 = swinging / missile away
        int weatherRound = 0;                // the last round the weather had its say (blizzard cold, lightning)
        int lairLast = -1;                   // the lair action taken last round (never the same twice running)
        uint32 lairPhases = 0;               // the boss's phases that have happened (bit n: the lair's action n)
        int aiCast = -1;                     // the creature's spell this turn (its stat block's index), or -1
        Position aiCastAt;                   // ...aimed at this spot (an area)
        std::vector<ObjectGuid> lairCalled;  // who a lair action has called in

        Combatant* Find(ObjectGuid g);
        Combatant* Current() { return (cur >= 0 && cur < int(order.size())) ? &order[cur] : nullptr; }
        Unit* GetUnit(Combatant const& c) const;
    };

    Encounter* EncounterOf(ObjectGuid g);
    // every running fight, one line per side member: health, faction, unit flags, where, distance / line of sight /
    // hostility to the nearest player (`.dnd fightdump`; the campaign writes it to the dice log when a fight stalls)
    std::string FightDump();
    Combatant* CombatantOf(ObjectGuid g);
    bool IsTurnOf(Unit* u);
    bool InCombat(Unit* u);
    void GrantGrace(Player* p, uint32 ms);   // no fight can start with this player for ms (just revived)
    bool InGrace(Unit* u);
    bool RespawnSpawn(Map* map, ObjectGuid::LowType spawnId);   // revive a spawn by creature.guid (dynamic respawns)

    void StartEncounter(Creature* source, Unit* trigger);
    void TryJoin(Player* p);
    // a player outside any fight who aims at someone in one (a shot, a spell, a blast's ground) joins that fight
    bool JoinFightOf(Player* p, Unit* target);
    // a talker's group between fights: one that would be friendly stands neutral with a talk cursor, so anyone can still
    // attack it (a right-click talks; a spell or a swing starts the fight - and cuts short anyone's conversation with it)
    void TalkerAtRest(Creature* c);
    // downed (DndCombat.cpp): 0 HP in a fight knocks a player down instead of killing them. Death saves on their turns
    // (10+, three to be stable; three failures and they die; a natural 20 gets them up, a 1 counts twice); damage while
    // down is a failure (two from close by). Help (an Action, next to them) makes them stable in a fight; healing or a
    // thrown potion gets them up. A won fight leaves them down until someone helps them up (1 HP) or heals them; a fight
    // with nobody left standing kills them.
    // fleeing (DndCombat.cpp): on your turn, with no living enemy within FLEE_RANGE of you, you can leave the fight. The
    // last one standing to flee ends it as an escape; a party fights on without you (walking near won't pull you back
    // in; casting at it will)
    bool CanFlee(Player* p, std::string& why);
    void Flee(Player* p);
    bool IsDowned(Unit* u);
    void KnockDown(Player* p);
    void GetUp(Player* p, int hp, std::string const& how);
    void DownedHit(Player* p, bool close);
    void RollDeathSave(Player* p);           // the downed player's turn (and the self-test's way in)
    bool SomeoneElseOnline(Player* p);       // another living player in the world (a friend who can raise the fallen)
    void UpdateFallen(Player* p, uint32 diff); // the fallen may release after all once everyone else has gone
    void UpdateDowned(Player* p);            // keeps the downed lying there
    void ForgetDowned(ObjectGuid g);
    void KillOutright(Unit* u);              // DndRules.cpp: a death the damage gate lets through
    // Brother Marrow (every graveyard's spirit healer, dnd_loader.cpp): raises the dead beside him - for a little silver
    // paid by a living friend, or for nothing when a ghost comes to him. Returns false if it couldn't (and says why)
    bool MarrowRaise(Creature* marrow, Player* dead, Player* payer);
    uint32 RaiseCost(Player* dead);          // 2 silver a level
    // more players, a bigger fight (every encounter is written for one): each player beyond the first brings one more
    // creature (a copy of a group's rank and file, or a lone creature's underlings), three at most; a lone creature
    // without underlings takes that many legendary actions a round instead. Hit points rise too:
    float PartyHpScale(int players, bool legendary);   // a group 1, 1.5, 2, 2.5; a loner 1, 1.75, 2.5, 3.25
    int TunedPartySize();                    // the party every fight is tuned for (.dnd party, else Dnd.PartySize)
    void SetTunedPartySize(int players);     // (the self-test's: 0 = back to the setting)
    // the host's choice (.dnd party N, tools/hostctl.py): saved in characters.dnd_server_setting, over the config's
    // the quests (tools/quests.py -> world.dnd_story_stage / dnd_story_place; DndStory.cpp): a stage fires once, the first
    // time its condition holds - its effects, its items to whoever did it, its XP to every character (a ledger: once each)
    void CheckStages(Player* by);
    void CreditStages(Player* p);
    void ForgetStagesPaid(ObjectGuid guid);   // (logging out)
    uint32 QuestXp(uint32 zone);              // the XP a zone's quest stages pay (with its encounters': one level)
    void UpdatePlaces(Player* p, uint32 diff);    // "reached:<place>": walking into one of the story's places
    bool HasItemNeed(Player* p, std::string const& spec);   // "118" / "118x3": carries it (bank not counted)
    void SetPartySetting(int players);       // 0: cleared, back to the config's
    // the host's difficulty (characters.dnd_server_setting 'hp_pct', 'talk_dc_pct'; .dnd difficulty): creatures' hit
    // points and an encounter's talk-check DCs, in percent of what's written (100 as written). A self-test: 100
    int DifficultyHpPct();
    int DifficultyDcPct();
    int TalkDc(int dc);                      // a talk check's DC as the host's difficulty has it
    void SetDifficulty(int hpPct, int dcPct);
    void SetTestDifficulty(int hpPct, int dcPct);   // (the self-test's own: 0 = as written)
    int PartySetting();                      // (0: none)
    void LoadPartySetting();
    // what each encounter becomes for each party size (tools/balance.py -> world.dnd_party_tuning): its hit points (in
    // percent of the stat blocks'), a lone creature's legendary actions, extra uses of each casting creature's spells.
    // None for an encounter: the formula (PartyHpScale, PartyHelp)
    struct PartyTuning { uint16 hpPct = 100; uint8 legendary = 0; uint8 spellBonus = 0; };
    PartyTuning const* GetPartyTuning(uint32 encounterId, int players);
    void LoadPartyTuning();
    int PartyHelp(int players);              // a loner's legendary actions: 0, 1, 2, 3
    constexpr uint32 TALKER_FACTION = 7;     // neutral to everyone
    bool JoinFightAt(Player* p, Position const& pos, float radius);
    void EndTurn(Unit* u);
    void UpdateCombat(uint32 diff);
    void OnUnitDied(Unit* u);
    void OnPlayerLeft(Player* p);
    void OnPlayerMoved(Player* p, Position const& pos);
    // the creatures whose reach a player leaves going from one spot to another swing at them (one reaction each);
    // false if that put them down or killed them. Walking calls it; so does a Jump (Mason, 2026-12-03: jumping out
    // of reach should provoke)
    bool OpportunityAttacks(Player* p, Position const& from, Position const& to);
    // Help on a downed ally in a fight: stable (no more death saves) but still down - a potion or healing gets them up
    // (Mason, 2026-12-03). Out of a fight Help still gets them up with 1 HP
    void Stabilize(Player* p, std::string const& by);
    void OnCreatureMoveDone(Creature* c);
    void PushEconomy(Player* p);
    // Magic Missile in a fight, a dart at a time (Mason, 2026-12-03: "targetable at three unique targets or any
    // combination", as BG3): the cast pays and sends the first; each recast that turn sends one more, free, at any
    // target; End Turn sends what's left at the last one's target. Outside a fight, or from a wand or scroll, all at once
    void FlushDarts(Player* p);
    void PushOrder(Encounter& e);
    void PushPositions(Encounter& e);

    // action economy helpers
    bool CanPay(Unit* u, Cost cost, std::string& why);
    Cost CostFor(Player* p, uint32 id, Cost base);   // DndSpells.cpp: what an action costs this character
    void Pay(Unit* u, Cost cost);
    void SetRooted(Player* p, bool rooted);

    // ---------------------------------------------------------------- actions / spells (DndSpells.cpp)
    struct ActionInfo
    {
        uint32 spellId;
        Cost cost;
        int8 slotLevel;      // -1 none, 0 cantrip, 1+ spell slot
        bool combatOnly;
        bool outOfCombatOnly;
    };
    ActionInfo const* GetAction(uint32 spellId);
    std::vector<uint32> const& WizardKit();
    std::vector<uint32> const& FighterKit();
    std::vector<uint32> const& ClassActions();       // every class action (fighter, barbarian, rogue, monk, sorcerer)
    bool KitHas(Player* p, uint32 id);
    std::vector<uint32> const& CommonActions();
    void ResolveHit(Unit* caster, Unit* target, SpellInfo const* spell);
    void ResolveDest(Unit* caster, Position const& dest, SpellInfo const* spell);
    void ResolveCast(Unit* caster, SpellInfo const* spell);
    void WeaponAttack(Unit* attacker, Unit* target, SpellInfo const* spell, bool opportunity);
    void CreatureAttack(Creature* c, Unit* target, bool ranged, bool opportunity);
    void CreatureLegendaryAttack(Creature* c, Unit* target, bool ranged);
    // concentration (DndSpells.cpp): one such spell at a time; damage calls for a CON save (DC 10 or half the damage,
    // War Caster: advantage) or it ends; so do falling and leaving the fight
    // magic item effects (DndRules.cpp; world dnd_item_effect, from MAGIC in tools/make_treats_sql.py), summed over what
    // a player has equipped
    void LoadItemEffects();
    // Inspiration (a scene read right, DndDialogue.cpp): held until a d20 of yours fails - an attack, a save, a check -
    // and that roll is rolled again (DndRules.cpp)
    void GrantHeroic(Player* p, std::string const& why);
    bool SpendHeroic(Player* p, std::string const& what);
    std::string TellFor(Player* p, uint32 encounterId);   // a scene's tell as this player reads it ("": none)
    // creature tricks (DndSpells.cpp; tools/tricks.py)
    bool IsTrickKind(std::string const& kind);
    CreatureTrick const* TrickOf(Unit* u, char const* kind);
    std::string TrickNames(Creature* c);
    void TrickTurnStart(Encounter& e, Combatant& c, Unit* u);
    void TrickBonus(Encounter& e, Creature* cr);
    bool CreatureTrickAct(Encounter& e, Creature* cr, Unit* target);
    bool TrickFortitude(Creature* c, int amount, DmgType type, bool crit);
    // throwing what you carry (DndSpells.cpp): the throw bar's list (TL^...), a throw ("main" or an item entry), a glint
    // picked up
    void LoadThrowables();
    void PushThrowables(Player* p);
    void ThrowFromBag(Player* p, std::string const& what);
    void PickUpThrown(Player* p, GameObject* go);
    int ItemSaveBonus(Player* p, Ability a);
    int ItemSkillBonus(Player* p, std::string const& skill);
    bool ItemSkillAdvantage(Player* p, std::string const& skill);
    bool ItemResists(Player* p, DmgType t);
    int ItemScore(Player* p, Ability a);             // the highest score an item sets the ability to (0: none)
    std::string ItemScoreSource(Player* p, Ability a);   // the item that sets it ("": none)
    float ItemSpeed(Player* p);
    int ItemInitiative(Player* p);
    int ItemTempHp(Player* p);                       // temporary HP when a fight starts
    bool ItemImmune(Player* p, std::string const& condition);
    int ItemDamageReduction(Player* p);
    int ItemHealOnKill(Player* p);
    struct ItemRider
    {
        std::string item;                            // the item's name, for the log
        Dice dice;
        DmgType type = DMG_FIRE;
        int creatureType = 0;                        // bane: only against this creature type
        std::string condition;                       // on_hit_cond: prone / frightened / poisoned / slowed
        int dc = 0;
        Ability ability = CON;
    };
    // kind: on_hit, bane, on_hit_cond (from the weapon in weaponSlot and from non-weapon gear), thorns (anything worn)
    std::vector<ItemRider> ItemRiders(Player* p, uint8 weaponSlot, std::string const& kind);
    // the bard and the druid (DndClasses.cpp)
    int InspirationMax(Player* p);           // CHA modifier (at least 1) a long rest
    int InspirationDie(Player* p);           // d6, d8 from level 5
    void Inspire(Player* bard, Player* ally);
    int HeldInspiration(Player* p);          // the die an ally holds (0: none)
    int SpendInspiration(Player* p, std::string const& on);   // rolls and gives up the held die
    struct BeastForm
    {
        uint32 spell;
        char const* name;
        uint32 display;
        int ac, hp;
        float speed;
        char const* attack;
        int bonus;
        char const* dice;
        DmgType type;
        int proneDc;                         // a hit knocks a creature prone unless it makes a STR save (0: never)
        char const* attack2;                 // a second attack in the Attack action (nullptr: one)
        char const* dice2;
        DmgType type2;
    };
    int ChannelMax(Player* p);               // Channel Divinity a short rest: 1 from level 2, 2 from 6
    int WrathMax(Player* p);                 // Wrath of the Storm a long rest (Tempest): WIS modifier, at least 1
    int HealBonus(Player* p, int spellLevel);   // Disciple of Life: + 2 + the spell's level
    BeastForm const* GetBeastForm(uint32 spell);
    BeastForm const* WildShapeOf(Player* p); // the form they are in (nullptr: themselves)
    int WildShapeMax(Player* p);
    int OwnTempHp(Player* p);                   // their own temporary HP (in Wild Shape, not the beast's pool)
    void StartWildShape(Player* p, uint32 spell);
    void EndWildShape(Player* p, std::string const& why);
    void MoonbeamBurn(Player* owner, Unit* u);
    void BurnTurnStart(Unit* u);             // DndSpells.cpp: a creature on fire starts its turn   // DndSpells.cpp: a creature starting its turn in the light
    // a creature starting its turn in a lasting spell's area (Moonbeam, Cloud of Daggers, Stinking Cloud, Hunger of Hadar,
    // Sleet Storm); true if it loses the turn
    bool AreaTurnStart(Player* owner, Unit* u, uint32 spellId);
    // a lasting area that ends after so many rounds (a minute: 10) - or sooner, with its caster's concentration
    Area Lasting(Encounter const& e, uint32 spell, Position const& pos, float radius, ObjectGuid owner, int rounds = 10);
    void GuardiansStrike(Player* owner, Unit* u, bool entering);   // Spirit Guardians: the save, 3d8 Radiant, half speed
    bool IsConcentrationSpell(uint32 id);
    void ApplyPreBuffs(Combatant& c);           // buffs cast before a fight, handed to its Combatant (DndSpells.cpp)
    void ForgetPreBuffs(ObjectGuid g);
    void CarryBuffs(Encounter& e);              // a fight over: buffs go on, a fight fewer (DndSpells.cpp)
    void ForgetBuffs(Player* p);                // a long rest ends them
    int FallDice(float drop);                   // 1d6 a 9 m fallen, 20 at most (DndSpells.cpp)
    void FallDamage(Unit* u, float drop, Unit* by);
    void PlayerFallMove(Player* p, MovementInfo const& info, uint32 opcode);
    void ForgetTalkMemory();                    // failed talk checks and patience kept between talks (DndDialogue.cpp)
    bool ConcentrationLive(Encounter const& e, Combatant const& caster);   // still holding someone (Hex: always)
    void EndConcentration(Unit* caster, std::string const& why);
    void ConcentrationCheck(Unit* u, int damage, Unit* attacker);       // a player's or a casting creature's
    // the casting creatures (DndSpells.cpp; stat blocks' spells, tools/casters.py): the AI picks a spell that suits
    // (a crowd for a blast, a hurt ally for a heal, someone not yet held for a hold), the creature's spells resolve
    // with its own DC and attack bonus, and leveled spells have a few uses a fight
    int CreatureSpellDC(Creature* c);
    int CreatureSpellAttack(Creature* c);
    bool CreaturePlanCast(Encounter& e, Creature* cr, bool beforeMove = false);   // a spell to cast from here: e.aiCast, aiTarget
    void CreatureCastVisual(Encounter& e, Creature* cr); // the cast itself (the spell's look)
    void CreatureCastResolve(Encounter& e, Creature* cr);// ...and what it does
    int ConditionDC(ObjectGuid by);          // the save DC of whoever laid a condition (a player's or a creature's)
    void SpellTurnReset(Encounter& e, Combatant& c);     // a turn begins: short spells run out, Haste / Slow on its speed
    bool SpellTurnStart(Encounter& e, Combatant& c, Unit* u);   // ...acid, saves, lost turns (true: the turn is lost)
    bool SanctuaryHolds(Creature* cr, Unit* ward);       // a creature would attack someone warded: true if it can't
    // what a creature carries (tools/carried.py): rolled as it joins a fight; a potion when it's hurt, a scroll's spell when
    // it suits; what it didn't use falls to the players who won (their first clear)
    void RollCarried(Combatant& c, Creature* cr);
    void CreatureDrops(Encounter& e, std::vector<Player*> const& takers);
    bool CanCreatureCast(uint32 spellId);    // a spell the creature engine knows (tools/casters.py may list it)
    void PrepareCreatureAttack(Creature* c, Unit* target, bool ranged);   // roll now (the roll feed shows it)...
    void ApplyPendingAttack(Unit* attacker);                              // ...land it later
    uint32 CreatureMissile(Creature* c);                                 // the missile spell a creature's ranged attack flies as
    bool ThrowableWeapon(Player* p);                                     // the main-hand weapon can be thrown (Throw)
    bool IsCreatureMissile(uint32 spellId);
    bool HasPendingAttack(Unit* attacker);
    void LongRest(Player* p);
    void ShortRest(Player* p);
    void SetupNewCharacter(Player* p);
    void EnsureKit(Player* p);

    // levelling (DndLevels.cpp): what each level brings, the subclass / ASI choices and the level-up popup
    void OnLevelUp(Player* p, uint8 oldLevel);
    void PushPendingChoices(Player* p);
    void HandlePick(Player* p, std::string const& what);
    void PushClassInfo(Player* p);          // the Classes window's data (CF / CN / CE)
    void ClearLevelChoices(Player* p);
    bool HasFeat(Player* p, char const* feat);                  // "Resilient" matches any of its variants
    // subraces (DndLevels.cpp): chosen at level 1, before the starting feat ("pick^subrace^Hill Dwarf" -> "subrace:Hill Dwarf");
    // the race's own traits plus the subrace's
    std::vector<char const*> SubracesOf(uint8 race);            // empty: the race has none (it isn't asked)
    bool IsSubrace(Player* p, char const* name);
    bool RacialSaveAdvantage(Player* p, Ability a, std::string const& what, bool poison);   // by what the save is against
    bool RacialResists(Player* p, DmgType type);
    bool RacialSkill(Player* p, char const* skill);             // a skill proficiency the race or subrace gives
    bool RacialWeapon(Player* p, uint32 itemSubclass);          // a weapon the race is trained with
    std::string FeatOption(Player* p, char const* feat);        // the variant taken: "CON", "Fire" ("" none / not taken)
    bool WearsHeavyArmour(Player* p);
    bool IsSpellAction(uint32 spellId);      // a cantrip or a slot spell (not a weapon attack or a class action)
    bool IsSubclass(Player* p, char const* name);
    int EvocationBonus(Player* p);           // Evocation: + INT to an evocation spell's damage (0 otherwise)
    void RaiseArcaneWard(Player* p, int slotLevel);
    int AbsorbWithWard(Player* p, int damage);   // returns the damage left over

    // ---------------------------------------------------------------- classes (DndClasses.cpp)
    struct ClassDef
    {
        uint8 id;
        char const* name;
        uint8 wowClass;
        int hitDie;
        Ability save1, save2;
        Ability cast;                        // spellcasting ability (ABILITY_COUNT: not a caster)
        int subclassLevel;
        std::vector<char const*> subclasses;
        std::array<int, ABILITY_COUNT> abil; // the recommended build until the player makes their own
        std::vector<char const*> skills;     // the class's skill list (the builder picks two)
    };
    ClassDef const* ClassInfo(uint8 cls);
    ClassDef const* ClassInfo(Player* p);
    uint8 DndClassForWow(uint8 wowClass);
    bool IsClass(Player* p, uint8 cls);      // has levels in it (the first class always does)
    // multiclassing (DndClasses.cpp)
    int ClassLevel(Player* p, uint8 cls);    // the levels in a class (0: none)
    std::vector<std::pair<uint8, int>> ClassLevels(Player* p);   // the classes with levels, the first class first
    bool Multiclassed(Player* p);
    int CasterLevel(Player* p);              // 5e's multiclass spellcaster level: the full casters' levels added up
    int ClassSlotsMax(Player* p, uint8 cls, int spellLevel);     // the slots that class alone would have (what it knows)
    int ClassPending(Player* p);             // levels gained whose class isn't chosen yet
    std::vector<uint8> const& PlayableClasses();
    uint8 ClassByName(std::string const& name);                // CLASS_NONE: no such class
    std::string SubclassOf(Player* p, uint8 cls);              // "" until chosen
    uint8 SubclassClass(std::string const& subclass);          // the class a subclass belongs to
    uint8 CastingClass(Player* p);           // whose spellcasting ability the spell being cast uses (NoteCastingClass)
    void NoteCastingClass(Player* p, uint32 spellId);
    bool ClassGivesSpell(Player* p, uint8 cls, uint32 spellId);   // that class's own list has it (DndSpells.cpp)
    int ExtraAttacks(Player* p);             // Extra Attack: 1 from level 5 of a martial class (they don't stack)
    uint32 RespecCost(Player* p);            // copper
    bool Respec(Player* p, std::string& why);  // back to level 1's choices, every level's class and pick to choose again
    bool IsCaster(Player* p);
    int UnarmoredBase(Player* p);            // Unarmored Defense / Draconic Resilience (0: none)
    float ClassSpeedBonus(Player* p);
    int ClassHpBonus(Player* p);
    DmgType DraconicElement(Player* p);
    int RageMax(Player* p);
    int KiMax(Player* p);
    int SorceryMax(Player* p);
    int SneakDice(Player* p);
    bool HasEvasion(Unit* u);                // a rogue or monk from 7: a DEX save for half takes none, a failed one half
    // Razorman Christmas (DndRazorman.cpp): every hero is a quillboar of one of three tribes (the subrace), and looks it
    void KeepQuillboarLook(Player* p);       // on login, a tribe chosen, and now and then (cheap when nothing changed)
    // cinematics (DndCinema.cpp): a scene staged for one player - its own cast, a camera the view follows, subtitles
    bool InCinema(Player* p);
    bool StartCinema(Player* p, uint32 id, float speed = 1.f);
    void StopCinema(Player* p, bool finished);
    std::string CinemaCheck(Player* p, uint32 id);          // why a scene can't play now ("": it can)
    void QueueFirstLoginCinema(Player* p);    // a new character: the 'first_login' scene, once the addon's hello comes
    bool CinemaHello(Player* p);              // the addon is up: a queued scene starts soon (true: hold character creation)
    void UpdateCinema(Player* p, uint32 diff);
    void CinemaMessage(Player* p, std::string const& msg);  // the addon's "cine^skip" / "cine^play"
    void ForgetCinema(Player* p);             // logging out, changing maps
    void ReloadCinemas();
    uint32 CinemaLength(uint32 id);
    std::vector<uint32> CinemaIds();
    ObjectGuid CinemaCamera(Player* p);
    std::vector<ObjectGuid> CinemaCast(Player* p);
    bool CinemaPending(Player* p);
    bool CinemaHolds(Player* p);              // a scene queued or playing: a new hero's choices and creation wait for it
    void HoldForPrologue(Player* p, std::string const& line);   // a line for the log once the scene is over
    void AfterPrologue(Player* p);            // the scene over: the held welcome, the choices, character creation
    // a scene's marks and shots, for the staging test: the cast's own marks first (kind "mark"), then every cam / place /
    // walk / run beat in order (a shot: x, y, z what it looks at, o the way, num how far back, glide its ms to get there)
    struct CineMark { std::string kind; uint8 actor; float x, y, z, o, num; int32 glide; };
    std::vector<CineMark> CinemaMarks(uint32 id);
    bool ConfiguredTownZone(uint32 zone, bool& configured);   // Dnd.TownZones, when the realm lists its own
    int MartialDie(Player* p);
    int KiDC(Player* p);
    bool HasExpertise(Player* p, std::string const& skill);
    // advantage on Strength checks (Shove, Athletics): a raging barbarian; Aspect of the Bear (Bear Totem 6) always
    bool StrengthCheckAdvantage(Player* p);
    // a long log line in packet-sized pieces, cut between words, each piece closing the colour it opened and the next
    // reopening it; the addon gets the first as <kind>^ and the rest as <kind>+^ (indented under it)
    std::vector<std::string> LogChunks(std::string const& text);
    void SendLog(Player* p, std::string const& kind, std::string const& text);
    void LogFind(Player* p, std::string const& text);   // what a treat taught you: the log's Finds tab keeps it
    bool TryHide(Player* p, std::string& why);
    // sneaking out of combat (Hide outside a fight): one Stealth roll; each hostile creature that comes within its aggro
    // range rolls Perception against it once. Strike from hiding with advantage; whoever never noticed starts Surprised.
    void StartSneaking(Player* p);
    bool IsSneaking(Player* p);
    bool SneakStruck(Player* p);                 // already attacked from hiding (the fight is about to start)
    void MarkSneakStruck(Player* p);
    void ClearSneakStruck(Player* p);            // the strike started no fight (a silent kill): still unseen
    void StopSneaking(Player* p, std::string const& why = "");
    bool SpotsSneaker(Creature* c, Player* p, int adv = 0);   // rolls once per creature; true = noticed (or not sneaking)
    // a creature looking around: only what's in its sight cone (120 degrees ahead, in line of sight) can be seen; a
    // sneaker who walks up within 3 m in front of it is seen outright; anyone else in the cone gets SpotsSneaker's roll
    bool InSightCone(Creature* c, Unit* u);
    bool NoticesSneaker(Creature* c, Player* p);
    // a kill that started no fight: every creature nearby that had the sneaker or the victim in its cone looks again
    void SneakKillWitnessed(Player* p, Unit* victim);
    // after an attack from hiding has resolved (ResolveHit): a survivor starts the fight (the sneaker revealed);
    // a kill only does if a creature that saw it spots them
    void ResolveAmbush(Player* p, Unit* victim);
    // a kill made unseen (no fight): the last of an encounter's group down wins it, as a fight would (XP, cleared);
    // a creature outside any encounter pays its own XP
    void OnUnseenKill(Player* p, Creature* victim);
    bool SneakRevealed(Player* p);
    void Unhide(Unit* u);
    bool MetaArmed(Player* p, char const* which);
    void SetMeta(Player* p, char const* which, bool on);
    void TakeMeta(Player* p, uint32 spellId);
    bool CastHas(Player* p, uint32 spellId, char const* which);
    void ForgetClasses(ObjectGuid g);
    void UseCastMeta(Player* p, char const* which);
    void WildSurge(Player* p);
    bool HasMetamagic(Player* p, char const* name);      // DndLevels.cpp: the sorcerer's picks
    // the warlock: Pact Magic (a few slots, all of one level, back on a short rest), invocations and the pact boon
    int PactLevel(Player* p);
    int PactSlots(Player* p);
    bool HasInvocation(Player* p, char const* name);
    bool HasPact(Player* p, char const* name);
    int CastLevel(Player* p, uint32 spellId, int spellLevel);    // the level a spell goes off at: the slot it was cast with
    void NoteCastLevel(Player* p, uint32 spellId, int level);
    // upcasting: "the next cast of this spell takes a slot of this level" (picked on the action bar, DnDUpcast.lua)
    void ArmUpcast(Player* p, uint32 spellId, int level);
    void SpendUpcast(Player* p, uint32 spellId);
    // mounts (DndSpells.cpp): everyone rides their people's beast between fights, nobody in one
    uint32 MountSpellOf(Player* p);
    void GiveOrMail(Player* p, uint32 item, uint32 count);
    uint32 MailEveryone(uint32 item, uint32 count, uint32 senderEntry);   // a delivery to every character (DndStory.cpp)   // into the bags, what doesn't fit by post (DndStory.cpp)
    void DismountPlayer(Player* p);
    bool CanMount(Player* p, std::string& why);
    int SlotToSpend(Player* p, uint32 spellId, int spellLevel);   // 0: free (invocations, a moving Hex)
    void AfterDamage(DamageCtx const& d, int amount, int absorbed);   // DndSpells.cpp: Agathys, Rebuke, patrons

    // ---------------------------------------------------------------- weather (DndWeather.cpp)
    enum WeatherKind : uint8 { WEATHER_CLEAR, WEATHER_FOG, WEATHER_FLURRIES, WEATHER_SNOWFALL, WEATHER_BLIZZARD, WEATHER_DRIZZLE,
        WEATHER_DOWNPOUR, WEATHER_THUNDERSTORM, WEATHER_GALE, WEATHER_COUNT };
    WeatherKind WeatherAt(Unit* u);                      // what's falling on u (clear indoors)
    char const* WeatherName(WeatherKind k);
    void SetWeather(uint32 mapId, uint32 zone, WeatherKind kind, bool forced);
    bool BoltRain(Unit* u);                              // Call Lightning tears the clouds open: a drizzle where u stands
    void UpdateWeather(uint32 diff);
    void UpdateWeatherAura(Player* p, uint32 diff);
    void ForgetWeather(ObjectGuid guid);
    void SendZoneWeatherTo(Player* p);
    int WeatherSlow(Unit* u);                            // tenths of a metre off the turn's movement
    int WeatherRangedPenalty(Unit* attacker);
    bool WeatherRangedDisadvantage(Unit* attacker, Unit* target, std::string& why);
    int WeatherDamage(Unit* victim, int amount, DmgType type, bool alreadyVulnerable, bool alreadyResisted, std::string& note);
    float WeatherJump(Unit* u);
    int WeatherPerception(Unit* u);

    // ---------------------------------------------------------------- the self-test jig (DndTest.cpp, ".dnd selftest")
    // Headless bot characters cast every action through the real spell path against test creatures, with the dice
    // rigged so every outcome can be checked exactly. Hooks below are inert unless a run is in progress.
    namespace Test
    {
        bool Running();
        int ForcedRoll(int sides);                          // a rigged die (0: roll for real)
        bool Capture(Player* p, std::string const& msg);    // a bot's addon message: kept by the jig, not sent
        bool IsBot(ObjectGuid g);                           // one of the jig's bots
        void Announced(std::string const& text);            // an announcement about a bot (the jig keeps it)
        void Start(ChatHandler* handler, std::string const& filter);
        void Update(uint32 diff);
    }
    void SetTestStats(CreatureStats const& s);           // DndRules.cpp: test stat blocks, ahead of dnd_creature
    void ClearTestStats();
    bool AddCreatureToFight(Creature* c, Unit* inFightWith);
    void AbandonFight(Player* p);
    void GoFirst(Player* p);
    // what you can see (tools/make_patch.py STATUS_AURAS / GROUND_VISUALS): each combatant's conditions and lasting effects as
    // auras (the stock spell's look, a buff or debuff with our name and tooltip), each lasting area as a patch on the ground
    enum Visual : uint32
    {
        STATUS_ASLEEP = 201501, STATUS_HELD, STATUS_RESTRAINED, STATUS_ENTRANCED, STATUS_FRIGHTENED, STATUS_TURNED, STATUS_POISONED,
        STATUS_BURNING, STATUS_OUTLINED, STATUS_BLESSED, STATUS_SHIELD_OF_FAITH, STATUS_BARKSKIN, STATUS_BLUR,
        STATUS_SPIRIT_GUARDIANS, STATUS_CONCENTRATING, STATUS_HEROISM, STATUS_STUNNED, STATUS_BLINDED, STATUS_BANED,
        STATUS_HASTED, STATUS_SLOWED, STATUS_SANCTUARY, STATUS_MIRROR_IMAGE, STATUS_ENFEEBLED, STATUS_LAUGHING, STATUS_BLADE_WARD,
        STATUS_BANISHED, STATUS_INVISIBLE, STATUS_STONESKIN, STATUS_DEATH_WARD, STATUS_FIRE_SHIELD,
        STATUS_LAST = STATUS_FIRE_SHIELD,
        STATUS_WILD_SHAPE = 201532,          // a druid in Wild Shape: the stack count is the beast's hit points left
        STATUS_MARKER = 201550,              // the hover preview's arrow over whoever an area spell would catch
        GROUND_CLOUD_OF_DAGGERS = 201601, GROUND_MOONBEAM, GROUND_STINKING_CLOUD, GROUND_HUNGER_OF_HADAR, GROUND_SLEET_STORM,
        GROUND_BONFIRE, GROUND_FLAMING_SPHERE, GROUND_BLACK_TENTACLES,
        ELIXIR_AURA_BASE = 201660,           // + the elixir's place among the elixirs' stock spells, in order
        ELIXIR_AURA_LAST = 201679,
    };
    void SyncVisuals(Encounter& e);
    bool CantReact(Combatant const& c);      // incapacitated: no reactions (Opportunity Attacks, Uncanny Dodge...)
    Creature* SphereOf(Encounter& e, ObjectGuid owner);    // a Flaming Sphere's ball of fire, if it's out
    Area* SphereArea(Encounter& e, ObjectGuid owner);
    float const SPHERE_ROLL = 9.f;           // Flaming Sphere: 30 ft a turn
    uint32 const NPC_FLAMING_SPHERE = 9103001;
    uint32 const NPC_BOLT_END = 9103002;     // an invisible mark at the far end of a Lightning Bolt, for its beam (3 s)
    uint32 const NPC_GORE_MEAT1 = 9103003;   // the pieces a creature killed by a spell bursts into (tools/summons.py): flesh,
    uint32 const NPC_GORE_MEAT2 = 9103004;
    uint32 const NPC_GORE_BONES = 9103005;   //   and bones
    uint32 const NPC_HADAR_TENTACLE = 9103006;   // Hunger of Hadar: tentacles writhing up out of the dark, while it lasts
    uint32 const DISPLAY_BONE_PILE = 25537;  // what's left of its body: a heap of bones (still lootable; whole again on respawn)
    uint32 const SPELL_FLAME_SPHERE_LOOK = 55928;   // (stock: Ahn'kahet's flame sphere, a molten ball on an invisible stalker)
    std::vector<ObjectGuid> BossUnitsOf(ObjectGuid player);   // the creatures engaged as this player's "boss" units
    // the story (DndStory.cpp, tools/story.py): one shared world - flags, standing, the lean - read and changed by
    // conversations and encounters' endings, shown in the Journal
    void LoadStory();
    int StoryValue(std::string const& key);              // "story:flag", "rep:ironforge", "lean"
    bool StoryCond(std::string const& cond);             // one condition ("story:x", "!story:x", "rep:ironforge>=2"...)
    bool StoryConds(std::string const& list);            // comma-separated: all of them
    bool IsStoryCond(std::string const& cond);           // the story's (not a clue's or a find's)
    void StoryApply(std::string const& effects, Player* by);
    void StoryOutcome(uint32 encounterId, std::string const& how, Player* by);   // the first ending: "peace", "sour", "fight"
    void StoryNodeReached(uint32 node, std::string const& effects, Player* by);
    uint32 StoryStartNode(uint32 encounterId, uint32 node);
    bool StoryAbsent(uint32 encounterId);
    std::string StoryRumor(uint32 zone);
    void StoryCreatureAdded(Creature* c);
    void CreditAbsent(Player* p);
    void PushJournal(Player* p);
    // the Chronicle: one shared record of what happened, who did it and when - encounters settled, the Journal's new
    // entries, standing and finds (characters: dnd_story_log; the Journal's Chronicle tab)
    void StoryLog(std::string const& who, std::string const& kind, std::string const& text);
    void PushChronicle(Player* p);
    // clues learned in a conversation, shared: what one of you learned from them, the others know when they talk to them
    // (scope: the encounter id, or "t<spawn>" for a villager)
    void StoryLearnClue(std::string const& scope, std::string const& clue);
    std::vector<std::string> StoryClues(std::string const& scope);
    void StoryTestSet(std::string const& key, int value);   // the self-test's: a flag straight into the state
    void StoryTestCheckMilestones();                         // the self-test's: run the milestone check now
    void StoryTestStage(std::string const& id, std::string const& cond, std::string const& effects, uint32 xp, uint32 item);
    void StoryTestPlace(std::string const& id, uint32 map, float x, float y, float z, float radius, std::string const& cond);
    void StoryTestClearQuests();                             // (the self-test's stages and places, ids "test...", gone)
    uint32 DndZoneOf(Player* p);                         // DndProgress.cpp: the zone (dnd_zone id) the player is in
    void AoePreview(Player* p, std::string const& spellName);   // hovering an area spell: who it would catch ("" clears)
    void ForgetAoePreview(ObjectGuid g);                     // DndCombat.cpp: before the first turn, this player goes first (the jig)                // DndCombat.cpp: the fight just ends - no wipe, no grace (the spell jig)
    // the spell jig (DndJig.cpp, `.dnd jig`): every spell, class action and consumable, tested by hand on the Shimmering Flats
    bool InJig(Player* p);
    bool IsJigDummy(ObjectGuid g);
    CreatureStats const& JigDummyStats(ObjectGuid g);
    void JigRefill(Player* p);                   // the start of the player's turn in the jig: everything back
    void OpenJig(Player* p, bool teleport = true);
    void LeaveJig(Player* p, bool teleport = true);
    void JigMessage(Player* p, std::string const& msg);
    void ForgetJig(Player* p);                   // logging out: the build goes back first
    std::vector<uint32> AllActionIds();          // DndSpells.cpp: every action the rules know (sActions)   // DndCombat.cpp: one more enemy in a running fight
    void AbortEncounter(Unit* u);                        // end u's fight on the spot: no XP, nothing reset
    CreatureAI* MakeCombatantAI(Creature* c);      // dnd_loader.cpp: the encounter AI, for summoned creatures

    // ---------------------------------------------------------------- the endgame (DndEndgame.cpp)
    // a boss's home acting at the top of each round (5e lair actions; DndCombat.cpp LairRound)
    struct LairAction
    {
        std::string kind;                    // "burst": damage around someone (save for half); "grip": save or restrained
                                             // to the next round; "call": one more of the boss's people; "phase": the
                                             // boss changes, once, the first round it starts at or under `most`% of its
                                             // hit points - `text` told, `dice` healed, `entry` its new look (0: keep);
                                             // "aid": the party's friends strike one of the boss's side for `dice`
                                             // (no save); "mend": they heal everyone in the party `dice`
        std::string name, text;
        Dice dice;
        DmgType type = DMG_NECROTIC;
        Ability save = DEX;
        int dc = 13;
        float radius = 3.f;
        uint32 entry = 0;                    // call: who comes
        uint8 most = 2;                      // call: at most this many at once
        std::string stop;                    // a comma-separated list, off if any holds (DndEndgame.cpp LairStopped):
                                             // "story:<flag>" set / "if:<flag>" not set (the shared story);
                                             // "cleared:<encounter id>" / "found:<treat flag>": off if anyone in the fight has it;
                                             // "before:<n>" / "after:<n>": off until / once the lair's n-th action (a
                                             // phase, counted from 1) has happened
        uint8 partyMin = 1;                  // only when fights are tuned for this many players or more (tools/balance.py)
    };
    void LoadEndgame();
    std::vector<LairAction> const* GetLair(uint32 encounterId);
    void SetTestLair(uint32 encounterId, std::vector<LairAction> const& actions);   // self-test (empty: none)
    bool LairStopped(LairAction const& a, std::vector<Player*> const& party);
    bool LairSave(Unit* source, Unit* target, Ability a, int dc, std::string const& what);   // DndSpells.cpp
    // endgame encounters pay items, coin and titles instead of XP (first clear, like XP)
    bool HasRewards(uint32 encounterId);
    void GiveRewards(Player* p, EncounterDef const& def);
    void SetTestReward(uint32 encounterId, uint32 item, uint32 count, uint32 money, uint32 title,
        std::string const& cond = "");                    // all 0: none; cond: a story condition it waits on
    // attunement (5e): only this many magic items with effects work at once
    constexpr int ATTUNEMENT_SLOTS = 3;
    bool NeedsAttunement(uint32 itemEntry);  // DndRules.cpp: it has effects (dnd_item_effect)
    int AttunedCount(Player* p, Item const* except, uint8 exceptSlot);
    // elixirs: an item's effects worn until the end of the next fight (or an hour); one at a time
    uint32 ActiveElixir(Player* p);
    uint32 ElixirItemForSpell(uint32 spell);
    void DrinkElixir(Player* p, uint32 item);
    void EndElixir(Player* p, std::string const& why);
    void UpdateElixir(Player* p, uint32 diff);
    void ForgetElixir(ObjectGuid g);
    // a portal keeper sends the player to their idx-th destination (false: why says why not)
    bool PortalSend(Player* p, Creature* keeper, uint32 idx, std::string& why);
}

#endif
