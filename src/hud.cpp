// The panel: the keys of the keyboard ViceNativeELS uses, cut out of the keyboard as they sit on it (Y U I O over J K L,
// the lower row a quarter key to the right), each key carrying its function's icon and, for what it switches on, a
// lamp in its corner like Caps Lock's.
// Measured in units of a screen 1080 / kScale tall; everything scales with the window height.
#include <windows.h>
#include <cmath>
#include "main.h"
#include "hud.h"

namespace {

const uint32_t kPlate = 0x0C0D0FE6, kPlateEdge = 0x2E3238FF, kShadow = 0x00000059, kSkirt = 0x15171BFF,
               kFace = 0x272B31FF, kFaceTop = 0x3C424AFF, kLegend = 0xA0A7B1FF, kOff = 0x5A6069FF, kReady = 0xBFC4CBFF,
               kOn = 0xFFFFFFFF, kBezel = 0x08090BFF, kLampOff = 0x30343AFF, kRed = 0xF0363DFF, kBlue = 0x3B74FFFF,
               kAmber = 0xFFB224FF;

// Key: 40 square on a 44 pitch, 6 of plate around; the plate is 195 x 96, its right edge 32 from the screen's, its
// bottom 40 above the screen's. All of it in units of a 1080 / kScale line screen: 1.15 makes a key 46 px at 1080p.
const float kKey = 40, kPitch = 44, kPad = 6, kShift = 11, kW = 195, kH = 96, kScale = 1.15f;

float g_h = 1080 / kScale, g_w = g_h * 16 / 9;  // the screen in units
float g_px = 0;                                  // the window's height in pixels (0: unknown)

// Edges land on whole pixels (a unit is 1.15 px at 1080p): the chamfers' pieces meet without seams and the 1-unit
// edges stay sharp. Edges, not sizes, are rounded, so pieces that share an edge still share it.
float snap(float v, float px) { return px > 0 ? std::round(v * px) / px : v; }
void rect(float x, float y, float w, float h, uint32_t c) {
    const float pw = g_px * g_w / g_h;
    const float x0 = snap(x / g_w, pw), y0 = snap(y / g_h, g_px);
    float x1 = snap((x + w) / g_w, pw), y1 = snap((y + h) / g_h, g_px);
    if (g_px > 0) {  // at least a pixel, on small windows
        x1 = std::fmax(x1, x0 + 1 / pw);
        y1 = std::fmax(y1, y0 + 1 / g_px);
    }
    drawRect(x0, y0, x1 - x0, y1 - y0, c);
}
// cy: where the middle of a capital sits. Segoe UI: baseline 1.079 em below the box top, caps 0.70 em tall.
void text(const char* s, float x, float cy, float size, uint32_t c, int align) {
    drawText(s, x / g_w, (cy - 0.74f * size) / g_h, size / g_h, c, align);
}
// A rectangle with 2-unit cut corners, in pieces that don't overlap (so a translucent colour stays even).
void chamfer(float x, float y, float w, float h, uint32_t c) {
    rect(x + 2, y, w - 4, h, c);
    rect(x + 1, y + 1, 1, h - 2, c);
    rect(x + w - 2, y + 1, 1, h - 2, c);
    rect(x, y + 2, 1, h - 4, c);
    rect(x + w - 1, y + 2, 1, h - 4, c);
}
// A keycap: the top face over a 3-unit front skirt, its upper edge catching the light.
void cap(float x, float y) {
    chamfer(x, y, kKey, kKey, kSkirt);
    chamfer(x, y, kKey, kKey - 3, kFace);
    rect(x + 2, y, kKey - 4, 1, kFaceTop);
}
// The lamp in the key's upper right corner: two 4 x 4 halves sunk in a dark bezel.
void lamp(float x, float y, uint32_t a, uint32_t b) {
    rect(x + 25, y + 5, 10, 6, kBezel);
    rect(x + 26, y + 6, 4, 4, a);
    rect(x + 30, y + 6, 4, 4, b);
}

// Icons, 2-3 unit strokes, about 20 x 15 around (cx, cy); the face under the legend row runs from y + 15 to y + 37.
void iconLightbar(float cx, float cy, bool on, uint32_t c) {
    rect(cx - 11, cy + 3, 22, 3, c);
    rect(cx - 10, cy - 3, 9, 5, on ? kRed : c);
    rect(cx + 1, cy - 3, 9, 5, on ? kBlue : c);
    if (on) {  // the beams: the shape changes too, not only the colour
        rect(cx - 13, cy - 7, 2, 3, kRed);
        rect(cx - 6, cy - 9, 2, 4, kRed);
        rect(cx + 4, cy - 9, 2, 4, kBlue);
        rect(cx + 11, cy - 7, 2, 3, kBlue);
    }
}
enum Speaker { kBare, kWaves, kMuted };
void iconSpeaker(float cx, float cy, Speaker m, uint32_t c) {
    rect(cx - 9, cy - 3, 5, 7, c);
    rect(cx - 4, cy - 5, 2, 11, c);
    rect(cx - 2, cy - 7, 2, 15, c);
    if (m == kWaves) {
        rect(cx + 2, cy - 3, 2, 7, c);
        rect(cx + 6, cy - 6, 2, 13, c);
    } else if (m == kMuted) {  // an x of 2-unit squares, 8 across
        for (float i = 0; i < 4; ++i) {
            rect(cx + 1 + 2 * i, cy - 4 + 2 * i, 2, 2, c);
            rect(cx + 7 - 2 * i, cy - 4 + 2 * i, 2, 2, c);
        }
    }
}
void iconFlash(float x, float cy, uint32_t c) {  // two squares on the diagonal: lamps taking turns
    rect(x, cy - 6, 6, 6, c);
    rect(x + 7, cy + 1, 6, 6, c);
}
void iconWave(float x, float cy, uint32_t c) {  // five bars rising and falling
    const float h[5] = {5, 10, 15, 10, 5};
    for (int i = 0; i < 5; ++i) rect(x + 3.0f * i, cy - h[i] / 2, 2, h[i], c);
}
void iconPulse(float cx, float cy, uint32_t c) {  // one short burst on a flat line
    rect(cx - 11, cy + 4, 7, 2, c);
    rect(cx - 4, cy - 6, 2, 12, c);
    rect(cx - 2, cy - 6, 4, 2, c);
    rect(cx + 2, cy - 6, 2, 12, c);
    rect(cx + 4, cy + 4, 7, 2, c);
}
void iconRamp(float cx, float cy, uint32_t c) {  // the wind-up: bars climbing
    for (float i = 1; i <= 4; ++i) rect(cx - 14 + 5 * i, cy + 8 - 4 * i, 3, 4 * i, c);
}
void iconHorn(float cx, float cy, uint32_t c) {  // a thin tube into a stepped bell
    rect(cx - 10, cy - 1, 9, 3, c);
    rect(cx - 1, cy - 3, 3, 7, c);
    rect(cx + 2, cy - 5, 3, 11, c);
    rect(cx + 5, cy - 8, 3, 17, c);
}
void digit(int d, float x, float cy, uint32_t c) {
    const char s[2] = {char('0' + d), 0};
    text(s, x, cy, 18, c, 1);
}

// The key's legend, upper left: its letter, or with a controller the d-pad arm or the left stick's push.
enum Hint { kLetter, kPadUp, kPadDown, kPadLeft, kPadRight, kPadA, kStickUp, kStickDown };
void dpad(float gx, float gy, Hint h) {  // 13 across, the pressed arm lit
    rect(gx, gy + 5, 13, 3, kOff);
    rect(gx + 5, gy, 3, 5, kOff);
    rect(gx + 5, gy + 8, 3, 5, kOff);
    if (h == kPadUp) rect(gx + 5, gy, 3, 5, kOn);
    if (h == kPadDown) rect(gx + 5, gy + 8, 3, 5, kOn);
    if (h == kPadLeft) rect(gx, gy + 5, 5, 3, kOn);
    if (h == kPadRight) rect(gx + 8, gy + 5, 5, 3, kOn);
}
void legend(const HudState& s, float x, float y, const char* letter, Hint h) {
    if (!s.pad || h == kLetter) {
        text(letter, x + 10, y + 10, 13, kLegend, 1);
    } else if (h <= kPadRight) {
        dpad(x + 4, y + 4, h);
    } else if (h == kPadA) {  // the A face button: a light disc with its letter
        chamfer(x + 4, y + 4, 13, 13, kOn);
        text("A", x + 10.5f, y + 10.5f, 10, kFace, 1);
    } else {  // the stick's ring, its cap pushed to the edge
        chamfer(x + 4, y + 4, 13, 13, kOff);
        chamfer(x + 6, y + 6, 9, 9, kFace);
        rect(x + 8, h == kStickUp ? y + 5 : y + 11, 5, 5, kOn);
    }
}

Toast g_toast = kToastNone;
ULONGLONG g_toastUntil = 0;

void setWindow(float aspect, float pixels) {
    g_w = g_h * (aspect > 0.5f ? aspect : 16.0f / 9);
    g_px = pixels;
}

}  // namespace

void showToast(Toast t) {
    g_toast = t;
    g_toastUntil = GetTickCount64() + 2500;
}

void drawToast(float aspect, float pixels) {
    if (!g_toast || GetTickCount64() >= g_toastUntil) return;
    setWindow(aspect, pixels);
    // a plate with one key, its icon struck through: no lightbar here, or no tones and horn off game 1.0.2.1
    const float w = g_toast == kToastBuild ? 120.0f : 52.0f, h = 52, x = g_w - 32 - w, y = g_h - 40 - kH - 8 - h;
    rect(x, y + h, w, 2, kShadow);
    rect(x, y, w, h, kPlate);
    rect(x, y, w, 1, kPlateEdge);
    const float kx = x + kPad, ky = y + kPad;
    cap(kx, ky);
    if (g_toast == kToastNoLights) iconLightbar(kx + 20, ky + 19, false, kOff);
    else iconWave(kx + 13, ky + 19, kOff);
    for (int i = 0; i < 11; ++i) rect(kx + 8 + 2 * i, ky + 29 - 2 * i, 3, 3, kRed);
    if (g_toast == kToastBuild) text("1.0.2.1", kx + kKey + 9, y + h / 2, 15, kReady, 0);
}

void drawHud(const HudState& s) {
    setWindow(s.aspect, s.pixels);
    const float ox = g_w - 32 - kW, oy = g_h - 40 - kH;
    auto top = [&](int i) { return ox + kPad + i * kPitch; };             // Y U I O
    auto low = [&](int i) { return ox + kPad + kShift + i * kPitch; };    // (LB) J K L, a quarter key on
    const float ty = oy + kPad, ly = oy + kPad + kPitch;

    // the plate: the upper row's strip over the lower row's, so its outline steps like the keyboard's rows
    const float lx = (s.pad ? low(0) : low(1)) - kPad, mid = kPad + kKey + 2;
    rect(ox, oy + mid, lx - ox, 2, kShadow);
    rect(lx, oy + kH, ox + kW - lx, 2, kShadow);
    rect(ox, oy, kW - kShift, mid, kPlate);
    rect(lx, oy + mid, ox + kW - lx, kH - mid, kPlate);
    rect(ox, oy, kW - kShift, 1, kPlateEdge);
    rect(ox + kW - kShift, oy + mid, kShift, 1, kPlateEdge);

    // J: lights only (the ELS stage), or everything off
    float x = low(1);
    cap(x, ly);
    legend(s, x, ly, "J", kPadUp);
    lamp(x, ly, s.lights ? kRed : kLampOff, s.lights ? kBlue : kLampOff);
    iconLightbar(x + 20, ly + 26, s.lights, s.lights ? kOn : kReady);

    // K: the siren's sound: sounding (waves), muted with the lights on (x), off (bare)
    x = low(2);
    cap(x, ly);
    legend(s, x, ly, "K", kPadDown);
    lamp(x, ly, s.sound ? kAmber : kLampOff, s.sound ? kAmber : kLampOff);
    iconSpeaker(x + 20, ly + 26, s.sound ? kWaves : s.lights ? kMuted : kBare, s.lights ? kOn : kReady);

    // L: the flash pattern, its number
    x = low(3);
    cap(x, ly);
    legend(s, x, ly, "L", kPadRight);
    iconFlash(x + 6, ly + 26, s.lights ? kOn : kReady);
    digit(s.pattern, x + 30, ly + 26, s.lights ? kOn : kReady);

    // Y: the horn (wah) while held, with the lights on
    x = top(0);
    cap(x, ty);
    legend(s, x, ty, "Y", kStickDown);
    lamp(x, ty, s.wah ? kAmber : kLampOff, s.wah ? kAmber : kLampOff);
    iconHorn(x + 20, ty + 26, s.wah ? kOn : s.lights ? kReady : kOff);

    // U (LB + A): the tone, the one playing or, silent, the one picked
    x = top(1);
    cap(x, ty);
    legend(s, x, ty, "U", kPadA);
    const int tone = s.sound && s.tone >= 1 && s.tone <= 3 ? s.tone : s.toneSel;
    iconWave(x + 5, ty + 26, s.sound ? kOn : kReady);
    digit(tone, x + 30, ty + 26, s.sound ? kOn : kReady);

    // I: a blip, with the lights on
    x = top(2);
    cap(x, ty);
    legend(s, x, ty, "I", kPadLeft);
    lamp(x, ty, s.blip ? kAmber : kLampOff, s.blip ? kAmber : kLampOff);
    iconPulse(x + 20, ty + 26, s.blip ? kOn : s.lights ? kReady : kOff);

    // O: the manual wind-up while held, with the siren sounding
    x = top(3);
    cap(x, ty);
    legend(s, x, ty, "O", kStickUp);
    lamp(x, ty, s.tone == 4 ? kAmber : kLampOff, s.tone == 4 ? kAmber : kLampOff);
    iconRamp(x + 20, ty + 26, s.tone == 4 ? kOn : s.sound ? kReady : kOff);

    if (s.pad) {  // LB, held for the d-pad keys and A: its name over a plain d-pad
        x = low(0);
        cap(x, ly);
        text("LB", x + 20, ly + 13, 14, kReady, 1);
        dpad(x + 14, ly + 21, kLetter);
    }
}
