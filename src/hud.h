#pragma once

// What the panel shows; main.cpp reads it from the game every frame. New fields go at the end.
struct HudState {
    float aspect;             // window width / height
    bool lights;              // lightbar on
    bool sound;               // siren audible (lights on and not muted)
    int pattern;              // 1..4
    unsigned avail;           // bit p set: the car has pattern p
    int tone;                 // what the siren plays now: 1..3, 4 manual, 0 nothing
    bool wah;                 // the horn sounds (Y, or the stick down), on its own or over the siren
    bool pad;                 // a controller is connected: d-pad and stick hints instead of letters
    bool blip;                // a blip (I) is under way
    int toneSel;              // the tone U picked: 1..3
    float pixels;             // the window's height in pixels, to put edges on whole pixels (0: don't)
};

void drawHud(const HudState& s);

// A short notice drawn as a key with a slash over its icon, for 2.5 s, above the panel's place; drawToast every
// frame, in a car or not.
enum Toast { kToastNone, kToastNoLights, kToastBuild };  // a car without lights / tones and horn need game 1.0.2.1
void showToast(Toast t);
void drawToast(float aspect, float pixels);
