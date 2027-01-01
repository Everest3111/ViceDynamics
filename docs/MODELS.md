# Making a character that moves

The plugin moves spare bones that the game's own body already has. In your character's skeleton you **move** them to where the
tail, ears and hair are (don't turn them) and weight the mesh to them. Without the plugin those parts are then simply stiff.

> **Easier:** the [VicePeds Continued Importer](https://github.com/Everest3111/VicePeds-Continued/blob/main/docs/IMPORTER.md) does this for tail, ears, hair, eyes and blinking, and writes the settings file. This page is for doing it by hand, and for facial expressions.

## Tail: six joints, from the hips to the tip

| Joint | Game bone | Tag | Sits under |
| --- | --- | --- | --- |
| 0 | HH_R_WaistFront_Reverse_Root | 48FD | BM_Stomach_R_low |
| 1 | Tuck_L_Tgt | AA0B | BM_Stomach_L_low |
| 2 | Tuck_R_Tgt | A729 | BM_Stomach_R_low |
| 3 | BM_Stomach_WeaponTuck | DFC5 | BM_Stomach_low |
| 4 | PH_DuffleDrop_SM | 400A | SKEL_Spine0 |
| 5 | HH_R_WaistFront_Reverse | 9FD3 | joint 0 |

- The plugin reads the tail's shape from the model. It starts when joint 0 is within 35 cm of SKEL_Pelvis, joint 5 is more than
  70 cm away from it, and each piece is 5 to 60 cm long. With a settings file 15 cm and pieces of 3 cm are enough.
- Fade the weights over about a third of a piece on either side of a joint. The tail's root is weighted to SKEL_Pelvis.
- Leave the holster bones `HH_R_WaistFront_Root`, `HH_R_WaistRear_Root` and `HH_L_WaistRear_Root` where the game has them.
  Gun bones hang under them, and animation can carry a gun out into the tail.
- Hidden in vehicles, the tail shrinks to a point inside the body. Where that is comes from [the settings file](#the-settings-file).

### Six more joints for a smoother tail

New in 0.15.0. For a long, strongly curved tail you can put one more joint into the middle of each piece. They are optional,
but it takes all six:

| In the middle of the piece after joint | Game bone | Tag |
| --- | --- | --- |
| 0 | BM_L_NeckBack0 | E28A |
| 1 | BM_L_Top_Breast | E300 |
| 2 | BM_R_Top_Breast | CB11 |
| 3 | PH_L_Breast | FDDA |
| 4 | PH_R_Breast | FD3A |
| 5 (up to the tip) | BM_pelvisRearLo | D543 |

- Each has to rest within 45 % of its piece's length from the middle. `ViceHook.log` then says `six more bones in between`.
- Four of these bones also carry the wings of the tested character, so a model can have one or the other.

## Ears, mane and hair

| Chain | Joint 0 | Joint 1 |
| --- | --- | --- |
| Left ear | EarJaw_L (BCA3) | EarRig_L_Side (C068) |
| Right ear | EarJaw_R (BCC9) | EarRig_R_Side (1C5B) |
| Mane, back hair | Ponytail_Root (3F59) | BM_Throat2 (1182) |
| Left side | BM_L_Mastoid2 (9EE1) | none |
| Right side | BM_R_Mastoid2 (4052) | none |
| Front lock (Lucia's place only) | EarRig_L_Top (5766) | EarRig_R_Top (7CE0) |

- Joint 0 goes where the ear or hair leaves the head, slightly inside the surface. It carries the piece up to joint 1; joint 1
  carries the rest up to the tip. At joint 0, fade into SKEL_Head.
- The plugin only moves them when they rest within 1 cm of the places it knows. For your own character those come from
  [the settings file](#the-settings-file).
- Some masks, balaclavas, beanies and motorbike helmets use these bones too. One of those, shown on the character, gets pulled along.

## Eyes: up to five bones

The game can't use your avatar's blend shapes, so eyes and lids hang on spare bones of the head too. Every one of them is optional: with
only the two eyeballs the eyes look around but don't blink.

| Bone | What hangs on it | What it does | Used for the tested characters |
| --- | --- | --- | --- |
| Left eyeball, right eyeball | Each eyeball, fully | **Turns** about its own place, so put it at the point the eye turns about | FB_Teeth_L_Incisor01_Top (EC39), FB_Teeth_R_Incisor01_Top (77AA) |
| Lids down | What moves down when the eyes shut | Slides | FB_Teeth_L_Canine01_Top (F3C2) |
| Lids up | What moves up when the eyes shut | Slides | FB_Teeth_R_Canine01_Top (EA62) |
| Lids along | The lids around the pupils | Slides a little with the look | FB_Teeth_L_Incisor11_Top (04BA) |

- One bone for the lids serves both eyes. It can stand anywhere, for example between them: it only slides.
- Take the weights from your avatar's own "eyes closed" shape: a point that moves half as far as the furthest one gets half the
  weight. The rest stays on SKEL_Head.
- A point's weights can't add up to more than 1. If the same points follow two bones, make the weights smaller and let the bones go
  further.
- These are the game's upper teeth. That works because your character doesn't show the game's own teeth.

## Facial expressions: bones for brows, cheeks and mouth

> Experimental, and new in 0.15.0. The `face` lines pass the tests outside the game. Nobody has tried them in the game with another
> character yet.

It works the same in Jason's and in Lucia's place. The game picks a mood, such as happy or hurt, and the plugin slides a few bones of the
face. The game can't use your avatar's blend shapes, so you give each part of the face a spare bone and say how far it goes.

You don't need every shape. **Brows and the two corners of the mouth are a good start: three bones.**

### The eight shapes

| Shape | What it does | Moods that use it |
| --- | --- | --- |
| `browdown` | Brows down | Angry, furious, disgusted, focused, smug, hurt |
| `browinner` | Inner ends of the brows up | Sad, scared, hurt, surprised, tired, excited, drunk, kissing |
| `browouter` | Outer ends of the brows up | Surprised, excited, kissing, scared, content |
| `smile` | Corners of the mouth up | Happy, excited, smug, content, drunk |
| `frown` | Corners of the mouth down | Sad, furious, disgusted, hurt, scared, angry, tired, kissing, focused |
| `cheeks` | Cheeks up | Happy, hurt, disgusted, excited, focused, content, furious |
| `nose` | Nose wrinkled | Furious, disgusted, hurt, angry, focused |
| `wide` | Eyes wide open | Surprised, scared, excited |

Half-shut and closed eyes come from the `lids` lines, so they need [the bones for the lids](#eyes-up-to-five-bones).

### Step by step

These steps are for Blender. Work on a copy of your model.

1. **Pick a bone for each part of the face.** These seven are the ones the two tested characters use:

   | Bone | Tag | For example |
   | --- | --- | --- |
   | FB_Teeth_R_Incisor11_Top | 8EBA | Both brows |
   | FB_L_MouthBag | 6F58 | Left corner of the mouth |
   | FB_R_MouthBag | CDE7 | Right corner of the mouth |
   | FB_Teeth_L_Incisor10_Top | FEF6 | Left cheek |
   | FB_Teeth_R_Incisor10_Top | 8A67 | Right cheek |
   | FB_Teeth_L_Canine00_Top | F251 | Nose |
   | FB_Teeth_R_Canine00_Top | E8F1 | Spare |

   Don't use the lower teeth (names ending in `_Bot`): they hang on the jaw, and the face goes crooked when the mouth opens. A bone that
   is already used for the eyes, ears or hair can't be used again.
2. **Move the bone** to the part it moves. Don't turn it. It only slides, so the exact spot doesn't matter.
3. **Measure the shape.** Switch on your avatar's blend shape, for example the smile, and find the point that moves furthest. How far it
   moves along x, y and z is what you write in the settings file.
4. **Paint the weights.** The furthest point gets the full weight, a point that moves half as far gets half, and so on down to nothing. Take
   that weight away from SKEL_Head. All weights of a point must still add up to 1.
5. **Do the left and the right side with a bone each** where they move apart, as the corners of the mouth do.
6. **Switch the blend shapes off again** before you export. The model has to be saved with its neutral face.
7. **Write the lines** into the [settings file](#the-settings-file): one for each bone and shape.

```
# the numbers are only an example
face browdown  8EBA  0 -0.13 0.12  0 0 -0.010
face browinner 8EBA  0 -0.13 0.12  0 0 0.012
face smile     6F58  0.03 -0.14 0.02  0.004 0.002 0.012
face frown     6F58  0.03 -0.14 0.02  0 0 -0.009
face smile     CDE7  -0.03 -0.14 0.02  -0.004 0.002 0.012
face frown     CDE7  -0.03 -0.14 0.02  0 0 -0.009
```

- After the shape come the bone's tag, its place (x y z, from SKEL_Head) and how far it goes at full strength (x y z). A bone has the same
  place in all of its lines.
- One bone can take part in several shapes, as the brows do here. The weights are then the same for all of them.
- 24 bones at most, and none may go further than 20 cm.

### Try it

1. Start the game and look in `ViceHook.log`:

   | It says | What it means |
   | --- | --- |
   | `a face for expressions found, from the character's own file: 3 bones` | It works |
   | `the face in the character's own file doesn't fit this model` | A bone is missing, used twice, or more than 1 cm from the place in the file |
   | `some lines make no sense and were left out` | A typing mistake in a line |

2. In the menu, open **Jason's Dynamics** or **Lucia's Dynamics**, then the face page, and go through the moods under **Mood**. A mood you pick stays until you set it
   back to **Automatic**.
3. Too strong or too weak? Turn **Strength**, or change the numbers in the file and restart the game.

**If something looks wrong:**

| What you see | What to do |
| --- | --- |
| The skin tears or gets a hard edge | Let the weights fade out more softly |
| A part moves the wrong way | Swap the sign of that number: x is the character's left, y backwards, z up |
| The face never changes | Check that **Expressions** is on and what the log says |
| The lips don't form the words | That isn't there yet, on any character. When somebody talks, the game moves the jaw |

## The settings file

> **New in 0.16.0-rc1:** lines for added parts, which the importer writes by itself. `group` has the part's five values and its name, `chain` a row of bones that belongs to a part,
> `around` a round shape the parts stay out of. `face` also takes whole expressions (`happy`, `angry`, `sad`, `surprised`, `relaxed`), and `shut happy 1` says how far one shuts the eyes.
> Write one of these by hand only if you know the importer's output: open a file it made to see them.
>
> It passes the tests outside the game and has been played with an avatar and a test dummy. The lines for the eyes and the face are new in 0.15.0.

A plain text file with your character's numbers, so you don't have to change the source: `mods\ViceDynamics\jason.txt` for the
character in Jason's place, `mods\ViceDynamics\lucia.txt` for the one in Lucia's. It is read once, when the game starts.

A new character, one you pick under **Custom Characters**, gets a file of its own in `mods\ViceDynamics\New Characters`, for example
`My Character.txt`. The name is up to you. The plugin uses the file whose places all fit the character's bones. It moves with
the menu settings under **Custom Characters' Dynamics**. Write `who lucia` for a body like Lucia's; without it, it counts as one like Jason's.

```
# the numbers are only an example
tail 0 0.12 0.05  0 1.20 -0.30  0.12 0.02
part ear  2 BCA3 C068  0.07 0.02 0.18  0.09 0.03 0.27  0.11 0.05 0.36  20 30
part ear  2 BCC9 1C5B  -0.07 0.02 0.18  -0.09 0.03 0.27  -0.11 0.05 0.36  20 30
part side 1 9EE1  0.09 0.03 0.05  0.12 0.05 -0.15  20 30
eye left  EC39  0.035 -0.07 0.10
eye right 77AA  -0.035 -0.07 0.10
lids down  F3C2  0 -0.10 0.10  0 0.004 -0.040
lids up    EA62  0 -0.10 0.10  0 -0.010 0.042
lids along 04BA  0 -0.10 0.10  0.016 0 0  -0.016 0 0  0 0 0.022  0 0 -0.028
face smile 6F58  0.03 -0.14 0.02  0.004 0.002 0.012
face smile CDE7  -0.03 -0.14 0.02  -0.004 0.002 0.012
```

| Line | What follows |
| --- | --- |
| `tail` | The first joint, the last joint (x y z each, from SKEL_Pelvis), then how far ahead of the first joint and above it the hidden tail goes |
| `part` | `ear`, `mane`, `side` or `lock`, the number of joints (1 or 2), their tags, the place of each joint, the tip (x y z each, from SKEL_Head), then how many degrees it may swing down and to the side |
| `eye` | `left` or `right`, the bone's tag, its place (x y z, from SKEL_Head) |
| `lids` | `down` or `up`, the tag, the place, then how far the bone goes to shut the eyes (x y z) |
| `lids along` | The tag, the place, then how far the bone goes when the eyes look left, right, up and down (x y z each) |
| `face` | [The shape](#the-eight-shapes), the tag, the place, then how far the bone goes for that shape (x y z) |

- All lengths are in metres: x to the character's left, y backwards, z up. They have to fit the model to within 1 cm.
- One `part` line for each ear and each piece of hair, eight at most. Leave out any `eye`, `lids` or `face` line you have no bone for. A line starting with `#` is a note.
- `ViceHook.log` says what was read: `Jason's own file: a tail, 3 parts of ears and hair, eyes, a face`.
  For a new character it also says when the file fits: `another character: moves with the custom characters' settings, on a body like Jason's, its own file: My Character`.

"Left" is the character's own left. Tags are the bones' numbers in hexadecimal.
