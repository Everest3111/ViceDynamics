<h1 align="center">ViceDynamics</h1>
<p align="center"><b>Real-time dynamic physics, experimental eye and facial expressions support for <a href="https://github.com/Everest3111/VicePeds-Continued">VicePeds Continued</a> characters.</b><br>With a clear first-person view, parts that stick out hidden in vehicles, and consumables (food, drinks etc.) that properly reach the mouth.</p>
<p align="center">
  <a href="#will-it-work-with-my-character">Will it work?</a> ·
  <a href="#install">Install</a> ·
  <a href="#using-it">Using it</a> ·
  <a href="#settings">Settings</a> ·
  <a href="#what-the-log-is-for">The log</a> ·
  <a href="#troubleshooting">Troubleshooting</a> ·
  <a href="KNOWN-ISSUES.md">Known issues</a> ·
  <a href="docs/MODELS.md">Making a character</a> ·
  <a href="#build">Build</a>
</p>

<p align="center">
  <a href="https://github.com/Everest3111/ViceDynamics/releases/latest"><img src="docs/badge-v0.15.1.svg" alt="Release: v0.15.1"></a>
  <a href="https://github.com/Everest3111/ViceDynamics/releases/tag/v0.16.0-rc2"><img src="docs/badge-v0.16.0-rc2.svg" alt="Pre-release: v0.16.0-rc2"></a>
</p>

<p align="center"><img src="docs/importer-preview.gif" width="640" alt="A blue and a pink dummy standing, walking and running with their bones shown, the tails, ears and hair moving"></p>

<p align="center"><img src="docs/preview.gif" width="640" alt="Two furry characters standing on a street at night, their tails, ears and hair moving"></p>

> **This was VicePhysics.** From 0.15.0 the file is `ViceDynamics.asi`. **Delete the old `VicePhysics.asi`** when you update: with both, only one of them runs.
> Your settings come along by themselves.

VicePeds Continued puts your character into the game. ViceDynamics makes the rest of them move.

The game only knows how to animate people, so a tail or long ears stay stiff as a board, the eyes stare straight ahead, a muzzle blocks
the view in first person, and a burger stops short of the mouth. This plugin takes care of all of it, live while you play, with sliders to make it yours.

It is an **optional plugin for [VicePeds Continued](https://github.com/Everest3111/VicePeds-Continued)**. To make your own character, use the
[VicePeds Continued Importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md): it finds the tail, ears, hair and eyes for you, with two dummies to build on.

> Downloads are under [Releases](https://github.com/Everest3111/ViceDynamics/releases).
> [VicePeds Continued](https://github.com/Everest3111/VicePeds-Continued) is by the same author and carries on the original VicePeds by FrosttysBots.

> **Coming from 0.14.0 or older? Please update.** Those moved the tail the wrong way in turns and runs. What still needs testing is in [Known issues](KNOWN-ISSUES.md).

> **Made for furry avatars,** and tested with one in Jason's and one in Lucia's place.
> **Bring your own character (BYOC) is experimental:** the [importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md) does most of the preparation now, but is new itself. See
> [Will it work with my character?](#will-it-work-with-my-character)

> **Facial expressions are experimental and still being worked on.** So far they have only been seen in the game on the two characters this was made with. See
> [Facial expressions](#facial-expressions-experimental)

> **Story mode only,** with your own copy of the game. There are no game files or characters here.

## What it does

**Physics**

| Part | How it moves |
| --- | --- |
| **Tail** | Lags behind and drifts when you turn, trails when you run, floats when you swim, and goes limp with you in a ragdoll |
| **Ears** | Bob with your steps, blow back at speed, and flick by themselves now and then |
| **Mane and hair** | Swing as you move, and stream back on bikes and boats |
| **Wings** (new) | Sway when you walk, lie back in a run, open in a long fall. Hidden in closed vehicles, or switched off |

**Added parts** (new in 0.16.0-rc1, for characters from the [importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md))

Any other bone can have dynamic physics too: a cape, a skirt, a chest fluff, and the spring bones of a VRM. Every part has a switch and five sliders in the menu, under **Added Parts** with the character's name.

**Eye simulation** (new, for characters with [eye bones](docs/MODELS.md#eyes-up-to-five-bones))

| Part | What it does |
| --- | --- |
| **Blinking** | The eyes blink when the game has the original character blink, and by themselves when it doesn't |
| **Looking around** | The pupils jump from place to place and look into your turns, and the eyelids go along with them |
| **Closing** | The eyes shut when the game shuts the original's, for example asleep. Two switches also shut them when you are knocked down, or lie still |
| **Following the game** | The eyes turn to where the game wants your character to look, for example at somebody they talk to |

<h4 id="facial-expressions-experimental">Facial expressions (experimental, still being worked on)</h4>

The face takes on the mood the game gives the original character: the expressions you pick for a selfie, and moods in scenes and fights.
When a mood lasts, the face relaxes to a hint of it after a few seconds. A mood you pick in the menu stays as it is.

| Status | What it covers |
| --- | --- |
| **Works** | Happy, smug and angry faces, seen in the game with the selfie expressions |
| **Hardly tested** | Sad, surprised and hurt faces, closing one eye alone for a wink, and moods in cutscenes |
| **Not there yet** | Lips and cheeks that form the words. When somebody talks, the game moves the jaw. Some faces look a bit odd, mostly around the mouth |
| **Needs** | A character with face bones. [The guide](docs/MODELS.md#facial-expressions-bones-for-brows-cheeks-and-mouth) shows how to add them to yours, in Jason's or Lucia's place |

Don't like it? Switch **Expressions** off, or turn **Strength** down.

**Fixes for characters that aren't shaped like people**

| Fix | What it does |
| --- | --- |
| **First person** | Your own head is hidden, so no muzzle or mane blocks the view |
| **Vehicles** | In cars, planes and helicopters the tail tucks away and the ears and hair lie flat. On boats and bikes the tail stays out, unless you choose to hide it there too |
| **Eating and drinking** | The hand goes all the way to your character's mouth, not to where a person's would be |
| **Phone** | On foot the view goes to first person while you look at the phone, and back when you put it away. Calls, scanning with the phone's camera and gadgets like the key cloner keep your normal view |

**Clothes and wings to switch** (for a character whose model was made for them)

| Switch | What it does |
| --- | --- |
| **Lucia's Clothes** | Changes between two outfits while you play. Both are in the model, each on spare bones of its own. The one worn follows the body, the other is shrunk to almost nothing inside the chest, so nothing has to load |
| **Lucia's Wings** | Wings on or off. They hang on six spare bones, three on each side |
| **Jason's Jacket, Lucia's Sweater** (new) | One piece of clothing on or off while you play. The body under it is in the model too |

On other characters these switches do nothing. There is no guide yet for making such a model.

All of it can be switched off or tuned in the game: see [Settings](#settings).

Tails, ears, hair and eyes also move on the other lead when they stand by, and in cutscenes.

## Will it work with my character?

So far three furry avatars, a winged character and a test dummy have been played. Bringing your own character is **experimental**: the importer does most of it, but a model may need changes. If you try one, open an issue and tell how it went.

**The easy way is the [VicePeds Continued Importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md):** it finds the tail, ears, hair and eyes of your model and writes the settings file for you. It
has been played in the game with an avatar and a test dummy; your model may differ, so please tell how yours goes.

A character straight from the original VicePeds importer won't get a moving tail or ears by itself:

| Your character | What you get |
| --- | --- |
| Through the **[VicePeds Continued Importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md)**, with bones in its tail, ears, hair and eyes | Moving tail, ears, hair and eyes, and blinking. In Jason's or Lucia's place, or as a new character |
| Prepared by hand, in **Jason's or Lucia's place**, with the tail joints from [docs/MODELS.md](docs/MODELS.md) | A moving tail. Its shape is read from the model |
| The same, with ear and hair joints **and a [settings file](docs/MODELS.md#the-settings-file)** with its numbers | Moving ears and hair too |
| The same, with eye bones and their lines in the settings file | Moving eyes and blinking too |
| The same, with [face bones](docs/MODELS.md#facial-expressions-bones-for-brows-cheeks-and-mouth) and their lines in the settings file | Facial expressions too. Experimental; for other characters not tried in the game yet |
| Without those joints | No movement. The hidden head, the phone view and the hands don't need them |
| Other people standing around | They are never moved |

Without a settings file the plugin uses the ear, hair and eye numbers of the two characters it was tested with, and their spot for a hidden
tail.

## What you need

| Needed | Details |
| --- | --- |
| The game | The Xbox Series version, build **1.0.2.1**. With any other version the plugin does nothing |
| [ViceHook](https://github.com/0x000NULL/vicehook) | Loads the plugin. Built with the SDK of **0.29.2**, last played with **0.35.0** |
| [VicePeds Continued](https://github.com/Everest3111/VicePeds-Continued) | Puts your character into the game. Get it under its [Releases](https://github.com/Everest3111/VicePeds-Continued/releases) |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | Optional, for the settings menu and **Show Bones**. Last played with 0.15.0 |
| [VicePeds Continued Importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md) | Optional, to put your own character in. Needs Python |

## Install

1. Get your character into the game first, with VicePeds Continued or the [VicePeds Continued Importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md), and check that it shows up.
2. **Close the game.**
3. Download `ViceDynamics-0.15.1.zip` from [Releases](https://github.com/Everest3111/ViceDynamics/releases) and unzip it, or [build](#build) `ViceDynamics.asi` yourself.
4. Copy `ViceDynamics.asi` into the `mods` folder, next to `ViceHook.dll`. It is the folder VicePeds Continued is in too. **If `VicePhysics.asi` is there, delete it.**
5. Start the game and load your save.

```
mods\
├── ViceHook.dll
├── VicePeds.asi
├── Kerosene.asi          optional
└── ViceDynamics.asi      this plugin
```

**To check it,** open `ViceHook.log` in the same folder and look for these lines:

```
[ViceDynamics] 0.15.1 ready: ...
[ViceDynamics] tail found: ...
[ViceDynamics] ears and hair found: ...
[ViceDynamics] eyes found
```

**Update:** close the game and copy the new file over the old one. Settings in Kerosene stay.
**Remove:** close the game and delete `ViceDynamics.asi`. It changes no game files and no save.

## Using it

There is nothing to switch on, and ViceDynamics has no keys of its own. Load in and move: walk, turn quickly, swim, take a boat.

To change something, open Kerosene (its menu key is in its own README) and go to **Addons > ViceDynamics**. Changes count at once, so you can stand in
the street and try. They are kept for next time, every description ends with the default, and every page with numbers has **Reset to Normal**.

**Some starting points**

| You want | Change |
| --- | --- |
| A firmer, livelier tail | Stiffness up |
| A soft, heavy tail | Stiffness down |
| A tail that stops sooner | Settle Speed up |
| Less drifting after a quick turn | Turn Looseness down |
| Hair or ears that bob less when walking | Hair Bounce or Ear Bounce down |
| Ears that stand still | Ear Movement and Ear Flicks to 0 |
| Eyes that always look about by themselves | Eyes Follow the Game off |
| Stronger or weaker expressions | Jason's, Lucia's or Custom Characters' Dynamics, then Face: Strength |
| Calmer eyes | Look Changes and Blinking down |
| Consumables (food, drinks etc.) that stop short of the mouth, or go into the face | Eating and Drinking: Further Forward, Further Up |

## Settings

The page starts with these rows. The switches for everybody are below them.

| Row | What is in it |
| --- | --- |
| Custom Characters' Dynamics | Tail, ears, hair, mane, eyes and face of every character you added to the game |
| Jason's Dynamics | The same for the character in Jason's place |
| Lucia's Dynamics | The same for the character in Lucia's place |
| Eating and Drinking | How far the hands go to the mouth |
| Experimental | Clothes and wings of models that bring them, and **Bones** |

**Experimental**

| Setting | Default | What it does |
| --- | --- | --- |
| Jason's Jacket | on | Off: the jacket is gone. For a model whose jacket comes off |
| Lucia's Sweater | on | Off: the sweater is gone. For a model whose sweater comes off |
| Lucia's Clothes | Christmas | Which of the model's two outfits Lucia wears: Christmas or Goth Set. For a model that brings both |
| Lucia's Wings | on | Off: the wings are gone. For a model with wings |
| Lucia's Wing Movement | 100 % | 0–200 %. How much the wings swing and flap. 0: stiff |

**The switches for everybody**

| Setting | Default | What it does |
| --- | --- | --- |
| Tail Movement | on | Off: the tails stay stiff |
| Floaty Motion | off | On: the air holds tail, ears and hair back. They stream behind in a run, rise in a fall and glide back. Off: springier |
| Hide Head in First Person | on | Off: your own head can block the view |
| Hide Tail in Vehicles | on | In cars, planes and helicopters |
| Hide Tail on Boats | off | On boats and jet skis |
| Hide Tail on Bikes | off | On motorbikes and quads. Some bicycles aren't recognised yet |
| Stay Clean | on | Dirt and blood on your avatar go away by themselves, every two seconds. The game's own Jason and Lucia get dirty as usual. One switch with **Keep my character clean** in VicePeds Continued, from 1.1.1 |
| First Person with the Phone | on | On foot, while you look at the phone. In a call, during a scan with the phone's camera and with gadgets the view stays as it is |
| Fold Ears in Vehicles | on | Under a roof the ears lie back and the hair lies flat |
| Close Eyes in a Ragdoll | off | The eyes close while you are knocked down and limp |
| Close Eyes Lying Still | off | The eyes close after about four seconds of lying still |
| Eyes Follow the Game | on | The eyes turn to where the game wants your character to look, as far as the sliders allow. Off: they always look about by themselves |
| Blinks Follow the Game | on | The eyelids close when the game closes the original's. Off, or when the game does nothing: they blink by themselves |
| Expressions | on | Experimental. The face shows moods. Needs a character with face bones |
| Write the Log | on | Notes what the plugin does, to find problems: see [What the log is for](#what-the-log-is-for). Off: only errors are written, and nothing is measured |

**Tail** (Jason's, Lucia's and Custom Characters')

| Setting | Range | Default | What it does |
| --- | --- | --- | --- |
| Stiffness | 50–200 % | 100 | How strongly it is pulled back to its shape |
| Side Swing | 50–200 % | 150 | How loosely it swings left and right when you turn |
| Settle Speed | 60–250 % | 120 | How soon it stops swinging |
| Idle Sway | 0–300 % | 100 | How much it sways by itself on land |
| Walking Sway | 0–100 % | 25 | How much of the hips' swaying is passed on |
| Maximum Bend | 15–60° | 60 | How far each joint may bend |
| Swimming Looseness | 50–200 % | 100 | How loose it is and how wide it sweeps in water |
| Turn Looseness | 0–200 % | 100 | How far it is left behind and drifts after a quick turn, and with Floaty Motion also when you run |
| Tail in the Wind | 0–300 % | 100 | How much the wind of a ride lifts it, on bikes and boats |

**Ears, hair and mane** (Jason's Ears and Mane, Lucia's Ears and Hair, Custom Characters' Ears, Hair and Mane)

| Setting | Range | Default | What it does |
| --- | --- | --- | --- |
| Ear Movement | 0–200 % | 100 | How loose the ears are. 0: they stand still |
| Ear Stiffness | 50–200 % | 150 | How strongly they are pulled back upright |
| Ear Settle Speed | 50–250 % | 100 | How soon they stop swinging |
| Ear Maximum Bend | 30–150 % | 100 | How far they may swing out |
| Ears in the Wind | 0–300 % | 100 | How much they blow back at speed |
| Ear Bounce | 0–200 % | 100 | How much they bob with every step |
| Ear Flicks | 0–300 % | 0 | How often an ear flicks by itself. 0: never |
| Hair / Mane Stiffness | 50–200 % | 100 | How strongly it is pulled back to its shape |
| Hair / Mane Movement | 0–200 % | 100 | How loose it is. 0: it stays still |
| Front Hair Movement | 0–200 % | 100 | The same for the front hair alone. Not for Jason |
| Hair / Mane Settle Speed | 50–250 % | 100 | How soon it stops swinging |
| Hair / Mane Maximum Bend | 30–100 % | 100 | How far it may swing out |
| Hair / Mane in the Wind | 0–300 % | 100 | How much it blows back at speed |
| Hair / Mane Bounce | 0–200 % | Lucia 30, others 50 | How much it bobs with every step |

**Eyes** (Jason's, Lucia's and Custom Characters')

| Setting | Range | Default | What it does |
| --- | --- | --- | --- |
| Try It Out | Off, Left, Right, Up, Down, Closed | Off | Holds the eyes there while you set the values below. Not kept for next time |
| Blinking | 0–300 % | 100 | How often they blink. 0: never |
| Blink Speed | 30–200 % | 100 | How fast the lids close and open |
| Look Sideways | 0–35° | 18 | How far the pupils turn left and right at most |
| Look Up and Down | 0–25° | 12 | How far they turn up and down at most |
| Look Speed | 10–300 % | 100 | How fast they jump from one place to the next |
| Look Changes | 0–300 % | 100 | How often they look somewhere else. 0: straight ahead |
| Look into Turns | 0–200 % | 100 | How much they look to the side you turn to |
| Eyelids Follow | 0–150 % | 60 | How much the lids go along with the pupils |
| Sleepy Eyes | 0–80 % | 0 | How far the lids hang down |

**Face** (Jason's, Lucia's and Custom Characters', experimental)

| Setting | Range | Default | What it does |
| --- | --- | --- | --- |
| Mood | Automatic, Neutral, Happy, Smug, Angry, Sad, Surprised, Hurt | Automatic | Automatic: what the game shows on the original's face, and what goes on, such as a hit or a fall. Any other stays |
| Strength | 0–130 % | 100 | How strong the expressions are. 0: none |
| Change Speed | 20–300 % | 100 | How fast the face goes from one to the next |

**Eating and Drinking**

| Setting | Range | Default | What it does |
| --- | --- | --- | --- |
| Hands Reach the Mouth | on / off | on | Off: the hand stops where a person's mouth would be |
| Further Forward | 0–12 cm | 7 | How far the hand goes on, away from the face |
| Further Up | 0–8 cm | 1 | How far it goes up |

The two distances count for both leads. The game's own Jason and Lucia eat and drink as usual. Without Kerosene the defaults are used.

**Bones** (under Experimental, needs Kerosene 0.15 or newer)

| Setting | Choices | Default | What it does |
| --- | --- | --- | --- |
| Show Bones | on / off | off | Draws the skeleton over the picture, through the body and through walls |
| Whose | Yours, Both | Yours | The one you play, or Jason and Lucia both |
| Style | Bars, Lines | Bars | Bars as thick as real ones, or thin lines |
| Fingers | on / off | on | Off: the hands stay clear |

## Good to know

- **Problems, limits and what still needs testing** are listed in [KNOWN-ISSUES.md](KNOWN-ISSUES.md), with what you can do about them.
- **Other mods:** used together with VicePeds Continued, Kerosene and VI-Emotes. The order they load in doesn't matter.

## What the log is for

ViceDynamics keeps a plain text log, so a problem can be found when something looks wrong. **It stays on your PC and nothing is sent anywhere:**
the plugin has no code to go online.

| Question | Answer |
| --- | --- |
| **Where** | In `ViceHook.log` in the `mods` folder, on lines with `[ViceDynamics]`. Open it with any text editor |
| **What it notes** | Only the game: which moving parts your character has, how far they swing, where the eyes look, which mood the face shows, when the view, the phone or a vehicle changes something, your ViceDynamics settings, and how much time the plugin takes |
| **What it doesn't** | No key presses, no screenshots, no names, accounts or passwords, and nothing from other programs |
| **Switch it off** | **Addons > ViceDynamics > Write the Log**. Then only errors are written |

ViceHook and the other plugins write to the same file, and their lines can hold more, such as folder names. So look through it before you share it.

## Troubleshooting

Everything the plugin does is in `ViceHook.log`, on lines with `[ViceDynamics]`.

| You see | What it means |
| --- | --- |
| The game freezes and closes | With 0.15.0-rc4 the log can cause it: update to the newest version. With that one please report it, with the time |
| `VicePhysics.asi is in the mods folder too` | The older version is still there. Close the game and delete that file |
| No `[ViceDynamics]` lines at all | The file isn't in the folder ViceHook loads from, or ViceHook itself isn't running |
| `off: this is not game build 1.0.2.1` | Another game version. It needs an update of the plugin |
| `off: the game's code for ... is not what 1.0.2.1 has` | Another mod has changed the same place in the game. Try without it |
| `off: a fault in the pose work` | Something went wrong and the plugin stopped itself. Please report it |
| `no tail on this character` | The model's tail joints aren't where they should be: [docs/MODELS.md](docs/MODELS.md) |
| `no moving ears or hair on this model` | Its ear and hair joints don't match its numbers: [the settings file](docs/MODELS.md#the-settings-file) |
| `no moving eyes on this model` | The model has no eye bones, or they don't match its numbers. Everything else works without them |
| The face never changes | The character has no face bones, or **Expressions** is off. Blinking and looking work without them |
| `some lines make no sense and were left out` | A line in the character's settings file is wrong |
| The view stays in first person after the phone | Switch **First Person with the Phone** off and on again, and please report it with the time |
| No ViceDynamics page in Kerosene | Check that the addon isn't switched off in Kerosene's addon settings |

**Reporting a problem:** look at the [known issues](KNOWN-ISSUES.md) first. If it isn't there, open an issue with your game, ViceHook and Kerosene versions, what you were doing, and the
`[ViceDynamics]` lines from the log. Look through them first and leave out anything private. Don't attach game files.

## Build

You need Visual Studio 2022 with **Desktop development with C++**, CMake 3.21 or newer, and Git.

```
git clone https://github.com/Everest3111/ViceDynamics
git clone --branch v0.29.2 https://github.com/0x000NULL/vicehook
cd ViceDynamics
cmake -S . -B build -A x64 -DVICEHOOK_SDK=../vicehook/template/SDK
cmake --build build --config Release
```

The result is `build/Release/ViceDynamics.asi`.

## How it works

The plugin hooks one place, five bytes right after the game has posed a skeleton, so other mods that hook the pose function
itself (VI-Emotes, ViceHook, Kerosene) have already run. There it moves the joints and writes their places back. It checks the
game's version and code first and stays out if anything differs. Nothing is written to disk except log lines, and once your saved settings with the plugin's new name.

| File | What it is |
| --- | --- |
| `src/main.cpp` | The hook, finding the characters, vehicles, first person, the settings page |
| `src/tail.h` | The tail's springs |
| `src/hair.h`, `src/hairshape.h` | The ears' and hair's springs, and where they are on each model |
| `src/wardrobe.h`, `src/wardrobedata.h` | The wings' springs and the outfits, and which bones they hang on |
| `src/piecedata.h` | Which bones clothing that comes off hangs on |
| `src/bones.h` | Drawing the skeleton |
| `src/character.h` | Reading a character's own settings file |
| `src/eyes.h` | Blinking and looking around |
| `src/mood.h`, `src/moodtable.h` | The expressions, and how far each face bone goes for them on the two tested characters |
| `src/gamemood.h`, `src/face.h`, `src/clip.h` | Reading the game's own mood, look and eyelids |
| `src/arm.h` | Taking the hand to the mouth |

**Planned:** finished facial expressions with a guide for your own character, a guide for wings and outfits, and simple
collision for the tail.

## Credits and licence

MIT, see [LICENSE](LICENSE). Made to go with [VicePeds Continued](https://github.com/Everest3111/VicePeds-Continued). Built on
[ViceHook](https://github.com/0x000NULL/vicehook) by Ethan Aldrich and the
[Kerosene](https://github.com/ACDevkit/Kerosene) addon API; see [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

ViceDynamics is built with the help of AI tools and tested in the game by its author.

No characters are included. Before you use somebody's avatar, check that its creator's terms allow it.

Not affiliated with Rockstar Games, Take-Two Interactive, or any of the projects above.
