# Known issues

What is known to be wrong, what still needs testing, and what you can do about it. Found something that isn't here?
Please [open an issue](https://github.com/Everest3111/ViceDynamics/issues).

| Issue | Versions | State |
| --- | --- | --- |
| [New parts that still need testing](#new-parts-that-still-need-testing) | 0.15.0-rc6 | Being tested |
| [The importer is new](#the-importer-is-new) | 0.15.0-rc6 | Being tested |
| [The game's own Jason or Lucia eats beside the mouth](#the-games-own-jason-or-lucia-eats-beside-the-mouth) | Up to 0.15.0-rc5 | Changed in 0.15.0-rc6, please report how it looks |
| [Tail and ears swing too much on a bicycle](#tail-and-ears-swing-too-much-on-a-bicycle) | Up to 0.15.0-rc4 | Changed in 0.15.0-rc5, please report how it looks |
| [Ears, hair or clothes get thinner or thicker](#ears-hair-or-clothes-get-thinner-or-thicker) | Up to 0.15.0-rc4 | Fixed in 0.15.0-rc5 for the bones the plugin moves |
| [Facial expressions are unfinished](#facial-expressions-are-unfinished) | All of 0.15.0 | Being worked on |
| [The character floats in high heels](#the-character-floats-in-high-heels) | Seen in Lucia's place | Not looked into yet |
| [The game can crash while the log is on](#the-game-can-crash-while-the-log-is-on) | 0.15.0-rc4 only | Fixed in 0.15.0-rc5 |
| [Tail, ears and hair react wrongly to turns and running](#tail-ears-and-hair-react-wrongly-to-turns-and-running) | Up to 0.15.0-rc4 | Fixed in 0.15.0-rc5 |

## New parts that still need testing

Seen in the game and fine: changing between the two outfits, wings on and off, wings in cars, the size of the clothes while moving, and the
look from far away. Not seen yet, or not long enough:

- **Falling or getting knocked over** as Lucia: do clothes and wings stay on the body?
- **Changing between Jason and Lucia:** are face, tail and clothes right each time?
- **The [twelve-bone tail](docs/MODELS.md#six-more-joints-for-a-smoother-tail)** (new): does it keep its shape, also with more body fat or muscle?
- **Ears, mane and face** while talking
- **Stay Clean:** do dirt and blood go away within about two seconds on your avatar, and stay on the game's own Jason and Lucia?
- **Jason's Jacket and Lucia's Sweater** (new): no gaps at the shoulders, standing, walking, in a car and far away?
- **Show Bones** (new): do the bones lie on the body, also when knocked down and in a vehicle?
- **Close Eyes in a Ragdoll** and **Close Eyes Lying Still** (new)

If you try one of these, an issue with what you saw helps, also when it works.

## The importer is new

- The whole import has been tested outside the game. A character with a tail, ears and hair made with it hasn't been played yet.
- It doesn't prepare eyes, faces, wings or clothes to switch.
- A character saved as somebody new gets no moving parts. That works in Jason's or Lucia's place.
- The program isn't signed, so Windows may ask before it starts.

[How to use it](docs/IMPORTER.md)

## The game's own Jason or Lucia eats beside the mouth

**What happened:** with your avatar as one lead and the game's own character as the other, that one's hand went too far when eating and drinking.
Since 0.15.0-rc6 only avatars get the longer way.

## Tail and ears swing too much on a bicycle

They should be calmer since 0.15.0-rc5. **If they still swing too much:** turn the tail's **Stiffness** up and **Ear Movement** down.
**Hide Tail on Bikes** doesn't help on every bicycle: the plugin doesn't recognise some of them yet.

## Ears, hair or clothes get thinner or thicker

**What happens:** a part of your character changes its thickness while it moves, or when the body gets heavier or more muscular.

**Why:** spare bones of the game's body are borrowed for these parts. Some of them are there to show muscles and body fat, and the game makes
them larger and smaller. Whatever hangs on them changes with them. Since 0.15.0-rc5 every bone the plugin moves keeps its own size.

**If you make a character:** for parts the plugin does **not** move, avoid these bones. They are known to be resized, or belong to the parts of
the body the game shapes:

| Where | Bones |
| --- | --- |
| Neck | BM_Throat2, BM_L_Mastoid2, BM_R_Mastoid2, BM_L_NeckBack0, BM_L_NeckBack2, BM_R_NeckBack2 |
| Hips | BM_pelvisRearLo, BM_pelvisFront, BM_L_Pelvis |
| Thighs | BM_L_Quadriceps, BM_R_Quadriceps, BM_L_ThighInner, BM_R_ThighInner |

- The list isn't complete. Other bones named after a muscle are likely to behave the same way.
- [The guide](docs/MODELS.md#ears-mane-and-hair) uses the first three for the mane and side hair. That is fine: the plugin holds their size.
- The six [tail joints](docs/MODELS.md#tail-six-joints-from-the-hips-to-the-tip) aren't among the bones the game shapes.

## Facial expressions are unfinished

- The mouth doesn't move when your character talks, and some faces look a bit odd around the mouth.
- Winks with one eye, sad, surprised and hurt faces, and moods in cutscenes have hardly been tested.
- They only work on the characters this was made with.

**If they bother you:** switch **Expressions** off, or turn **Strength** down.

## The character floats in high heels

**What happens:** a character whose own shoes are hidden stands a little above the ground when the outfit has high heels.

**Until it is fixed:** choose an outfit with flat shoes.

## The game can crash while the log is on

**Only in 0.15.0-rc4, fixed in 0.15.0-rc5.** The game froze for a moment and closed, at any time while playing: a line in the log could get
longer than the space for it. Please update. If you can't, switch off **Addons > VicePhysics > Write the Log** in Kerosene.

## Tail, ears and hair react wrongly to turns and running

**In all versions up to 0.15.0-rc4, fixed in 0.15.0-rc5.** They stayed too stiff in turns, and in a run they could blow to the wrong side,
because the plugin misread the direction the character faces. Please update. If you had changed sliders because of this, try
**Reset to Normal** first.

## Limits, not bugs

- **No collision:** a tail can go through walls, furniture and other people. Wings too.
- **Tall ears and big heads** can stick out of a car's roof.
- **Some hats, masks and helmets** use the same bones as the ears and hair, and get pulled along.
- **Other gestures near the face** can set off the hand movement for eating and drinking a little.
- **Your own character** needs preparation, and its settings file hasn't been tried in the game yet: see
  [Will it work with my character?](README.md#will-it-work-with-my-character)
