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

**Close the road:** when the run ends, each of the four lanes has a standing wreck across its middle 180 cm, no more than 60 m from the junction along the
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
- **Music** has three states: Menu, Driving (Drive), Results. Pause, and Options opened from it, keep what was playing.
- **Moving between tiles:** a press picks the nearest tile in that direction. Among tiles whose centre lies that way, the one with the least
  distance along plus three times the distance across wins; tiles that overlap the current one across the direction come before any that don't. Disabled tiles are skipped.
  If there is none, the choice stays, and the menu may then step a selector left or right.
