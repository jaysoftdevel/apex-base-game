# Apex Relay

## Glassport at night

Follow the black 17 Spar from the M2 through West Quayside to Glassport Stadium as the last daylight fades in heavy rain.

[![The 17 Spar on Glassport Beltway beside the turquoise and red lights of Glassport Stadium](showcase/glassport-stadium-showcase.webp)](showcase/glassport-stadium-showcase.webp)

| M2 East–West Motorway · Westbank | West Quayside · Exchange |
|:---:|:---:|
| [![The 17 Spar passing motorway traffic at 193 km/h, with headlights reflected on the wet road](showcase/m2-westbank-showcase.webp)](showcase/m2-westbank-showcase.webp) | [![The 17 Spar braking at a blue-lit junction beneath the interchange](showcase/west-quayside-showcase.webp)](showcase/west-quayside-showcase.webp) |

*Max preset · 2048 × 1152 · Color-graded screenshots with the original HUD*

Open any image at full size or compare the original captures from [Glassport Stadium](showcase/glassport-stadium.webp), [Westbank](showcase/m2-westbank.webp) and [West Quayside](showcase/west-quayside.webp).

## Build the game

This workspace contains Apex Relay, organized into separately versioned source components. Rendering and physics use JSD Game Engine 0.5.178 with Apex Relay's rendering updates. `ENGINE_REVISION` records the [upstream engine baseline](https://github.com/jaysoftdevel/3d-engine/commit/5910437dddf630e127549ed50f0a59d6b9dfc7e3).

See [START-HERE.md](START-HERE.md) for unpacking the four source archives, building a combined release, cleaning each component, and bringing over local edits.

## Engine sound, nitrous and paint in 0.2.10

Each player car has a [tunable exhaust and default body color](VEHICLES.md#engine-sound-and-default-paint) in its stats file. Listen for the valve opening when nitrous engages, the sustained rush under load and the short release when you lift. The offline preview tool can play the same acceleration twice with nitrous on the second pass.

## Vehicle packaging and damage in 0.2.9

Run `python3 -B tools/zip_vehicles.py` before distributing cars. Each player ZIP now requires the matching `.stats.json`. The packer also [updates existing archives](VEHICLES.md#player-car-stats) when you tune a car without unpacking its GLB.

Damage affects engine sound, power delivery and steering on the player car, rivals and moving traffic. See the [vehicle guide](VEHICLES.md#vehicle-condition) for a repeatable audio comparison.

## Player car stats and engine sound in 0.2.8

Each of the nine player cars has a [stats file](car-assets/assets/vehicles/player/) for its engine, transmission, drive layout, chassis and suspension upgrades. Edit the matching `.stats.json` and rebuild. The [vehicle guide](VEHICLES.md#player-car-stats) explains units, validation and how to render a five-second engine sample per car.

The game synthesizes the engine and induction sound from the compiled vehicle configuration, RPM, throttle, load, boost and gear changes. The same model data drives the garage, workshop and vehicle simulation.

## Lighting performance in 0.2.7

Minimal and Performance spend less time lighting the road behind distant traffic. You can still see the bulbs on distant cars, streetlights and tunnel fixtures. Their light on the pavement fades sooner, with a tighter range when frame times stay high. Player headlights retain their beam settings.

- **Minimal** skips individual tyre shadows on traffic, light shafts from streetlamps and accent lighting along pedestrian paths. It keeps a simple shadow under nearby vehicles.
- **Performance** turns off sun shadow maps and screen-space ambient occlusion on hardware where those passes were active. Close traffic retains soft shadows underneath and brief tyre contact shading. Expect less shading around corners and beneath structures.
- Both presets use fewer secondary lights around houses, monuments and the airport. High, Max and Custom retain their existing lighting and shadow budgets. This patch leaves resolution, world draw distances and texture detail unchanged.

## High and Max performance in 0.2.6

High and Max keep their existing view and streaming distances, texture resolution, mesh detail, vegetation transitions, shadows, reflections, light ranges and post-processing. The adaptive scene controller remains limited to Minimal and Performance.

- The city renderer checks groups of objects before scheduling work. It keeps separate records for shadow casters, reflection contributors, streamed meshes and objects with a previous detail level. It also checks horizontal distance so tall façades keep their trim.
- Street and tunnel lamps inherit the camera planes already checked for the group. The renderer checks each light volume independently of its visible bulb, so a lamp outside the frame can still light the road.
- On dense light grids, adjacent screen tiles can share the same ordered list of lights. This reduces CPU writes and GPU uploads while preserving the original tile coverage and accumulation order.
- Vehicles reuse draw preparation across pieces of a single uploaded mesh. Every piece retains its own submission, including transparent glass. Damage projections are reused only when the model and contact data match.
- The mixer computes the fixed playback rates for rolling, gravel, spray, brake, skid and scrape sounds when the audio device is configured. Pitch, voice count, filtering and synthesis stay live.

## Adaptive scene detail in 0.2.5

Minimal and Performance now adjust distant scenery while driving. The game uses completed CPU and GPU timings when available and elapsed frame time as a fallback. It responds to sustained overload and restores detail more slowly once the load falls. The controller leaves resolution, saved preferences, traffic density and world streaming distances alone. It holds its current level while paused and during layer inspection.

| Preset | Scene timing target | Distant detail | Ambient traffic engines |
|---|---|---|---|
| Minimal | 30 FPS | Earlier roadside and canopy simplification, fading façade trim and shorter distant light pools | Up to two within 96 m |
| Performance | 60 FPS | More detail retained, with the same gradual adjustments across hardware tiers | Up to four within 124 m |
| High, Max and Custom | Existing renderer settings | Existing detail and lighting ranges | Existing voice selection |

The timing targets guide detail changes. Achievable frame rate depends on the hardware and scene.

- On the two lower presets, frustum and occlusion tests discard entire branches before scheduling workers. Streaming still looks around corners, and shadows and reflections keep independent visibility checks.
- Shared roadside meshes use consistent materials for batching. Trees switch to crossed billboard cards at a distance. The switch accounts for the projected size of each group and uses separate entry and exit distances.
- Streetlamps retain their visible emitters. Only their more distant road illumination fades earlier under load. Vehicle lights, tunnel fixtures and track projectors keep their ranges.
- Procedural vegetation writes indexed leaves directly, reuses construction buffers and skips redundant samples when baking sky lighting and generating the bark trim sheets.
- The vehicle compiler shares identical encoded channels and uses eight-bit normalized color only where it preserves the previous 16-bit values exactly, in addition to the existing paint coverage encoding. It removes unused image, texture and sampler entries when material references are fully understood. Release builds continue to discard unused code.
- The mixer reserves voices for the player and race rivals before selecting nearby traffic. Ambient engines fade over the last 32 m on the two lower presets. Radio and tunnel processing are unchanged.

The first build after upgrading from 0.2.4 regenerates the cooked vehicles. Source GLBs, ZIP archives and saved profiles stay in place.

## Collision damage, radio and tunnel sound in 0.2.4

- The player, race rivals and moving traffic share a stronger crash response. The speed into the surface, contact impulse and relative masses determine the energy absorbed by each vehicle. Repeated impacts can deepen a dent and loosen parts. A hit to the side has less room to crush the car than a hit to the nose.
- A sustained wall grind wears through paint at the point of contact. The streak follows movement across the panel. When one bumper corner stays against the wall, wear builds up in that spot. The surface fit follows rounded bumper edges and leaves gaps at openings.
- The upper-right radio panel shows the clock, station and track while driving and in on-screen benchmarks. It also indicates mute, power-off, zero volume and unavailable audio. Benchmark radio changes last only for the run.
- Engine and tyre sounds pick up a deeper stereo echo in tunnels. The effect builds with speed and load, softens in the cockpit and fades at the portals.

## Home entrances and Stadium Express in 0.2.3

- Paths at houses, rowhouses and apartment buildings follow the ground in level sections. A change in height adds stairs with a concrete base that extends into the soil. The safehouse has a supported porch and a separate path beside the driveway.
- The M45 now carries three through lanes in each direction under Glassport Stadium. Each direction keeps a separate single-lane stadium exit and entrance. In the drive benchmark, seek to 64% for the approach.
- New benchmark runs use `glassport-12` because the extra lanes change traffic and passing choices. Compare runs within the same recipe. The report reader still accepts earlier results.

## Benchmark loading in 0.2.2

The live benchmark reserves 30% of its progress bar for engine startup. The remaining stages track city construction, the starting district and vehicle preparation. The neighbourhood passes report progress by streets processed. Percentages describe work completed and do not predict remaining time.

Compare `startup_city_wait_ms` and `startup_vehicle_wait_ms` in the measurement folder’s `run.txt` with the same preset, car and shader cache state. The numbered `startup_city_stage_N` entries identify the observed phase and the matching `_ms` entries give its wait in milliseconds. Work completed before the benchmark starts waiting is excluded from these stage times.

## Traffic and roads in 0.2.0

Apex Relay 0.2.0 is the baseline for the 0.2.x series. Game patches start at 0.2.1. That baseline shipped with JSD 0.5.176.

- NPCs and the benchmark driver follow their lane centres and settle back after a pass. Trucks follow their body centre, while buses follow the path checked for their overhang.
- The M45 and local tunnels get more traffic within the existing vehicle pool. Front and rear NPC indicators have brighter lenses and a wider, softer glow.
- Speed signs follow the same limits as traffic. Look for changes along streets, reminders after motorway merges and overhead signs in both stadium tunnels.
- Pavement, curbs and crossing pads follow road edges more closely. The minimap holds the street name through a crossing and updates after the car commits to a new road.
- The benchmark uses recipe `glassport-11`. Start a new comparison series after upgrading because the traffic mix and driving line have changed.

## Contact damage in 0.1.87

- Collision damage applies to the player, race rivals and moving traffic. Closing speed, the estimated contact impulse, relative mass and impact angle determine how much the panel crushes and where it creases. Repeated hits can deepen a dent.
- Scratches follow the motion of the object across the panel. Separate contacts, direction reversals and abrupt jumps start new marks. A straight impact can dent and dull the finish without drawing a streak.
- Body contacts use the imported vehicle surface. A missing or ambiguous surface at an opening can leave a gap in a scratch. Cosmetic marks stay out of the cabin. Full restoration includes paint refinishing, even when the mechanical condition is still good.

## Tunnel lighting and the M45 benchmark in 0.1.86

- Ceiling strips stay on day and night. Their warm 3200 K glow and road lighting now fade over the same distances as highway lamps at the selected graphics quality. The light on the pavement can remain visible when the fixture itself is above the camera.
- Continuous guardrails follow both M45 bores, the four slip roads and the three smaller road tunnels. Rounded ramp dividers and smooth collision faces keep cars clear of wall joints and rail details. The rails taper into the approaches.
- The drive benchmark now takes the M45 from the M40 to the M5 under Glassport Stadium. Seek to 64% for the approach and follow the car to 71% for the exit. The later M40 pass still shows the stadium at 21:00 on the route clock.
- Recipe `glassport-10` introduced the tunnel route and its sampling windows. Those reports still open in 0.2.1.

## 17 Spar in 0.1.85

- The original 17 Spar LED model gets a continuous front corner profile on each side and clean rear quarters. The lower intakes, wheel arches, paint, cockpit and 63 authored lights stay in place.
- A recessed plate surround fits the rear bumper. The game places the dynamic registration on its enamel face at every distance.
- The model processor removes coincident and collapsed faces from the two reduced detail levels and preserves distinct glass, trim and light guides.
- In benchmark layer 2, the solid colour follows the painted surface across upload batches. The renderer keeps each draw's original mesh and motion identity.

## Stadium Express in 0.1.84

- The lower-right damage warning and upper integrity meter use the worse of body and engine damage. Tyres and alignment retain separate readings. Tyre wear still affects grip, and the fuel warning still works.
- Trucks with no configured speed governor can drive normally. Freight routes account for turning radius, and long trucks have a progressive steering boundary at junction exits.
- Stadium stalls use the street fleet and parked-car colliders. A bay stays empty when no installed NPC car fits.
- City and airport parking garages have open decks, angled façade fins, switchback stair towers, revised ramps, marked aisles, pedestrian crossings and illuminated entrances.
- M45 Stadium Express replaces the former local stadium tunnel. Two one-way bores link the M40 and M5 under the stadium district. Separate entry and exit ramps serve each direction. Follow the illuminated overhead signs to the stadium or stay on the main carriageway.

## Vehicle finishes and visibility in 0.1.83

The Default paint slot follows each car's stats. Jet black is available separately. Choose **F** and **Original** together in the paint shop to restore the model's original finish. Previously selected custom colors and finishes are preserved. The brake halo follows the active lamp geometry, including separate LED stop cells.

Rebuild once to regenerate vehicle detail levels. The converter protects thin truck panels from overlapping when viewed at a distance. Wireframe and normal views now share the current camera's opaque wall coverage. Fully hidden vehicles and scenery can skip the camera pass while still contributing to visible shadows, light spill and reflections.

## Frame pacing in 0.1.82

The city renderer starts submitting completed groups in order while workers continue visibility checks. Traffic loading reuses texture buffers and keeps unused mip cleanup on the loader thread. The live benchmark records the time spent servicing traffic model uploads in the `traffic_service_ms` column of `drive.csv`.

On Direct3D 12, opaque depth and velocity passes use smaller vertex outputs. Tighter light bounds reduce the number of candidate lights tested per pixel. Rebuild the engine and shaders together after updating. Graphics settings and view distances are unchanged.

## Python build dependencies in 0.1.80

Run `./build.sh` on Linux or `build.bat` on Windows. The build creates `build/.venv` and uses its pip to install NumPy, SciPy and Pillow. Use standard x64 CPython 3.10–3.15 with venv and ensurepip. A clean build needs access to PyPI or a configured pip mirror. No manual activation is needed. See [build instructions](START-HERE.md) for reuse and repair.

## World entry in 0.1.79

Free roam and the driving benchmark warm the starting district within 130 m of the spawn, measured to the nearest point of each cell. The loader keeps the road network, physics, placement heights, coarse ground and structural silhouettes available across Glassport. It streams higher detail toward the camera, selected route and likely turns. The survey cache is optional and is rebuilt when its build key or stored data changes.

The player, race grid, nearby vehicles and a representative of each active traffic type are prioritized. A distant NPC can briefly use another vehicle of matching type fitted to its physical dimensions. Its real model loads in the background. The handoff waits while the stand-in remains visible within 35 m. Reference captures that require the complete vehicle set retain that mode.

Benchmark reports separate the wait for the district, scenery setup and remaining vehicle preparation. Compare startup plus warmup at the same preset, route, car and resolution. A first run builds caches. Compare it separately from later runs. DX12 can transfer ready texture mip chains on the copy queue when the graphics queue has more work than fits in one upload slice. Copy totals are part of the mip total. The local memory sample is not a peak.

## Vehicle lights in 0.1.81

The GLB importer keeps the LED guides, projectors, stop prisms, seals and optical liners aligned across all three mesh levels. Loading scenes use the running lights with the brakes released. In the garage and on the road each headlamp projects one low beam with a 76.5° horizontal spread, a shallow upper cutoff and a soft shoulder. Light tapers with distance on surfaces and in fog. The brake glow gain rises by 50% at full braking, including the high stop lamp. The running lights keep their previous brightness. Separate guide segments stay visible without projecting extra spots. The original KHR sources remain available to the importer and inspection tools.

NPC rear lights and their road illumination use the same distance and fog fade. Where individual LEDs become too small to resolve, the renderer merges their contribution by lamp bank while keeping the high stop separate. A wet reflection depends on the road surface, the camera, the lens height and the road slope. It can be much dimmer than the visible lamp, especially in the distance.

### Verify the vehicle input

For the segmented 17 Spar, use the 63-source GLB in `car-assets/assets/vehicles/player/17-Spar.glb`. Keep one active copy per model. The build gives the existing extracted fleet precedence over the external archive tree in `car-assets/vehicle-zips/assets/vehicles`. If you maintain ZIP sources, update the corresponding archive as well. This patch leaves your GLBs and archives untouched.

Rebuild after applying the update. The changed processor invalidates old vehicle conversions automatically. The first build can take longer. In `build/release/glb-cars/vehicle-report.txt` on Linux or `build/win/glb-cars/vehicle-report.txt` on Windows, look for the model name followed by `63 KHR sources`, `Daytime ring`, `Head projector`, `Tail lens` and `Stop lens`. The 12-source export lacks the segmented registration data. Other vehicles will have their own counts.

The original 17 Spar geometry at the highest detail level remains at 2,445,640 triangles. Preserving the optical assemblies and their adjacent edges brings its two reduced levels to 1,003,701 and 542,129 triangles. The assemblies share mesh data across levels. Graphics presets are unchanged.

## Building façades and texture streaming in 0.1.77

As you approach a building, the distant shell covers the detailed wall while its first colour map loads. The shell fades away more slowly if that map is late. Window trim, glass and other attached details fade in with distance and time. The building keeps an opaque surface for depth testing. A quick reversal can bring back the skyline without immediately discarding the nearby geometry.

The streamer requests a small wall preview first, up to 256 px or 128 px under pressure. It fills in finer colour, normal and surface maps as the new view settles. Moving from a 64 px texture to 1024 px takes about 420 ms at normal frame rates. Each displayed frame advances the fade by at most 33 ms, so one slow frame cannot skip it. The final texture limits and graphics presets remain unchanged.

Repeated visible requests can use spare upload time within the existing burst limit. Preparation skips unused night mask levels and groups small maps to reduce render thread handoffs. Larger uploads stay separate so the loading animation can run between them.

## Open-world entry and sharp turns in 0.1.76

The loader reuses repeated road and kerb samples, checks nearby obstacles during city placement and hands small mesh uploads to the graphics thread in groups. It keeps the same geometry, detail levels and draw distances. During free roam the game spreads route prediction across frames, limits the cost of indexing new scenery, and keeps recently prepared meshes available for a quick change of direction within the existing memory budget.

The first open-world load saves the terrain in groups of eight tiles. A complete repeat load from the same spawn can print `Apex Relay terrain  7744/7744 startup tiles reused from disk`. A different spawn can change which groups need full detail. Missing, damaged or incompatible groups rebuild on demand. The loader checks for 1 GiB of free space before enabling writes. Allow about 589 MiB of extra storage for the current world.

The cache lives under `$XDG_CACHE_HOME/jsd/glassport-terrain` on Linux (normally `~/.cache/jsd/glassport-terrain`) or `%LOCALAPPDATA%\JSD\glassport-terrain` on Windows. You can delete this directory with the game closed. Setting `JSD_TEXTURE_CACHE=0` disables both terrain and texture caching.

## LED light guides in 0.1.75

The vehicle importer preserves identified projector, running light, tail guide and brake cell geometry at each detail level. The renderer uses the emitting area for close illumination and reflections. Each road projector retains its own direction, output, cutoff and range. The default traffic rig now uses two headlamp banks and follows measured lens contours nearby.

Use the updated 17-Spar GLB for the shaped light rig. Replace the existing player model in the source fleet before rebuilding. See [vehicle lighting](VEHICLES.md#led-light-guides) for the node layout and the difference between the standard GLB lights and the extended in-game surfaces.

## Open-world loading in 0.1.74

Terrain tiles are prepared concurrently on systems with four or more logical CPUs. Uploads still follow map order. While the city is loading, the selected car and the existing traffic roster can start decoding on their own worker. The graphics preset, draw distances, texture sizes, LODs, lighting, spawn radius and readiness checks are unchanged.

Generated paving maps and compressed vehicle textures can be reused between launches. The cache uses up to about 600 MiB under `$XDG_CACHE_HOME/jsd/texture-build` (normally `~/.cache/jsd/texture-build`) or `%LOCALAPPDATA%\JSD\texture-build`. Missing, stale or damaged entries are regenerated. The directory can be removed with the game closed. Set `JSD_TEXTURE_CACHE=0` to skip both reads and writes for comparison.

For timings, use the same saved position, car, preset and time spent in the menu. The log shows the time spent waiting for each remaining city stage, the number of models completed in parallel, remaining vehicle preparation and the final driving view. A stage may already be finished when you enter Open World.

## First-person driving in 0.1.73

Press **V** or click the **right stick** to cycle through Chase, Close chase, Hood, **First person**, Front bumper and Far chase. First person uses the driver's seat. Hold **C** to look back, or drag with the middle mouse button to look around the car. Release to return to the seat.

Cars with a usable windshield retain their own cabin. For imported cars with an opaque shell, a fitted 3D cockpit provides a windshield opening, a painted hood, live speed and RPM needles, and a steering wheel that follows the driver's hands. The exterior remains available for shadows and reflections. No GLB changes are required.

The live benchmark starts in Chase. **V** and the right stick also work while the benchmark is paused. Switching the benchmark camera leaves the saved driving view unchanged. Keep one view throughout a run when comparing performance.

## GLB vehicle lighting in 0.1.72

Player cars, racers, traffic and garage previews share one light rig per model. The first active-scene `KHR_lights_punctual` instance disables the entire default rig. Light switches and driving controls use the source photometry. See [vehicle lighting](VEHICLES.md#lights-in-glb-vehicles) for Blender export conventions and controls.

## Body paint in 0.1.71

In the garage paint studio or a career body workshop, select a color swatch and choose a finish. Rotate the car to preview the reflections. Apply commits both choices to the selected vehicle. The F swatch uses the factory color with any finish. Combine F with Original to restore the stock material. Saved custom colors retain their IDs.

Rebuild after installing this update. The vehicle converter finds paintable surfaces in imported player cars and prepares coverage for cars that share a single texture across multiple parts. See [VEHICLES.md](VEHICLES.md#body-paint) for optional overrides.

## Garage previews and loading in 0.1.70

The selected car begins decoding when the asset packages and settings are ready. The title screen and main garage prepare both neighbouring cars in the menu's performance order, starting with the last direction of travel. Up to four preview-only cars stay warm. Cars in the active race and traffic fleet stay available independently. Changing paint, bodywork, tuning or orbit still uses the current selection. While a new car is being prepared, the room remains interactive and a brief loading label appears after 80 ms. A complete intermediate model can be displayed until the finest requested mesh is resident.

The moving loading screen targets 60 Hz. Frame times drive the camera and progress strip. Model decoding, texture filtering, compression and district preparation yield to animation and input. Geometry and texture uploads each target 2.5 ms of CPU work per live view warm-up pass. An individual driver call can take longer. The game continues requesting visible resources before starting the drive. Offline captures keep synchronous full-detail preparation. Esc and F12 remain available during cancelable loads.

Run the relay-preview-stream CTest to exercise worker handoff, cancellation, failure, shutdown and animation timing. Check a cold game start, repeated direction changes in the garage and a long-distance fast travel under the desired display settings.

## Tunnel routes, powertrains and driving optics in 0.1.69

The original two-way Stadium Tunnel was replaced in 0.1.84 by the M45 Stadium Express between the M40 and the M5. North Orchard Road, Mill Brook Lane and Bracken Way use cut-and-cover sections with landscaped decks. The ceiling lights run throughout the day. Tunnel reflections enter the sound mix progressively at each portal.

At junctions without active signals, side roads yield to main streets. Broad two-way collectors take precedence over local access roads even when both have a single marked lane per direction. Painted yield lines and NPC gap selection share this ranking. Roundabouts, active signals, committed turns and blocked exits retain their safety checks.

This release used prerecorded engine banks. Version 0.2.8 replaces them with engine synthesis.

Player bodywork has a separate clearcoat response, with reduced polish on dirty or matte finishes. Playable cars have more detailed shell and tire casters. Two additional contact patches follow the player car's grounded axles. Speed blur and speed-related texture filtering fade between 12 and 40 metres of camera depth, including on the road. Optical depth of field remains a separate setting.

## Driving and rendering in 0.1.68

The open-world loading phase prepares a small set of visiting player cars alongside ordinary traffic. The active player model selects up to three guests from the class-weighted catalog. The two-percent chance of a guest in ordinary car traffic stays in place. If no dedicated ordinary vehicles are installed, the warmed parking pool supplies the rest. The player garage still contains the entire playable catalog.

Traffic bodies draw up to 420 metres away at highway speed. Forward spawns use an additional lead distance. A lift or short road transition eases back to the local draw range. Distant traffic uses the lowest car LOD without occupants, exhaust or extra shadow passes. The player headlights use an individual fitted lens and projector pattern on each side.

For a recurring pause, capture the lines beginning with `[Apex slow frame]` in the terminal during normal driving. They identify frames of 250 ms or longer, at most once in three seconds. The line gives the internal resolution, wall times by phase, queued meshes, upload size and reported local video memory. A zero memory budget means no reading. No GPU readback or continuous log file is required. The drive benchmark retains its own tracing.

## Open-world entry and rendering in 0.1.67

Open-world preparation starts during the interactive showroom and driving shader warm-up. CPU workers build city data and prepare the next vehicle while graphics commands stay on the render thread. A vehicle with more than 48 MiB of decoded buffers finishes installing before the next decode starts. Original vehicle assets and saves are unchanged.

The regular drive and the live benchmark warm the selected rendering path. Supported GL drivers restore validated program binaries on subsequent launches. Direct3D 12 uses its existing pipeline cache and Direct3D 11 uses its built shader code. The optional warm-up can be skipped. New driver versions, shader edits or changes to the enabled effects may trigger fresh compilation.

For timing, start the game twice with the same car, preset and saved location. Compare the shader startup counts, world entry wait and driving view time in the console. The world entry timer measures remaining wait after menu preparation. It excludes time spent looking at the menu.

Camera clipping follows the frame edge. A separate bounded queue warms hidden assets at speed and around corners. Visible textures and structures take priority. High-speed peripheral blur is stronger within the existing sample limits, with the subject mask and HUD preserved. The motion blur switch still applies.

## Visibility, foliage and vehicle storage in 0.1.66

This performance release starts from 0.1.65. The first build recooks vehicle GLBs with quantized normals and unit-range attributes. Vehicle positions and original files stay untouched. The release linker discards unused sections while retaining runtime catalogs.

Drive past the highway groves to see the three tree detail levels. A shared cutout atlas covers distant trees. The city lighting and façade queries now propagate clip-plane masks. Static sky response is baked during world preparation and dynamic lights remain active. Weather adds synthesized wind and rain to the existing vehicle ambience.

Build the CMake target `relay-scene-efficiency-tests` to check visibility, baked light, atlas generation, LOD transitions, particle reuse and stereo synthesis. The vehicle conversion tests are in `tests/test_vertex_storage.py`.

## Glassport Stadium

Take M40 exit 68 on either carriageway in the northeast. Follow the illuminated signs to P1 South, P2 West, P3 North or P4 East. Select Glassport Stadium on the map for directions to Stadium Way. The two return ramps lead back to the ring via Stadium Drive and the underpass.

The stadium outside the ring has 70,023 modeled seats across three tiers and 4,204 marked parking spaces. Six overflow lots connect to the surrounding streets, with ten lit access gates including the four main approaches. The field, stepped stands, trussed canopy, light towers, entrance signs and parking areas use the same world coordinates in every graphics preset. To capture the stadium and its access roads in a renderer check, run the game with `--verify-stadium DIRECTORY --size 1600x900`.

Use `--verify-materials DIRECTORY --size 1600x900` to capture the rainy M40 approach, stadium, pit lane, airport, port, vehicle finish, skyline and neon storefront using the game renderer.

## Traffic and lights in 0.1.35

Brake glow follows each model’s rear lenses, including separate center strips where fitted. On wet roads the viewing angle and road slope determine where reflected light is visible. Turning traffic accounts for front and rear overhang. The benchmark checks parallel lanes through entrance and exit sections and looks beyond a queue for room to merge.

## Vehicles in 0.1.40

The roster contains 15 playable cars and eight traffic models. Owners of the retired fastback receive 81,900 credits once, subject to the wallet cap. The other cars retain their IDs and upgrades. The benchmark now uses the Caldera R, which has the most triangles at the highest detail level. Compare runs using the same vehicle.

## Vehicles in 0.1.39

The garage and race grids use the same hardware score. Classes 1–4 enter Street, 5–9 Sport, 10–13 Pro and 14–20 Elite. Installed equipment can change the class within each chassis limit. Paint and cosmetic options affect the displayed build score only. Career profiles receive the withdrawn vehicle's original price once, retain their other cars and keep the original model slots.

## Frame pacing and screenshots in 0.1.38

Static street paving shares draw batches by material and location. The Direct3D 12 mesh cache now tracks reusable resources in order of last use and protects each frame’s visible and predicted requests. Near-camera spray, steam and smoke have a soft size limit. On Direct3D 12, overlapping clouds also share a shading budget. These changes leave the view distance, skyline and driving route intact.

Select **Settings → Screenshot format** for JPEG or PNG. The choice carries into the benchmark. The four new city timings at the end of `drive.csv` break down the world portion of scene setup. They overlap the parent metric and should be read separately.

## Long-distance night driving in 0.1.37

At long range the skyline uses fixed lights along the actual tower outlines. Near the city, the detailed cornices and ribs return gradually. The distant mast lights use the same positions as the close view. The camera reduces both physical defocus and distant blur to 70% of the previous radius while preserving the original focus, exposure and motion blur.

## Driving view and motorway ramps in 0.1.36

With motion blur enabled, nearby lane markings and roadside objects streak more strongly at motorway speeds. The driving camera protects the player car and keeps the distant road clearer. Nitrous adds a short zoom trail. OpenGL and Direct3D 12 follow scene motion and depth. Direct3D 11 uses a lighter radial filter. Minimal retains its lens zoom without requiring a motion buffer.

The sidewalk tapers before each local ramp. The road surface continues under the deck across both shoulders. This treatment applies to entrances and exits in every graphics preset.

## Benchmark rendering stages

Press `,` to remove one stage and `.` to restore one. The stages are cumulative. The HUD, camera, driving simulation and mesh streaming stay active. Full restores the benchmark preset. Start a live run with `bash benchmark.sh --preset performance` or `benchmark.bat --preset performance`.

| Stage | Work enabled |
| --- | --- |
| 1 | Wireframe with position transforms and depth testing |
| 2 | Solid mesh fill with a flat diagnostic color |
| 3 | Vertex deformation and normal visualization |
| 4 | Surface textures, material properties and normal maps |
| 5 | Lighting, sky and shadows |
| 6 | Transparency, particles, weather and effects |
| 7 | Screen-space and temporal processing, including the selected anti-aliasing mode |
| 8 | Exposure, bloom, post-processing and color grading |
| 9 | Full preset, including enabled motion blur, depth of field and speed effects |

Each stage respects preset limits and available hardware. The renderer still transfers the scene to the display and draws the interface. An earlier stage cannot cancel commands already submitted to the GPU.

After a run with layer changes, see Rendering layers in the benchmark report or open `render-layers.csv` in the trace folder. It groups timed frames by stage. It skips paused redraws, switch frames, seeks, screenshots and recorded shader compilation or loads. A blank GPU time means no timing result matched the measured frames. The original `drive.csv` retains individual frame timings. For a useful comparison, use the same camera, route segment, preset and weather, and allow time for streaming to settle after switching. The route and traffic can affect results.

## Live drive benchmark

Run **`benchmark.bat`** on Windows or **`bash benchmark.sh`** on Linux after a desktop Release build. Choose Minimal, Performance, High or Max. The default opens the full-screen desktop game and follows the selected car for 29.59 km from Southhaven Docks through Glassport Sign Overlook and Station Approach, through the M45 beneath Glassport Stadium and onto the M5, past the stadium on the outer M40, then to Glassport International Airport. Keep the game visible at its starting resolution. Escape stops the run. The benchmark uses its own session and leaves your career untouched.

Press **F12** during a visible run to save the displayed frame, including the HUD, in that run’s `screenshots` folder. Each requested capture uses the platform's normal frame readback and asynchronous screenshot writer with the saved game format. The benchmark includes this time. Look for `screenshot` and `screenshot_ms` in `drive.csv`. For comparable performance runs, avoid manual screenshots. The optional automatic finish image still runs after measurement.

Start the benchmark from the scripts. The old graphics test and its menu entry have been removed. Only a collision or blockage by another traffic vehicle can trigger recovery after more than five seconds at a standstill. A red light or a queue waiting for one clears the timer. If the obstruction persists after green, the full five seconds must elapse again. The driver then checks ahead for an unoccupied section of the same route. If no safe gap exists it waits and checks again. Recovery preserves wear and damage. Compare runs with similar reset counts and recovery distances. The summary and Excel history include both measurements, and `run.txt` stores `traffic_resets` and `recovery_metres`.

The guide ranks passing lanes 30 times per second. It predicts the space needed to leave the route, pass a queue, and merge back. A clear lane two lanes over can beat a nearby lane with slower traffic. On undivided streets it can cross a painted centreline from any lane if the opposing traffic, sight distance and return gap allow. The driver excludes shoulders and divided opposing carriageways. If traffic fills the predicted opening during a pass, the driver slows down in time to merge before the borrowed lane splits from the route. On tight, clear bends it uses a short handbrake input and countersteers back into line. The trace records handbrake input and the report counts drifts.

The live HUD uses the driving shortcut area for the preset, route section, distance progress, elapsed time, system CPU and RAM, and adapter GPU and VRAM. A dash means the counter is unavailable. The FPS readout includes frame time.

The benchmark starts in chase view with the HUD, streams scenery, updates traffic, processes collisions and plays vehicle audio. By default, heavy rain and wet roads continue from 16:00 to 22:00 in game. The guided driver follows a route, forecasts gaps and uses throttle, steering and service brakes. Traffic can delay the car. Recipe `glassport-12` keeps the driver facing the next leg at both surface checkpoints. With the route clock, it reaches the ridge at 18:00 and downtown at 20:00. The M45 enters cover at 19.04 km and emerges at 20.87 km. At 19.73 km the car passes beneath the stadium at about 20:27. The chase camera follows the road underground, then turns toward the stadium on the M40 around kilometre 24.94 at 21:00. Choose **Inspect M45 tunnel** or **Inspect stadium pass** in the HTML report to select the closest measured frame in the corresponding section. The default clock follows distance, so traffic delays leave the stadium lighting unchanged. The driver considers crossing two motorway lanes, borrowing a full-width exit lane and passing on the opposing side of undivided streets. It predicts traffic through the return, rejects blind crests and keeps its original destination. At a narrow meeting with a turning vehicle, the guide checks its own curb for room to give way. At a standstill the driver can back up to make steering room after checking rear traffic, parked cars and the road behind. The report counts a pass after the car returns. Giving way does not count as a pass. Inspect the contact count separately. The guide corrects the car to its course at 30 Hz. Only compare timings across the same route recipe. The live route clock follows real time with the normal physics catch-up limit. A prolonged stall can extend the drive. The benchmark measures presentation intervals at the selected preset with adaptive resolution and frame interpolation disabled. It requests uncapped presentation and warns if the driver declines VSync control. The output and HUD start at the display’s pixel resolution. Minimal holds the gameplay starting scale throughout the benchmark, up to 810 pixels high. Normal play can still adjust the viewport while driving. The operating system, driver and game control thread and GPU scheduling.

Each scenario option is independent. For example, run `benchmark.bat --preset performance --car camaro-v8 --time night --weather showers` on Windows or `bash benchmark.sh --preset performance --car camaro-v8 --time night --weather showers` on Linux. Omitting all three options uses the last selected car, the distance-based clock and heavy rain. Fixed lighting keeps traffic and physics running. Match the car, time and weather as well as the recipe and graphics settings when comparing runs.

| Launcher option | Effect |
| --- | --- |
| `--list-cars` | List playable car IDs and names without starting a drive. |
| `--car camaro-v8` | Select a playable model by ID or quoted showroom name, such as `"Camaro V8"`. |
| `--time route` | Use the original 16:00 to 22:00 lighting sequence, `day` for noon or `night` for midnight. The launcher also accepts `--day` and `--night`. |
| `--weather clear` | Choose `clear`, `overcast`, `showers`, `heavy-rain` or `sea-fog`. The road surface follows the weather selection. |
| `--preset minimal` | Select a preset without the prompt. Also accepts performance, high and max. |
| `--runs 2` | Compare the slowest frame in each shared 25 m section across fresh launches. Driver caches remain intact. Accepts 1 through 5. |
| `--windowed` | Use a visible 1280 × 720 window. |
| `--size 1920x1080` | Choose a window size. Accepted range is 960 × 540 to 3840 × 2160. |
| `--seconds 30` | Time a short opening section after warmup. The report marks it as partial. |
| `--snapshot` | Save `finish.jpg` (default) or `finish.png` with the HUD after the timed drive. The game reads the final frame on the untimed pass. |
| `--native` | Render the 3D scene at the full output size for comparison. |
| `--preset-scale` | Take the raw renderer scale from the preset before applying a gameplay budget. |
| `--offscreen` | Explicitly run without a game window. Defaults to 1280 × 720 output. |
| `--fixed-step` | Reproduce the old 30 Hz schedule with eight physics ticks per draw. Elapsed time depends on frame rate. |
| `--sampled` | Simulate the full route, time 22 short windows including four around the M45 crossing and four on the M40 stadium pass, and draw occasional frames between them. |
| `--workbook FILE.xlsx` | Append results to this shared Excel file across sessions and presets. |
| `--output PATH` | Write a fresh session inside this directory. The default is `benchmarks`. |
| `--report FOLDER` | Rebuild a report from an existing completed trace. |

### Measurement folders

The launcher groups runs by preset, local start date, local time and game version. Each run has its own start time to the millisecond. Simultaneous launches get a numeric suffix if needed.

A Max session might be saved as `benchmarks/drive-max-2026-12-30_19-30-00-v0.2.2/`. Inside it, a measurement folder such as `ApexRelay-FPS-2026-12-30_19-30-04-318-v0.2.2/` contains the trace files. Use the measurement folder with `--report`. Existing folders keep their original names.

### Excel history

Both launchers write one worksheet per completed run to `benchmarks/Apex-Relay-Benchmarks.xlsx`. If you change `--output`, the workbook follows that directory. Use the same `--workbook` path to collect results from different directories. Only the launchers run the reporting step. They use Python 3.10+ and the layout in `tools/benchmark_template.xlsx`. Excel and additional Python packages are optional.

A two-run benchmark creates two tabs such as `2026-12-22 Minimal` and `2026-12-22 Minimal (2)` using local time. Each tab includes frame times, CPU and GPU load, RAM and VRAM peaks, nine route sections when covered, pass attempts, completed passes, contacts and timing. A clear counts after the guide has passed the blocker and returned to its route. New runs also list passes across two lanes, in opposing lanes and in turn or exit lanes. Unavailable counters show `n.a.`. The measurements finish before Excel export starts.

Close the workbook while testing. If Excel locks the file, the launcher keeps the run in a sibling `.xlsx.pending` directory and retries on the next export. To import a previous trace or retry immediately, pass `--report PATH_TO_TRACE --workbook PATH_TO_XLSX`. Reimporting the same trace skips its existing sheet. The importer supports glassport-1 through glassport-11 and keeps the original worksheet contents. Use a dedicated Apex workbook. Keep the trace ID in each sheet for duplicate detection.

For a quick on-screen check run `benchmark.bat --seconds 30 --snapshot` on Windows or `bash benchmark.sh --seconds 30 --snapshot` on Linux. Timing begins after loading and warmup and stops on a frame boundary. A slow frame can extend the run.

In the HTML report, select a location to compare stage timings with the 33.33 ms frame budget. The GL timer gap estimates time outside named rendering passes. Submission stalls and work without individual queries can both affect it. Two new OpenGL CPU measurements cover instance packing and upload, and light clustering and upload. Use `run.txt` for traffic contacts and completed passes, and `drive.csv` for steering, throttle and brake histories.

For intermittent stalls start with `benchmark.bat --preset minimal --runs 2` or `bash benchmark.sh --preset minimal --runs 2`. Open the generated `report.html` for frame spikes, route positions and resource readings. The report identifies the adapter, display mode and actual resolution. Software rendering places graphics work on the CPU. Adapter counters can include other processes. Empty counters are unavailable. `matched-sections.csv` compares live runs by distance. Fixed-step and sampled runs compare identical steps in `matched-frames.csv`.

The raw command `--drive-benchmark DIRECTORY --preset minimal` defaults to full-screen live rendering. It accepts the display and timing options above except the launcher shorthand `--fullscreen`. The launchers require Python 3.10 or later and also produce HTML, Markdown and comparison tables. Use `--offscreen --sampled` to match 0.1.25’s offscreen diagnostic recipe.

The benchmark and the interactive game share the driving shader warm-up policy. Compare `program_compile_ms` and `program_load_ms` with frame spikes. They count JSD shader programs or pipeline state creation and cache restores. Drivers can compile additional code internally. In `drive.csv`, `simulation_thread_cpu_ms` measures CPU on the thread advancing that step. Rendering step N overlaps simulation of step N+1, so `slow-frames.csv` also aligns `next_sim_thread_cpu_ms` to the submitted frame. A long simulation only blocks submission to the extent shown in `simulation_join_ms`. Thread clocks can have coarse granularity, especially on Windows.

## Southhaven and the city districts in 0.1.24

The two cargo piers and the southern quay use the same surveyed paving boundaries for rendering and tire contact. Concrete blocks give way to asphalt on the roads and to grass inside the planted beds. Warehouses, processing plants, hotels and public gardens now share the waterfront with two moored freighters.

The north has wider glass frontages and blue enamel, the east has tighter spacing and basalt piers, the south has recessed balconies and clay façades, and the west has metal screens and braced crowns. These changes affect the layout of lots and buildings. Existing streets, navigation and race routes keep their coordinates.

Run the game with `--verify-southhaven DIRECTORY --size 1536x864` to check the property mix, street access, highway setbacks and garden locations. The check saves three PPM frames from the live renderer in the specified directory. The regular simulation tests also cover tire patches, material channels and route prediction.

## Measure the render pipeline

The driving loop uses two input slots and can advance physics while the renderer submits the preceding frame. Run with `--diagnose-fps DIRECTORY` to capture active play. In `frames.csv`, `next_simulation_ms` is the worker duration, `simulation_overlap_ms` is the portion concurrent with CPU render submission and `simulation_join_ms` is the final wait. Set `APEX_FRAME_PIPELINE=0` before launch to run synchronously. Only compare equivalent driving sessions.

On Windows with an NVIDIA DXR 1.1 adapter and a Release build, run this from the game root.

```bat
py -3 tools\profile_rtx.py D:\Profiles --pipeline --windowed --size 1920x1080
```

The tool creates a new directory and runs the same seven Max 30 route scenarios twice. The direct reference turns off bundles, indirect draws and asynchronous compute. The candidate restores automatic selection. Both use the current build, early depth, worker preparation, adaptive resolution and the render graph. This test isolates DX12 scheduling. The interactive simulation overlap requires a driving trace. Check the per-run missed frames, internal resolution, feature counts and `direct-vs-pipeline.csv` together. The 30 FPS test fails on any measured interval longer than 1000/30 ms.

## Application icons

The Windows executable includes the multi-size icon and version metadata. In a Linux source or player directory run `bash desktop/install-desktop.sh` to register this copy for the current user. Add `--desktop` to create a desktop shortcut too. Rerun after moving the folder.

## Play the compiled release

In the main menu and garages, scroll to zoom, hold the right mouse button and drag to pan, or drag with the middle button to orbit. The main menu and garages remember their camera framing independently during the session.

The title presents the active car in a live pit bay. Its ceiling panels account for light on the car and the highlights in its paint. The workshops use their own lighting rig. Garage controls and vehicle specifications frame the car on either side.

The radio uses the active keyboard layout. On German keyboards, press **+** for the next song, **#** for the next station and **-** to toggle mute. **T** switches the radio on or off. The compact LCD shows the station, song and Glassport time. When the radio is off, the panel shows **Radio off**, the clock and Glassport's weekday and date. A speaker icon indicates mute while the current broadcast keeps running silently.

Source builds copy the current assets into the game directory. For a pack-only player build, cook the three asset packs from the updated source tree. The world, audio and vehicle packs use a shared release format.

Windows 10 and 11 x64 require native Direct3D 12. The Direct3D 12 build requires feature level 12_0, Shader Model 6.6 and Resource Binding Tier 3 or higher. Windows 10 requires build 18363.1350 or later for the Agility SDK. Builds 19041 and 19042 require revision 789 or later. Linux x86-64 requires glibc 2.38 or later and OpenGL 4.6 Core. [Microsoft Agility SDK requirements](https://devblogs.microsoft.com/directx/gettingstarted-dx12agility/)

### PC requirements to validate

These are provisional hardware targets for release testing. Native GPU benchmarks are still needed to establish minimum and recommended performance.

| Component | Minimum target | Recommended target |
| --- | --- | --- |
| OS | Windows 10 22H2 x64 or Windows 11 x64 | Windows 11 x64 |
| CPU | Ryzen 5 3600 or Core i5-10400 | Ryzen 5 5600 or Core i5-12400 |
| RAM | 16 GB | 32 GB |
| GPU | GeForce RTX 2060 6 GB or Radeon RX 6600 8 GB | GeForce RTX 3060 12 GB or Radeon RX 6700 XT 12 GB |
| Performance test | 1080p, Performance preset, target 30 FPS | 1080p, High preset, target 60 FPS |

Use Ubuntu 24.04 LTS x86-64 with an OpenGL 4.6 Core driver as the Linux validation baseline. Start with the Minimal graphics preset. The packed player requires glibc 2.38 and GLIBCXX_3.4.32 or newer. [Ubuntu 24.04 LTS release notes](https://documentation.ubuntu.com/release-notes/24.04/)

With motion blur enabled, the shutter length grows with road speed, while the car remains protected. Automatic depth of field gradually softens the skyline from 95 to 410 metres and reduces distant facade texture requests. Nearby windows use finer surface and interior maps. Manual focus and the Off setting bypass the distance effect.

The driving lens begins to tighten above 58 km/h and magnifies the road progressively. Mounted cameras retain more peripheral vision. This works even when motion blur is disabled. Hold **Shift** under throttle with a fitted, charged nitrous kit. Injection multiplies the current magnification and temporarily raises the forward speed governor by up to 5%. Torque, gearing and drag still determine the speed you can reach. The camera eases back when the valve closes. There are no colored NOS trails.

A wall hit produces a short impact and a sustained slide produces abrasion. Sliding speed, pressure, contact material and wetness influence the spark shower and scrape. Hot fragments cool as they slow and bounce. The audio follows the side of the impact and changes inside the cabin.

Vented manholes can release short plumes at night. Their condensed mist picks up light from nearby emitters. This effect needs road decals, particles and spare frame time. It stops during visible texture pressure or when the renderer sheds quality.

Glassport uses right-hand traffic. The beltway and the north–south and east–west motorways each have three through lanes in both directions. Both cross-city routes connect to both directions of the beltway at each end. Two-lane turning links carry traffic between each pair of connecting carriageways. Local ramps connect the Beltway, M1 and M2 to surface streets, including six added accesses on the two cross-city motorways. Local exits begin with a gentle turn off the motorway. The Beltway uses 550-metre speed-change sections with 120-metre tapers. M1 and M2 use 140-metre speed-change sections with 72-metre tapers. Exit lanes lead into their off-ramps and end at the split. Acceleration lanes begin at their on-ramp connections. Short dotted lines tie the markings together and numbered signs guide drivers to the exits. The minimap draws the full visible highway deck and ramp curves. The three motorways use precomputed vertical profiles with gradual grade changes across shared decks. Concrete medians have 24-metre paved crossovers marked by cones that move when hit. The beltway encloses the metropolitan street network, with apartments, shops, offices, houses and workshops along the district streets. Connected suburban streets and neighborhood loops extend outside the Beltway. New residential plots fill suitable frontage, with smaller houses, local shops, and wider lots farther from downtown. The map shows eight more suburban races, 12 neighborhood workshops and eight additional fuel stops. Buildings and highway supports clear street pavement, waterfront routes, driveways and motorway decks.

**Minimal** shows up to 48 rain streaks while driving. Wind and road speed change the angle, shelter under elevated roads reduces the rain, and pausing holds each streak in place. The effect uses the regular sprite batch and leaves the full particle simulation off. Custom graphics with particles switched off still suppress rain streaks.

High and Max draw additional tree branches and leaf clusters, layered grass blades and planted flowers. The existing **Ground clutter** setting controls their visibility and range in Custom. Max requests façade detail ahead of the car and streams road normals and surface maps through an intermediate 2,048 px level. Separate approach and departure thresholds help keep the same building detail when the camera moves near a transition.

Both backends render using linear HDR. High and Max use ACES tone mapping. Max extends sun shadow coverage, uses light from nearby fixtures for the street tint and adjusts exposure as the camera passes under viaducts. The camera meters the scene below the horizon more heavily and limits the effect of small, intense lights. Bloom places a soft halo around bright highlights. In the OpenGL renderer, High and Max use depth-clustered lighting and HDR temporal reconstruction. The temporal pass resolves the moving HDR scene before exposure and bloom, and the reflection pass uses the same color clipping for its history. A sunset HDR panorama supplies light and reflections as the sun approaches the horizon. Wet asphalt retains its surface texture beneath a reflective water film. OpenGL High and Max combine screen-space reflections with local probes and a mirrored view of nearby rivers and lakes. The Graphics menu shows both requested and active values when a backend or driver adjusts a setting.

Car paint and polished trim use separate paint and clearcoat roughness values. OpenGL combines the sky with prefiltered local reflections at scene resolution. Moving cars stay out of the OpenGL incremental city cubemap captures, and their planar reflections still appear on nearby water. Sun and spotlight filters account for the orientation of the surface receiving the shadow.

On Direct3D 12, Reflection Quality enables opaque screen-space reflections for wet pavement and car paint. Medium and above blend nearby building reflections from a prefiltered, box-projected atlas where screen-space coverage falls away. The engine bakes the atlas from Glassport's building shapes during loading. High and Ultra sun shadows split near and far coverage in broad outdoor scenes, with stable texel alignment and a blended transition. Depth of Field uses the camera lens and focus distance with the opaque depth buffer. Both renderers use the same display transfer, with a soft highlight shoulder and hue-preserving gamut compression.

Glassport generates crushed-stone asphalt, broom-finished paving slabs and cast concrete while loading. The renderer varies the surface colour, roughness and water retention in world space. Fine aggregate, normals and material channels stream together. Asphalt repairs reuse those maps at a separate scale. City lighting adjusts solar transmission, sky, wet ground bounce, streetlights and fog together from time of day and current weather.

`--night-reference DIRECTORY --size 1920x1080` captures the same downtown viewpoints in dry, wet and rainy night conditions at fixed internal resolution. The output includes camera and streaming data for each image. Software rendering uses reduced effects and records that choice in its metadata.

Use `--streetscape-reference DIRECTORY --size 1280x720` with an empty directory to inspect a tower lobby, the lower façade, an outdoor food court, a framed sign back, a ramp approach and wet-night lighting. This run checks overhead clearances for registered fixtures, verifies lane signal coverage and checks the lighting at each intersection. The CSV records each camera position and any outstanding meshes or texture levels at capture.

Use `--architecture-reference DIRECTORY --size 960x540` to survey the generated buildings, check station transfers, and capture the skyline, boulevard, plaza and metro entrances in a fresh directory. The run writes `views.csv`, `buildings.csv`, `reference.txt` and lossless PPM frames. The building family codes are 1 for heritage, 2 for residential, 3 for industrial, 4 for other modern buildings, 5 for glass curtain walls and 6 for architectural concrete with large windows.

Use `--district-reference DIRECTORY --size 1920x1080` for the four Glassport stations by day, by night, on a wet night and in rain. Use an empty directory on each run. After the fixed views, the game records 29 steps through a turn, stop and reversal with the Compact HUD. The speeds and poses are scripted for rendering tests. Review `turn.csv` with its images and `settled-times.csv` with the fixed views. Both include synchronization and shader warm-up costs. The full `--route-profile` run lists each scenario’s five slowest measured frames in `slowest-frames.csv`.

The Windows build compiles HLSL shaders ahead of time with the DirectX Shader Compiler. Bloom thresholds source HDR pixels before filtering the halo at half resolution, preserving small emissive details. Sun shadows use four hardware-filtered comparison taps with the same weights as the previous nine taps. It prepares the standard scene pipelines during startup and reuses the pipeline binaries on drivers with cache support. Direct3D 12 rejects covered fragments early and draws opaque shadow casters with a depth-only pass. The OpenGL renderer filters draw batches for the camera, shadows, and reflection captures independently. It retains valid sun shadow cascades when another cascade changes and uses roughness-filtered versions of the planar reflection. The OpenGL hardware path prepares its raster and compute shader variants during startup and reuses compatible cached binaries on subsequent starts. Linux software rendering uses Minimal for compatibility testing and render profiling.

Select **Temporal** under **Upscaling** and set the **3D render scale** below 100% to reconstruct the scene from jittered samples and motion history. High starts at 90% and Max starts at 100%. At native scale, Max applies temporal anti-aliasing without enlarging the image. Interactive Direct3D 12 Max can adapt down to 70% under sustained GPU load. With contact shadows off, the opaque pass writes motion vectors alongside color and reflection data. The full-resolution HUD is composited after scene reconstruction.

Cockpit rain follows the visible windshield, vehicle speed, wind, and rainfall. Automatic wipers clear the glass as they sweep. Higher weather quality on Direct3D 12 integrates fog over a camera-aligned 3D grid and lights the volume with the sun and nearby lamps.

The service brakes distribute pressure according to weight transfer and installed hardware. Tire grip accounts for braking and cornering together. The handbrake applies progressively to the rear wheels and can lock them even at speed.

Jersey barriers protect the shoulders and ramp edges. The render and collision meshes share the same joints through curves, merges and median openings. The cars retain their detailed meshes and use separate materials for lamp reflectors and outer lenses. Tire spray responds to the contact water depth, tire slip and speed.

Collision damage applies to the player, race rivals, and city traffic. Heavy impacts bend the affected bodywork across adjoining factory panels and glass. Lamps and trim follow the deformed body. A glancing scrape can expose primer along the path of contact. The force into the panel determines the depth of the dent. Damaged vehicles retain their shape in the garage, repair preview, and at different mesh detail levels.

Highway supports follow elevated deck spans. Their footing, column and cap dimensions account for the deck width, height and span. The bridge layout uses girders where there is room underneath and side trusses for wide crossings with limited clearance. On city streets, green direction signs lead to reachable motorway entrances. Street signs, trash bins, benches, bus shelters, traffic signals and street lights can break loose in a collision. The force needed to move a fixture depends on its mass and how it is mounted. Released props tumble and slide under physics. Impacts can damage the car and produce material-specific sound and debris. Damaged signals and street lights go dark.

Street bridge walkways follow the surveyed road grade. The walkway mesh joins the roadway at the curb and blends into the approach. Handrail posts, bars, and bases follow the walkway height along the span. Close views show bolted footplates, weld gussets, rail sleeves, girder splices, and pier bearing anchors.

Frequently used world surfaces ship with precompiled mip chains. The 48 façade material sets cover office towers, masonry storefronts, homes, and industrial buildings. Generated buildings vary the cladding color, pattern placement, and window layout. The game scans for textures up to 1,500 m ahead and up to 30° outside each horizontal edge of the camera view. It reads coarse detail first and blends in finer mips as the car approaches. Illuminated windows retain half their brightness at 1 km. Compatible renderers use precompressed BC7 façade color and BC5 normal maps. The loose build and the world `.pak` share the same compiled mip chains.

### Build player packages from a source tree

Build the Release configuration, then add the `jsd-cook-materials` target to build the material cooker. Use its path in `--cooker` and the matching SDL2 runtime from the game build in `--sdl`.

```bash
cmake --build build/release --target jsd-cook-materials
python3 tools/package_runtime.py cook --cooker build/release/jsd/jsd-cook-materials --out build/player-packs
python3 tools/package_runtime.py stage --game build/release/apex-relay \
  --sdl build/release/jsd/dependencies/sdl2/libSDL2-2.0.so.0 --engine ../jsd-game-engine \
  --packs build/player-packs --out build/apex-relay-v0.0.1-linux-x86_64
```

On Windows, run `cmake --build build\win --config Release --target jsd-cook-materials`. Use Python 3.10+ and pass the produced `jsd-cook-materials.exe`, `apex-relay.exe` and its matching SDL2 DLL to the same commands. If the build used the Direct3D 12 Agility SDK, packaging takes the matching runtime and license from the executable’s `D3D12` directory. Development builds can load loose assets.

## Build and run on Linux

The Linux and Windows builds share the same graphics presets, controls and saved preferences. The Performance preset adapts to the active driver and its capabilities.

Run the build from the updated game directory. The executable reports its version with `--version`.

```bash
./build.sh /path/to/jsd-game-engine
./run.sh
```

To use a different engine directory for one build, pass it to `./build.sh /path/to/jsd-game-engine`. The engine directory contains `JSD_PROJECT.json` and `CMakeLists.txt`. The build verifies the engine version and local dependencies, then compiles the engine and game from source. Release and Debug run from `build/release` and `build/debug` respectively. Run the engine's `install_deps.sh` to install the OpenGL and desktop build dependencies.

Desktop play tries the installed OpenGL driver first. Hardware-backed Mesa drivers for AMD and Intel and the proprietary NVIDIA driver all qualify. If the driver fails under X11 GLX, the engine can retry through EGL. Mesa software rendering is the fallback where available and starts the game in Minimal. Run `./run.sh --gpu-info` to see the selected renderer, driver version, acceleration features and any failed attempts. `./run.sh --verify-renderer` runs the offscreen renderer diagnostic.

| Command | Purpose |
|---|---|
| `./build.sh --configuration Debug` | Build the Debug executable |
| `./run.sh --debug` | Launch the Debug game |
| `./run.sh --benchmark-map /tmp/glassport-route --size 2560x1440` | Save `benchmark-route.png` from the in-game map using the current benchmark itinerary and time of day at each stop |
| `./run.sh --minimal-profile /tmp/apex-minimal --size 1920x1080 --windowed` | Measure the Minimal preset against a 30 FPS target on the motorway and downtown routes |
| `./run.sh --max-profile /tmp/apex-max --size 1920x1080 --windowed` | Measure Max at a fixed native resolution and save six comparison frames |
| `./run.sh --route-profile /tmp/glassport-routes --size 1920x1080` | Profile the same motorway and city routes in dry day, dry night and wet night conditions |
| `./build.sh --build-tests` | Compile the game and test executables |
| `./test.sh` | Run the vehicle simulation and audio tests |
| `./test.sh --headless` | Run tests in an existing EGL-only build |

Run `./clean.sh` to remove the game's entire build directory, including release, headless, debug, and Windows artifacts there. For an out-of-tree build, pass the same `RACE_BUILD_DIR` used by `build.sh`. The cleaner checks that the custom directory was configured for this source tree. The script also removes unchanged vehicle copies generated from ZIPs. It keeps original ZIPs, edited models, hand-added sources, the separate engine folder and saved profiles.

### Windows source build

Use Command Prompt with Python 3.10+, CMake 3.21+, and Visual Studio 2022 or 2026 with Desktop development with C++ and the Windows 11 SDK 22H2 or newer. Direct3D 12 builds use `dxc.exe` with Shader Model 6.6 support or newer. The build looks for it in the Windows SDK and on PATH. From the engine directory, `install_deps.bat --check` checks the toolchain, and `install_deps.bat --install` can install missing prerequisites with WinGet. The game compiles JSD, SDL2, and Jolt from source.

For a Windows 10 Direct3D 12 release with the latest shader path, use Agility SDK 1.621.0 and DXC with Shader Model 6.10 support. Pass `--agility-sdk` or set `JSD_D3D12_AGILITY_ROOT` to the extracted SDK. A fresh CMake configuration also checks the Windows NuGet package cache. The build SDK can be newer than the target Windows installation.

```bat
build.bat --check
build.bat
run.bat
```

| Command | Purpose |
|---|---|
| `build.bat "D:\Projects\JSD Engine" --configuration Debug` | Build for Windows x64 using an explicit engine path and Debug configuration |
| `build.bat --dxc "D:\DirectX\bin\x64\dxc.exe"` | Select a DirectX Shader Compiler explicitly |
| `build.bat --agility-sdk "D:\DirectX\Microsoft.Direct3D.D3D12.1.621.0"` | Build with this extracted Direct3D 12 Agility SDK NuGet package |
| `run.bat --debug` | Launch the Debug game |
| `build.bat --build-tests` | Compile the game and tests for Windows x64 |
| `test.bat --matrix` | Verify both compiled configurations, including the game version and renderer |
| `build.bat --dx12 --build-tests` | Force the Direct3D 12 build under `build\win` |
| `clean.bat` | Remove local build outputs, unchanged extracted vehicle copies and the build selected by `RACE_BUILD_DIR` |

Release and Debug binaries, their matching SDL DLLs, and assets are under `build\win`. The build records the generated SDL DLL name in each configuration. The launcher checks for that DLL before starting the game. The build reads `engine-relative.txt` when no engine path is given. Use `RACE_BUILD_TYPE` and `RACE_JOBS` for the configuration and job count. The build scripts also accept `--cmake`, `--generator`, and `--toolset`.

If MSVC reports C1001 in `relay-simulation`, `build.bat` retries with one compiler worker. If the compiler still crashes, it retries with conservative optimization for `src/race/roadside.cpp` and `src/race/progress.cpp`. The build directory keeps the original build log, the retry logs, and the compatibility setting if it was needed.

If C1001 persists, use a separate build directory to select another installed MSVC toolset. The following example uses MSVC 14.51 with Visual Studio 2026.

```bat
set "RACE_BUILD_DIR=%CD%\build\win-msvc-1451"
build.bat "..\3d-engine" --configuration Release --generator "Visual Studio 18 2026" --toolset "version=14.51"
```

Use `apply.bat GAME` from the versioned update folder. Pass the base checkout with initialized submodules. The updater checks the game and engine versions and applies each affected submodule. After compiling the test targets, `test.bat` runs the Windows regression suite.

Both platforms read the game release from `VERSION` and require the JSD source release in `ENGINE_VERSION`. For a Windows release check, build both configurations with `--build-tests`, then run `test.bat --matrix`.

### GPU selection on Windows

Apex Relay uses Direct3D 12 for all Windows configurations. Build hosts can compile for deployment without an eligible adapter. Set `RACE_BUILD_DIR` to choose another build folder. The Linux client continues to use OpenGL.

Windows uses 10-bit PQ output on a display running in HDR mode at launch. Set `JSD_SDR=1` to force SDR. With VSync disabled, the flip swap chain requests variable refresh presentation when DXGI allows tearing. Actual refresh behavior depends on your driver and display.

For optional FSR 2.2, set `JSD_FSR2_ROOT` before building to a directory containing `src/ffx-fsr2-api` and the x64 Release libraries `lib/ffx_fsr2_api_dx12_x64.lib` and `lib/ffx_fsr2_api_x64.lib`. Use matching MSVC runtime settings. Choose temporal upscaling below native resolution. Set `JSD_FSR2=1` before launching to prefer it over DLSS. Debug builds skip the Release-only AMD package. Both SDKs are optional.

High targets 60 Hz with adaptive internal resolution. For High or Max, set `APEX_FRAME_TARGET=2160p60` or `1440p60` to select an internal resolution ceiling and 60 Hz budget. The display and HUD remain at the selected window resolution. Max retains its existing default frame budget unless overridden.

For the highest image quality, select **Max** and launch with `APEX_FRAME_TARGET=native`. This asks the renderer for 100% internal resolution, disables automatic resolution changes and frame interpolation, and removes the adaptive GPU time budget for Max. The driver and the game's display limits still apply. The mode trades frame rate for detail. Clear the variable to restore adaptive scaling.

- Windows Command Prompt uses `set APEX_FRAME_TARGET=native` then `run.bat --dx12 --release`
- Linux uses `APEX_FRAME_TARGET=native ./run.sh`

### RTX on native Direct3D 12

Select **Max** to use hardware city shadows and reflections with DXR 1.1. The engine traces simplified static building and light geometry. Motion, fine shadow detail and visible reflections still use the raster scene. Interactive Max on eligible NVIDIA adapters targets 30 FPS. Its internal resolution responds to sustained GPU pressure, with a 50% minimum per axis and a native-resolution HUD. At 5.76 megapixels or above on cards with up to 12 GiB it starts at two-thirds scale. Lower resolutions start at native. The two-thirds step can use DLSS Quality when the runtime is present. Other steps use the engine's temporal reconstruction. Custom settings retain their selected scale.

The Max lighting pass uses a baked sky aperture beneath elevated decks and a layered wet-road highlight. Street covers and cracks are fixed to the city terrain. Use `--max30-profile` for the adaptive driving test. Each of the seven conditions discards 24 warm-up frames and measures 120 successive intervals between returns from Present. The final run, `beltway-max-day-wet`, follows the middle lane of the Glassport Beltway for roughly 328 m at 295 km/h in daylight with 83% surface wetness after rain.

`routes.txt` reports P95, P99, worst frame time and deadline misses. `route-profile.txt` records the aggregate verdict, measured frame counts, GPU features and actual reconstruction paths. PASS requires every measured interval to meet 1000/30 ms. The command disables VSync and frame interpolation. The timer measures the application and presentation path. Physical scan-out is outside its scope.

Check `slowest-frames.csv` for the five slowest frames and road positions in each condition. Older Max 30 captures cover the first six conditions. The comparison tool leaves their beltway measurements blank. Compare the shared conditions individually because the overall verdict includes every condition in the run.

The default build includes DXR. To add DLSS Super Resolution, supply the NVIDIA SDK and the application's own NGX GUID with `build.bat game-engine --dx12 --dlss-sdk "D:\SDKs\DLSS" --dlss-project-id "%JSD_DLSS_PROJECT_ID%"`. Use `--no-dlss` to clear the cached SDK. Set `JSD_D3D12_ADAPTER_LUID` to an adapter LUID from the diagnostic output to override adapter selection. `JSD_D3D12_FRAME_LATENCY` accepts 1 (default), 2 or 0 to disable the waitable presentation path.

Compare `--raster-profile` (native Max with city rays off), `--max-profile` (native Max) and `--rtx-profile` (NVIDIA DXR, fixed DLSS Quality when available). Each takes a separate output directory. Compare matched sizes and presentation modes with `python tools/compare_route_profiles.py baseline candidate --allow-mismatch`. Check the recorded coverage before attributing a performance difference to a feature.

`run.bat --gpu-info` reports the Direct3D 12 driver and detected DXGI adapters. It marks the adapter that created the active device and reports its feature level, shader model, resource binding tier and acceleration features.

Windows borderless fullscreen uses the monitor’s configured desktop resolution. Windowed output follows the window’s drawable size in physical pixels. The **3D render scale** changes the internal render resolution independently of display output. The display menu shows the current output size.

```bat
run.bat --gpu-info
run.bat --verify-renderer
run.bat --render-profile "D:\Profiles\Direct3D12" --windowed
run.bat --minimal-profile "D:\Profiles\Minimal" --size 1920x1080 --windowed
run.bat --raster-profile "D:\Profiles\Raster" --size 1920x1080 --windowed
run.bat --max-profile "D:\Profiles\Max" --size 1920x1080 --windowed
run.bat --dx12 --release --max30-profile "D:\Profiles\Max30" --size 1920x1080 --windowed
run.bat --rtx-profile "D:\Profiles\RTX" --size 1920x1080 --windowed
run.bat --route-profile "D:\Profiles\Routes" --size 1920x1080
py -3 tools\compare_route_profiles.py "D:\Profiles\Before" "D:\Profiles\After" --csv "D:\Profiles\route-comparison.csv"
```

`--backend-info` reports the rendering API and feature support. The render profile records frame times and the renderer’s available pass counters.

The route profile captures dry daylight, dry night, and wet night on each of the same motorway and city routes. It records 120 measured frames per condition at a fixed internal resolution with VSync, interpolation, and dynamic scaling disabled. It uses High on hardware renderers and Minimal on software renderers. Add `--windowed` after the size option to sample desktop presentation.

Capture a baseline and candidate with the same renderer, resolution, and presentation mode. Pass each output directory to `compare_route_profiles.py`. If a directory holds multiple captures, select the specific `ApexRelay-FPS-*` folder. The tool reports P95 and P99 frame time, per-pass GPU time, upload fence waits, queue waits, and RAM and VRAM use for each scenario. Sample counts show the coverage of asynchronous GPU timestamps and hardware counters. Blank values identify unavailable measurements. Use `--allow-mismatch` when comparing configurations such as Direct3D 11 and 12. Each backend can group different work into the same timing category.

Run `test.bat --matrix` after building both configurations with tests to check native graphics startup, rendered frames and the Windows regression suite.

### Smart App Control

Smart App Control can block a local Windows build if it cannot establish trust in the game or one of its DLLs. Use a code-signing certificate issued by a publisher-signing CA in the Microsoft Trusted Root Program. Make the certificate and its signing provider available in your Windows **Current User → Personal** certificate store and install the Windows SDK Signing Tools. [Microsoft signing guidance](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/code-signing-for-smart-app-control)

```bat
set "JSD_SIGN_CERT_SHA1=YOUR_CERTIFICATE_THUMBPRINT"
build.bat --sign
run.bat
```

`build.bat --sign` signs the selected configuration's executables and compiled runtime DLLs with SHA-256 and verify the timestamped signatures before continuing. Set `JSD_SIGNTOOL` to the full path to `signtool.exe` if the SDK tool cannot be located. `JSD_SIGN_TIMESTAMP_URL` overrides the RFC 3161 timestamp service. Run the signing step for each configuration you intend to launch or distribute. Smart App Control remains enabled.

### Build output

Linux and Windows builds use all detected logical CPUs by default. Set `RACE_JOBS` or pass `--jobs N` to use a specific limit. Windows builds share the compiler worker limit across game and dependency projects through MSBuild's MultiToolTask scheduler.

On both platforms build launchers show the compiled targets and diagnostics and save the stage logs in the build directory. They print and save `build-summary-release.txt` or `build-summary-debug.txt` with the game and engine version tags, stage times, and exact byte sizes for the binaries, linker inputs, and resolved runtime libraries. Dependency names without a resolved file are listed with their resolution status.

## Graphics and display

A fresh profile uses the **Performance** graphics preset in borderless fullscreen at the desktop resolution. All stock presets, including **Minimal** and **Performance**, draw to at least 500 m using distant geometry. Existing stock presets adopt the new distance automatically. The FPS and frame-time overlay starts on. The game saves display and graphics choices, including custom settings, when they change and on a normal exit. Camera and transmission choices return on the next launch. Earlier profiles are imported automatically. Toggle the overlay with **F3** or in Settings. It stays in the driving HUD and uses measured frame time including presentation.

**Minimal** targets 30 FPS while driving. It uses 4× anisotropic filtering where available, adds detail to nearby surfaces and tightens the field of view during nitrous injection without the full-screen boost effect. At 1920 × 1080 it starts at 1440 × 810 and can drop to 1152 × 648 after sustained slow frames. The HUD stays at display resolution. The preset uses the authored asphalt, up to 256 px material maps, basic wet-road reflections and spatial upscaling where supported. The first 128 MiB of staged mesh payloads stay in memory. Additional immutable geometry uses a compressed, session-only cache in the user's cache directory on Linux or the temporary directory on Windows. At registration, individual texture levels of 256 KiB or more above the current quality limit can also use file-backed storage. Select Minimal before loading the city to minimize startup memory. Raising the quality restores the source bytes. The game falls back to RAM if it cannot write there. A cache on a RAM disk can still consume system memory.

Use `--minimal-profile DIRECTORY --size 1920x1080 --windowed` to check performance. In the new run folder, check the adapter in `route-profile.txt`, then open `routes.txt` for FPS and the count of frames over 33.33 ms. The summary includes median and 95th percentile frame times. Each of the six runs includes 24 warm-up and 120 measured frames with VSync off. Camera and weather are repeatable. This test exercises traffic, physics and city rendering without the driving HUD. Use F3 to check normal play with your usual display settings.

For a repeatable **Max** comparison, use `--max-profile DIRECTORY --size 1920x1080 --windowed`. The two routes each run in dry daylight, dry night and wet night conditions. Max stays selected even on software drivers, which can take much longer to finish. The run disables frame interpolation and adaptive resolution. Check `requested.ini`, `effective.ini` and the adjustments in `route-profile.txt` for driver and backend limits. Each scenario saves a lossless PPM frame. Compare two completed runs using `python3 tools/compare_route_profiles.py BEFORE AFTER` with the respective run folders. Keep the display size, hardware and driver the same.

For a longer session, add `--diagnose-fps DIRECTORY`. The process writes `memory.csv` about twice a second while sampling is active. Each row gives the current and peak process working set, system usage and available GPU counters. Windows adds private commit and Linux adds anonymous resident pages and swap. Blank fields mean unavailable. The peak includes time before sampling began. Close the game normally to finish the detailed frame report. A partial memory log can survive an interrupted run. Read the log with `python3 tools/analyze_memory.py DIRECTORY` or `py -3 tools\analyze_memory.py DIRECTORY`. Pass a specific run folder if the directory holds multiple runs.

For adaptive Minimal comparisons, also check the range of internal pixel counts. The same display resolution can have a different rendering cost on two runs. The route comparison tool includes the fraction of frame times above the target and the median rendered pixel count.

A pair of values such as `HIGH / MEDIUM` shows the saved request and the active renderer setting. Advanced shader and lighting options are managed by the presets. Existing custom profiles retain their saved values.

### Resetting the car

Press **R** to return to a clear lane. The car stops and keeps its damage, tire wear, dirt, wetness, fuel and NOS in Free Drive. The pause menu's **Reset position** and the controller reset use the same action. On a timed course, the existing checkpoint and fuel penalties still apply.

Press **O** to reset and service the car in Free Drive. The service repairs damage, replaces worn tires, cleans the car and replenishes NOS. An empty tank receives a travel reserve in Open World. In Career, **O** resets the position and opens the roadside service prices. Choose a service to authorize the charge or go back to keep driving without it. Use the pause menu for a tow. Timed events retain their normal recovery rules.

With navigation active, the car follows the current section of the route, including when that direction differs from the last driving direction. Otherwise, a reset uses your last stable forward movement. Spins and short reversing maneuvers do not change it. One-way lanes and the official direction of a timed event still apply.

### Loading and HUD

The host draws a progress strip during device initialization. Once the renderer and interface are ready, three live camera moves show the selected vehicle in the gallery and performance workshop. The camera moves and zooms at the active aspect ratio and render scale. The car keeps its paint, wheels, tint, body kit, suspension height and current damage. The sequence uses resident room geometry and real lights. Press **Esc** or **B** during a cancellable load to go back. For reproducible studio and minimap views, run the game with `--capture-loading DIRECTORY --size 1920x1080`.

The four minimap letters follow the same directions as the full map. North is cyan. All letters stay upright as the road view turns.

Switch **Driving HUD** to **Compact** in Settings for a smaller speed and gear display and quieter overlays. The radio display stays above the weather in the upper-right corner. The FPS and frame-time overlay remains separately configurable.

The HUD, map, showroom previews follow their submission order. In regular driving F12 captures the scene before HUD drawing. Frame interpolation is optional during driving with vertical sync on a display of at least 90 Hz while frame time is below 50 ms. Each presented frame receives the HUD at display resolution.

Street lamps project a tapered shaft from the center of the fixture. The flare changes with viewing angle and fades behind obstructions. The OpenGL and DirectX 12 paths share the same cone calculation. The legacy DirectX 11 renderer uses a lower-cost approximation.

At High local-light detail with Medium or better shadow quality, up to two nearby streetlights project scenery shadows. Their illuminated areas add independently and share the same shadow fade in fog. Low-detail lighting retains its existing long-range unshadowed lamps. The sun uses its mapped cascades near the camera and can use building proxies beyond them.

The high-detail geometry retains its instance transforms when indexed meshes and meshlets share a frame with CPU-drawn geometry.

Camera height is limited by the surface below the lens, including the raised promenade and the garage floor. The camera can look down and orbit below the car’s horizontal plane when there is space. Streetlight selection uses the car’s position and heading, so orbiting does not switch nearby lights on or off.

At startup the renderer links or restores the shaders needed for the saved graphics preset. Driving warmup also prepares the lens, temporal scaling, and virtual material programs used by that rendering path. Driver-specific program binaries are cached and compressed when they save space. Other effects prepare their shaders when first enabled.

Glassport ships prefabricated material sets with prefiltered mip chains for asphalt, paving, kerbs, timber, brick, roofs, tree bark, soil, water, and interiors. Windows have furnished geometric bays near the street with twelve interior designs, including meeting rooms, equipment racks, plant rooms, music rooms, cafés and laundry rooms. Distant floors use twelve separate façade atlases. The city warms the coarse opaque tiles before the first drive. GPU visibility feedback streams finer pages into a shared physical cache. Roads and connected junctions share metre-scaled world UVs. Sidewalk slab joints follow street stationing on straights and curves, fan around corner curbs, and follow the riverwalk on the quays. Lane markings follow the road spline and sit on the rendered road surface. Most other world materials use triplanar mapping, and window atlases follow the building elevations. Material occlusion reduces indirect light in small recesses.

Paint uses roughness variation from the packed material map and softer clearcoat. Existing normal maps supply fine relief, with procedural detail limited to nearby surfaces. Matte rubber, concrete and timber respond differently from paint, metal and glass. Plane trees, birches, willows and orchard trees have tapered branches and layered leaf sprays with distinct silhouettes. A shared cutout atlas supplies the leaf shapes and diffuse wrap softens backlighting.

The garage uses a directional key and a prefiltered studio environment. Outdoors, the sun supplies the shadow maps. Nearby street fixtures and player headlights still illuminate the road. Sign and signal lamps retain their emissive surfaces. Performance uses environment lighting and an inexpensive contact AO path on compatible hardware. High and Max add filtered ambient occlusion, screen-space reflections and local probe updates. Bloom and distance haze follow their own settings.

To regenerate the original material assets, run `python3 tools/bake_glassport_materials.py` with NumPy and Pillow installed. Building and running the game uses the included assets.

Choose **Settings → Graphics** to select a preset. The preset reads **Custom** whenever the rendering and scenery settings differ from all four presets. Matching a preset restores its name. Click the arrows or use Left and Right to step through values. Select an on/off setting to toggle it.

| Preset | Internal scale | Anti-aliasing | Surface textures | Lighting and detail |
|---|---:|---|---|---|
| Minimal | 60–75% at 1080p | Off | 256 px | Compact forward rendering, basic wet-road highlights and vehicle contact shading |
| Performance | 57%, 70%, or 85% | FXAA or SMAA | 512 or 1,024 px | Device-dependent resolution, filtering, shadows and scenery detail |
| High | 90% | Temporal | 2,048 px | 2,100 m view distance, detailed materials, shadows, reflections and clouds |
| Max | 100% | Temporal when scaled | 4,096 px | 6,400 m view distance, 7,200 m skyline, native temporal AA and the highest supported lighting settings |

At Max, asphalt texture remains visible under the reflective film. Water collects unevenly, and rain disturbs the reflections. Vehicle paint and glass respond to shelter. Contact shadows follow wheel steering and suspension. Up to three nearby moving traffic vehicles contribute tire spray within the existing particle limit.

Prior stock Minimal, Performance, High and Max profiles migrate to the corresponding presets. Other saved configurations retain their values and are classified by what they match on the active renderer.

The single Graphics screen covers display mode, V-Sync, render scale, anti-aliasing, textures, shadows, screen-space reflections, draw distance and motion blur. On Linux it also offers display resolution. Windows fullscreen uses the native desktop resolution. Use **Reset to Performance** to restore the preset appropriate to your hardware. The game shows a blank progress bar screen during shader preparation and initial city loading.

Performance draws scenery to 500 or 600 m with a full-resolution HUD. Motion blur follows the movement of the camera and individual objects. The driving cameras retain focus on the car while depth of field softens objects outside the focus plane. Set the focus distance, aperture and blur radius in **Camera & lens**.

Temporal AA reconstructs the image across 16 subpixel sample positions with separate handling for motion, depth, and transparent surfaces. High starts with temporal reconstruction at 90%. Max starts with native temporal AA and rejects history that belongs to a different surface at moving edges. A display-resolution edge filter keeps diagonal edges smooth when the camera settles.

Press **F12** to save a screenshot at the current output resolution. Choose **Settings → Screenshot format** to switch between JPEG (`.jpg`, default, quality 94 with full colour resolution) and lossless PNG (`.png`). The game remembers the selection for future sessions and benchmark captures. Regular driving captures omit the HUD. A confirmation appears after saving. The drive benchmark includes the HUD and writes to the run folder. The startup splash, menus, map, graphics benchmark and loading screens include their visible interface. Press F12 once per image. The game reads back the frame on the render thread, then hands encoding and saving to one worker. A second capture waits for the previous write if necessary. Outside the drive benchmark, the game saves captures to the `screenshots` folder next to its preferences. The console prints the full path.

Dry asphalt retains its aggregate, repairs, and rough direct-light highlights. A damp road darkens as it retains water, and a heavier film gradually reflects its surroundings. Puddles keep sharper reflections. **Street reflections** controls that wet response. Basic uses the sky and nearby light pools. Screen Space adds traced reflections, and Hybrid blends two local captures for offscreen detail. The engine's indirect specular material weight preserves direct lighting at every setting. Car paint, architectural glass, and metals keep their own material response.

Glassport has stepped office towers on central avenues, brick apartments and shops along the waterfront, and pitched-roof houses and workshops on the outer road network. Planting, front paths, railings, and loading doors distinguish the parcels at street level. The harbor water uses traveling directional waves, fine ripples, and rougher reflections in wind and rain. Shallow street puddles have a separate, smaller ripple scale.

Glass-fronted offices and towers have recessed lobbies with transom signs, glass doors, and reception furniture. Metal sunshades project in front of selected upper windows, and apartment balconies carry planted boxes. Avenue junction signs use the connected street names. The river walk has mounted rescue rings, and cast-iron service covers have identification letters, grip bars, and key slots. The smallest details stream near the camera according to Material detail.

Tall office buildings carry the finish and window spacing of the upper floors down to the entrance hall. Recessed doors, the reception desk, seating, planters and illuminated signs sit inside the lobby. Outdoor food counters with shaded seating occupy level plots off the sidewalk. The street furniture pass places hydrants and paired recycling bins around public paths.

Glass podiums have an aluminum mullion grid, spandrel bands, stone bases, and metal door rails and tracks. Masonry façades use deep sills, lintels, and segmental stone arches. House fronts include shutters and stepped entries, workshops have door tracks and protective guards, and retail fronts have paneled bases, transoms, and pilasters. The relief atlas keeps major features legible at a distance. Smaller details stream within 32, 56, or 86 metres according to Material detail.

Glassport has brighter reflections on coated tower glass and storefront glazing, with local street captures along the main avenues. Brushed metal window caps, spandrel louvers, entry intercoms, address plates, rain pipes, and workshop conduits add detail up close.

LED storefront fascias and double-sided projecting signs identify shops by name and logo. Glassport has 24 additional business designs with bookshops, florists, bakeries, cafés, bike shops, tailors, camera shops, and record stores. Their display windows use different stock and fixtures. Rooftop boards and transit displays carry twelve local campaigns, including the Relay Cup and Glassport Ferries. The panels use separate color and emission textures and dim as daylight fades. Nearby lighting can carry the larger signs' color into wet streets. The panels stream in scenery batches and use the existing reflection and lighting budget.

Foundry Bridge has steel side arches with paired hangers and bearing plates. Across the city, bridge girders and cross braces sit beneath the decks. Selected skyline towers have cross-bracing, fins, or open-frame crowns over planted podium terraces. Avenue transit stops have curved glass canopies, framed windbreaks, and route boards.

Glassport's waterfront landings have timber pontoons, steel gangways, mooring cleats, and rubber fenders beyond the quay rail. The curb inlets follow the road surface and stay clear of lane markings. Westgate Market has arched fanlights and a glazed canopy on steel brackets. Eastbank Ferry has an enamel-trimmed entrance hood and a ticket window. The Orchard Press has exposed gable trusses.

Steel gantries point to connected streets and bridges. Green advance direction signs appear on the right before major junctions and Beltway 40 entrances. Their arrows follow the connecting streets, and the distance shown is measured along the approach. Large LED billboards light up arterial roads and the beltway, with sizes and setbacks fitted to each site. Selected tower roofs have louvered ventilation housings and railed service decks. Workshop shutters have guide rails, rolled housings, bottom seals, and latches.

Bridge approaches have flush expansion joints with steel edges and a dark flexible seal. Rail-mounted markers sit above the parapets. Office and tower lobby canopies have individual glass panels, a metal frame, and wall-mounted stay rods.

The city grid opens into curved parkways at the lake and sweeping S-bends through the orchards. Route guidance, minimaps, lane markings, curbside lots and tire contact follow the same centerlines. Asphalt, kerbs, sidewalks and terrain share surface boundaries. Road crowns and kerb ramps ease into junctions. The parkway layout takes inspiration from Boston’s Emerald Necklace. [Parkway map](https://www.cityofboston.gov/parks/pdfs/emeraldn.pdf)

Downtown avenues have four or six travel lanes, with curbside parking bays on wider shoulders. Major bridges have four travel lanes. Cafés have outdoor seating and planters. Transit shelters and standalone bus stops have route signs and timetables. Waste bins, hydrants, service cabinets, and bicycle stands sit back from the travel lanes. The driving minimap shows the actual building footprints, width of the streets and pavements, major lane dividers, crossings, water, and the nearest street name. It shares the full map’s route colors and race, fuel, workshop, repair, dealer, and waypoint icons. Its range increases with driving speed.

Street lamps brighten at dusk, at night and in poor visibility. Their lenses and facing traffic signals use depth-tested sprites through 554 m and fade toward 640 m. Minimal uses up to four nearby road lamps and Performance uses up to eighteen, depending on the active renderer. The pools are short-range, unshadowed spots in the existing lighting pass. Higher Local Lights settings extend the reach and include building and transit fixtures.

The west end of Foundry Bridge has a brick-and-stone clock house and three street-facing shops on Canal Avenue. Street age and wheel wear blend into continuous asphalt at junctions. Granite kerbs and concrete paving share their mesh boundaries. The masonry uses 0.72 × 0.36 m ashlar. Street lamps, shop lights, and wet highlights have distinct strengths. The chase camera tracks the car's cabin as the focus point when autofocus is on.

Street-facing, side, and rear façades have recessed windows above street level. Metal mullions, stone lintels, shutters, projecting sills, and balcony rails cast shadows against the upper walls. Furnished storefronts and selected rooms have desks, lights, and shelves behind reflective glazing. Distant floors use curtain glass, masonry, siding, and workshop atlases with relief, roughness, and emissive maps. Those atlases retain finer mips across a street or plaza.

New connected local streets serve houses and low-rise shops outside the Beltway and dense blocks nearer downtown. Building plots reserve a clear approach to the public sidewalk. Spare developable plots can hold pocket parks, plazas, or courts, shown in green on the city map. Cafés, clubs, groceries, bakeries, pharmacies, and bookshops differentiate their storefronts. Upper floors use 20 additional window layouts, and the skyline adds faceted shafts, narrower upper floors, and distinctive crowns.

Glassport uses 120 façade atlases and 36 furnished interior designs. Each room has a matching unlit state. The compiler builds BC7 colour, BC5 normal, roughness and emission chains for all 156 sheets. The source PNGs include all the authored levels. Building materials are assigned by parcel, so the lobby, middle floors, and crown keep their identity.

The skyline uses shared, always-available coarse maps. Smaller colour and night-light mips remain resident for the wall sheets. The streaming system predicts which surfaces will become visible along the road and at nearby junctions. It gives preview textures priority over fine relief under load and budgets close-up interior detail separately. Slower frames on fast roads advance the CPU scan farther within the same texture slot limits.

The city preloads scenery within a region 20% wider and taller than the viewport in screen space. As the car moves, it also prefetches terrain tiles and architectural detail along its heading and upcoming navigation turns. Visible detail gets upload priority. The main passes draw within the viewport and skip scenery fully hidden by solid buildings. Nearby geometry can still contribute to visible shadows and reflections. Utility covers follow the road surface and runoff leaves subtle color changes along the gutters and paving edges.

Road paint and utility covers use depth bias to stay in front of their pavement at long range. Surface relief, window interiors, glass refraction and secondary vehicle lights ease out with distance. Fog, glass, light sprites and tire spray compose in HDR before antialiasing and the driving HUD.

High material detail requests the configured texture limit for nearby city surfaces and façade atlases where the original maps support it. Fine geometry uses a wider exit distance to avoid rapid switching. Large mips stream in rows or compressed block rows under a 512 KiB frame budget. Each mip becomes visible after all its rows arrive.

**Off-screen reflection rays** supplement screen hits and cubemap captures on nearby glossy asphalt and puddles. Rays intersect the city’s static building proxies in a GPU hierarchy. Max enables the feature automatically. It is also adjustable in the Lighting page.

**GPU frame-time target** defaults to 60 FPS in Performance. Sustained GPU load reduces samples for occlusion, screen-space effects, cloud and fog integration, and optional world reflection traversal. Sustained headroom restores samples. The target preserves the selected render resolution, geometry, texture limits, and shadow maps.

Glassport uses the Sundog showcase's photographic sky, scanned gravel, and two rock assets. The sky fades into the local atmosphere as weather and sunlight change. Boulders share their streaming meshes and textures across the city, and animated grass fills exposed verges. Gunmetal shutters, pipework, valve controls, and lit steam mark service areas and the Foundry Pump House. [Asset credits](game-assets/assets/glassport/CREDITS.md)

## Garage and driving

Open **Garage → Car model** and use Left / Right, the controller D-pad or the on-screen arrows to cycle through all installed playable cars in performance order. The counter shows your position in the lineup. Each car keeps its own performance tune, paint and installed upgrades. The selected car is saved for your next Open World drive. Continue and Load game restore the car from the chosen session. The powertrain panel shows peak torque, brake horsepower (BHP), and metric horsepower (PS). Vehicle slot numbers preserve existing garage, Career and race data.

The Daybreak 20 uses three detail levels with fitted factory panels, separate lamp housings and unmarked wheels.

### Export one vehicle at a time

Run `python3 -B tools/zip_vehicles.py car-assets/assets/vehicles`. Each GLB gets its own archive under `vehicle-zips/`. Only archives over 50,000,000 bytes are split. Editing one vehicle leaves the other ZIPs untouched. See [the vehicle guide](VEHICLES.md) for staging and failed-push recovery.

### Import a new car

Run the usual build. If `car-assets/assets/vehicles/` has no vehicle inputs, the build restores the player, NPC and PT models from `car-assets/vehicle-zips/assets/vehicles/`. Run the cleaner before rebuilding to refresh unchanged extracted copies after an archive update. You can also supply loose GLBs and ZIPs directly in `car-assets/assets/vehicles/`. The pre-build processor automatically extracts the required GLBs and matching JSON sidecars into temporary build storage. A loose GLB takes priority over an archived copy with the same relative path. You can replace the entire fleet. The pre-build processor creates the vehicle catalog, stores the wheel mounts and prepares the meshes for both loose and packaged games. See [the vehicle input guide](VEHICLES.md) for requirements, optional calibration and incremental builds.

## Open world

Choose **Open World** to start in Glassport. Dense streets extend through the beltway interior around the existing downtown and waterfront. The new districts have open plots between streets. Outside the beltway, country roads connect the existing rural sites and motorway approaches. Tree pits, cast-metal grates, transit shelters, and seating furnish the avenues. Major avenues have four to six marked travel lanes, wider sidewalks, and longer signal arms. The map and minimap show the larger streets with wider strokes. The fourteen city events and waypoint navigation share the city road network. Closed-course races use the full marked race width.

Open World traffic uses the same chassis, suspension, tires, and collision physics as the player. Drivers follow right-hand lanes, slow for curves and cars ahead, stop for red signals, and yield when they cross or merge. Impacts can shove or spin cars. Hard hits dent panels, break lights, and can leave detached parts on the road. Nearby engines, tires, and collisions are audible from their positions. Drivers may honk when hit or cut off. A driver held up by the player in their lane may honk after a random delay.

The river promenade follows both developed banks through stepped seating courts, timber landings, shaded seating, planted terraces, and low path lighting. Ramps and landward transitions lead from the quay to garden paths. The deck and ramps support tires and chassis, and railings, planters, bollards, and pergola posts have collision geometry. The river and lake have shoreline guards. A car that reaches open water returns to the closest usable street lane. The stepped public spaces take inspiration from contemporary waterfronts in Chicago and Hamburg. [Chicago Riverwalk](https://www.sasaki.com/projects/chicago-riverwalk/) · [HafenCity terraces](https://www.hamburg-tourism.de/sehen-erleben/hamburg-maritim/marco-polo-terrassen/)

Yellow centerlines separate opposing traffic. White dashes separate lanes going the same way, and white edge lines separate travel lanes from shoulders. Crosswalks, stop bars, direction arrows, and parking bays follow the surveyed pavement. Paint stops where street footprints meet. [FHWA marking reference](https://mutcd.fhwa.dot.gov/pdfs/11th_Editionr1/part3r1.pdf)

Downtown towers cluster around seven centres. Glass curtain walls and architectural concrete share the large urban buildings. The generator balances towers, offices and blocks of six or more storeys separately. Brick belongs to the historic stock. Short streets need room for building plots, and the ground follows the sidewalk past each forecourt.

Look for planted islands at converging routes with enough clear space. Through streets and compact T junctions keep direct lanes. Follow the traffic signals at junctions with four or more arms. On an approach without lights, a row of white triangles marks where to yield.

All six stations have a lit entrance with a local route board. From street level the stairs and paired escalators rise in a straight line along the tracks, with level landings between flights. A glass lift beside the lower landing opens on the island platform. This is animated scenery viewed from the car. Use the station marker for travel. The airport line now follows the public side of the perimeter, avoiding the ridge south of the terminal. The route height follows local road and motorway clearance with a maximum grade of 2.8% and level platforms.

Glassport uses metre-scaled rolled asphalt and staggered concrete paving. Intersections, Civic Square, driveways and adjoining sidewalks use the same terrain mesh, including their kerb transitions. Scanned brick and concrete, cut-stone kerbs, chipped paint, roof coverings, timber, and weathered glass have their own surface detail. The texture streamer prioritizes the highest mips for nearby surfaces. [Scan credits](game-assets/assets/glassport/CREDITS.md)

Shop windows have stocked shelves and lighting set back behind the glass. Warm Foundry fixtures and cooler civic LEDs create distinct pools of light. The pools fade continuously with distance, with streetlights and building fixtures using separate budgets. Low fixtures light bridge walkways and riverwall steps. As rain accumulates, asphalt develops a more continuous reflective film while puddles retain sharper highlights. Local lights reflect even on Basic. Screen Space and Hybrid capture the surroundings, including nearby storefronts and signs.

Press **M** or **D-pad Down** to open the full map. Each event and service uses the same symbol on its pin and in the destination list. Focus an entry to read what it offers. In Open World, select an entry or click a street to set a waypoint. Close the map with **M**, **Esc**, or **B** to follow the cyan arrows. The arrows stay at fixed positions on the planned route and fade as you pass. Taking a wrong turn recalculates the route. Race arrows sit at fixed intervals around the course and change color to indicate braking. Glowing start gates match their map pins. Westbank is lime, River Crossing is cyan, Orchard Run is amber, and Lakeside is violet. The HUD map zooms out with speed to show more of the route ahead.

In Open World, click a destination on the minimap or select a visible pin, list entry or street on the full map. Confirm **Fast Travel** with the button, **F**, or controller **X**. Your car arrives stopped and keeps its fuel, tuning and condition. The destination determines the parking bay or public road approach. Race and workshop entry rules still apply. The minimap shows destinations only within its current range.

**Northstar Motor Park** is northeast of the city. Seven events on Northstar Drive use the same start straight. The South Esses and East Bend extend beyond the oval. At the eastern fork, Riverside makes a longer loop before rejoining East Bend. Enter Grand Prix or Endurance for combinations of the two outer sectors. The cyan route on the map leads to the race entrance. The racing line inside the park follows the selected layout.

Glassport has 23 fuel stops identified by pump icons on the full map. Follow the painted arrows from the widened entrance into either one-way asphalt pump aisle. Each of the four pumps has its own round, glowing refuel pad. The HUD shows the amount of fuel, the station rate, and the total price before you press **Enter / A**. Continue through the marked exit to leave. Career charges the purchase to your balance and buys only as much fuel as your cash covers. Sandbox records the same price in total spending and has unlimited funds. The purchase price rounds up to the next whole dollar.

Scroll over a block to zoom around the cursor. At close range, the map draws building footprints and shows the road name under the cursor. Middle mouse drag pans, and **Home** or right-stick click returns to the car. The full map draws directly to the display while the race clock is paused. Losing window focus during driving or while the map is open pauses the race.

**Foundry Garage** is on Canal Avenue near the Open World start. Drive through the open door, stop in the marked bay, and confirm **Enter Garage** with **Enter / A**. In Open World, the garage opens on your current car. Pick another model and choose **Return to driving** to leave in that car. Each car keeps its own fuel and damage during the session. In Career, use the Career garage or safehouse to switch owned cars. Career tuning workshops service the car you drove in.

The **Glassport Beltway** covers 14.5 km, with a divider separating three marked lanes in each direction. Sixteen ramps connect to local roads at four grade-separated interchanges. Raised signs on the right announce each exit, and overhead gantries mark the approach to the exit lane. Dedicated spotlights illuminate both signs at night. Approach arrows distinguish continuing lanes, exits and merges. Exit gantries belong to departures. On-ramps carry destination panels on the verge, clear of the main carriageway. City approaches use street-name blades, speed limits and one-way ramp signs. The city map and minimap show the beltway in blue. Route guidance takes the correct carriageway to an exit when you set a destination while on the beltway.

In Open World, each race ring shows the event name and requirements, even when your car class or career level prevents entry. Slow to 21.6 km/h or less and press **Enter / A** when prompted. If you are parked in a service bay, move out of the bay to enter the event. Event cards and race summaries list the required driver level and eligible car classes. Starting a city event uses the car's current fuel, nitrous, and wear. Returning to the city after a finish restores the condition recorded at the finish line. The navigation panel displays the distance along the entire remaining route.

Races and free roam use the same roads, terrain, water levels, and obstacle shapes. Race chevrons show turns, and a checkpoint validates each street on the selected route. City roads stay open during the event. Select Championship from the main menu for a four-round series.

Orchard Run starts beside a covered grandstand and an eight-bay pit building. The starting grid lines up with the race positions, and catch fencing and a pit wall follow the grade of Orchard Belt. The following section has 4.3% banking, low kerbs, and paved runoff with separate tire contact. The start straight, corner treatments, and trackside layout draw on LibreCorsa's circuit references. [LibreCorsa press gallery](https://librecorsa.org/press#rise)

## Career

Choose **New career** on the title screen, select one of six drivers, and confirm the difficulty. Driving starts in the worn Gritline 16 on the Moorland Safehouse driveway. The new driver has **$2,000** for fuel, service, and upgrades.

Finish events to earn prize money and driver experience. Finish position, venue, car class and rival skill affect the payout. The top career status bar displays the current driver, level, progress toward the next level, cash, active car class and score, and body integrity. It stays visible in the career garage, on the map, and during driving. The **Progression tree** shows driver levels 1 through 20 and the requirements for powertrain, chassis, and body upgrades. The character, experience, cash, fitted parts, mileage, fuel, and wear are stored in `career.txt`.

Existing careers keep their garage, funds, debt and experience. Saves from before the experience system receive XP based on past finishes. Choosing **Start new career** in the career garage archives the previous profile and its automatic checkpoint before the new profile is saved.

Drive to Harbor Auto Repair when the car is still running. If it cannot drive, press **O** for roadside service or choose **Tow to repair shop** in the pause menu. Towing costs **$195** and brings the same car to the shop with its damage and fuel level intact. **Roadworthy service** restores enough condition and fuel to get back on the road. **Full restoration** also repairs cosmetic and structural damage. A disabled car qualifies for emergency credit for the tow and roadworthy service if you are short on cash. Up to half of future prizes repays the balance.

Westbank Motor Exchange displays the Daybreak 20. Park inside its marked bay and press **Enter / A** to open the showroom. The career garage tracks the car’s condition, mileage, paint and performance upgrades.

Every timed event has a minimum career level and an entry range within car classes **1–20**. The map, minimap, career event list, and roadside prompts reveal races as the driver's level and the fitted car meet those requirements. The eight outer sprints, circuits and endurance events follow the same rules. Free-drive outside a career uses the car's class alone. A car starts in its factory class and can move up to three classes higher, capped at class 20. The Gritline 16 starts in class 1 and can reach class 4. Fitted performance hardware raises the score and can change class. Cosmetic work raises the score only. Quick setup adjustments leave the rating unchanged. The workshop previews the score and class before fitting a kit.

Rivals use different models and fitted upgrades within the player's numbered class. In classes with few eligible models the grid repeats eligible cars. Difficulty affects reaction, cornering pace, and braking margins.

Each workshop has its own building and working floor. **Independent shops** stock entry-level kits and admit drivers from level 1. **Performance shops** admit drivers from level 5 and stock the middle tier. **Specialists** admit drivers from level 12 and stock race-grade equipment. Each kit still has an individual level, price, and fitment requirements. Workshop map markers and entry prompts appear when the driver reaches the required level. Choose Vine Farm or Beacon Hill for early performance work and Fen Cross or Slate End for early bodywork.

## Time and weather

Choose **Pause → NPC traffic** and press **Enter**, use left or right, press controller **A** or click the row. The switch starts on. Switching it off clears moving civilian vehicles and their collisions in the open world. You can also change the preference during a race for when you return to the open world. Switching it back on lets traffic return gradually after you resume. The game remembers this preference across drives and restarts. Race opponents, parked cars, aircraft and traffic lights keep working.

In the pause menu, select **Day / night +12 h** to advance the local clock exactly twelve hours. Press **Enter**, click the row or use controller **A**. Repeat to return to the original time. It works in Release and Debug. This session-only preview leaves race progress, timers and weather unchanged.

Use **Pause → Weather** during free driving or a race. Click **Automatic**, **Clear**, **Overcast**, **Showers**, **Heavy rain** or **Sea fog**. With the keyboard or controller, press **Tab** or a shoulder button to switch panels, move up or down and confirm with **Enter** or **A**. The forecast continues in the background while you drive. Choosing **Automatic** returns to that forecast. Rainwater already on the road dries gradually. Manual conditions apply to the current session and loading a save restores the automatic forecast.

Tire effects respond to frictional work and the rate at which the tread sheds heat. Dry, sustained wheelspin or sliding on pavement can produce rubber smoke. Water cools the contact patch, and spinning on a wet road produces spray. The smoke follows the wind after grip returns. The tread heat estimate is used only for effects.

A full in-game day takes **30 minutes**. A translucent panel in the upper-right driving HUD shows local time, current weather, and a countdown to the next forecast condition. Time advances while driving and during the live Results background, continues across open-world race entries, and pauses in the full map and other menus. Sunlight, shadows, the sky, streetlights, building lights, and headlights respond to the time of day.

At **Max**, the sun casts a solid car silhouette. The shadow follows the vehicle, terrain and time of day. Tyre rotation and fine body details no longer redraw holes in the silhouette. Cloud cover softens the sun and a thick storm deck removes its direct reflection. The visible sun creates a lens reflection when bloom is enabled. Passing behind an opaque building or bridge blocks the effect.

On clear nights the sky darkens away from Glassport. Faint stars become easier to see as you leave the lights behind. Street lamps, the city glow, lunar brightness and weather control their visibility. Moonlight adds cool fill to the road and bodywork. For a quick comparison, stop on a dark country road and look up using the middle mouse button, then visit the city at the same hour.

New careers start on dry roads at 06:34. Sandbox sessions start at 15:12. Clear spells last 1½–3½ minutes of active play. Other conditions last roughly 40 seconds to 2¼ minutes. The weather schedule randomly chooses a different condition and a duration at each change, with heavy rain and sea fog appearing less often. Transitions take about 11 seconds. Rain changes visibility, sound, spray, road sheen, and tire grip. Roads stay damp after rain and dry gradually.

## Saving and continuing

Pause while driving and choose **Save Game** to write the manual slot. **Load Game** opens that slot from the title or pause menu. **Save and exit to main menu** and normal application exit write the separate **Continue** checkpoint. Career and championship results also update Continue. Loading a driving checkpoint restores the car, fuel and wear, race grid and lap timing, time of day, weather forecast, and any active map destination selected from the destination list. Continue also recognizes an existing Career profile or Championship when no checkpoint is present.

## Race formats

The driving HUD shows total race progress across every lap, based on the checkpoint sequence. It reaches 100% at the classified finish. The race clock starts at the green flag. Lap and race times account for when the car crosses the timing line within each simulation step.

In a race with opponents, colored markers show their positions on the minimap. The markers for the cars directly ahead and behind have a white ring. If either car is outside the visible area, a matching arrow points toward it. The HUD shows each rival’s name and time gap. The gap compares when the two cars reach the same point on the course and uses official finish times once both cars are classified. Manual saves and Continue preserve the timing history. Earlier saves collect new timings as the cars advance.

The full map and HUD minimap show the course centerline, clipped to the visible area. The projected racing line on the road uses the paved width to straighten the corner entry, apex and exit. Follow its position on the road and use **Target speed** in the HUD. The guide stays green at the recommended pace, blends toward amber near the limit, and turns red when the next section needs more braking than the current speed and distance allow. Tire grip, wear, rain, braking capacity and the car's setup affect the recommendation. The speed display follows your Gameplay units.

During a race the HUD shows your event personal best and best lap. Results shows the event's three fastest local runs, fastest lap, and your local rank when the finish makes the saved top eight. Records are specific to the circuit and format. Career records also use car class and opponent skill. The records save in `race-records.txt` in the player profile.

After you finish, press **Enter / A** to open Results immediately. The results retain the times already recorded and classify outstanding opponents as unfinished. Autopilot continues at a reduced pace under the live Results cameras. The race time, classification, payout, and fuel purchase balance stay fixed while you watch.

Choose **Rookie**, **Skilled**, or **Expert** before starting Open World, Career, or a new Championship. Every race has one player and seven computer-controlled opponents from the selected performance class. The opponents span a range of pace, braking, and reaction within your chosen difficulty. The Championship awards 25 points to the winner and saves standings after each round. Glassport has buildings, bridge railings, signal masts, and trees with colliders. Asphalt, paved sidewalks, gravel verges, and grass retain separate tire behavior.

| Course | Route | Kilometers per lap | Checkpoints per lap | Laps |
|---|---|---:|---:|---:|
| Westbank Circuit | Old town and western quay | 3.00 | 18 | 2 |
| River Crossing | Foundry and Sluice bridges and civic avenues | 3.91 | 27 | 2 |
| Orchard Run | South quarter and paved orchard lanes | 2.97 | 18 | 2 |
| Lakeside Technical | Eastbank lake and short urban blocks | 1.98 | 19 | 2 |

| Added event | Format | Eligible classes |
|---|---|---|
| Docklands Sprint | Point to point | Street, Sport |
| Crown Sprint | Point to point | Sport, Pro, Elite |
| Southgate Sprint | Point to point | Street, Sport, Pro |
| Exchange Circuit | Two-lap circuit | Street, Sport |
| Meridian Circuit | Two-lap circuit | Pro, Elite |
| Quayside Circuit | Two-lap circuit | Sport, Pro, Elite |
| Dragway Quarter Mile | Eight-lane standing start | Street, Sport, Pro |
| Dragway Half Mile | Eight-lane standing start | Pro, Elite |
| Glassport Endurance | Four laps | Sport, Pro, Elite |
| Orchard Endurance | Five laps | Street, Sport, Pro |

For the rendering audit and improvement sequence, see [Graphics roadmap](GRAPHICS-ROADMAP.md).

## Verification

```bash
ctest --test-dir build/release --output-on-failure
```

The simulation checks cover street connectivity, bridge traversal, race checkpoints, tire grip, drift recovery, all 48 track, class, and skill combinations, Career progression and repairs, and a heavy-rain race. Linux Mesa EGL captures cover game entry, obstacle clearance, the full map, weather and time of day, the garage, and graphics settings.

```bash
./build.sh --headless
./build/headless/apex-relay --capture /tmp/apex-relay-captures
./build/headless/apex-relay --capture-career /tmp/apex-relay-career
```

For four 720p render-profile scenes, run `./build/headless/apex-relay --render-profile /tmp/glassport-profile`. The suite covers bridge sunlight, wet Exchange Avenue at night, lakeside fog, and workshop lighting. Each scene saves a rendered frame and 24 timing samples after warm-up. On a desktop build, add `--windowed` to either command to use the display driver. Frame times include GPU completion and presentation. Pass timings are asynchronous and may refer to an earlier frame.

The engine and its dependencies retain their original licenses. The DejaVu font raster asset is accompanied by `assets/type-license.txt`.

The Nightshift Coil retains its garage slot and its three-dial instrument cluster.
