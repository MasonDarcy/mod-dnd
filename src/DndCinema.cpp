/*
 * mod-dnd cinematics: a scene the server stages for one player, played on the stock client.
 *
 * The client has no scripted camera for addons, so the server makes one: an invisible flying marker the player's view
 * is bound to (Player::SetViewpoint - how Mind Vision works), which the client's camera follows from behind, looking
 * at it. The marker is moved in short eased steps (every CAMERA_STEP ms, each step its own little spline with its own
 * heading), so a shot can dolly and turn at once; the addon (DnDCinema.lua) sets how far behind the camera hangs (the
 * zoom), draws the letterbox bars, the subtitles and the titles, and sends Escape back as a skip.
 *
 * The cast are summons only their viewer can see (visibleBySummonerOnly), in a phase of their own (PHASE_CINEMA): the
 * viewer stands in it alone, so the world around - its people, other players - is out of the picture until the scene
 * comes back to the present ("present": the world's phase again, with the cast's beside it). The viewer's own character
 * is rooted and hidden while the past plays; the clock and the weather can be the scene's (sent to them alone).
 *
 * A scene is data (tools/cinema.py; Razorman Christmas's prologue is tools/rm_prologue.py): its cast, each at a mark,
 * and its beats in time order - camera shots, walks, emotes, lines. A scene with trigger 'first_login' plays for a new
 * character once the addon says the world is up (its "hello"); character creation opens when it ends. The addon's
 * /prologue plays it again (DnDCinema.lua: "cine^play"), and a GM's .dnd cinema <id>.
 */
#include "Dnd.h"

#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Map.h"
#include "MiscPackets.h"
#include "MotionMaster.h"
#include "MoveSplineInit.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "Timer.h"
#include "Weather.h"
#include "WorldPacket.h"
#include <array>
#include <cmath>
#include <map>

namespace Dnd
{
    namespace
    {
        uint32 const PHASE_CINEMA = 1u << 29;            // (zone gates use 1 << zone id below 31, the story 1 << 30)
        uint32 const CAST_ENTRY = 9103001;               // a nameless, harmless body every actor wears (tools/cinema.py)
        uint32 const INVISIBLE_DISPLAY = 11686;
        uint32 const CAMERA_STEP = 150;                  // ms between the camera's steps
        uint32 const HELLO_DELAY = 2500;                 // after the addon's hello: the world streams in first

        struct CineActor
        {
            uint8 id = 0;
            uint32 display = 0, mount = 0, emoteState = 0;
            float scale = 1.f, x = 0.f, y = 0.f, z = 0.f, o = 0.f;
            std::array<uint32, 3> weapons{};
            uint8 stand = 0;
            bool shown = true;
        };

        struct CineBeat
        {
            uint32 at = 0;
            uint8 actor = 0;
            std::string kind;
            float x = 0.f, y = 0.f, z = 0.f, o = 0.f, num = 0.f;
            int32 arg = 0;
            std::string text;
        };

        struct CinemaDef
        {
            uint32 id = 0, map = 0, length = 0;
            std::string name, trigger;
            std::vector<CineActor> cast;
            std::vector<CineBeat> beats;
        };

        std::map<uint32, CinemaDef> sCinemas;
        bool sCinemasLoaded = false;

        struct Glide
        {
            bool on = false;
            float fx = 0.f, fy = 0.f, fz = 0.f, fo = 0.f;    // from
            float tx = 0.f, ty = 0.f, tz = 0.f, to = 0.f;    // to
            uint32 start = 0, len = 0, nextStep = 0;
        };

        struct Showing
        {
            uint32 cinema = 0, t = 0;
            std::size_t next = 0;
            float speed = 1.f;
            std::map<uint8, ObjectGuid> actors;
            ObjectGuid camera;
            Glide glide;
            uint32 oldDisplay = 0;
            bool present = false;
        };

        std::unordered_map<ObjectGuid, Showing> sShowings;
        struct Pending { uint32 cinema = 0; bool helloSeen = false; uint32 left = 0; };
        std::unordered_map<ObjectGuid, Pending> sPending;
        std::unordered_map<ObjectGuid, std::string> sHeldWelcome;   // a new hero's welcome, for after the prologue

        void LoadCinemas()
        {
            sCinemas.clear();
            sCinemasLoaded = true;
            if (QueryResult r = WorldDatabase.Query("SELECT id, name, `trigger`, map FROM dnd_cinema"))
                do
                {
                    Field* f = r->Fetch();
                    CinemaDef& d = sCinemas[f[0].Get<uint32>()];
                    d.id = f[0].Get<uint32>();
                    d.name = f[1].Get<std::string>();
                    d.trigger = f[2].Get<std::string>();
                    d.map = f[3].Get<uint32>();
                } while (r->NextRow());
            if (QueryResult r = WorldDatabase.Query("SELECT cinema, actor, display, scale, mount, weapon1, weapon2, weapon3, x, y, z, o, "
                "stand, emote_state, shown FROM dnd_cinema_actor ORDER BY cinema, actor"))
                do
                {
                    Field* f = r->Fetch();
                    auto itr = sCinemas.find(f[0].Get<uint32>());
                    if (itr == sCinemas.end())
                        continue;
                    CineActor a;
                    a.id = f[1].Get<uint8>();
                    a.display = f[2].Get<uint32>();
                    a.scale = f[3].Get<float>();
                    a.mount = f[4].Get<uint32>();
                    a.weapons = { f[5].Get<uint32>(), f[6].Get<uint32>(), f[7].Get<uint32>() };
                    a.x = f[8].Get<float>();
                    a.y = f[9].Get<float>();
                    a.z = f[10].Get<float>();
                    a.o = f[11].Get<float>();
                    a.stand = f[12].Get<uint8>();
                    a.emoteState = f[13].Get<uint32>();
                    a.shown = f[14].Get<uint8>() != 0;
                    itr->second.cast.push_back(a);
                } while (r->NextRow());
            if (QueryResult r = WorldDatabase.Query("SELECT cinema, at_ms, actor, kind, x, y, z, o, num, arg, text FROM dnd_cinema_beat "
                "ORDER BY cinema, at_ms, seq"))
                do
                {
                    Field* f = r->Fetch();
                    auto itr = sCinemas.find(f[0].Get<uint32>());
                    if (itr == sCinemas.end())
                        continue;
                    CineBeat b;
                    b.at = f[1].Get<uint32>();
                    b.actor = f[2].Get<uint8>();
                    b.kind = f[3].Get<std::string>();
                    b.x = f[4].Get<float>();
                    b.y = f[5].Get<float>();
                    b.z = f[6].Get<float>();
                    b.o = f[7].Get<float>();
                    b.num = f[8].Get<float>();
                    b.arg = f[9].Get<int32>();
                    b.text = f[10].Get<std::string>();
                    itr->second.beats.push_back(b);
                    itr->second.length = std::max(itr->second.length, b.at);
                } while (r->NextRow());
            LOG_INFO("module", "mod-dnd: {} cinematics", sCinemas.size());
        }

        CinemaDef const* Def(uint32 id)
        {
            if (!sCinemasLoaded)
                LoadCinemas();
            auto itr = sCinemas.find(id);
            return itr == sCinemas.end() ? nullptr : &itr->second;
        }

        // the ground under a mark: the data's height is the map's terrain (tools/cinema.py reads the client's); the
        // server's own, models and all, within a few metres of it, wins (a hut floor, a bridge)
        float GroundAt(Map* map, float x, float y, float hint)
        {
            float z = map->GetHeight(PHASEMASK_NORMAL, x, y, hint + 3.f, true, 8.f);
            return z > INVALID_HEIGHT ? z : hint;
        }

        Creature* Find(Player* p, ObjectGuid g)
        {
            return g ? ObjectAccessor::GetCreature(*p, g) : nullptr;
        }

        Creature* ActorOf(Player* p, Showing const& s, uint8 id)
        {
            auto itr = s.actors.find(id);
            return itr == s.actors.end() ? nullptr : Find(p, itr->second);
        }

        // the viewer's clock: a time of day of the scene's (hour 0-23), or the world's own again (-1)
        void SendClock(Player* p, int hour)
        {
            time_t now = GameTime::GetGameTime().count();
            time_t t = now;
            if (hour >= 0)
            {
                std::tm lt = Acore::Time::TimeBreakdown(now);
                t = now - (lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec) + hour * 3600 + 1800;
            }
            WorldPacket data(SMSG_LOGIN_SETTIMESPEED, 4 + 4 + 4);
            data.AppendPackedTime(t);
            data << float(0.01666667f);
            data << uint32(0);
            p->SendDirectMessage(&data);
        }

        void Harmless(Creature* c)
        {
            c->SetFaction(35);
            c->SetReactState(REACT_PASSIVE);
            c->SetUnitFlag(UnitFlags(UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC));
            c->ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
        }

        Creature* Spawn(Player* p, Showing& s, CineActor const& a, float x, float y, float z, float o)
        {
            TempSummon* c = p->SummonCreature(CAST_ENTRY, x, y, GroundAt(p->GetMap(), x, y, z), o, TEMPSUMMON_MANUAL_DESPAWN,
                0, nullptr, true);
            if (!c)
                return nullptr;
            c->setActive(true);                          // (a mark across a grid line keeps its grid loaded)
            Harmless(c);
            if (a.display)
                c->SetDisplayId(a.display);
            c->SetObjectScale(a.scale > 0.f ? a.scale : 1.f);
            for (uint32 slot = 0; slot < 3; ++slot)
                c->SetVirtualItem(slot, a.weapons[slot]);
            if (a.mount)
                c->Mount(a.mount);
            if (a.stand)
                c->SetStandState(a.stand);
            if (a.emoteState)
                c->SetEmoteState(Emote(a.emoteState));
            s.actors[a.id] = c->GetGUID();
            return c;
        }

        CineActor const* CastOf(CinemaDef const& d, uint8 id)
        {
            for (CineActor const& a : d.cast)
                if (a.id == id)
                    return &a;
            return nullptr;
        }

        float Ease(float u)                              // smoothstep: a shot settles in and out of its move
        {
            u = std::clamp(u, 0.f, 1.f);
            return u * u * (3.f - 2.f * u);
        }

        float AngleBetween(float from, float to, float u)    // the short way round
        {
            float d = std::remainder(to - from, 2.f * float(M_PI));
            return Position::NormalizeOrientation(from + d * u);
        }

        // one camera step: a short spline to the next point of the glide, facing as the glide has it by then
        void CameraStep(Showing& s, Creature* cam)
        {
            Glide& g = s.glide;
            // where the glide is due to be at the end of this step
            float u = g.len ? std::min(float(g.nextStep + CAMERA_STEP - g.start) / float(g.len), 1.f) : 1.f;
            float e = Ease(u);
            float x = g.fx + (g.tx - g.fx) * e, y = g.fy + (g.ty - g.fy) * e, z = g.fz + (g.tz - g.fz) * e;
            float o = AngleBetween(g.fo, g.to, e);
            float dist = cam->GetExactDist(x, y, z);
            float stepSecs = float(CAMERA_STEP) / 1000.f / std::max(s.speed, 0.01f);
            if (dist < 0.02f)
                cam->SetFacingTo(o);
            else
            {
                Movement::MoveSplineInit init(cam);
                init.MoveTo(x, y, z, false, true);
                init.SetFly();
                init.SetOrientationFixed(true);
                init.SetFacing(o);
                init.SetVelocity(std::max(dist / stepSecs, 0.05f));
                init.Launch();
            }
            g.nextStep += CAMERA_STEP;
            if (u >= 1.f)
                g.on = false;
        }

        void Say(Player* p, std::string const& speaker, std::string const& line)
        {
            Send(p, Acore::StringFormat("KI^say^{}^{}", speaker, line));
        }

        void RunBeat(Player* p, Showing& s, CinemaDef const& d, CineBeat const& b)
        {
            Creature* a = b.actor ? ActorOf(p, s, b.actor) : nullptr;
            Map* map = p->GetMap();
            std::string const& k = b.kind;
            if (k == "cam")
            {
                // x, y, z: what the shot looks at (the marker); o: which way it looks; num: how far back the camera
                // hangs; arg: the ms the move takes (0: a cut)
                Creature* cam = Find(p, s.camera);
                if (!cam)
                    return;
                if (b.num > 0.f)
                    Send(p, Acore::StringFormat("KI^zoom^{:.1f}^{}", b.num, b.arg ? uint32(b.arg / s.speed) : 0));
                if (b.arg <= 0)
                {
                    s.glide.on = false;
                    cam->NearTeleportTo(b.x, b.y, b.z, b.o);
                    return;
                }
                Glide& g = s.glide;
                g.on = true;
                g.fx = cam->GetPositionX();
                g.fy = cam->GetPositionY();
                g.fz = cam->GetPositionZ();
                g.fo = cam->GetOrientation();
                g.tx = b.x;
                g.ty = b.y;
                g.tz = b.z;
                g.to = b.o;
                g.start = s.t;
                g.len = uint32(b.arg);
                g.nextStep = s.t;
                CameraStep(s, cam);
            }
            else if (k == "place")
            {
                if (!a)
                {
                    if (CineActor const* ca = CastOf(d, b.actor))
                        Spawn(p, s, *ca, b.x, b.y, b.z, b.o);
                    return;
                }
                a->GetMotionMaster()->Clear();
                a->StopMoving();
                a->NearTeleportTo(b.x, b.y, GroundAt(map, b.x, b.y, b.z), b.o);
            }
            else if (a && (k == "walk" || k == "run"))
            {
                a->SetStandState(UNIT_STAND_STATE_STAND);
                a->GetMotionMaster()->Clear();
                a->GetMotionMaster()->MovePoint(1, b.x, b.y, GroundAt(map, b.x, b.y, b.z),
                    k == "walk" ? FORCED_MOVEMENT_WALK : FORCED_MOVEMENT_RUN, b.num, 0.f, true, true);
            }
            else if (a && k == "face")
            {
                if (b.arg > 0)
                {
                    if (Creature* other = ActorOf(p, s, uint8(b.arg)))
                        a->SetFacingToObject(other);
                }
                else
                    a->SetFacingTo(b.o);
            }
            else if (a && k == "emote")
                a->HandleEmoteCommand(uint32(b.arg));
            else if (a && k == "state")
                a->SetEmoteState(Emote(b.arg));
            else if (a && k == "stand")
                a->SetStandState(uint8(b.arg));
            else if (k == "say")
            {
                std::size_t bar = b.text.find('|');
                std::string speaker = bar == std::string::npos ? "" : b.text.substr(0, bar);
                std::string line = bar == std::string::npos ? b.text : b.text.substr(bar + 1);
                Say(p, speaker, line);
                if (a && b.arg >= 0)
                    a->HandleEmoteCommand(b.arg ? uint32(b.arg) : uint32(EMOTE_ONESHOT_TALK));
            }
            else if (k == "title")
                Send(p, Acore::StringFormat("KI^title^{}^{}", b.text, uint32(b.arg / s.speed)));
            else if (k == "fadeout" || k == "fadein")
                Send(p, Acore::StringFormat("KI^fade^{}^{}", k == "fadeout" ? "out" : "in", uint32(b.arg / s.speed)));
            else if (k == "music")
                p->PlayDirectMusic(uint32(b.arg), p);
            else if (k == "sound")
            {
                if (a)
                    a->PlayDistanceSound(uint32(b.arg), p);
                else
                    p->PlayDirectSound(uint32(b.arg), p);
            }
            else if (a && k == "follow")
            {
                if (Creature* other = ActorOf(p, s, uint8(b.arg)))
                {
                    a->SetStandState(UNIT_STAND_STATE_STAND);
                    a->GetMotionMaster()->Clear();
                    a->GetMotionMaster()->MoveFollow(other, b.num, b.o);
                }
            }
            else if (a && k == "stop")
            {
                a->GetMotionMaster()->Clear();
                a->GetMotionMaster()->MoveIdle();
                a->StopMoving();
            }
            else if (a && k == "hide")
            {
                if (TempSummon* ts = a->ToTempSummon())
                    ts->UnSummon();
                s.actors.erase(b.actor);
            }
            else if (a && k == "scale")
                a->SetObjectScale(b.num);
            else if (a && k == "display")
                a->SetDisplayId(uint32(b.arg));
            else if (a && k == "mount")
            {
                if (b.arg)
                    a->Mount(uint32(b.arg));
                else
                    a->Dismount();
            }
            else if (a && k == "weapon")
                a->SetVirtualItem(uint32(b.num), uint32(b.arg));
            else if (k == "npcemote")
            {
                // someone of the present-day world (after "present"): the nearest of that entry to the mark
                if (Creature* c = p->FindNearestCreature(uint32(b.num), 80.f))
                    c->HandleEmoteCommand(uint32(b.arg));
            }
            else if (k == "night")
                SendClock(p, b.arg);
            else if (k == "weather")
            {
                if (b.arg < 0)
                    map->SendZoneWeather(p->GetZoneId(), p);
                else
                {
                    WorldPackets::Misc::Weather w(WeatherState(b.arg), b.num);
                    p->SendDirectMessage(w.Write());
                }
            }
            else if (k == "present")
            {
                // back to now: the world as it is (its people, the other players) and the cast still beside it; the
                // viewer's own hero back in the picture
                s.present = true;
                p->SetPhaseMask(PHASEMASK_NORMAL | PHASE_CINEMA, true);
                if (p->GetDisplayId() == INVISIBLE_DISPLAY)
                    p->SetDisplayId(s.oldDisplay ? s.oldDisplay : p->GetNativeDisplayId());
                p->SetFacingTo(b.o);
            }
        }
    }

    bool InCinema(Player* p) { return p && sShowings.count(p->GetGUID()) != 0; }

    void ReloadCinemas() { LoadCinemas(); }

    uint32 CinemaLength(uint32 id)
    {
        CinemaDef const* d = Def(id);
        return d ? d->length : 0;
    }

    std::vector<uint32> CinemaIds()
    {
        if (!sCinemasLoaded)
            LoadCinemas();
        std::vector<uint32> out;
        for (auto const& [id, d] : sCinemas)
            out.push_back(id);
        return out;
    }

    std::string CinemaCheck(Player* p, uint32 id)
    {
        CinemaDef const* d = Def(id);
        if (!d)
            return "no such scene";
        if (!p->IsInWorld() || p->GetMapId() != d->map)
            return "it plays on another map";
        if (InCinema(p))
            return "one is playing already";
        if (EncounterOf(p->GetGUID()) || InDialogue(p))
            return "not in the middle of a fight or a conversation";
        if (!p->IsAlive() || p->IsInFlight() || p->IsBeingTeleported() || p->GetVehicle())
            return "not now";
        return "";
    }

    bool StartCinema(Player* p, uint32 id, float speed)
    {
        if (!CinemaCheck(p, id).empty())
            return false;
        CinemaDef const& d = *Def(id);
        sPending.erase(p->GetGUID());
        Showing& s = sShowings[p->GetGUID()];
        s = Showing();
        s.cinema = id;
        s.speed = std::max(speed, 0.01f);
        s.oldDisplay = p->GetDisplayId();

        p->StopMoving();
        p->SetControlled(true, UNIT_STATE_ROOT);
        p->SetPhaseMask(PHASE_CINEMA, true);         // (the cast summoned next take the viewer's phase)
        p->SetDisplayId(INVISIBLE_DISPLAY);

        // the camera: where the first shot is (a scene opens with one at 0), until that shot places it
        TempSummon* cam = p->SummonCreature(CAST_ENTRY, p->GetPositionX(), p->GetPositionY(), p->GetPositionZ() + 3.f,
            p->GetOrientation(), TEMPSUMMON_MANUAL_DESPAWN, 0, nullptr, true);
        if (!cam)
        {
            sShowings.erase(p->GetGUID());
            p->SetControlled(false, UNIT_STATE_ROOT);
            p->SetPhaseMask(PHASEMASK_NORMAL, true);
            p->SetDisplayId(s.oldDisplay);
            return false;
        }
        cam->setActive(true);                            // (the shots may be a grid or two away from the viewer)
        Harmless(cam);
        cam->SetDisplayId(INVISIBLE_DISPLAY);
        cam->SetDisableGravity(true);
        cam->SetCanFly(true);
        s.camera = cam->GetGUID();
        for (CineActor const& a : d.cast)
            if (a.shown)
                Spawn(p, s, a, a.x, a.y, a.z, a.o);
        Send(p, "KI^start^" + d.name);
        // the beats at 0 (the first shot) before the view is bound, so it opens there
        while (s.next < d.beats.size() && d.beats[s.next].at == 0)
            RunBeat(p, s, d, d.beats[s.next++]);
        p->SetViewpoint(cam, true);
        return true;
    }

    void StopCinema(Player* p, bool finished)
    {
        auto itr = p ? sShowings.find(p->GetGUID()) : sShowings.end();
        if (itr == sShowings.end())
            return;
        Showing s = itr->second;
        sShowings.erase(itr);
        if (Creature* cam = Find(p, s.camera))
        {
            if (p->GetViewpoint() == cam)
                p->SetViewpoint(cam, false);
            if (TempSummon* ts = cam->ToTempSummon())
                ts->UnSummon();
        }
        for (auto const& [id, g] : s.actors)
            if (Creature* c = Find(p, g))
                if (TempSummon* ts = c->ToTempSummon())
                    ts->UnSummon();
        p->SetControlled(false, UNIT_STATE_ROOT);
        p->SetPhaseMask(PHASEMASK_NORMAL, true);
        if (p->GetDisplayId() == INVISIBLE_DISPLAY)
            p->SetDisplayId(s.oldDisplay && s.oldDisplay != INVISIBLE_DISPLAY ? s.oldDisplay : p->GetNativeDisplayId());
        if (!p->GetSession() || p->GetSession()->PlayerLogout())
            return;
        SendClock(p, -1);
        if (p->GetMap())
            p->GetMap()->SendZoneWeather(p->GetZoneId(), p);
        Send(p, finished ? "KI^end" : "KI^end^skipped");
        AfterPrologue(p);
    }

    bool CinemaHolds(Player* p) { return p && (InCinema(p) || sPending.count(p->GetGUID()) != 0); }

    void HoldForPrologue(Player* p, std::string const& line) { sHeldWelcome[p->GetGUID()] = line; }

    // the scene over (or it couldn't start): what a new hero was kept from meanwhile - their class's welcome, the choices
    // still to make (tribe, feat, subclass...) and character creation
    void AfterPrologue(Player* p)
    {
        auto itr = sHeldWelcome.find(p->GetGUID());
        if (itr != sHeldWelcome.end())
        {
            Log(p, itr->second);
            sHeldWelcome.erase(itr);
        }
        PushPendingChoices(p);
        if (!GetSheet(p).created)
            Send(p, "C^open");                       // a new character: on to making them
    }

    void QueueFirstLoginCinema(Player* p)
    {
        if (!sCinemasLoaded)
            LoadCinemas();
        for (auto const& [id, d] : sCinemas)
            if (d.trigger == "first_login" && p->GetMapId() == d.map)
            {
                sPending[p->GetGUID()] = { id, false, 0 };
                return;
            }
    }

    bool CinemaHello(Player* p)
    {
        if (InCinema(p))
        {
            // a /reload in the middle: the addon is back in the scene
            Send(p, "KI^start^" + Def(sShowings[p->GetGUID()].cinema)->name + "^resume");
            return true;
        }
        auto itr = sPending.find(p->GetGUID());
        if (itr == sPending.end())
            return false;
        itr->second.helloSeen = true;
        itr->second.left = HELLO_DELAY;
        return true;
    }

    void UpdateCinema(Player* p, uint32 diff)
    {
        if (!sPending.empty())
        {
            auto pit = sPending.find(p->GetGUID());
            if (pit != sPending.end() && pit->second.helloSeen)
            {
                if (pit->second.left > diff)
                    pit->second.left -= diff;
                else
                {
                    uint32 id = pit->second.cinema;
                    sPending.erase(pit);
                    if (!StartCinema(p, id, 1.f))
                        AfterPrologue(p);
                }
            }
        }
        auto itr = sShowings.find(p->GetGUID());
        if (itr == sShowings.end())
            return;
        Showing& s = itr->second;
        CinemaDef const* d = Def(s.cinema);
        if (!d || !p->IsInWorld() || p->IsBeingTeleported())
        {
            StopCinema(p, false);
            return;
        }
        s.t += uint32(float(diff) * s.speed);
        while (s.next < d->beats.size() && d->beats[s.next].at <= s.t)
        {
            CineBeat const& b = d->beats[s.next++];
            if (b.kind == "end")
            {
                StopCinema(p, true);
                return;
            }
            RunBeat(p, s, *d, b);
            if (!InCinema(p))
                return;
        }
        if (s.glide.on && s.t >= s.glide.nextStep)
            if (Creature* cam = Find(p, s.camera))
                CameraStep(s, cam);
        if (s.next >= d->beats.size() && s.t >= d->length + 500)
            StopCinema(p, true);
    }

    void CinemaMessage(Player* p, std::string const& msg)
    {
        if (msg == "skip")
        {
            if (InCinema(p))
                StopCinema(p, false);
            else
                Send(p, "KI^end^skipped");           // (the addon still thinks it's in one: a restart in the middle)
        }
        else if (msg == "play")
        {
            for (uint32 id : CinemaIds())
                if (Def(id)->trigger == "first_login")
                {
                    std::string why = CinemaCheck(p, id);
                    if (why.empty())
                        StartCinema(p, id, 1.f);
                    else
                        Log(p, "|cffc8b890The prologue can't play now: " + why + ".|r");
                    return;
                }
        }
    }

    void ForgetCinema(Player* p)
    {
        StopCinema(p, false);
        sPending.erase(p->GetGUID());
        sHeldWelcome.erase(p->GetGUID());
    }

    // (the self-tests: what a showing holds)
    ObjectGuid CinemaCamera(Player* p)
    {
        auto itr = sShowings.find(p->GetGUID());
        return itr == sShowings.end() ? ObjectGuid::Empty : itr->second.camera;
    }

    std::vector<ObjectGuid> CinemaCast(Player* p)
    {
        std::vector<ObjectGuid> out;
        auto itr = sShowings.find(p->GetGUID());
        if (itr != sShowings.end())
            for (auto const& [id, g] : itr->second.actors)
                out.push_back(g);
        return out;
    }

    bool CinemaPending(Player* p) { return sPending.count(p->GetGUID()) != 0; }

    std::vector<CineMark> CinemaMarks(uint32 id)
    {
        std::vector<CineMark> out;
        CinemaDef const* d = Def(id);
        if (!d)
            return out;
        for (CineActor const& a : d->cast)
            out.push_back({ "mark", a.id, a.x, a.y, a.z, a.o, 0.f, 0 });
        for (CineBeat const& b : d->beats)
            if (b.kind == "cam" || b.kind == "place" || b.kind == "walk" || b.kind == "run")
                out.push_back({ b.kind, b.actor, b.x, b.y, b.z, b.o, b.num, b.arg });
        return out;
    }
}
