# Apex Relay vehicle inputs

## Player body surfaces in 0.2.11

The revised GLBs use locally fitted surface normals, tangent corrections and small geometry edits on painted panels. Their wheel anchors, panel topology, UVs and paint colors stay intact. Retain the supplied vertex normals when editing or exporting. The build preserves them at full detail. For lower levels of detail it selects representative samples using both position and normal direction on player paint and glass, separating samples that face different directions. Changes to the importer invalidate its conversion cache.

The model updater checks original GLBs by content before applying the changes. It also checks the game's per-car ZIPs and split ZIPs. Keep every archived volume together. Existing engine, exhaust, suspension and color settings remain in the car's own JSON. A normal build refreshes the runtime data after installation.

## Python dependencies and textured paint

Linux and Windows builds use `build/.venv`. The build installs NumPy, SciPy and Pillow with pip before the GLB batch starts. `tools/prebuild_cars.py`, `tools/zip_vehicles.py --cook` and car updates use the same setup. Listing vehicles and creating ZIPs alone require only standard Python.

For **Vehicle paint dependency Pillow unavailable**, close the build and run `python3 tools/build_python.py --repair` on Linux or `py -3 tools/build_python.py --repair` on Windows. Check any pip index, proxy, certificate or DLL errors. The build checks both JPEG and PNG support. A separate **Cannot decode embedded paint texture** error identifies the image index in the GLB.

## Body workshop packs

Keep the 35 body packs under `car-assets/assets/vehicles/body/`. Each GLB contains the variants for one matching car. The vehicle importer and per-car ZIP exporter skip this directory. The game build stages matching packs in `assets/vehicles/body/` or stores them in `relay-vehicles.pak`. Keep the body packs with your checkout when sharing a fleet. Only the matching base models need player stats.

## Change the fleet

1. Use the ZIP checkout under `car-assets/vehicle-zips/assets/vehicles/` or supply local GLBs or ZIPs in `car-assets/assets/vehicles/`. Use one self-contained car per GLB. The build searches subdirectories, accepts mixed-case extensions and spaces, and allows gaps in numbered filenames. Keep at least one playable car.
2. Run `python3 -B tools/update_car.py --list` from the checkout root to see the inputs. On Windows use `py -3` in place of `python3`.
3. Run the normal game build with `./build.sh` or `build.bat`. Rebuild after adding, replacing, renaming or deleting GLBs.

In free play, open **Garage → Car model** or enter a workshop. Use Left and Right or the on-screen arrows to cycle through the playable fleet. The counter shows your position in performance order. Each model retains its own setup. Career uses its existing ownership rules. Traffic-only models stay in traffic.

The entire lineup can be replaced. The build ignores the earlier sample folder `car-assets/input/`, any old `APEX_CAR_INPUT` cache entry and Blender projects. If you have an earlier sample you still want, copy it once into the vehicle folder. Keep backups outside that folder. Existing calibrated player and traffic GLBs are optional and retain their original settings when present.

If the usual starter or default vehicle is missing, the game uses the first installed player car. For new imports the order follows the relative filename. When dedicated traffic models are missing, traffic uses installed player cars. A career with an unavailable active car uses another owned car or receives the installed starter. Unavailable vehicles stay hidden, and the career keeps their ownership records for when they return.

## Restore a ZIP checkout

Run `./build.sh` or `build.bat` as usual. The importer first checks `car-assets/assets/vehicles/` for a local fleet. The importer ignores the body pack directory during this check. If no local fleet is present, it restores these archives before converting the models. Empty subfolders and Git placeholders are fine.

| Archive directory under `car-assets/vehicle-zips/assets/vehicles/` | Restored files under `car-assets/assets/vehicles/` |
| --- | --- |
| `player/` | `player/` |
| `NPC/` | `NPC/` |
| `PT/` | `PT/` |

Keep all parts of a split archive together, starting with `.zip.001`. The build verifies the GLBs and matching JSON files as it extracts them, checks for conflicting destinations and keeps the original archives. The source checkout needs space for the extracted files in addition to the converted models in the build tree. No manual extraction is required.

Once a local fleet is present, builds use it directly. To refresh after replacing ZIPs, run `./clean.sh` followed by `./build.sh`, or `clean.bat` followed by `build.bat`. The car-assets component cleaner also clears the extracted copies. The hidden file `.apex-extracted.json` in the vehicle folder records the generated files. Leave it in place for cleanup. The cleaner removes unchanged generated copies and keeps hand-added files, modified models and modified GLB/JSON pairs. If local models remain, those take precedence on the next build. Move them aside first if you want to restore the complete ZIP fleet.

## Vehicle roles and bus routes

Use one vehicle per GLB. The input folder is `car-assets/assets/vehicles/`. Role names are case insensitive. Subfolders, ZIP members, split ZIPs and adjacent JSON overrides are supported.

| Relative folder | Other accepted examples | Used for |
| --- | --- | --- |
| `player/` | `player-cars/`, untagged loose files | Garage, driving and occasional ambient appearances |
| `NPC/` | `NPC cars/`, `NPC-vehicles/` | Traffic subject to truck size and road restrictions |
| `PT/` | `public transport/`, `PT-vehicles/` | Rigid buses on approved routes only |

For a flat collection use prefixes such as `NPC-van.glb` and `PT_city.glb`. Explicit folders take precedence. Hand-authored archives such as `PT.zip` can contain untagged files. A mixed archive can contain all three folders. Avoid conflicting group names along one path. For a generated per-vehicle ZIP moved into a new explicit group, the outer folder overrides the old group stored in that ZIP. The previous sibling folder `car-assets/assets/NPC-vehicles/` is also read by the build for compatibility. Avoid keeping duplicate copies there.

Keep one or more player vehicles. Only player imports use persistent garage slots. A model ID can appear once in each group. The compiler stores ordinary traffic and buses under separate `npc-glb-` and `pt-glb-` names. Existing calibrated traffic slots keep their dedicated traffic assignment. Every successful batch publishes all three groups to the same runtime manifest. The build reports each source, role, size and triangle counts under `<build>/glb-cars/vehicle-report.txt` and `vehicle-report.json`.

Run `python3 -B tools/zip_vehicles.py` from the checkout root to package the editable models. With just the ZIPs and loose JSON files, the packer can refresh the embedded metadata in place. Run the normal game build for automatic validation, conversion and installation. To run the conversion before compiling, pass `--cook build/release` on Linux or `--cook build/win` on Windows. Use the same build folder when compiling for cache reuse. A custom input folder uses a separate trial registry in that build folder. Do not mix trial and production build folders.

### Buses

Export a rigid two-axle model with four wheel groups. Rear dual tyres are supported in a single rotating group per side. The maximum combined rear tread is 0.82 m. Models with a detected additional axle require a different rig. Use the actual dimensions and wheel locations. A bus must fit both the importer limits and the road network. No automatic resizing is performed. Keep articulated and independently steered extra axles out of this group.

At traffic warmup the game finds connected public curb lanes and tests the measured chassis, axle positions, steering radius, slope, junction arcs, median, curb, rail and overhead clearance. Loops are at least 500 m with at least two sidewalk stops spaced at least 150 m apart. Service vehicles follow the approved turns, observe signals, approach stops under braking and wait 4–6 seconds. They share the normal NPC cap, with at most two local buses. Enable NPC traffic for service. There are no random detours onto unsuitable streets.

With tests enabled, run `ctest --test-dir build/release -R "relay-(glb|transit|loose)" -V`. On Windows use `ctest --test-dir build/win -C Release -R "relay-(glb|transit|loose)" -V`. The `relay-transit-routes` test prints route counts per bus and fails for a model with no safe route. The game logs its dimensions and keeps that model out of service. Check units, width, length, height and axle positions if this occurs.

## One ZIP per vehicle

From the checkout root, run the following command after editing your cars.

```sh
python3 -B tools/zip_vehicles.py car-assets/assets/vehicles
```

On Windows use `py -3 tools\zip_vehicles.py car-assets\assets\vehicles`. Packing loose files uses only the Python standard library. Archive verification and conversion use the other game tools. The normal game build still requires its usual dependencies.

- For every player model, the packer validates `Name.stats.json` before publishing any car. A player ZIP contains `Name.glb`, `Name.stats.json` and, when present, the separate `Name.json` for geometry or paint. NPC and public transport assets may omit stats. Any supplied stats must validate.
- The script scans subdirectories and keeps the original files. New ZIPs go under `vehicle-zips/` with relative folders preserved. A fingerprint covers the paths and contents of the model and both JSON files. For an existing generated ZIP or split ZIP, you can edit the matching loose stats by itself. Rerun the packer to copy your changes into the archive. Other cars stay untouched.
- Loose files take precedence over their archived counterparts. Keep each edited file in a single location. A ZIP-only checkout also works with just embedded metadata. A missing or malformed player stats file stops packing. If an archive was created by hand, use `--output` with a separate empty directory to export updated per-car ZIPs while keeping the original archive intact.
- Each output file is at most 50,000,000 bytes. The cap applies after compression, including ZIP headers. A ZIP at the limit remains one file. Only an oversized model is split into sequential byte ranges such as `Urban.zip.001`, `Urban.zip.002`. Keep the parts together. A single part cannot be opened independently.
- If a car grows or shrinks, its previous generated ZIP or parts are replaced only after verification. The tool refuses to overwrite a manually created ZIP. Removing or renaming an original does not automatically delete a previously exported car. Remove its old ZIP or all its old volumes when retiring it.
- Use `--max-mb 40` for a smaller cap, or `--output PATH` for a different output directory. For an external source folder, an example is `python3 tools/zip_vehicles.py /data/my-cars --output car-assets/assets/vehicles/vehicle-zips`.

### Build and distribution

For ZIPs stored directly in the local vehicle folder, run `./build.sh` or `build.bat`. During configuration, the importer reads each normal or multipart ZIP and extracts its models and matching JSON files into isolated temporary folders under the build tree. It finishes all extractions and CRC checks before starting the first conversion. An unreadable archive or missing part stops the batch. Extracted inputs are removed afterward. Conversion caching remains active.

The build uses a loose GLB when its relative path matches an archived member. Other archive-only cars are included. Keep vehicle IDs unique within each role. The old v0.1.53 `_github` directory remains a fallback for checkouts that contain only that legacy mirror. If migrating an old collection, restore all desired GLBs before replacing that mirror with per-car ZIPs.

The standalone tool makes no Git changes. To also stage per-car archives in the game submodule, run `python3 -B tools/cluster_vehicles.py --stage` from the checkout root. This compatibility command now uses the same one-model packer. It stages the generated files, adds ignore rules and removes previously tracked raw GLBs from the index while keeping the local files. It does not commit or push. Review old grouped ZIPs and remove obsolete ones from the repository separately. Use `--preview` for a temporary packaging test or `--audit --base origin/main` for the local Git history check.

### Recover from a failed push

First check the remote branch, then refresh its tracking reference. These examples assume main on origin. Adjust both names if needed.

```sh
git -C car-assets status --short --branch
git -C car-assets fetch origin
python3 -B tools/cluster_vehicles.py --audit --base origin/main
```

The audit reports uncompressed blob sizes. The actual pack depends on Git compression and deltas. A disconnect alone does not establish a size violation. If the branch is behind or diverged, reconcile it first. If you have local changes outside the intended vehicle update, separate them before continuing.

For a new update use these commands from the game root. Inspect the staged changes before committing. A deletion of an original GLB in the Git diff means its tracked copy is being removed. Its local file stays in place. Back up your originals on other machines before pulling a commit that untracks previously tracked assets.

```sh
python3 -B tools/cluster_vehicles.py --stage --base origin/main
git -C car-assets diff --cached --stat --no-renames
./build.sh
```

Review and stage glb-slots.json separately if the build added IDs. If the audit found no oversized earlier blobs and the total transfer fits, commit the reviewed index normally and push the car-assets branch. Update the parent repository's submodule reference after that push succeeds.

If an oversized archive was already in an **unpublished local commit**, adding a cleanup commit leaves the large object in history. The following optional example consolidates the unpublished commits and reviewed index into one new commit. Use only on your own local main branch when origin/main is an ancestor, the failed commits were never shared, and you want to combine their changes. Start after staging the clusters. Do not use this workflow for a shared or diverged branch. Keep the local backup branch off the remote.

```sh
cd car-assets
git log --oneline origin/main..HEAD
git diff --cached --stat --no-renames origin/main
```

After reviewing the combined changes, the following guarded command saves the old tip and moves the current local branch back to the remote base. A soft reset preserves the working files and index.

```sh
test "$(git branch --show-current)" = main &&
git merge-base --is-ancestor origin/main HEAD &&
git branch backup-before-vehicle-clusters HEAD &&
git reset --soft origin/main
```

Stop if any command fails. Review the index again. For a small enough transfer, commit and audit before pushing.

```sh
git diff --cached --stat --no-renames
git commit -m "Store the Apex fleet as size-limited vehicle archives"
python3 -B ../tools/cluster_vehicles.py --audit --base origin/main
```

If the audit is clear and the pack fits, use `git push origin main` from car-assets. Avoid force-pushing or pushing the backup branch.

### Large total transfers

GitHub's [file limit](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-large-files-on-github) and [single-push limit](https://docs.github.com/en/get-started/using-git/troubleshooting-the-2-gb-push-limit) are separate. If the combined transfer could exceed 2 GiB, split the pending changes into multiple commits **before** making a giant commit. Push each batch separately. For example, ten 50 MB files give a batch of at most 500 MB before other changes. Consider a temporary remote branch for these batches, then merge the complete set once verified so main stays buildable. Include every volume and the final inventory. For frequent large updates consider Git LFS. Git history continues growing with revised ZIPs.

## ZIP archives

Leave the original ZIPs in their source directory. A ZIP can contain multiple cars in nested folders. To override settings for a model inside an archive, include the matching JSON beside it in that archive. For example, `City.zip!/Cars/Urban.glb` uses `City.zip!/Cars/Urban.json`. The build lists archive members using `!/`. Keep one source per ID within a role, plus its generated ZIP if needed.

Use unencrypted Stored or Deflate ZIPs with standard forward-slash paths. The importer accepts archived GLBs up to 1 GiB and JSON files up to 8 MiB each. Runtime size limits still apply. It ignores Blender projects, macOS resource forks and other unrelated files. It does not open ZIPs within ZIPs. Every source ZIP needs at least one GLB. Absolute paths, parent traversal, symbolic links, duplicate member paths and damaged data stop the build.

ZIPs stored directly under the local vehicle folder are extracted into temporary storage on each configuration. Unchanged models can reuse their compiled files. Deleting a ZIP removes its models from the next successful build while keeping their slot reservations.

## Vehicle build reports

See [GLB-MODEL-FIXES.md](GLB-MODEL-FIXES.md) in the repository root for the latest list of vehicle issues. The normal CMake build refreshes the marked section after vehicle import, even when a model fails. The most recent configuration wins. A successful import clears the list. Keep manual notes outside the generated section. If a standalone import was run with the default output path, refresh the list with `python3 -B tools/vehicle_checklist.py build/glb-cars/vehicle-report.json`.

For a normal Linux release build, check `build/release/glb-cars/vehicle-report.txt` or `build/release/glb-cars/vehicle-report.json`. Every CMake configuration writes under its own `glb-cars` directory. The console prints the path. Running `build/.venv/bin/python -B tools/prebuild_cars.py` directly uses `build/glb-cars` unless you pass `--output`.

The importer checks readable archives and loose GLBs, records the source path and failing stage, and suggests a fix. An unreadable archive is reported as a unit. Independent models continue through conversion. The report lists each successful model, its cooked size and the triangle count at each generated detail level. The JSON also includes automatically fitted wheel numbers. Each run replaces the previous report.

When a car fails, configuration stops after the remaining inputs have been checked. The last published vehicle catalog, slot assignments, manifest and models remain intact. Newly converted cars wait under `.retry` outside the active fleet. The next run verifies fingerprints and checksums before reusing them. A successful build clears the retry files. An error in one processing stage can prevent later checks on that same car, so rerun after fixing the reported inputs.

For an unreliable tyre diameter, check the wheel number, estimated diameter and tread measurements in the error. The initial diameter estimate must be greater than 0.26 m and less than 1.58 m. A final wheel fit must have a radius greater than 0.14 m and less than 0.75 m. These checks serve different stages. A failed estimate can come from the chassis or steering geometry in the contact slice. Inspect scale and axes before editing the model. If the wheels are joined to the body, use measured hub positions in the JSON sidecar as described below. The importer does not guess replacements for a rejected fit.

## How the build works

CMake calls `tools/prebuild_cars.py` before compiling the game, vehicle library or vehicle pack. The local vehicle folder determines model membership after any required ZIP restoration. An optional same-stem JSON file can adjust an individual GLB. The slot registry preserves saved IDs and the generated manifest records the build outputs. Neither can bring a deleted vehicle back into the lineup. Reconfigure each build directory when sharing a checkout between presets.

The pre-build validates the batch and writes a header, manifest and vehicle GLBs under `<build>/glb-cars/`. The manifest records source and output fingerprints and, for new conversions, dimensions, triangle counts, lights and image counts. Only changed inputs or damaged outputs need a new conversion. The loose build and release pack read the same manifest. A failed conversion stops configuration before publishing any car from that batch.

Imported car identities come from the node's `extras.vehicle.id` or the file stem. Player IDs are normalized to lowercase ASCII slugs and prefixed with `glb-`. Names come from the vehicle node or file stem. Keep IDs unique and stable when changing artwork. The append-only `car-assets/glb-slots.json` keeps existing player IDs stable across reordering and renames that retain the same ID. Keep it with the source files, including across clean builds. Removing an input retires its slot from selection. Restore the same ID to reuse the slot. Back up saves before retiring a vehicle you own. Run one configure at a time when adding models to this shared registry.

On Windows substitute build/.venv/Scripts/python.exe for build/.venv/bin/python. To check the batch without compiling, run `build/.venv/bin/python -B tools/prebuild_cars.py`. The default output is `build/glb-cars/`. CMake uses its own build directory. Use `build/.venv/bin/python -B tests/test_glb_prebuild.py` for fixture tests. With tests enabled, the CTest cases are `relay-glb-prebuild` and `relay-glb-cars`. The latter loads each model through JSD and exercises fitted lights, wheels, registration and shadow casters.

## Source requirements

Use a static, self-contained glTF 2.0 binary with a default scene, uncompressed triangle meshes and four wheels. For best results export straight, separate wheels. Several nodes, indexed or unindexed triangles, interleaved buffers, parent transforms, vertex colors, normals and one UV set are supported. Embed PNG or JPEG maps. The renderer consumes base color, metallic and roughness, normal and emissive maps. Export without skinning, animation, morphs, Draco, meshopt, sparse accessors or texture transforms. Each cooked vehicle may occupy up to 1 GiB including the three detail levels and embedded images. Vehicles over 128 MiB use uncompressed package entries with checksums. Other assets retain the 128 MiB default. This is a file size limit. Decoded textures, geometry and GPU buffers need additional memory. Consolidate materials if the compiler reports too many batches. The catalog supports up to 190 reserved import slots.

Defaults are meters, +Y up, +Z forward. The importer reads `extras.vehicle` from the root vehicle node. An optional adjacent JSON file can override units, orientation, name and ID. For example, `coupe.glb` can have a `coupe.json` file containing

```json
{
  "id": "coupe-07",
  "name": "Coupe 07",
  "upAxis": "+Y",
  "forwardAxis": "-Z",
  "metersPerUnit": 1.0
}
```

The importer looks for separate wheel meshes first. If a wheel is joined to the chassis, it tries to fit the exposed tyre at that corner, separate its triangles and remove any steering angle it detects. This affects the converted output only. Look for `fittedWheels` and `steeringRemovedDegrees` in the generated metadata. Check the wheel arches with the steering turned, especially if suspension or trim intersects a tyre.

If there is too little exposed tread for a reliable fit, export separate wheels or supply a `wheels` array in the JSON to override detection. List four rows in front negative X, front positive X, rear negative X, rear positive X order. Each row is `[hubX, hubY, hubZ, radius, treadWidth]` in meters after axis conversion, centered on the horizontal bounding box with Y zero at ground level. This override partitions triangles by wheel cylinders. Inspect the result closely if the body intersects those cylinders.

The near level keeps all source triangles. Medium and far models cluster vertices with UV-aware grouping. The compiler extracts hub-local wheels for steering and suspension.

### Lights in GLB vehicles

Add `KHR_lights_punctual` nodes to the active scene. The importer transforms the light nodes and the vehicle body into the same chassis coordinates. The renderer applies the current vehicle pose once. Moving between mesh detail levels leaves the light rig unchanged. Multiple nodes can instance the same light definition.

| Type | Authored output | Geometry |
| --- | --- | --- |
| Point | Candela | Position, optional range in metres |
| Spot | Candela | Position, local −Z direction, inner and outer half-angles in radians, optional range |
| Directional | Lux | Local −Z direction, independent of translation |

Light color is a linear RGB multiplier. Point and spot lights use inverse-square attenuation. An omitted range has no finite cutoff. Spotlights keep the authored inner cone and fade to zero at the outer cone. The converter fits non-emitting lens and damage anchors to the car surface. Those anchors have no effect on a GLB light's origin or direction.

Any light instance in the active scene selects the authored rig for the entire car. This includes a single emitter, a light with zero intensity and a light whose name the game does not recognize. A car with only two headlights will have no generated taillights or reverse beam. Unused definitions and nodes outside the active scene do not disable fallback.

Use `node.extras.vehicleLight.role` to connect lamps to switched circuits. Recognized names also work. The controls switch the authored output on or off. A lamp with zero intensity stays dark unless it has an explicit positive `onIntensityCd` for its switched state.

| Role | Control |
| --- | --- |
| `headlight`, `head` | Vehicle light switch |
| `taillight`, `tail` | Vehicle light switch and braking when no separate brake circuit exists |
| `brake` | Brake input |
| `reverse` | Reverse gear |
| `indicator`, `front_signal`, `rear_signal` | Turn signal. Use `end` with `front` or `rear` and `side` with `left` or `right`. Explicit `control` values `turn_left` and `turn_right` also work. |
| Other or unnamed | Authored intensity stays active |

Rebuild after replacing a GLB. The converter checks the light types, colors, intensity, range and cone angles during the existing vehicle processing stage. No additional sidecar or tool is required.


#### LED light guides

Place a spot or point node at the exit of each short section of the lens. Model the luminous face as separate geometry from the housing. Keep the projector and the running light strip separate. Name emitting materials for their purpose, for example `Headlight DRL`, `Head projector`, `Taillight LED`, `Brake lens` and `CHMSL brake`. The converter keeps each recognized luminous primitive intact across all three mesh detail levels. A hollow guide keeps its unlit center.

For each section add this optional entry to the light node's `extras` object.

```json
{
  "vehicleLight": {
    "role": "taillight",
    "element": "guide",
    "sourceSpan": [0.045, 0.0, 0.0],
    "sourceCrossSpan": [0.0, 0.005, 0.0]
  }
}
```

The example is 90 mm long and 10 mm wide at unit scale. Both vectors are **half** dimensions from the node origin in local coordinates. Orient the first along the strip tangent and the second across the emitting face. Use mutually perpendicular vectors. Parent scale and rotation transform both axes. Translation moves only the center. Directional lights ignore these fields.

Use `element` values `drl` for the headlight strip, `projector` for its driving optic, `guide` for the rear outline, `stop` for the separate side brake cells and `stopBar` for the center stop lamp. Use the role table above to control each circuit. For a normally dark brake lamp set the KHR intensity to zero and put its powered output in `onIntensityCd`. Split a strip's total candela among its sections by length or measured output. Repeating the full output per section will overexpose the lamp.

The half-spans are JSD metadata. Other GLB readers can render the standard `KHR_lights_punctual` nodes as individual lights. JSD keeps standard light behavior for unextended nodes. On cars without a light rig, Apex measures the luminous triangles and distributes the available output across each housing. As the car recedes, these samples blend into one finite aperture per side. Unidentified geometry uses fitted fallback locators.

Geometry provides dimensions, axles, tread and ride height. Conversion preserves the original mesh layout. It cannot extract individual doors or interior instruments from a combined body.

## Body paint

The normal build prepares imported player cars for repainting. No Blender export step is required. The converter detects likely body panels by material name and considers surface area when names are missing. It excludes wheel geometry and skips recognizable glass, rubber, trim, lamps and interiors. Dedicated traffic and bus inputs retain their original finishes.

When surfaces share a texture, the converter samples the body color and records paint coverage across all detail levels. JSD compares texels against that color so shading, details and panel seams can remain visible. Authored normal maps and the source GLB are preserved. The factory color with the Original finish bypasses the repaint shader.

### Optional overrides

For a car with separate materials, add a `paintMaterials` list to the existing matching JSON sidecar. Use exact glTF material names or zero-based indices. For example, for `Coupe.glb`, a `Coupe.json` file can contain

```json
{"paintMaterials": ["Bodywork", "Door_L", "Door_R", "Hood"]}
```

This treats the entire listed body surfaces as paint. Wheel-only materials and unknown names are rejected. Only use this form for dedicated painted panels.

When body paint shares a texture with other parts, specify a representative sRGB midtone from the original base color map, away from highlights or shadows. Include the base color factor and vertex tint if used. For a blue car with a shared material at index 0, the file could contain

```json
{"paintMaterials": [0], "paintSample": "#1262b2"}
```

The sample enables color matching on the listed materials. It can also be supplied alone for automatically selected panels. Merge the keys with any existing vehicle settings and rebuild. The import report lists invalid overrides. A decal, window or trim piece that shares exactly the same baked pigment as the body may need its own material for precise separation.

## Player car stats

Place `Name.stats.json` beside `Name.glb`. For example, [11-Pico.stats.json](car-assets/assets/vehicles/player/11-Pico.stats.json) goes in `car-assets/assets/vehicles/player/`. Keep its name when the GLB is stored in `vehicle-zips/player/11-Pico.zip` or split ZIP parts. Rebuild after tuning for local play. Rerun the packer before sharing the ZIP. One loose stats file overrides a copy inside a ZIP. Remove duplicate loose copies before building.

These are fictional starting values for game balance. A visual mesh alone cannot reveal an engine's output.

| Model | Engine | cm³ | kW / PS | Nm | Drive | Lowering in mm |
|---|---|---:|---:|---:|---|---|
| 07-Silt | V8, supercharged | 4999 | 432 / 587 | 720 | RWD 8AT | 0 / 9 / 17 / 26 |
| 08-Quarry | V10, natural | 5204 | 449 / 610 | 565 | AWD 7DCT | 0 / 7 / 14 / 20 |
| 11-Pico | I3, natural | 998 | 52 / 71 | 93 | FWD 5MT | 0 / 14 / 28 / 40 |
| 13-Mica | I4, turbo | 1598 | 151 / 205 | 275 | FWD 6MT | 0 / 12 / 24 / 34 |
| 14-Fallow | I4, natural | 1834 | 103 / 140 | 162 | FWD 5MT | 0 / 12 / 23 / 36 |
| 17-Spar | Wankel 2 rotors, turbo | 1308 | 227 / 309 | 315 | RWD 6MT | 0 / 10 / 18 / 29 |
| 21-Kestrel | I6, turbo | 2998 | 322 / 438 | 546 | RWD 6MT | 0 / 10 / 21 / 30 |
| 23-Flare | Boxer 6, twin-turbo | 3745 | 456 / 620 | 735 | RWD 7MT | 0 / 6 / 13 / 19 |
| 29-Ionwake | V12, twin-turbo | 5980 | 674 / 916 | 965 | AWD 8DCT | 0 / 5 / 10 / 16 |

### Authoring a car

Copy the nearest example, rename it to match the model and keep `schemaVersion` at 1. The build rejects unknown keys, duplicate keys, inconsistent units and unsupported combinations. Use a separate `Name.json` for geometry, axes and paint masks. Set the default body pigment in `Name.stats.json`. The stats file supplies the final mass, power and torque. Legacy GLBs without stats still import with fallback calibration for local play. Add a stats document before packing a player car.

- **Engine** — Choose `inline`, `V`, `W`, `boxer`, `Wankel` or `electric`. Set `position` to `front`, `mid` or `rear`. Electric drive also permits `dual`. Use total displacement in cm³ for `displacementCc` and total valve count for `valves`. Wankel engines use `rotors` with zero cylinders and valves.
- **Output** — Enter `powerKw`, `powerRpm`, `torqueNm`, `torqueRpm`, `idleRpm` and `redlineRpm`. Power and torque include factory boost. Omit `powerPs` for automatic conversion, or keep it within 0.55 PS of kW divided by 0.73549875. Imperial display uses mechanical horsepower.
- **Induction** — Use `natural`, `turbo`, `twin-turbo`, `supercharged` or `electric`. Turbo engines require `turboBoostBar`. A belt-driven supercharger requires a level from 1 through 3, swept volume per revolution in `sizeCcPerRev` and pressure in `boostBar`. Set unused boost and compressor values to zero. See [07-Silt](car-assets/assets/vehicles/player/07-Silt.stats.json).
- **Drivetrain** — FWD and RWD are two-wheel drive with front torque fractions of 1 and 0 respectively. AWD and 4WD distribute torque to both axles. List two to nine descending forward ratios for MT, AT or DCT. Set reverse ratio, final drive and shift duration in seconds.
- **Mass and energy** — Set total `massKg`, front axle load fraction and `fuelTankLitres`. Electric models use `batteryKwh`, one EV gear, zero idle RPM, zero displacement and zero cylinders, rotors and valves.
- **Suspension** — Set `springRateNPerM` and four nondecreasing `loweringMm` values between 0 and 50 for Factory, Street, Performance and Racing. Factory is always 0. The game caps the drop to preserve floor clearance and suspension travel.

Run `./build.sh` or `build.bat`. The importer checks stats even for cached meshes. The build directory contains `glb-cars/manifest.json`, `glb-cars/vehicle-report.txt` and the generated `glb-cars/include/apex_glb_catalog.hpp`. The game reads the compiled values. Changes take effect after rebuilding and restarting. In the garage, check the selected car’s powertrain and try each lowering stage in the workshop.

### Engine sound and default paint

The optional `color` and `exhaust` objects are siblings of `engine` in the same `*.stats.json`. To repaint one model, change its `color.default` value to an sRGB hex string such as `"#183F2B"`. The optional `color.name` describes the paint for editors. Rebuild and choose **Default** in the paint shop. The renderer applies that color to paintable body panels and retains material detail.

Existing saves on slot 0 now follow the model default. **Jet black** is still free. Saved custom finishes keep their IDs. The **F** swatch with **Original** restores the GLB material even if the stats file has been edited. Older cars without a color entry keep their black fallback.

The starting colors come from the GLB body pigments. Pipe dimensions and damping are game tuning values. To change the sound, try the same acceleration with the Silt’s H-pipe and then an X-pipe. The H-pipe preserves more of the V8 bank rhythm. Increasing the pipe length moves the main resonance down. Each length is an effective acoustic path in millimetres.

| Model | Default color | sRGB | Exhaust | Length × bore (mm) | Header spread (mm) | Muffling | Overrun |
|---|---|---|---|---:|---:|---:|---:|
| 07-Silt | Highland Green | `#183F2B` | `h-pipe` | 2740 × 76 | 290 | 0.24 | 0.52 |
| 08-Quarry | Volcanic Ember | `#FF7116` | `x-pipe` | 1430 × 70 | 62 | 0.13 | 0.62 |
| 11-Pico | Seafoam Mint | `#91D3B6` | `single` | 2410 × 39 | 190 | 0.84 | 0.025 |
| 13-Mica | Apricot Copper | `#D79979` | `single` | 2640 × 56 | 128 | 0.59 | 0.22 |
| 14-Fallow | Willow Sage | `#91A497` | `single` | 2880 × 49 | 212 | 0.49 | 0.11 |
| 17-Spar | Champagne Porcelain | `#F1EADA` | `dual` | 2300 × 67 | 140 | 0.19 | 0.78 |
| 21-Kestrel | Petrol Teal | `#1D5662` | `dual` | 3020 × 64 | 76 | 0.32 | 0.38 |
| 23-Flare | Tangerine Pearl | `#DF571A` | `dual` | 1270 × 72 | 525 | 0.22 | 0.59 |
| 29-Ionwake | Ionised Lagoon | `#3EAEC1` | `x-pipe` | 1710 × 80 | 48 | 0.29 | 0.45 |

If you add `exhaust`, supply all six properties.

| Property | Allowed values | What changes |
|---|---|---|
| `layout` | `single`, `dual`, `h-pipe`, `x-pipe` | How individual firing pulses combine at the outlet |
| `pipeLengthMm` | 550–4500 | Tailpipe and collector resonance |
| `pipeDiameterMm` | 28–140 | Pulse width and exhaust tone |
| `headerSpreadMm` | 0–800 | Difference in travel distance between header runners |
| `muffling` | 0–1 | Higher values soften the attack and reduce resonance |
| `overrun` | 0–1 | Higher values allow more afterfire on throttle lifts at high RPM. Zero disables pops. |

The firing interval follows RPM and cylinder count. Each rotor fires once per eccentric shaft revolution. Port pressure, air flow and resonances respond to displacement, valve flow, boost, load and engine condition. The mixer estimates an exhaust for combustion vehicles without a profile. Electric vehicles use their motor sound and skip combustion, exhaust and nitrous.

Nitrous uses the actual injection flow. The valve opens quickly, the line builds pressure, and the spray dies away after release. Active injection reinforces the low end of the current exhaust note. Engine damage affects the available dose and the sound. Cabin filtering and distance affect what the listener hears.

### Listen to the engine

The mixer follows the firing pulses, resonance, intake, boost and shift transients of each model. Traffic and rivals also run through the synthesizer. A separate electric path follows motor speed. Engine loop WAVs are no longer required.

For a repeatable comparison, build the optional `relay-engine-preview` target with `cmake --build <build-directory> --config Release --target relay-engine-preview`. Run the resulting program in a writable folder. It writes or replaces `engine-preview.wav` there and prints each model’s start time. With no arguments it plays through the installed fleet. To render just one car, pass its compiled asset stem, for example `glb-11-pico`. Each five-second slot follows a scripted run through idle, acceleration and lift-off.

To compare the same throttle and RPM trace with and without nitrous, run the preview twice within one command.

```sh
./relay-engine-preview --nos-comparison glb-07-silt glb-23-flare
```

The program writes or replaces `nos-preview.wav`. Each car gets five seconds without injection and five seconds with two metered bursts, one on either side of the first shift. The preview forces the injection signal for combustion cars so you can audition it independently of the installed upgrades. In a race you need a fitted kit and actual flow.

### Vehicle condition

A collision near the engine mount causes more engine damage. Each car uses its configured engine position. As engine and structural damage accumulate, throttle pickup slows, shaft torque falls, and less compressor pressure and nitrous assistance are available. At 98% engine damage or 99.5% structural damage the car loses propulsion. Service brakes stay responsive.

Body, alignment, tyre, engine, aerodynamic and wheel damage reduce steering travel and response. Front tyre damage counts more than rear tyre damage. Misalignment pulls the car towards one side. The pull is limited so you can countersteer at speed. Rivals and moving traffic use the same limits. Tyre wear alone does not cause engine misfires. Restoring the damaged components restores their performance.

Combustion engines develop uneven firing, mechanical knocks and weaker induction as engine distress rises. Electric motors develop a rough bearing sound. Changes blend in separately for each car. Engine distress combines direct engine damage and structural damage. It can differ from the overall integrity shown on the HUD.

Run the preview tool in a writable directory to hear three cars under identical scripted RPM and throttle inputs.

```sh
./relay-engine-preview --damage-comparison glb-11-pico glb-17-spar glb-07-silt
```

The program writes or replaces `damage-preview.wav`. Each car runs for five seconds at each of three engine distress levels, starting healthy, then 45%, then 85%. Omit the car names to render the full playable fleet.

## Vehicle performance and benchmark selection

For GLBs without a stats file, Apex Relay reads optional factory ratings from the vehicle node's `extras.vehicle` or the matching JSON sidecar. Sidecar fields override embedded ones. Supply numbers in kilograms, kilowatts and newton metres. For example, a sidecar can contain

```json
{"massKg": 1270, "powerKw": 193.5, "torqueNm": 321}
```

Omit unknown fields. If only power or torque is specified, the other scales with the base engine curve. The numbered fleet has game profiles selected by export ID or model name. Other cars use a stock profile based on body dimensions. Geometry alone cannot establish real power or torque. Prices are unchanged. Rebuild to refresh the catalog. The garage uses the same tuned ratings as the simulation. Metric PS and imperial HPS represent metric and mechanical horsepower respectively.

The benchmark reads `last-car.txt` in the user profile. This records the playable asset ID on garage selection or entering a drive, keeping career and free play setups independent. The benchmark uses the selected model with its stock setup. Use `--list-cars` to see the choices or `--car MODEL` to override the saved selection for one run.

## Complex vehicles in Apex Relay 0.1.59

The importer preserves the near-detail triangle stream and partitions it into primitives of up to 300,000 triangles for conversion. It accepts up to 1,024 material batches summed across each named part’s maximum LOD count. Multiple primitives can use the same material. For cars with many materials, surfaces on the same part with the same transform share a motion history entry. The 256 motion IDs per car still reserve space for the interior and shadow casters.

The large indexed GLB loader supports up to 8,000,000 vertices and 12,000,000 triangles in a single indexed primitive with normals. Other primitive types keep the standard bounds. All levels combined must fit within 1 GiB encoded and 2 GiB decoded geometry per vehicle. Decoded images and temporary arrays need additional memory. External assets retain their existing budgets. A build may need space for input archives, temporary extraction and both the new and previous fleet during a conversion.

At runtime the engine divides deferred meshes at triangle boundaries, measuring the combined bytes of the actual vertices and 32-bit indices. Each staging request fits 3 MiB. Source indices preserve seams and winding. The visible level switches once all requested batches are resident. The renderer can keep using a coarser level when resources are limited. DX12 retains its adaptive VRAM policy. The OpenGL mesh cache ceilings by texture tier are 96 MiB for Lowest, 192 MiB for Low, 384 MiB for Medium, 512 MiB for High and 768 MiB for Ultra. These are maximums, allocated as needed.

The relay-glb-cars test checks batch boundaries, index validity, triangle order and vertex attributes against the installed vehicles. Rebuild after applying the update. A one-time vehicle recook is expected because the converter changed. The original source GLBs and vehicle IDs stay in place.
