# Bigger Highways, Layout Settings and Layout Rules

Status: design for building. Three wishes from the owner: maps as big as real highways; a speed and a number of vehicles chosen for each layout;
and layouts that make sense (no ramp facing the wrong way, ramps on the ground).

## 1. The road

- **Length:** 6 km, straight. The present 600 m stretch, X -9000 to 51000 cm, stays where it is, with the same collision box and coordinates, so
  the junctions and hero starts do not move. The road goes on for 1.8 km behind it (to X = -189000) and 3.6 km ahead (to X = 411000).
- **Two carriageways.** The present road becomes the near carriageway: four lanes towards +X, driving on the left. The barrier at
  Y = 1000 to 1090 becomes the central barrier. A second carriageway of the same width, for traffic towards -X, lies from Y = 1090 to 3090, centred on
  Y = 2090. Its outer barrier is at Y = 3090 to 3180, with the footway, lamps and person-only collider that used to be behind the Y = 1000 barrier.
  All of it fits inside the bank at Y = 4500.
- **Why these sizes:** the UK standard for widening existing motorways gives lanes of 3.65 to 3.70 m, a 3.30 m hard shoulder and a 4.50 m central
  reserve, and allows at most four main lanes each way ([CD 127, table E/1.4 and clause 2.15](https://standardsforhighways.co.uk/tses/attachments/10442706-b592-42c8-85f8-2a0c779a8e37);
  the copy read is marked superseded). Our 3.6 m lanes are close enough not to move every layout for.
  Footbridges and gantries need 5.7 m of headroom there; ours have over 6.8 m.
- **Both ends** are closed by a concrete barrier across each carriageway with a solid box, so nothing drives off the world.
- **Along the road:** gantries every 600 m, footbridges about every 600 to 700 m (one stays at X = 17600; those at 2600 and 9600 go), lamp columns every
  44 m on both outer sides, marker posts every 100 m, dashes, kerbs and railings as now. The ten gantry spotlights become a pool that follows
  the camera and sits at the nearest lamp columns.
- **City:** the present buildings stay near the start. Buildings that would stand on the longer road move beyond its ends. Two smaller groups stand further along.
  `vds.CityDetail` sets what the towers cost, from the next layout build or restart: 2 draws them in full; 1, the default, builds no tower of over 6,000 pieces, stops drawing small parts
  at a distance (under about 5 pixels, and the walls at 500 m, whatever the view distance setting), puts a box for each tower beyond that (with
  the wall from `tools/unreal/import_scenery.py`, its windows lit from dusk, or plain without it), turns off most of their shadows and builds three towers a side in each further group;
  0 builds none.
  `vds.CityTrim` (default 3) saves more in the cheap city, on DirectX 11 only, as Lumen's rays would find what is missing. 1 leaves out the towers' back walls, except on
  towers that cast a shadow; they show as holes only to a camera flown behind them. 2 draws the second row of towers as boxes: plainer from 300 m, about 4 ms a frame less on a laptop. Boxes casting the near towers' shadows were tried
  and dropped: they put the whole junction in shade at golden hour and saved next to nothing. In test builds `vds.SceneryReport 1` lists each instanced mesh's triangles, and `vds.HideScenery` hides them by name.
  By day the towers' own windows have more rooms unlit (at least 0.97 at noon, 0.90 at golden hour, 0.60 at dusk) and are less bright (0.02 by day
  and at dusk, and 0.03 at midnight, of what they came with, times `vds.WindowGlow`, set in stops), and the boxes' windows are dimmed too.
- **Signs:** the gantry boards name invented places, with distances in km to match the gantry's place on the road. The exit is on the board at the
  driver's left.
- **Roadside:** the breakable lamp posts and barrels stand next to the barriers, clear of the edge lines and the hard shoulder's traffic.
- **Cost:** one mesh component for each 600 m stretch, so stretches out of view are not drawn. Small parts (railing posts, kerb seams, marker posts)
  stop drawing at a distance. Road collision is one box per 600 m; barriers and banks may use one long box for each extension.

Curves are not in this version: traffic steers along a straight lane and the barriers are straight boxes.

## 2. Which way traffic drives

One rule in `Core/TrafficLayout`, used by traffic, ramps, props, placing and the tests: for a layout and a place, the heading of its traffic.

| Place | Heading |
|---|---|
| Near carriageway, layouts 0 to 3 (T-Bone, Slip-Road, Pile-up, Gridlock) | 0 degrees in all four lanes |
| Near carriageway, Head-On and Stress | lanes 0 and 1: 0; lanes 2 and 3: 180 |
| Near carriageway, Convoy | lanes 0 to 2: 0; lane 3: 180 |
| Far carriageway | 180 |
| T-Bone side road; slip road | 90; 15 |

The three layouts with oncoming lanes are a **contraflow**: the far carriageway is closed for works, so its traffic uses this one, as happens on real
motorways. They get a solid yellow line between the two directions and a works barrier across the far carriageway in view of the start.
In Head-On, lane 0 comes up from behind the player, so that it runs into a crash instead of driving away from it.

## 3. Rules every layout must meet

Checked for every layout, for vehicle numbers from the lowest to the highest, at the lowest, standard and highest speeds:

1. The layout has exactly the chosen number of traffic vehicles, plus the player's car.
2. Every moving vehicle faces the way its lane drives. No lane has traffic in both directions. Only the two jackknifed convoy lorries stand across the road.
3. Nothing overlaps anything else at the start, using real vehicle sizes, and everything is on the road and at least 20 m from its ends.
4. The low end of every ramp faces the traffic that reaches it. Yaw is 0 in a +X lane and 180 in a -X lane.
5. No moving traffic starts behind a blockade, drums, a ramp or a parked vehicle in its path, so no crash starts without the player. The convoy's two
   jackknifed lorries therefore block lanes 0 to 2 and leave the oncoming lane 3 clear. A lorry too long to stand square between
   the barrier and lane 3 is angled.
   In the three contraflow layouts the drums stand on the hard shoulders, on alternate sides at Y = -870 and 870: out of every lane, clear of the
   barriers, and near enough for sliding wrecks to set off. Roadside barrels, posts and people keep clear of them. The convoy's first drum
   stands a few metres short of its design place, where the first jackknifed lorry reaches across the shoulder.
   Ramps in an oncoming lane are the exception: that traffic is meant to jump.
6. The player's own lane is clear from the start to the first ramp. In the contraflow layouts, drums stand at least 6 m from any ramp.
7. At the standard settings every layout looks as it did before, apart from the corrections above. Old and new output are compared.

## 4. Speed and number of vehicles for each layout

- **Speed** means the real speed of the layout's fastest traffic. Slower rows keep their share of it. Before, one global setting was multiplied by a hidden
  factor, so 94 km/h was shown while junction traffic drove at 70.
- **Vehicles** means other vehicles, not counting the player's.

| Layout | Standard speed | Standard vehicles |
|---|---|---|
| Junction T-Bone | 70 km/h | 24 |
| Slip-Road Merge | 70 km/h | 24 |
| Highway Pile-up | 70 km/h | 14 |
| Rush-Hour Gridlock | 45 km/h | 29 |
| Head-On Contraflow | 95 km/h | 39 |
| Mega Convoy and Ramps | 95 km/h | 54 |
| Stress Pile-up | 90 km/h | 99 |

- **Range:** 20 to 160 km/h in steps of 5; 5 to 150 vehicles, stepping through multiples of 5 and the standard number.
- **More vehicles** make longer lines, never tighter ones. **Higher speed** stretches the spacing in proportion above the standard speed; lower speed does not
  shrink it. Junction traffic goes round a loop whose length follows from the vehicles in a lane, their spacing and the present gap.
- **Rush Hour's traffic** keeps coming. Once the player is on the main road or in the crash, it is sent after them instead of going round the loop:
  - **Where from:** 220 m behind the player, or ahead when the player is about as fast or faster, in a lane with no wreck in the way. If there is none, nearer (down to 120 m), and past a long pile further (up to 400 m).
  - **Speed:** it nears the player at 8 m/s or more, from behind at its usual speed or faster, from ahead at half its usual speed or more.
  - **How often:** every 2 s at most, while fewer than six are on the way.
  - **Which:** one already on that side that only keeps its distance changes speed. Else one the player has left behind is moved, or a new one is made: up to 12 more than the layout has, then in place of old wrecks out of view or 200 m off.
    With all wrecks in view, 12 more are made, and after that the furthest wreck goes.
  - **Blocked lanes:** when old wrecks block all four lanes, those 30 m or more off and out of view, or 200 m or more off, are taken out of one lane. Nothing the player placed is ever taken away.
  - **Fresh car:** it starts where the first one did, far behind the traffic sent after that one. So up to eight vehicles are put back, one a frame, where the layout has its traffic at the start,
    those first that reach the junction about when the player does (3.5 s). Places with less than 35 m of room, or with an old wreck between them and the junction, are left out. The picture comes in from black over half a second meanwhile. Vehicles already on their way count towards the eight.
    Until the car is on the main road, more come from 120 m behind it, up to 14 on the way at once, so that a player who waits has traffic too.
    With few or slow vehicles the gaps are longer: with 12 at 40 km/h on the slip road, 11 s for a player who waits (calculated, not measured in the game).
  - What a wreck scored stays; its injuries leave the injury panel. Within 120 m of the road's west end none can come from behind. The rule is in `Core/TrafficFeed`.
- **Free play on the motorway** (Highway Pile-up and Rush-Hour Gridlock, where all four lanes go one way) has traffic that keeps coming too, and that looks where it is going:
  - **Sending:** as in Rush Hour, but from 400 m when it comes from ahead, every 1.25 s at most, into a lane that is also open just past the player if there is one.
  - **How many** goes by the View distance setting, because each car in view costs (`vds.HighwayTrafficLevel` overrides it):

    | | Low | Medium | High and above |
    |---|---|---|---|
    | On the way at once | 4, and a car that queues counts as one | 6, and a car that queues counts as half | 8 |
    | Added to the layout's own | none | 3, and 3 more once wrecks can't go | 6, and up to 40 in all once wrecks can't go |
    | Come up from behind from | 140 m | 180 m | 220 m |
    A queued car that could be used again (below) doesn't count.
  - **Used again first:** traffic left more than 50 m behind and out of view for 2 s, or 220 m behind even in view (150 m on Low). When there is no room for a new one, also one that has stood for 10 s, 25 m or more off and out of view.
    A wreck goes only out of view and 80 m off (30 m when there is no other way), or 200 m off.
  - **Distance:** each keeps a speed from which it can still stop behind what is ahead of it: 4 m short of a vehicle, 14 m short of a wreck or object. In the wet it allows for less grip.
  - **Lanes:** one held up changes to a lane that lets it go faster, if nobody there has to brake hard for it. If every lane is blocked they queue, and go on when there is room.
    Buses and lorries turn slowly, so they look for another lane 45 m sooner, and change only at 8 m/s or more with 45 m in hand. One that has had to stop behind a wreck stays there.
  - **Late drivers:** 15% of them (`vds.LateDrivers`) see a wreck or the queue behind it only at a third of their braking distance, and join the crash. They see ramps, barriers and drums in time.
  - **Open lanes:** the layouts' own barriers and drums are moved into one closed lane on Gridlock and to the roadside on Pile-up, because they shut three lanes out of four. None does that to a player whose car is undamaged.
  - **Runaway lorries**, and vehicles the player placed facing the traffic or on the far side, stop for nothing, as before. At the end of the road the rest queue instead of going round.
  - `vds.HighwayTraffic 0` switches it off. Test runs leave it off unless it is 2. Modes with a goal don't use it. The contraflow layouts don't have it yet.
  - The rules are in `Core/TrafficFlow` and `GetHighwayFeedRules`.
- **Kept for each layout** in the player settings, and used whenever that layout is loaded.
- **Where:** the Traffic and Speed tiles of the setup screen (docs/menus.md), for the road chosen there. Objects the player placed stay when the number changes.
- Labels lose their numbers: "Highway pile-up", not "Highway pileup (15)".
- **Best scores and medals** count only at the standard speed and number. Otherwise the results say "Custom settings: no medal or best score".
- **Test runs** always use standard settings unless `-VDSLayoutSpeed=<km/h>` or `-VDSLayoutVehicles=<n>` is given.

## 5. Traffic that reaches the end

An undamaged vehicle within 50 m of the end it is driving towards goes back to the start of its lane if that place is clear and neither place
is within 300 m of the player. If not, it stops short of the end, and goes back once that is allowed. Others in its lane queue behind it, each a
gap short of where the one in front comes to rest. Junction layouts keep their own loop, which takes traffic before it gets that far.

## 6. Placing objects

- Ramps, blockades, drums and vehicles always go on the road surface. The aim ignores vehicles and props, so an object goes on the road under the
  pointer, not on a car roof. A place off the road moves to the nearest edge where the object fits.
- Props are created without Unreal's overlap adjustment. It probably lifted ramps by about 60 cm, because the default box overlaps the road before the ramp's own shape exists.
- The heading starts as that lane's traffic direction. The player's rotation is added to it, so a ramp is right without turning and can still be turned.
- After a rebuild the layout keeps clear of placed objects. A prop with no free place left is left out, and the player's vehicle moves along its lane
  if something stands where it starts.
- A place already taken is refused with a message, and costs nothing in Set Piece.
- A vehicle placed on a side or slip road stays parked.

## 7. Traffic on the far carriageway

Cars passing the other way, so that the far side is not an empty road. They are scenery: they never count as vehicles, score or start a crash.

- **Where:** the four layouts that are not a contraflow. In a contraflow the far carriageway is closed, so there is none.
- **Number:** `vds.FarTraffic`, off by default, at most 60. 40 cost about 550 draw calls a frame on a laptop without an RTX card. Applied at the next layout build. Spread over the four lanes.
- **Speed:** towards -X, 88 km/h in the lane nearest the verge, then 100, 110 and 118 towards the central barrier, each car within 4% of its lane's.
- **Following:** a car keeps at least 1.5 s behind the one in front and brakes at up to 7 m/s2. It stops 8 m short of a wreck, a vehicle, a prop or a large piece of
  debris in its lane, and drives on when the lane clears. It halts at once only for something that appears ahead too close to brake for.
  If something comes in alongside it, it makes a crash stop at 28 m/s2 and waits there until the thing has gone.
- **Faster and oncoming traffic:** far cars within 25 m ahead of a faster or an oncoming cruising vehicle in their lane are taken off, and come back later at the edge of the window,
  so that it does not drive through them.
- **Window:** the cars stay within 900 m of the camera and the road's ends. One that leaves the window comes back at the other edge, if there is a clear 60 m there. At the road's ends they go, and come in, 5 m short of the barrier.
- **Drawn** as instances of the same static meshes as undamaged traffic, taken from up to 10 different traffic cars of the layout, with their colours.
  One transform update for each component and frame. The wheels turn with the distance driven. No far traffic if those cars have no shared meshes to take. Glass whose material is not marked for instanced meshes is left out; if the body's or a wheel's is not, so is the whole car.
- **Solid when it matters:** while the player's vehicle, or a damaged or stopped one, is on the far side, six far cars near it get a solid box each,
  the player's nearest first. Otherwise they have no collision.
- **Lights:** front and rear lamps glow at dusk and midnight.
- **Cost:** `vds.FarTrafficLooks` (default 4) is how many kinds of car there are; `vds.FarTrafficExtras` adds their glass (1) and motion vectors (2), both off by default.
- **Time** is game time: slow motion and pause apply, and nothing moves in staging. There, a car that something is put on is hidden until it is clear.

## 8. Checks

1. `tools/native-bench`: the rules in section 3, as native tests.
2. In Unreal, `-VDSLayoutCheck` builds every layout at the lowest, standard and highest number, logs one PASS or FAIL line each, and exits. It checks the spawned
   actors: number, heading against the lane rule, overlaps, ramp height within 1 cm of the road and ramp pitch and roll within 1 degree. It also
   places one ramp in each lane through the same code the player uses, once on open road and once aiming at a car.
3. Bot runs on the old and new road at standard settings, then the medals.
