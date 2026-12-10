<h1 align="center">
    <img src="docs/logo.webp" alt="ViceNativeELS" width="640">
</h1>

ELS-style control of the emergency lights and siren for GTA VI, built on the game's own lightbar and siren systems.
In a police car, ambulance or fire truck: lights only, siren on or muted, flash patterns, siren tones, the manual
wind-up, the horn over the siren and a short blip, each on its own key, with a small panel that shows what is on.

**Compatible with ViceHook (ScriptHook VI) and larp-amd**, on GTA VI build 1.0.2.1 (the Xbox build, PE timestamp
1794606036) running on PC.

![The panel: lights off, siren sounding with tone 2 and the horn, and muted with a controller connected](docs/panel.png)

## Requirements

- GTA VI 1.0.2.1 running on PC under **larp-amd**.
- **ViceHook** (ScriptHook VI) installed in larp-amd's `mods` folder; ViceNativeELS is a ViceHook script (`.asi`).
- Keyboard, or an Xbox / XInput / SDL controller.

## Install

1. Copy `ViceNativeELS.asi` into larp-amd's `mods` folder (`Larp\mods`), next to `ViceHook.dll`.
2. Start the game. `ViceHook.log` gets a `[ViceNativeELS] ready (game 1794606036)` line.

## Controls

They work inside a vehicle with an emergency lightbar.

| Keyboard | Controller | What it does |
|---|---|---|
| J | LB + d-pad up | Lights only (no sound); again turns everything off |
| K | LB + d-pad down | Siren: lights and sound on; with them on, mutes / unmutes the sound |
| L | LB + d-pad right | Next flash pattern (only the patterns this vehicle has) |
| I | LB + d-pad left | Blip: a short burst of the siren (siren on) |
| U | LB + A | Siren tone: 1 the siren's own, 2 the horn tone, 3 the horn + stick tone (the sounds the game plays when L3 is held, or L3 with the left stick up) |
| O (hold) | left stick up | Manual: winds the siren up while held (siren sounding) |
| Y (hold) | left stick down | Horn (wah) over the siren while held, without turning the siren off |

While LB is held, the d-pad, A and B are kept from the game.

U, O and Y drive the game's own horn and stick inputs, so the tones are the sounds the game itself plays for them.
They need build 1.0.2.1: on another build the panel shows a struck-through waveform with "1.0.2.1" and those keys do
nothing, while lights, siren, pattern and blip keep working.

## The panel

Bottom right, the keys the mod uses as they sit on the keyboard: Y U I O on top, J K L below. Each key shows its
letter, the icon of what it does and, for what it switches on, a lamp in its corner like Caps Lock's: red and blue
for the lights, amber for sound. L shows the pattern number, U the tone.

- Lights on: the lightbar icon gets beams. Siren: waves while sounding, an x when muted, bare when off.
- A key that does nothing right now is dimmed (Y and I with the lights off, O with the siren silent).
- With a controller connected the letters turn into the d-pad arm, the A button or the left stick push, and an LB key
  appears.
- In an emergency or police vehicle without a lightbar, a key press shows the lightbar struck through. In an ordinary
  car the keys are left to the game.

## Vehicles

Any vehicle whose lightbar carries the game's emergency flash patterns: police cars, ambulances, fire trucks. That
includes vehicles that are a civilian model with a police kit (the kit's parts can arrive after spawning, for
example from a trainer; the patterns are read again every second) and vehicles an AI driver left lit (the mod takes
over their lights).

## Build from source

Run `build.bat` (Visual Studio 2022 or newer, or the Build Tools, with the "Desktop development with C++"
workload). The output is `build\ViceNativeELS.asi`. The ViceHook SDK is included in `sdk\vicehook`.

## How it works

- Lights and siren use the game's natives (siren on, muted sirens, light pattern, lightbar state), checked against
  the 1.0.2.1 executable; if a native it needs is missing, the mod logs it and stays off.
- The patterns a vehicle has come from its emergency component's light set; the lights an AI left on are cleared
  flag by flag through the game's own routine.
- Tones, manual and horn patch a few instructions of the game's player siren routine while the key is held. Every
  patch checks the original bytes first and is undone when the key is released or the mod unloads.
- Vehicle class and the police check (the game's own natives) decide where the "no lightbar" notice appears.

## Reporting bugs

Open an issue at [github.com/paulohenriquekavasouza/vicenativeels/issues](https://github.com/paulohenriquekavasouza/vicenativeels/issues)
with:

- **What happened and what you expected**, and the steps to get there: the vehicle (its name, and whether it was
  spawned, taken from the street or an AI's), the keys or buttons you pressed, keyboard or controller.
- **The `[ViceNativeELS]` lines from `ViceHook.log`**, from the start of that session. They hold the game build, every
  vehicle you got in with its class and the patterns found, and every command with the state it left. Paste them as
  text, in a code block.
- **The versions**: ViceNativeELS (the release you downloaded), ViceHook and larp-amd.
- **The other mods** in the `mods` folder. If you can, check whether it still happens with only ViceHook and
  ViceNativeELS there.
- A screenshot or short clip of the panel and the car when it is something you see.

Search the open issues first: if yours is there, add your log and vehicle to it instead of opening a new one.

## Support

ViceNativeELS is free. If you'd like to support its development, you can donate on Ko-fi:

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/phkisnice)

## Credits

- [ViceHook](sdk/vicehook) SDK, MIT, by Ethan Aldrich: `sdk/vicehook` with its license and notice.
- GTA VI NativeDB from [ScriptHook VI](https://github.com/modpapi/scripthook-vi), CC BY 4.0, behind ViceHook's
  `natives.h`: native names and ids.

## License

ViceNativeELS is released under the [MIT License](LICENSE). The ViceHook SDK in `sdk/vicehook` keeps its own license
and notice.

ViceNativeELS is a fan-made mod. It is not affiliated with or endorsed by the game's developer or publisher.
