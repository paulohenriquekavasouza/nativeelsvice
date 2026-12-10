// ViceNativeELS - emergency lights and siren controls for GTA VI (Xbox build 1.0.2.1 on PC, under ViceHook and
// larp-amd), built on the game's own siren and lightbar systems.
//
// Keyboard: J lights only (or everything off), K siren sound (on / mute), L next flash pattern, I blip, U tone (1 the
// siren's own, 2 the horn held, 3 the horn held + left stick up), O left stick up while held (manual), Y horn while
// held (left stick down).
// Controller: hold LB + d-pad (up lights, down siren, right pattern, left blip) or LB + A (tone); the game's own left
// stick up / down.
// The natives and game code this relies on were found by static analysis of the 1.0.2.1 executable and checked
// in game.
#include <windows.h>
#include <xinput.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include "main.h"
#include "natives.h"
#include "hud.h"

namespace {

enum Cmd : unsigned { kLights = 1, kSiren = 2, kPattern = 4, kTone = 8, kBlip = 16 };
std::atomic<unsigned> g_pending{0};  // commands from the keyboard handler, run on the script fiber

// The game's 5 light patterns (hashes of its pattern table at 0x1465462b0); a car has its own set.
const unsigned kPatterns[6] = {0, 0x4033CB99, 0xD3E033B7, 0x30A142F2, 0x4B149EA1, 0x27C96086};

Vehicle g_veh;       // the car the state below belongs to
bool g_muted = false;
int g_pattern = 1;
unsigned g_avail = 0;  // bit p: the car has pattern p
ULONGLONG g_availAt = 0;  // when to read the car's patterns again
bool g_noLightsLogged = false;  // this car's "no known patterns" line is in the log
bool g_pad = false;    // a controller answered getPadState this frame
ULONGLONG g_blipAt = 0;  // when a blip turns the siren back on
float g_winPx = 0;       // the overlay's height in pixels, read with aspect()

void log(const char* f, ...) {
    static const char kTag[] = "[ViceNativeELS] ";
    char b[512];
    memcpy(b, kTag, sizeof kTag);
    va_list a;
    va_start(a, f);
    vsnprintf(b + sizeof kTag - 1, sizeof(b) - (sizeof kTag - 1), f, a);
    va_end(a);
    logLine(b);
}

// The game's state by address (1.0.2.1 only): the emergency component of a vehicle holds the siren byte +0x60
// (bits 3-5 the light pattern).
const unsigned kGame1021 = 1794606036u;
template <class F> F at(uintptr_t va) { return (F)((char*)getGameBase() + (va - 0x140000000)); }
char* emergencyOf(const Vehicle& v) {
    if (getGameVersion() != kGame1021) return nullptr;
    char* e = at<char* (*)(const Vehicle*)>(0x140d35050)(&v);  // handle -> entity
    return e ? at<char* (*)(unsigned)>(0x144e9dbe0)(*(unsigned*)(e + 0x9c)) : nullptr;
}

// The vehicle's siren sound object (what 0x141509770 reads): its state +0x9c (0 off), +0xb8 a player drives,
// +0xb9 AI fast siren.
char* sirenSound(const Vehicle& v) {
    if (getGameVersion() != kGame1021) return nullptr;
    char* e = at<char* (*)(const Vehicle*)>(0x140d35050)(&v);
    char* o = e ? at<char* (*)(unsigned)>(0x14506c3d0)(*(unsigned*)(e + 0x9c)) : nullptr;
    if (!o) return nullptr;
    char* list = (*(char* (**)(char*))(*(char**)o + 0x160))(o);
    return list ? at<char* (*)(char*, unsigned)>(0x144dd9c70)(list, 0xAC411D57) : nullptr;  // "siren"
}
// The car's light flags: the emergency component's set (+0x6C count,
// +0x70 entries of 0x28: +0 the mask of bits the flag brings along, +8 its definition with the hash at +0x10, +0x24
// its bit, +0x25 low nibble the reason it was set with) and the bits on now (+0x20).
struct LightSet {
    char* e = nullptr;
    unsigned n = 0;
    char* set = nullptr;
    unsigned long long mask = 0;  // every bit a pattern brings along
    unsigned long long on() const { return e ? *(unsigned long long*)(e + 0x20) : 0; }
    const char* def(unsigned i) const { return *(char* const*)(set + i * 0x28 + 8); }
};
LightSet lightSet(const Vehicle& v) {
    LightSet l;
    l.e = emergencyOf(v);
    if (!l.e) return l;
    l.n = *(unsigned*)(l.e + 0x6c);
    l.set = *(char**)(l.e + 0x70);
    for (unsigned i = 0; i < l.n; ++i)
        for (int p = 1; p <= 5; ++p)
            if (l.def(i) && *(const unsigned*)(l.def(i) + 0x10) == kPatterns[p]) l.mask |= *(unsigned long long*)(l.set + i * 0x28);
    l.mask &= ~(1ull << 5);  // on in every lights-off reading of every car (log 2026-12-10): not a light
    return l;
}
// The pattern whose light flag is lit, 0 none. A car the AI lit can keep a pattern's flag with the mode bits at 0
// (log 2026-12-10: mode 0, flag word 0x6400024, pattern 1's): 0x14006bd00(comp, hash) tests a named flag. Pattern 5 is
// one of the flags pattern 1 brings along (bits: 1 25, 5 22; words 0x6400024 and 0x4400024), so it reads as 1.
int litPattern(const Vehicle& v) {
    char* e = emergencyOf(v);
    if (!e) return 0;
    for (int p = 1; p <= 5; ++p)
        if (at<bool (*)(char*, unsigned)>(0x14006bd00)(e, kPatterns[p])) return p == 5 ? 1 : p;
    return 0;
}
bool lightsLit(const Vehicle& v) {
    const LightSet l = lightSet(v);
    return (l.on() & l.mask) != 0;
}

// Light flags still on after the lights went off (the AI's, and the ones a pattern brought along, which its own
// removal keeps: 0x14006c4f0 spares bits recorded in +0x30) go off one by one, each as itself, like the game's sweep
// (0x145363dea), but with the player's say: 0x14006c4f0(comp, &hash, reason 3, off, player, unlock, 0, 0, request,
// override). The AI locks its flags (+0x28) and the on/off native can't change a locked one; this unlocks them.
void clearLights(const Vehicle& v) {
    const LightSet l = lightSet(v);
    const unsigned long long before = l.on() & l.mask, locks = l.e ? *(unsigned long long*)(l.e + 0x28) & l.mask : 0;
    if (!before && !locks) return;
    for (unsigned i = 0; i < l.n; ++i) {
        const char* it = l.set + i * 0x28;
        const unsigned bit = (unsigned char)it[0x24];
        if (!l.def(i) || bit > 63 || !((before | locks) >> bit & 1)) continue;
        alignas(16) char request[0x80] = {};
        at<void (*)(char*, const unsigned*, unsigned char, bool, bool, bool, int, int, char*, bool)>(0x14006c4f0)(
            l.e, (const unsigned*)(l.def(i) + 0x10), 3, false, true, false, 0, 0, request, true);
    }
    log("stuck lights: bits %016llX locks %016llX, now %016llX locks %016llX", before, locks, l.on() & l.mask,
        *(unsigned long long*)(l.e + 0x28) & l.mask);
}

// A car's whole siren state, logged once 1.5 s after getting in, to see what an AI-lit car uses.
// What the car is meant to be, from the game's own checks. Class: native 0xB9A1D69F41F0839E -> 0x144aac1f0, the
// model's byte +0x3DA & 0x1F; 18 is VC_EMERGENCY, the 19th name hash of the class table 0x14647a790 that
// 0x143603bf0 indexes with the class (30 classes). Police: native 0x1A222320871FDED3 -> 0x14506c670, the tag
// "police" (joaat 0x79FBB0C5) on a component of the car when it has one, else the model's flag (+0x407 bit 2).
// Neither decides whether the car has lights: a police Lowline is a plain Lowline with a police kit, so the light
// set does; these say whether a car without them is expected to have them.
const int kClassEmergency = 18;
int carClass(const Vehicle& v) {
    static const bool ok = nativeExists(0xB9A1D69F41F0839Eull);
    return ok ? int(VEHICLE::_0xB9A1D69F41F0839E(v)) : -1;
}
bool policeCar(const Vehicle& v) {
    static const bool ok = nativeExists(0x1A222320871FDED3ull);
    return ok && _UNNAMED::_0x1A222320871FDED3(v) != 0;
}
bool emergencyCar(const Vehicle& v) { return carClass(v) == kClassEmergency || policeCar(v); }

// An emergency or police car whose set has none of the five patterns: what its set holds, to find its patterns.
void logNoLights(const Vehicle& v) {
    const LightSet l = lightSet(v);
    char hashes[12 * 9 + 1] = "";
    for (unsigned i = 0, len = 0; i < l.n && i < 12; ++i)
        if (l.def(i)) len += snprintf(hashes + len, sizeof hashes - len, " %08X", *(const unsigned*)(l.def(i) + 0x10));
    log("car %08X has no known pattern: class %d, police %d, emergency component %d, %u entries:%s",
        ENTITY::GET_ENTITY_MODEL(v), carClass(v), policeCar(v), l.e != nullptr, l.n, hashes);
}

void logCar(const Vehicle& v) {
    static bool bits = false;  // once: each pattern's flag bit (0x14006bee0), to tell overlapping patterns apart
    if (!bits && getGameVersion() == kGame1021) {
        bits = true;
        log("pattern bits: 1 %u, 2 %u, 3 %u, 4 %u, 5 %u", at<unsigned (*)(unsigned)>(0x14006bee0)(kPatterns[1]),
            at<unsigned (*)(unsigned)>(0x14006bee0)(kPatterns[2]), at<unsigned (*)(unsigned)>(0x14006bee0)(kPatterns[3]),
            at<unsigned (*)(unsigned)>(0x14006bee0)(kPatterns[4]), at<unsigned (*)(unsigned)>(0x14006bee0)(kPatterns[5]));
    }
    const char* e = emergencyOf(v);
    const char* s = sirenSound(v);
    log("car %08X: class %d, police %d, siren %d, audio %d, field %u, +0x60 %02X %02X %02X %02X, flags %016llX, "
        "sound state %d b8 %d b9 %d",
        ENTITY::GET_ENTITY_MODEL(v), carClass(v), policeCar(v), VEHICLE::IS_VEHICLE_SIREN_ON(v), VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v),
        _UNNAMED::_0x869C1F4818C690F1(v), e ? (unsigned char)e[0x60] : 0, e ? (unsigned char)e[0x61] : 0,
        e ? (unsigned char)e[0x62] : 0, e ? (unsigned char)e[0x63] : 0, e ? *(const unsigned long long*)(e + 0x20) : 0ull,
        s ? *(const int*)(s + 0x9c) : -1, s ? s[0xb8] : -1, s ? s[0xb9] : -1);
    const LightSet l = lightSet(v);
    unsigned long long own = 0;  // light bits with a set entry of their own: only those can be cleared one by one
    for (unsigned i = 0; i < l.n; ++i)
        if ((unsigned char)l.set[i * 0x28 + 0x24] < 64) own |= 1ull << (unsigned char)l.set[i * 0x28 + 0x24];
    log("car %08X: lit pattern %d, light bits %016llX, without an entry %016llX, locks %016llX", ENTITY::GET_ENTITY_MODEL(v),
        litPattern(v), l.mask, l.mask & ~own, e ? *(const unsigned long long*)(e + 0x28) : 0ull);
}
ULONGLONG g_logCarAt = 0;

// Siren tones: the player's siren sound is a state machine (0x14453b3e0) driven by the
// horn's hold detector (0x149e2ff20, state byte +0xc: bit 1 held past its threshold, bit 0 a tap) and by audio flag
// 0x1d (left stick up). Siren on: nothing -> "wail_loop"; horn held (L3) -> state 4; horn held + stick up -> state 3;
// stick up alone -> "manual_loop". U and O press those controls for the player by patching the two reads, checked
// byte for byte, 1.0.2.1 only.
struct Patch { uintptr_t va; unsigned char orig[8], held[8]; unsigned n; bool live; };
Patch g_horn[] = {
    // test rbx, rbx; sete dl; and dl, al (dl: the horn into the hold detector) -> mov dl, 1; nop
    {0x1438222aa, {0x48, 0x85, 0xDB, 0x0F, 0x94, 0xC2, 0x20, 0xC2}, {0xB2, 0x01, 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00}, 8},
    {0x143822586, {0xE8, 0xE5, 0x03, 0xAB, 0x01}, {0xB8, 0x01, 0x00, 0x00, 0x00}, 5},  // audio flag 0x1f: call 0x1452d2970 -> mov eax, 1
};
Patch g_stickUp[] = {
    {0x1438223c3, {0x76, 0x09}, {0x66, 0x90}, 2},  // audio flag 0x1d: jbe (stick not up) -> nop
};
// Held horn or stick up also make the routine switch the siren on in pattern 1 every frame (0x1438225d2: reason 3,
// 0x1419b8030); while ours are held that's skipped, so J, I and L keep working.
Patch g_keepSiren[] = {
    {0x1438225d5, {0x75, 0x5F}, {0x66, 0x90}, 2},  // jne (turn the siren on) -> nop
};
int g_tone = 1;                        // U: 1 normal, 2 the horn held, 3 the horn held and the stick up
std::atomic<bool> g_manualKey{false};  // O held: the stick up
// In a car with a siren the routine sounds the horn while the left stick is down (0x1438223ba: axis > 0.65 into
// [rsp+0x3f], then 0x143822800 -> 0x1456c7140, the "horn" component), apart from the siren, which keeps going.
Patch g_stickDown[] = {
    {0x1438223ba, {0x0F, 0x97, 0x44, 0x24, 0x3F}, {0xC6, 0x44, 0x24, 0x3F, 0x01}, 5},  // seta [rsp+0x3f] -> mov 1
};
std::atomic<bool> g_hornKey{false};  // Y held: the stick down
ULONGLONG g_hornSince = 0;             // when the patched horn went down

template <size_t N> bool patched(Patch (&ps)[N], bool held) {  // false when the code isn't what we expect
    if (ps[0].live == held) return true;
    if (getGameVersion() != kGame1021) return false;
    for (Patch& p : ps)
        if (memcmp(at<char*>(p.va), held ? p.orig : p.held, p.n) != 0) {
            for (Patch& q : ps) q.live = false;  // another version or another mod: leave that code alone
            return false;
        }
    for (Patch& p : ps) {
        char* c = at<char*>(p.va);
        DWORD old;
        VirtualProtect(c, p.n, PAGE_EXECUTE_READWRITE, &old);
        memcpy(c, held ? p.held : p.orig, p.n);
        VirtualProtect(c, p.n, old, &old);
        FlushInstructionCache(GetCurrentProcess(), c, p.n);
        p.live = held;
    }
    return true;
}
bool hasPattern(Vehicle v, int p) { return _UNNAMED::_0xFC9D0AD97D30A03C(v, int(kPatterns[p])) != 0; }
unsigned patterns(Vehicle v) {
    unsigned m = 0;
    for (int p = 1; p <= 4; ++p)  // ponytail: 5 looks like 1 in game (it's one of 1's flags), left out
        if (hasPattern(v, p)) m |= 1u << p;
    return m;
}

// On: the on/off native starts lights and sound in pattern 1, then the chosen pattern; the mute flag is set first.
void setOn(Vehicle v, bool on) {
    VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, g_muted);
    VEHICLE::_0x1B9107B9A2DDFF65(v, on);
    if (on && g_pattern != 1) VEHICLE::_0x23E82748BCEE97B8(v, g_pattern, 0, 0);
    if (!on) clearLights(v);
}

void run(unsigned cmd, Vehicle v) {
    logCar(v);  // the state the command starts from
    bool on = VEHICLE::IS_VEHICLE_SIREN_ON(v) != 0;
    const Hash field = _UNNAMED::_0x869C1F4818C690F1(v);
    const int lit = on ? 0 : litPattern(v);
    if (!on && (field || lit || lightsLit(v))) {  // lights the AI or a script left on without the siren: make them ours, silent
        if (field) VEHICLE::_0x4F5D183C846CFE99(v, 0, 0, 0);
        clearLights(v);  // the AI's, unlocked, so ours can go on and off
        if (lit && (g_avail & (1u << lit))) g_pattern = lit;
        g_muted = true;
        setOn(v, true);
        on = true;
    } else if (on) {  // the car may have come with its siren muted or in another pattern
        g_muted = !VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v);
        const char* e = emergencyOf(v);
        const int mode = e ? (e[0x60] >> 3) & 7 : 0;
        if (mode >= 1 && mode <= 5) g_pattern = mode;
    }
    if (cmd & kLights) {  // ELS stage: lights only, or everything off
        if (on) setOn(v, false);
        else { g_muted = true; setOn(v, true); }
    }
    if (cmd & kSiren) {  // the sound: on with the lights, or muted / unmuted
        if (!on) { g_muted = false; setOn(v, true); }
        else { g_muted = !g_muted; VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, g_muted); }
    }
    if (cmd & kPattern) {  // the next pattern this car has
        for (int i = 0; i < 5; ++i) {
            g_pattern = g_pattern % 4 + 1;
            if (g_avail & (1u << g_pattern)) break;
        }
        if (VEHICLE::IS_VEHICLE_SIREN_ON(v)) VEHICLE::_0x23E82748BCEE97B8(v, g_pattern, 0, 0);
    }
    if ((cmd & kBlip) && !g_blipAt && VEHICLE::IS_VEHICLE_SIREN_ON(v)) {  // a blip: off, back on 150 ms later
        setOn(v, false);
        g_blipAt = GetTickCount64() + 150;
    }
    if (cmd & kTone) {
        g_tone = g_tone % 3 + 1;  // the panel's tone row shows what plays
    }
    log("cmd %u: lights %d, muted %d, pattern %d, audio %d, tone %d, field before %u", cmd, VEHICLE::IS_VEHICLE_SIREN_ON(v),
        g_muted, g_pattern, VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v), g_tone, field);
}

// The overlay window's shape, checked once a second (ViceHook draws in its own window, class ViceHookOverlay).
float aspect() {
    static float a = 16.0f / 9;
    static ULONGLONG next = 0;
    if (GetTickCount64() >= next) {
        next = GetTickCount64() + 1000;
        RECT r;
        HWND w = FindWindowW(L"ViceHookOverlay", nullptr);
        if (w && GetClientRect(w, &r) && r.bottom > 0) {
            a = float(r.right) / float(r.bottom);
            g_winPx = float(r.bottom);
        }
    }
    return a;
}

// What the siren plays (its sound object's state): 2 "wail_loop" tone 1,
// 4 the horn held tone 2, 3 horn and stick up tone 3, 7 "manual_loop"; anything else (starting, broken) 0.
int toneNow(const Vehicle& v) {
    const char* s = sirenSound(v);
    switch (s ? *(const int*)(s + 0x9c) : 0) {
    case 2: return 1;
    case 4: return 2;
    case 3: return 3;
    case 7: return 4;
    }
    return 0;
}

// The horn sounding for the player: audio flag 0x12, which the player routine sets while it holds the horn on
// (0x1438227d1 in a car with a siren, the stick down or Y) and clears otherwise (0x143822789).
bool hornOn(const Vehicle& v) {
    if (getGameVersion() != kGame1021) return false;
    char* e = at<char* (*)(const Vehicle*)>(0x140d35050)(&v);
    return e && at<bool (*)(char*, unsigned)>(0x1453b65a0)(e, 0x12);
}

void hud(Vehicle v) {
    HudState s;
    s.aspect = aspect();
    const bool on = VEHICLE::IS_VEHICLE_SIREN_ON(v) != 0;
    const int lit = on ? 0 : litPattern(v);
    s.lights = on || _UNNAMED::_0x869C1F4818C690F1(v) || lit || lightsLit(v);
    s.sound = on && VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v) != 0;
    s.pattern = lit ? lit : g_pattern;
    s.avail = g_avail;
    s.tone = s.sound ? toneNow(v) : 0;
    s.wah = hornOn(v);
    s.pad = g_pad;
    s.blip = g_blipAt != 0;
    s.toneSel = g_tone;
    s.pixels = g_winPx;
    if (s.blip) {  // the siren is off for the blip's 150 ms: show what it comes back to
        s.lights = true;
        s.sound = !g_muted;
    }
    drawHud(s);
}

// Pad: hold LB, then a d-pad button. getPadState is newer than ViceHook 0.3.2, so it's looked up.
typedef BOOL (*PadFn)(VhPad*);
unsigned padCommands(bool active) {
    static PadFn pad = (PadFn)GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState");
    static WORD prev = 0;
    VhPad p = {};
    g_pad = pad && pad(&p);
    if (!g_pad) { prev = 0; return 0; }
    const WORD now = p.buttons, pressed = now & ~prev;
    prev = now;
    if (!active || !(now & XINPUT_GAMEPAD_LEFT_SHOULDER)) return 0;
    blockGameInput(VH_BLOCK_PAD_NAV);  // the d-pad, A and B stay ours while LB is held
    unsigned c = 0;
    if (pressed & XINPUT_GAMEPAD_DPAD_UP) c |= kLights;
    if (pressed & XINPUT_GAMEPAD_DPAD_DOWN) c |= kSiren;
    if (pressed & XINPUT_GAMEPAD_DPAD_RIGHT) c |= kPattern;
    if (pressed & XINPUT_GAMEPAD_DPAD_LEFT) c |= kBlip;
    if (pressed & XINPUT_GAMEPAD_A) c |= kTone;  // A is kept from the game too while LB is held
    return c;
}

void scriptMain() {
    const uint64_t need[] = {0x1B9107B9A2DDFF65ull, 0x23E82748BCEE97B8ull, 0xFC9D0AD97D30A03Cull, 0x2BD8340A7E0612F6ull,
                             0xA8F21F3C1960BF50ull, 0x869C1F4818C690F1ull, 0x4F5D183C846CFE99ull};
    for (uint64_t id : need)
        if (!nativeExists(id)) {
            log("native 0x%016llX is missing in this game (build %u): off", (unsigned long long)id, getGameVersion());
            for (;;) WAIT(1000);
        }
    log("ready (game %u)", getGameVersion());
    for (;;) {
        const Vehicle v = PED::GET_VEHICLE_PED_IS_USING(PLAYER::PLAYER_PED_ID(), FALSE);
        if (v != g_veh) {
            g_veh = v;
            g_blipAt = 0;
            g_tone = 1;
            g_manualKey = false;
            g_hornKey = false;
            g_logCarAt = v.valid() ? GetTickCount64() + 1500 : 0;
            g_muted = false;
            g_pattern = 1;
            g_avail = 0;
            g_availAt = 0;
            g_noLightsLogged = false;
        }
        // A police car is a plain model plus its kit's parts (lightbar, sirens), and the game builds the car's light
        // set as each part goes on (0x1407ca5a3, 0x143d436b5 -> 0x145362830), which can be after we got in: a trainer
        // can apply the preset after spawning, and a preset can change on the way. So the set is read again every second.
        if (v.valid() && GetTickCount64() >= g_availAt) {
            g_availAt = GetTickCount64() + 1000;
            const unsigned a = patterns(v);
            if (a != g_avail) {
                if (!g_avail || !(a & (1u << g_pattern))) {  // new set: its first pattern, or the one it came lit in
                    g_pattern = 1;
                    while (g_pattern < 4 && a && !(a & (1u << g_pattern))) ++g_pattern;
                    const int lit = litPattern(v);
                    if (lit && (a & (1u << lit))) g_pattern = lit;
                    g_logCarAt = GetTickCount64() + 1500;
                }
                g_avail = a;
                log("car %08X: patterns %X", ENTITY::GET_ENTITY_MODEL(v), a);
            }
        }
        if (g_blipAt && GetTickCount64() >= g_blipAt) {  // the blip's second half (reset when the car changes)
            g_blipAt = 0;
            setOn(v, true);
        }
        const bool lights = g_avail != 0;
        if (g_logCarAt && GetTickCount64() >= g_logCarAt) {
            g_logCarAt = 0;
            if (lights) logCar(v);
        }
        const unsigned cmd = g_pending.exchange(0) | padCommands(lights);
        if (g_manualKey && !(GetAsyncKeyState('O') & 0x8000)) g_manualKey = false;  // a key-up the handler missed
        if (g_hornKey && !(GetAsyncKeyState('Y') & 0x8000)) g_hornKey = false;
        const bool sounding = lights && VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(v);
        // The horn stays down at least past the detector's threshold: let go sooner and the game reads a tap, which
        // switches the siren off.
        const ULONGLONG now = GetTickCount64();
        if (sounding && g_tone >= 2 && !g_hornSince) g_hornSince = now;
        const float threshold = getGameVersion() == kGame1021 ? *at<float*>(0x149e2ff24) : 0.0f;
        const ULONGLONG minHold = 250 + (threshold > 0 && threshold < 5 ? ULONGLONG(threshold * 1000) : 1000);
        if (g_hornSince && !(sounding && g_tone >= 2) && now - g_hornSince >= minHold) g_hornSince = 0;
        const bool horn = g_hornSince != 0;
        const bool stick = sounding && (g_manualKey || (g_tone == 3 && horn && now - g_hornSince >= minHold));
        if (!patched(g_keepSiren, horn || stick) || !patched(g_horn, horn) || !patched(g_stickUp, stick) ||
            !patched(g_stickDown, lights && g_hornKey)) {
            g_tone = 1;
            g_manualKey = false;
            g_hornKey = false;
            showToast(kToastBuild);
        }
        if (lights) {
            if (cmd) run(cmd, v);
            hud(v);
        } else if (cmd && v.valid() && emergencyCar(v)) {  // in any other car the keys are left to the game
            showToast(kToastNoLights);
            if (!g_noLightsLogged) {
                g_noLightsLogged = true;
                logNoLights(v);
            }
        }
        const float a = aspect();
        drawToast(a, g_winPx);
        WAIT(0);
    }
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL alt, BOOL wasDown, BOOL up) {
    if (key == 'O' || key == 'Y') {  // held, not pressed
        (key == 'O' ? g_manualKey : g_hornKey) = !up && !alt;
        return;
    }
    if (up || wasDown || alt) return;
    switch (key) {
    case 'J': g_pending |= kLights; break;
    case 'K': g_pending |= kSiren; break;
    case 'L': g_pending |= kPattern; break;
    case 'I': g_pending |= kBlip; break;
    case 'U': g_pending |= kTone; break;
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        patched(g_horn, false);
        patched(g_stickUp, false);
        patched(g_keepSiren, false);
        patched(g_stickDown, false);
        scriptUnregister(module);
    }
    return TRUE;
}
