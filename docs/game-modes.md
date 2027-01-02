# Game Modes: Design and Test Plan

Status: design agreed for building; nothing here is in a release yet. Free play (staging, then driving) stays as it is and stays the default.

## Why

The game has seven crash layouts but no goals: no end to a run, no target, no result. Published reviews and designer interviews of crash games
point to the same few lessons. Only rules and ideas are borrowed; no code, names, art or data from those games is used.

| Lesson | Source | What we do |
|---|---|---|
| Let the whole pile-up finish before scoring. *Danger Zone 2* ended runs when the player's car stopped, and its reviewer said that ruined the chain reactions. | [bit-tech](https://bit-tech.net/reviews/gaming/danger-zone-2-review/1/) | A run ends only when nothing is still crashing and no traffic is about to hit the wreck. |
| Retrying must be instant. Loading, prompts and a countdown made *Danger Zone* a poor score-chaser. | [TechRaptor](https://techraptor.net/content/danger-zone-review-meet-me-half-way) | `R` restarts from any point, results included. No countdown and no confirmation. |
| An explosion earned by wrecks gives the player a second decision. | [Burnout wiki](https://burnout.fandom.com/wiki/Burnout_3_Crash) | The blast, charged by wrecks and steered by the player. |
| Score multipliers push everyone to one route. *Burnout Revenge* dropped them so there were several ways to gold. | [GameSpot preview](https://www.gamespot.com/articles/burnout-revenge-crash-mode-preview/1100-6130816/) | Scores add up; nothing multiplies them. |
| A timed free-for-all, a "how many got past" mode and a limited-traffic puzzle feel different from each other. | [Game Informer interview](https://gameinformer.com/games/burnout_crash/b/xbox360/archive/2011/08/03/developer-interview-burnout-crash) | Rush Hour, Roadblock and Set Piece. |
| Missions that punish damage feel odd in a crash game. | [Traxion on BeamNG](https://traxion.gg/how-beamng-is-more-than-just-a-physics-sandbox/) | No mode asks the player to avoid damage. |
| Developers' own times make unfair medals. *Neon White* used recorded runs with added errors. | [Vice](https://www.vice.com/en/article/neon-whites-developers-being-too-good-at-their-own-game-caused-real-problems) | Medals are set from many automatic runs with random mistakes, never by guess. |
| Fine-grained scores make even a good run feel improvable. | [Game Developer on Trials Fusion](https://gamedeveloper.com/design/q-a-welcome-to-the-future---designing-i-trials-fusion-i-) | Scores count damage in pounds, not just pass or fail. |

## Shared rules

- **Wrecked:** a traffic vehicle whose damage in this run reaches `WreckRatio` or that loses a part. Each vehicle counts once.
- **Wrecked:** a vehicle counts as wrecked at 5% damage or its first lost part. Heavier ones hardly gain damage, so theirs is the damage that a car driven into one
  at 60 km/h does (`GetWreckRatio`), worked out from the damage rules themselves, so it follows them when they change.
- **Score:** damage value in pounds for traffic vehicles, plus `WreckBonus` for each one wrecked. The player's own car never scores.
  In Pile-Up each vehicle first wrecked within `BlastWindowSeconds` (2 s) of your own blast adds £25,000 more, shown on the results as the blast
  bonus, so that timing a blast counts for more than what piles in by itself. The amount and the window are first guesses, to be tuned.
- **Marked vehicle:** in Pile-Up one traffic vehicle carries a marker with its distance, and wrecking it in the run adds `TargetBonus`, once. It is never in the
  player's own lane, so driving straight on at full throttle rarely gets it, and each restart marks another one, so that no one route is always best.
  It is chosen among vehicles that the player can reach: undamaged, moving unless the layout's traffic is parked, ahead of the player, not behind a parked vehicle that stands across its lane, and in a junction layout due at the
  crossing between 0.6 and 1.6 times the player's own time to get there (1.5 s to react and pull away, then the distance at 60 km/h). Along the highway, one that the car could not catch in 10 s flat out on an empty road is not among them, and one coming the other way that would pass the player within 5 s is marked only if no other fits. If none fits, the nearest one ahead in another lane is marked.
  The bonus is 40% of the layout's bronze score, rounded to £5,000. Before the player is involved, another is marked if the marked vehicle is damaged or, off the junctions, left more than 10 m behind; the new one is ahead of where the player then is. Test drives: the `aim` driver steers for the marked vehicle, and the run's seed chooses which that is.
- **Involved:** traffic damage counts only once you have touched a vehicle, a drum or something you placed. A touch counts only if you have driven in
  this run (throttle, brake, reverse or nitro) or your car had moved more than 3 m before anything struck it, so a parked car that is run into wins nothing.
  Damage to your own car from a barrier,
  a pole or a hard landing does not count as touching, so a run in which you only wreck yourself ends as "No crash".
- **Clock:** game time, so slow motion never costs the player time and pausing stops it.
- **Run states:** Ready (driving, no crash yet), Live (after the first wreck), Finished. If nothing is wrecked within `CommitSeconds`, the run ends as "No crash".
- **Settled:** no new damage for `SettleSeconds`, no damaged vehicle moving faster than 2 m/s, and no undamaged vehicle within 150 m
  heading for a wreck in its path. `LiveCapSeconds` ends a run that never settles.
- **Blast:** every `WrecksPerBlast` wrecks earns one, up to `MaxBlastsHeld`. `B`, or X on a gamepad, sets it off at the player's car, wrecked or not.
  It throws the car up and towards where the player is steering, or forwards if not steering.
- **Screen:** during a run the left panel shows speed, damage, the engine and DLSS only, and the key bar goes after 12 s. The Controls page lists the keys.
- **Sounds:** a tick for each of the last five seconds to drive or to crash at all, and one each for a blast earned, the marked vehicle wrecked, and the result.
- **Results:** medal, score, gap to the next medal, best score, vehicles wrecked, blasts used and why the run ended. The wreck stays visible and the
  camera keeps working. `R` drives again; the screen also offers the next job, the setup and the job board.
- **Medals:** none, bronze, silver, gold, platinum. Best scores are kept per mode and layout.

## Modes

| Mode | Layouts | Goal | What the player decides | Ends when |
|---|---|---|---|---|
| **Pile-Up** | all seven | Most damage from one crash | Where and when to hit; when to blast | Settled, or 8 s with nothing happening and the player's car at a stand, or the cap |
| **Rush Hour** | Junction T-Bone, Slip-Road Merge | Most damage in 90 s | When to blast, and when to fetch a fresh car | Time is up: the car blasts once more by itself, then the wreck settles (8 s at most) |
| **Roadblock** | Junction T-Bone, Slip-Road Merge | Stop the traffic before eight vehicles get through | How to cover four lanes; blasts push wrecks into open lanes | Eight escapes, no moving undamaged traffic is left, or the same 8 s |
| **Set Piece** | Highway Pileup (15), Rush-Hour Gridlock (30) | Build a chain on a budget, then start it with one hit | What to place and where | As Pile-Up |

- **Rush Hour** and **Roadblock** need traffic that keeps coming, which only the two junction layouts have. In Rush Hour more keeps being sent (docs/highways.md section 4).
- **Rush Hour** scores crashes only within `ChainSeconds` (6 s, a first guess) of the player's last hit or blast, so parking in the traffic wins little.
  A hit is the first time the player drives into each vehicle, closing at 3 m/s or more and faster than it closes on them; being run into counts only if they were driving at 6 m/s or more, and nothing within 1.5 s of a shove does.
  A vehicle wrecked while nothing scores earns no blast and no wreck bonus later.
  **Fresh car:** once nothing scores, `B` uses a blast if one is held, and otherwise takes the player's car away and puts a new one at the start, as often as they like. One that hasn't met traffic can be changed after 10 s, or once it has driven off and stood for 2 s.
  If crashes still score when time runs out, so do the last blast and what follows; if not, they don't. `-VDSChainSeconds=` changes the time in test builds.
- **Roadblock** score adds `EscapeBonus` for each of the eight allowed escapes not used. The line is 60 m past the junction.
  An escape is an undamaged vehicle that was still short of the junction at the first wreck and later passes the line. One that goes round the
  loop counts again as a new vehicle.
  Nothing counts as an escape in the first 6 s after the first wreck; the HUD counts them down. A vehicle over the line in that time never counts.
  The 6 s and the limit of eight are first guesses, to be tuned.
- **Set Piece** starts in staging with 10 credits: car 1, SUV 1, van 2, bus 4, lorry 5, ramp 2, blockade 1, drums 3. Deleting something you placed
  refunds it; the layout's own vehicles cannot be deleted. Vehicles the player's car touches do not score, only the ones the chain reaches. No blast.
- In Set Piece the layout's traffic and any you placed stand still until you are involved, then drive off at their usual speed, so that nothing but you starts the chain.
- The goal is shown in one line while staging, and during a run until the first crash. The job board shows it too, with the best score,
  the medal scores and the extra aims.
- In the other modes staging is skipped: choosing the job, or `R`, puts the player straight in the car.

## How it is tested

1. **Rules** live in `Core/ChallengeRules`, plain C++17 without Unreal, tested in `tools/native-bench`.
2. **Automatic runs in Unreal:** `-VDSModeBot=<mode>,<layout>,<driver>,<runs>,<seed>` plays runs back to back, writes one CSV line for each, then exits.
   `-VDSModeBotClean` also saves a picture a second of each crash, without the driving display, in `Saved/TitleShots`: the title picture comes from these.
   Drivers: `idle` (does nothing), `aim` (as `human`, but steering for the marked vehicle, with a delay of at most 0.6 s; it changes lane through gaps and goes round what is in the way, and at a junction it waits until setting off will meet it, or in Rush Hour any moving vehicle, for 4 s at most; the choosing is in `Core/BotAim`), `flat` (full throttle, straight), `human` (random delay, steering error and blast delay), `noblast` (as `human`, never blasts), `stop` (full throttle, straight, then the handbrake from the first wreck on; `rushhour,tbone,stop,1,1` shows whether traffic keeps coming, with a log line for each vehicle sent).
   In Rush Hour they leave the T-Bone's side road flat out only at traffic they will meet, and otherwise slow down and turn along the road.
   From the crash on in Rush Hour, once across a junction without one, or when held up, `human`, `noblast` and `aim` follow the road (`FollowRoad` in `Core/BotAim`): in the lanes, after the nearest
   moving vehicle ahead, slowly if there is none, round wrecks by trying short routes ahead, and backing away when stuck against something. In the other modes they do so only before the crash, and `aim` not while it has a marked vehicle.
   In Rush Hour all but `idle` and `stop` take a fresh car when they can. The log says when scoring goes on and off.
   One launch can play several groups, separated by semicolons. Without rendering and with a fixed step it runs as fast as the PC allows,
   with the same game time in each frame (PowerShell needs the quotes):
   ```
   UnrealEditor-Cmd.exe <uproject> -game -nullrhi -nosound -unattended -nosplash -benchmark -fps=30 "-VDSModeBot=pileup,tbone,human,20,1;pileup,headon40,human,20,1"
   ```
   Physics steps at 60 Hz whatever the frame rate, but the cars push on it once a frame, so compare a few runs with a normal launch before
   trusting the scores; `-fps=60` is nearer to play and slower. The lines are in the log under `Saved/Logs`.
3. **Medals** come from those lines through `tools/playtest/fit_medals.py`: bronze at the median run of the `aim` driver where it has at least 20 runs, otherwise of `human`, silver at the 80th percentile,
   gold at the 95th, platinum 10% above the best run seen.

**Medals now: provisional, not fitted.** They are judged from one to three runs each, some made before the blast bonus, and scaled by the
number of vehicles where there were none. They stand until there are 20 runs per driver.

| Mode | Layout | Bronze | Silver | Gold | Platinum |
|---|---|---|---|---|---|
| Pile-Up | Junction T-Bone | £450k | £620k | £800k | £1.0m |
| Pile-Up | Slip-Road Merge | £450k | £620k | £800k | £1.0m |
| Pile-Up | Highway Pileup (15) | £200k | £300k | £400k | £550k |
| Pile-Up | Rush-Hour Gridlock (30) | £300k | £450k | £600k | £800k |
| Pile-Up | Head-On (40) | £80k | £130k | £190k | £280k |
| Pile-Up | Convoy (55) | £200k | £350k | £550k | £850k |
| Pile-Up | Stress (100) | £300k | £600k | £1.0m | £1.6m |
| Rush Hour | Junction T-Bone | £450k | £650k | £850k | £1.1m |
| Rush Hour | Slip-Road Merge | £450k | £650k | £850k | £1.1m |
| Roadblock | Junction T-Bone | £300k | £500k | £750k | £1.0m |
| Roadblock | Slip-Road Merge | £300k | £500k | £750k | £1.0m |
| Set Piece | Highway Pileup (15) | £100k | £150k | £220k | £300k |
| Set Piece | Rush-Hour Gridlock (30) | £350k | £500k | £650k | £850k |

A mode passes when all of these hold on each of its layouts, over at least 20 `human` runs:

| Check | Pass |
|---|---|
| Doing nothing wins nothing | `idle` never earns a medal |
| Skill matters | gold score is at least 1.5 times bronze |
| No single obvious answer | `flat` earns gold in under 10% of runs |
| Aiming pays, where a vehicle is marked | median `aim` score at least 15% above `flat` |
| The blast matters, where there is one | median `human` score at least 15% above `noblast` |
| Runs are short | median run 15 to 75 s; Rush Hour up to 105 s |
| Runs end properly | under 5% end at the cap |
| Restart is quick | under 2 s from `R` to driving on the laptop |

**Loop:** change one thing, run the bots, keep it only if a failing check improves and no passing check breaks. Stop when every mode passes and a fresh
review finds nothing Critical, High or Medium. Bots cannot judge fun, so people's feedback comes first whenever there is some.
