# Jobs, Points, Codes and Menus

Everything but driving is chosen in menus, and every mode works the same way: choose a job, set it up, drive, crash, see the results.
Agreed with Hector on 1 January 2027, with plain wording: no insurance jokes. Mock-up and plan: the project's `game-modes/ui-redesign` folder.

Built in steps. Steps 1 and 2 are plain C++ in `VDSDeformation/Core`, tested without Unreal.

## Jobs

A job is a mode on one road. There are eleven: Pile-Up on all seven layouts, Rush Hour on layouts 0 and 1, Set Piece on 2 and 3, in that order.
Free Drive is free play and is not a job. Roadblock is no longer offered; closing the road is an extra aim of Pile-Up at the two junctions.
`ChallengeMode` keeps its numbers, because saved best scores use them.

## Points

Each job gives 1 to 4 points for its best medal and 1 for each of three extra aims, so 77 in all. Aims are kept once met, in any run.
Nothing is locked. Points and aims, like medals, are only won at the standard speed and number of vehicles with the layout as shipped.

| Mode | Aim 1 | Aim 2 | Aim 3 |
|---|---|---|---|
| Pile-Up, layouts 0 and 1 | Wreck the marked vehicle | Wreck 15 vehicles | Close the road: a wreck in every lane |
| Pile-Up, layouts 2 to 6 | Wreck the marked vehicle | Wreck 10, 18, 8, 20, 30 vehicles | Catch 3 with one blast |
| Rush Hour | Wreck 25 vehicles | Use 3 cars or fewer, and win a medal | Keep one crash scoring for 20 s |
| Set Piece | Reach 8 vehicles with the chain | Finish with 3 credits unspent, and win a medal | Set off drums |

All numbers are first guesses, to be tuned with the medals. A run that ends as "No crash" meets no aim.

| Points | 0 | 6 | 12 | 24 | 40 | 60 | 77 |
|---|---|---|---|---|---|---|---|
| Rank | Learner | Bumper | Wrecker | Smasher | Demolisher | Crash Expert | Pileup Legend |

**Close the road:** when the run ends, each of the four lanes has a crashed vehicle standing across its middle 120 cm, no more than 60 m from the junction along the
road. Vehicles that get past are not counted: a pile-up can settle before any has had time to.

## Codes to beat

After a run at standard settings the results show a code of eight characters, such as `7KQ2-M9XD`. Typed in on another PC, it opens the same job with that
total to beat. No server or account.

- It holds the job (4 bits), the rules version (4), the score in whole pounds (24, so at most £16,777,215; more is given as that) and a check (8).
- Letters are Crockford's base 32: capitals and digits without I, L, O, U. Reading ignores case, spaces and dashes, and takes I and L as 1 and O as 0.
- The bits are mixed, so that similar scores give different codes. This stops slips and idle tinkering, not someone who reads the source.
- `JobRulesVersion` goes up whenever scoring, handling or a layout changes enough to make old totals unfair. A code with another version is read, but
  shown as from another version, with its total for information only.
- A wrong character is refused: the check must catch every single wrong character and every swap of two neighbours.

## Menu flow

Screens (`VDS::MenuScreen`): FirstStart, Title, Jobs, Setup, Build, Drive, Results, Pause, Options, EnterCode.

```
FirstStart > Drive (a rolling crash: Pile-Up, layout 2)
Title > Jobs > Setup > Build > Drive > Results > Drive again, the next job, or Jobs
      > Setup for Free Drive > Build > Drive
      > EnterCode > Setup of that job, with the total to beat
      > Options
Drive > Pause > Drive, Drive again, Setup, Options or Title
```

- Jobs can go straight to Drive with the last setup. Setup can skip Build, except in Set Piece, which always builds first.
- **Back** goes to the screen it was opened from: Options from Pause goes back to Pause. Back from Drive pauses. Back from Results goes to Jobs, or to Setup
  after Free Drive. Back from Title does nothing. Back from FirstStart does nothing.
- **Music** has three states: Menu, Driving (Drive), Results. Pause, and Options opened from it, count as Driving.
- **Moving between tiles:** a press picks the nearest tile in that direction. Among tiles whose centre lies that way, the one with the least
  distance along plus three times the distance across wins; tiles that overlap the current one across the direction come before any that don't. Disabled tiles are skipped.
  If there is none, the choice stays, and the menu may then step a selector left or right.

## Look

`VDSMenuStyle` holds every colour, the lettering (Barlow Condensed) and the pictures in `Content/UI`, which are packaged as loose files. Screens are laid
out on a page of 1280 by 720, scaled to fit. Positions, sizes and movement follow the mock-up; where its words are insurance jokes, these take over:
the results are headed "Results", the total is "Total", the three aims are "Extra aims", and there is no slogan, claim number, stamp or "Paid out".
A new best shows "New best". Panels slide in once, in 0.3 s, by position only. Menu movement can be set to Calm, which drops that.
No blur, no see-through panels over the 3D view except short banners.

## Screens

The menu is one Slate widget, `SVDSGameMenu`, made when a screen is shown and thrown away when driving. It takes all input while up, as `SVDSPauseMenu` does, and the
game is paused behind it, except in Build. `SVDSPauseMenu` stays for Graphics, Controls and Credits, opened from Options, in the new colours and lettering.

| Screen | Holds |
|---|---|
| **FirstStart** | "How much blood?": Off, Low, Full with a line on each; Low is chosen. Then a rolling crash: Pile-Up on layout 2, no other questions. Shown until it has been answered once. |
| **Title** | Logo. Next job (the cheapest point to win next), Job board, Free drive, Beat a code, Options, Quit. Rank, points and the bar to the next rank. |
| **Jobs** | Three tabs, a sign for each road with its medal and aims, and a panel with the goal, the four medal scores, the best score and the aims. Drive and Change setup. |
| **Setup** | Road, car, weather, time, amount of traffic, speed, camera, slow motion, as tiles. A panel says plainly whether medals count. |
| **Build** | Along the bottom: the eight objects with their prices, Turn, Undo, Drive. The rest of the screen is the road: a click or A places, right click or X takes away. |
| **Results** | The lines that make the total, the total, the medal, the next goal, points and rank, the aims, the code. Drive again, Next job, Change setup, Job board. |
| **Pause** | Resume, Drive again, Change setup, Options, Main menu; and at once, without a restart: camera, slow motion, weather, time. In Free drive also: runaway lorries, look around freely, save and load the scene, and replay. |
| **Options** | Gore, menu movement, people near the road, slow motion on impact, frame rate counter; volumes where the game has them; then Graphics (with Colours, Scenery and Crash effects), Controls, Credits. |
| **EnterCode** | Eight boxes filled by typing, or from a grid of the 32 characters by mouse or pad. Says at once if it is no code or from another version. |

- **Amount of traffic:** Quiet, Standard, Busy, Packed are 0.5, 1, 1.5 and 2.5 times the road's standard number; **speed:** Slow, Standard, Fast are 0.6, 1 and 1.5 times
  its standard speed, both rounded and limited as today. A saved choice that is none of these shows as the nearest.
- **Gore** is `vds.Gore`: 0 off, 1 low, 2 full, saved as a number. A saved "off" from before stays off; "on" becomes low.
- **Kept between downloads:** best scores, aims, the gore answer and menu movement are also written to `PileupLab/progress.txt` in the user's own settings
  folder (`%LOCALAPPDATA%` on Windows), and the better of the two copies counts. Scores from another `JobRulesVersion` are left out. Unattended runs leave it alone.
- **A total to beat**, from a code, shows in Setup, above the score while driving, and in the results as beaten or by how much not. It holds for that job until another is chosen.

## Keys

Driving keeps: steer, accelerate, brake, handbrake, nitro, blast or fresh car (B, X on a pad), look around, camera (C, Y on a pad), pause (Esc, P, Start) and restart (R). A car left on its side or roof for 1.5 s brings up a line that says how to start again, except in Rush Hour, which offers a fresh car.
Every other key that changed a setting is gone; the same choice is in a menu. F8 and F10 stay for DLSS, as they are in the published notes.

- **Pad:** the right stick looks around. In Build the left stick moves the pointer, A places, X takes away, the shoulder buttons turn the piece, and the D-pad moves along the tray.
- **Retry:** R, or A on the results, is driving again within 3 s, with no questions.
- Test runs (`-VDSModeBot`, `-VDSLayoutCheck`, `-VDSTrafficTest`, `-VDSAutoShowcase`, the speed test and replays) start as today, with no menu.
  `-VDSMenu=<screen>` opens one screen, for pictures and tests.
- `-VDSNoMenu` (and `-VDSPersonTest` and `-VDSHandlingTest`, which are also test runs) opens no menu: the game starts in staging, Enter drives and Esc pauses.
