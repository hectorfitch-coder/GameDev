# How the player's car drives

Code: `Core/CarHandling` (plain C++), called from `AVDSDestructibleVehicle::DriveOnTyres`. Traffic keeps its older, simpler tyres.

- **Steering** turns the front wheels. Full steering is limited by speed, so a held key asks for about 95% of the grip and no more. Keys are smoothed inside the car.
- **Tyres** grip in proportion to slip up to 6 degrees, then lose 17% in a full slide. Dry-road peak: car 1.0 g, SUV 0.9, van 0.8, bus and lorry 0.6. Rain and oil scale it. Grip rises 20% between 80 and 200 km/h.
- **Stability control** nudges the car towards the turn the front wheels ask for. It works within the grip there is.
- **Brakes:** S brakes, then reverses, up to about 45 km/h. Space locks the back wheels, for a slide that is caught again after you let go.
- **Acceleration and nitro** are the same as before.
- **Frame rate:** the forces are worked out in 4 ms steps within each frame, so the car drives the same from 20 to 120 fps.

Before this, steering was a twist of up to about 180 degrees a second on the whole body, and the front wheels only looked as if they turned. `vds.Handling 0` brings that back for comparison. The `aim` test bot always reckons with the new handling, so do not compare its scores with it off.

## Tests

- `tools/native-bench/test_car_handling.cpp`: old and new on a flat plane, without Unreal. Run by `build_and_run.ps1`.
- `-VDSHandlingTest` in the game (add `-nullrhi` for speed): the same manoeuvres with Unreal's physics at 30, 60 and 120 fps, as `[VDSHandling]` lines in the log.

## Borrowed ideas (no code copied)

- [Jolt Physics](https://github.com/jrouwe/JoltPhysics) (MIT): a tyre that peaks at a small angle and keeps 83% in a slide.
- [ArcadeCarPhysics](https://github.com/sergeymakeev/ArcadeCarPhysics) (MIT): steering limit by speed, downforce, grip returning gradually after the handbrake.
- [Car and Driver compact SUV test](https://news.yahoo.com/tech/comparison-test-2024-compact-suvs-134700326.html): 0.79 to 0.85 g, and 163 to 182 ft from 70 mph.
