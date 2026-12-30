# Architecture — Vehicle Destruction Sandbox

## Design Principles

1. **Unreal Engine 5.9 native first (WebGPU / DX11 aligned):** Build on UE 5.9's built-in simulation stack (`Chaos Vehicles`, `Chaos Modular Vehicles`, `Chaos Destruction`, `Mass Entity`, `Niagara`, `MetaSounds`, `Enhanced Input`, `Unreal Replay System`). Primary renderer targets **Mobile/WebGPU** with **DX11** defaults in `Config/DefaultEngine.ini` (no Nanite/VSM/RT); Desktop RTX `DX12 / SM6 / Lumen / Nanite` overrides remain commented in the same file. Third-party Wasm plugins must include C++ source code for Emscripten `6.0.10`, and runtime JSON scenarios (`VDSScenarioEditor`) allow unlimited new crash setups without recompiling C++.
2. **Engine-independent core where testable:** The plastic deformation lattice, chain-reaction scorer, scenario data model, and 3-tier LOD traffic controller live under `Source/VDSDeformation/{Public,Private}/Core/` with **zero Unreal header dependencies**, enabling automated unit testing and native C++17 benchmarking without launching the Editor.
3. **Transport-agnostic delivery boundary:** The game simulation emits structured telemetry and accepts JSON command envelopes (`VDS::CommandEnvelope`). Primary delivery is **UE 5.9 Native WebAssembly + WebGPU** (multi-threaded Chaos Physics in the browser, hosted free as static files with COOP/COEP headers); optional **Pixel Streaming (WebRTC)** remains decoupled behind the same envelope.
4. **Content safety guardrail:** Strictly fictional closed-course highway environments. **No human injury or fatality models, metrics, or visuals exist anywhere in the data model or scoring pipeline.** All outcomes are measured solely as fictional property damage, structural deformation, detached components, and chain-reaction combo multipliers.

## Four Core Gameplay Phases

```mermaid
flowchart LR
    Setup["1. Scenario Setup\n(Editor, Vehicles, Weather, Save/Load)"] --> Drive["2. Driving\n(1P/3P/Exterior, KB/Mouse/Pad)"]
    Drive --> Sim["3. Physics Simulation\n(Dynamic Collisions, Crumple, Debris, Free Cam)"]
    Sim --> Replay["4. Results & Replay\n(Property Damage, Combos, Slow-Mo, Scrubbing)"]
    Replay -->|"Instant Reset"| Setup
    Replay -->|"Retry Immediately"| Drive
```

1. **Scenario Setup (`VDSScenarioEditor`)**
   - Fictional closed-course highway presets: `Straightaway`, `CurvedInterchange`, `TunnelExit`, `TollPlazaMerge`.
   - Runtime placement, repositioning, rotation, initial velocity, and AI-vs-Player toggling for vehicles and props (`ConcreteBarrier`, `WaterBarrel`, `OverheadGantry`, `TrafficCone`).
   - Vehicle categories: `Car`, `SUV`, `Van`, `Bus`, `Lorry`.
   - Environmental conditions: weather (`Clear`, `Overcast`, `Rain`, `Fog`), time of day, road friction multiplier.
   - JSON save, load, snapshot capture, and instant reset.
2. **Driving (`VDSVehicles`)**
   - Player possesses any selected vehicle with Enhanced Input bindings for keyboard, mouse, and gamepad.
   - Cameras: First-Person (cabin), Third-Person (chase spring arm), Exterior (orbit/hood/wheel rig).
   - Physically tuned suspension, mass distribution, and grip scaling from scenario friction.
3. **Physics Simulation (`VDSDeformation` + Chaos)**
   - Dynamic collisions, chain reactions, plastic crumpling, detachable panels/wheels, glass shatter, and pooled debris.
   - Free spectator camera switchable at any instant without pausing simulation.
4. **Results & Replay (`VDSReplay` + `VDSCore`)**
   - Fictional property-damage value (`£`/credits fictional valuation), percentage structural damage per vehicle, detached parts count, glass panes shattered, active cascade combo window (`2.5 s`), and multiplier.
   - `DemoNetDriver` recording, playback, pause, slow-motion time dilation, timeline scrubbing, camera angle switching, and instant scenario reset.

## Hybrid Vehicle Destruction Architecture

Full tetrahedral/node-beam soft-body simulation per vehicle does not scale gracefully to 50–100 concurrent vehicles inside UE 5.9 alongside Lumen, Nanite, and Chaos Destruction. We adopt a **three-layer hybrid rigid-body + plastic lattice** architecture:

| Layer | Technology | Responsibility |
|---|---|---|
| **1. Rigid Body & Breakable Joints** | **Chaos Modular Vehicles** (Cluster Unions + breakable constraints) + Chaos Destruction | Vehicle chassis motion, weight transfer, suspension, two-way environmental interaction, and physical detachment of doors, bonnet/hood, bumpers, and wheels once joint impulse thresholds break. |
| **2. Permanent Plastic Crumpling** | **`VDS::DeformationLattice`** (pure C++17 `4×3×6` 3D lattice) → **`RealtimeMeshComponent` (MIT Core)** | Captures impact point/direction/impulse in local space; applies **radial falloff**, **zone stiffness** (soft front/rear crumple zones, stiff A/B/C pillars & passenger cell, rigid chassis rails), **strain hardening** (progressive resistance approaching max crush depth), and **volume-conserving lateral bulge**. Evaluates trilinear vertex displacements only when dirty, feeding deformed vertex buffers to RMC (and optionally updated simplified collision bounds). |
| **3. Secondary Destruction & VFX** | **Chaos Destruction** Geometry Collections + **Niagara** + **MetaSounds** | Shattering windscreens/side/rear windows, persistent pooled debris chunks, sparks, dust, smoke plumes, and procedural impact/metal-groan/glass audio. |

### Vehicle Category Presets (`VDS::DeformationLattice`)

| Category | Dimensions `(W × H × L m)` | Mass `(kg)` | Base Fictional Value | Crumple Profile |
|---|---|---|---|---|
| `Car` | `1.85 × 1.45 × 4.50` | `1,450` | `28,000` | Soft front/rear zones, stiff centre cell |
| `SUV` | `2.05 × 1.80 × 4.90` | `2,250` | `46,000` | Higher bumper plane, reinforced chassis rails |
| `Van` | `2.10 × 2.35 × 5.60` | `2,900` | `42,000` | Flat short nose, long cargo rear |
| `Bus` | `2.55 × 3.20 × 12.00` | `12,500` | `185,000` | Heavy frame, high momentum transfer |
| `Lorry` | `2.55 × 3.70 × 16.50` | `22,000` | `240,000` | Cab crumple zone, rigid heavy trailer mass |

## 3-Tier Physics & Deformation LOD (10 → 100 Vehicles)

To progress from **10 → 25 → 50 → 100 vehicles** cleanly:

- **Tier 0 (Active / Hero Collision):** Player vehicle + any vehicle involved in an impact within the active window or close to camera. Full Chaos Modular Vehicle physics + full `4×3×6` deformation lattice + dirty-vertex mesh update + detachable panels/glass/Niagara debris.
- **Tier 1 (Mid-field / Cooling):** Vehicles near the player/cascade but not actively deforming this frame. Simplified Chaos kinematics + coarse/throttled lattice updates + reduced debris rate.
- **Tier 2 (Mass Entity Traffic):** Distant cruising highway traffic managed kinematically (in UE 5.9, via **Mass Entity** fragments). Immediately **promoted to Tier 0** when distance drops below threshold or an incoming impulse hits their bounding volume.

## UE 5.9 Module Dependency Graph

```mermaid
flowchart TD
    Core["VDSCore\n(Types, Enums, Command Envelope)"]
    Deform["VDSDeformation\n(Pure C++17 Core + UVDSDeformationComponent)"]
    Vehicles["VDSVehicles\n(Chaos Vehicle Pawn, Cameras, AI Controller)"]
    Editor["VDSScenarioEditor\n(Runtime Scenario Subsystem & JSON Save/Load)"]
    Replay["VDSReplay\n(DemoNetDriver, Slow-Mo, Scrubbing)"]

    Deform --> Core
    Vehicles --> Core
    Vehicles --> Deform
    Editor --> Core
    Editor --> Vehicles
    Editor --> Deform
    Replay --> Core
```
