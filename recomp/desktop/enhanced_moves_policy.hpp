#pragma once
// Optional moves policy only. Pure host input/state -> request -> accepted signal.
// No emulated RAM, native callbacks, game/score/audio writes or input consumption.
// Native integration must prove each hook/target and reserve native controls first.
#include <cstdint>

namespace encore_enhanced_moves {
enum class Action : uint8_t { None = 0, Stomp = 1, AirBoost = 2, Homing = 4 };
using Mask = uint8_t;
constexpr Mask bit(Action a) noexcept { return static_cast<Mask>(a); }
constexpr Mask All = bit(Action::Stomp) | bit(Action::AirBoost) | bit(Action::Homing);

// Logical DS inputs after remapping; native guest keys are never masked.
// Bind each fresh physical A press to exactly one optional action. Pressing
// or releasing Down while A remains held must never synthesize another edge.
struct AChord {
    bool held=false;
    Mask action=0;
    constexpr Mask update(unsigned keys) noexcept {
        const bool a=(keys&1u)!=0;
        if(a&&!held) action=bit((keys&0x80u)?Action::Stomp:Action::Homing);
        if(!a)action=0;
        held=a;return action;
    }
};
constexpr Mask faceLevels(unsigned guest,Mask boundA) noexcept {
    return static_cast<Mask>(boundA|((guest&0xc00u)?bit(Action::AirBoost):0u));
}
constexpr Mask faceClaims(unsigned guest,bool extendedBoost) noexcept {
    // Native B/R priority; X/Y retain original boost compatibility.
    if(guest&0x102u)return All;
    Mask m=0;
    if(guest&0xc80u)m|=bit(Action::Homing);
    if((guest&0xc00u)||!(guest&0x80u))m|=bit(Action::Stomp);
    if(extendedBoost&&(guest&3u))m|=bit(Action::AirBoost);
    return m;
}
constexpr bool stompInput(unsigned held,unsigned pressed) noexcept {
    return (pressed&1u)!=0u&&(held&0x80u)!=0u&&((held|pressed)&0xd02u)==0u;
}
constexpr bool homingInput(unsigned held,unsigned pressed) noexcept {
    return (pressed&1u)!=0u&&((held|pressed)&0xd82u)==0u;
}
constexpr bool airBoostInput(unsigned held,unsigned pressed,bool extendedBoost) noexcept {
    return (pressed&0xc00u)!=0u&&((held|pressed)&0x102u)==0u&&
           (!extendedBoost||((held|pressed)&3u)==0u);
}

struct Options {
    bool stomp = false;
    bool airBoost = false;
    bool homing = false;
    constexpr Mask enabled() const noexcept {
        return static_cast<Mask>((stomp ? bit(Action::Stomp) : 0) |
                                 (airBoost ? bit(Action::AirBoost) : 0) |
                                 (homing ? bit(Action::Homing) : 0));
    }
};

// Adapter supplies positive, verified native facts. Default is fail-closed.
// ownerEpoch identifies a particular live actor lifetime, not a reused pointer.
// mode 0 is Story; stage encodes native zone in low byte, act in high byte.
struct Sample {
    uint64_t ownerEpoch = 0;
    uint32_t frame = 0; // Advancing native simulation clock, not wall clock.
    uint16_t zoneAct = 0xffffu;
    uint8_t mode = 0xffu;
    Mask rawPressed = 0; // Logical action level; adapter maps physical buttons.
    Mask nativeClaims = All; // Native input owner wins, including pending hover/trick.
    bool live = false;
    bool gameplay = false;
    bool paused = true;
    bool airborne = false;
    bool confirmedGroundContact = false; // Real native contact, never !airborne alone.
    bool ordinaryAir = false; // Exact verified native action/collision state.
    bool nativeTrick = false;
    bool nativeHover = false;
    bool nativeBoostAir = false; // Positive narrowly classified native trick / post-hover Air Boost context.
    bool nativeStompAir = false; // Private deliberate spin re-entry, independent from boost.
    bool nativeHomingAir = false; // Genuine clean post-hover with live native target only.
    bool nativeTrickHoming = false; // Controllable trick-capable air (spring) with a live native target.
    bool nativeBusy = true; // Gimmick, vehicle, launcher, animation, death, goal, etc.
    bool superActive = false; // Existing Super Sonic/Burning Blaze dash has priority.
    bool nativeSuperStomp = false; // authoritative private exclusive permit, Stomp only
    bool stompHookReady = false;
    bool boostHookReady = false;
    bool homingHookReady = false;
    uint64_t homingTargetToken = 0; // Opaque native-verified target; never a guess.
};

struct Request {
    Action action = Action::None;
    uint32_t ticket = 0;
    uint64_t targetToken = 0;
    constexpr explicit operator bool() const noexcept { return action != Action::None; }
};

class Policy {
    uint64_t owner = 0;
    uint16_t stage = 0xffffu;
    uint32_t previousFrame = 0;
    uint32_t serial = 0;
    Mask previousPressed = 0;
    bool sampled = false;
    bool charged = false, stompCharged = false;
    Request pending{};

    static constexpr bool normalStory(const Sample& s) noexcept {
        return s.ownerEpoch != 0 && s.live && s.gameplay && s.mode == 0 &&
               (s.zoneAct & 255u) < 7u && (s.zoneAct >> 8) < 2u;
    }
    static constexpr bool eligibleAir(const Sample& s, Action a) noexcept {
        if (!normalStory(s) || s.paused || !s.airborne ||
            s.confirmedGroundContact || s.nativeBusy || s.nativeHover ||
            (s.superActive && !(a==Action::Stomp&&s.nativeSuperStomp)))
            return false;
        if (s.ordinaryAir && !s.nativeTrick) return true;
        // Each optional action requires its own narrowly proven context;
        // native active hover always wins, and Homing never interrupts tricks.
        return (a == Action::AirBoost && s.nativeBoostAir) ||
               (a == Action::Stomp && s.nativeStompAir) ||
               (a == Action::Homing && ((s.nativeHomingAir && !s.nativeTrick) || s.nativeTrickHoming));
    }
    static constexpr bool single(Mask m) noexcept {
        return m && (m & static_cast<Mask>(m - 1u)) == 0;
    }

public:
    constexpr bool airBoostCharged() const noexcept { return charged; }
    constexpr bool stompAvailable() const noexcept { return stompCharged; }

    // Returns at most one proposal for this simulation frame. Never suppress
    // guest keys here. Native hook must accept it synchronously before commit.
    constexpr Request tick(const Options& options, const Sample& s) noexcept {
        pending = {}; // A stale/uncommitted request has no effect.
        const Mask pressed = static_cast<Mask>(s.rawPressed & All);
        const bool newActor = !sampled || s.ownerEpoch != owner || s.zoneAct != stage;
        const bool rewind = !newActor && s.frame < previousFrame;
        const bool advanced = newActor || (!rewind && s.frame > previousFrame);
        const Mask edges = static_cast<Mask>(pressed & ~previousPressed);
        previousPressed = pressed; // Sample raw levels even when OFF/blocked/paused.
        if (newActor || rewind || !s.live || !s.ownerEpoch) charged = stompCharged = false;
        owner = s.ownerEpoch;
        stage = s.zoneAct;
        previousFrame = s.frame;
        sampled = true;

        // A life/scene initialized in air must first land. Pause, enabling the
        // option, repeated frames, hover, and guessed ground flags do not recharge.
        if (advanced && normalStory(s) && !s.paused && !s.airborne &&
            s.confirmedGroundContact && !s.nativeBusy && !s.nativeHover && !s.nativeTrick)
            charged = stompCharged = true;

        // Avoid a synthetic edge when entering a new actor/act, rewinding,
        // or returning to the same simulation clock.
        if (newActor || rewind || !advanced) return {};

        const Mask actionEdges = static_cast<Mask>(edges & options.enabled() & ~s.nativeClaims);
        // If multiple optional actions are pressed together, leave all controls
        // native instead of guessing which action should take priority.
        if (!single(actionEdges)) return {};

        Action action = static_cast<Action>(actionEdges);
        if (!eligibleAir(s,action)) return {};
        if (action == Action::Stomp && (!stompCharged || !s.stompHookReady)) return {};
        if (action == Action::AirBoost && (!charged || !s.boostHookReady)) return {};
        if (action == Action::Homing && (!s.homingHookReady || !s.homingTargetToken)) return {};

        // Nonzero monotonically changing request ticket; never use frame as a
        // request identity, since native clocks can restart across acts.
        ++serial;
        if (!serial) ++serial;
        pending = {action, serial, action == Action::Homing ? s.homingTargetToken : 0u};
        return pending;
    }

    // Commit only the exact pending ticket, after the native hook reports
    // success. A rejected/stale proposal must not charge-spend or claim a key.
    // Return true only when the adapter may claim that accepted logical edge.
    constexpr bool commit(Request req, bool nativeAccepted) noexcept {
        if (!req || !pending || req.ticket != pending.ticket ||
            req.action != pending.action || req.targetToken != pending.targetToken)
            return false;
        pending = {};
        if (!nativeAccepted) return false;
        if (req.action == Action::AirBoost) charged = false;
        if (req.action == Action::Stomp) stompCharged = false;
        return true;
    }
};
} // namespace encore_enhanced_moves
