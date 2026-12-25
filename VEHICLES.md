# Apex Relay vehicle inputs

## Change the fleet

1. Place ZIP archives or loose GLBs in `car-assets/assets/vehicles/`. Use one self-contained car per GLB. The build searches subdirectories, accepts mixed-case extensions and spaces, and allows gaps in numbered filenames. Keep at least one playable car.
2. Run `python3 -B tools/update_car.py --list` from the checkout root to see the inputs. On Windows use `py -3` in place of `python3`.
3. Install NumPy and SciPy in the Python environment that CMake uses for new cars. Run the normal game build with `./build.sh` or `build.bat`. Rebuild after adding, replacing, renaming or deleting GLBs.

In free play, open **Garage → Car model** or enter a workshop. Use Left and Right or the on-screen arrows to cycle through the playable fleet. The counter shows your position in performance order. Each model retains its own setup. Career uses its existing ownership rules. Traffic-only models stay in traffic.

The entire lineup can be replaced. The build ignores the earlier sample folder `car-assets/input/`, any old `APEX_CAR_INPUT` cache entry and Blender projects. If you have an earlier sample you still want, copy it once into the vehicle folder. Keep backups outside that folder. Existing calibrated player and traffic GLBs are optional and retain their original settings when present.

If the usual starter or default vehicle is missing, the game uses the first installed player car. For new imports the order follows the relative filename. When dedicated traffic models are missing, traffic uses installed player cars. A career with an unavailable active car uses another owned car or receives the installed starter. Unavailable vehicles stay hidden, and the career keeps their ownership records for when they return.

## Prepare GitHub vehicle clusters

From the game root run `python3 -B tools/cluster_vehicles.py`. On Windows use `py -3` in place of `python3`. The script needs only Python's standard library. The regular build dependencies remain unchanged.

- The script measures compressed sizes, groups whole cars with their JSON sidecars and verifies every output against the original bytes. It keeps all original GLBs, ZIPs, sidecars and Blender files in place. Loose GLBs and existing vehicle ZIPs are treated as different inputs. Keep each vehicle ID in just one place.
- It writes `car-assets/assets/vehicles/_github/` with the ZIPs and a small inventory. It appends ignore rules to the vehicle folder's .gitignore to keep untracked raw GLBs and input ZIPs local. An existing tracked file stays tracked until you remove it from the index. The optional staging mode below handles this.
- The default cap is 90 MiB **per file**. Use `--max-mib 48` for smaller files. Models that fit stay in independent ZIPs. If one model exceeds the cap even after compression, its ZIP is split into sequential byte ranges with suffixes .zip.001, .zip.002 and so on. Keep all parts together. The game build reads across the parts directly. To inspect one manually on Linux, concatenate the ordered parts to a ZIP outside the vehicle directory.
- All original vehicle inputs take precedence as a set. A fresh checkout with only the generated inventory builds from the clusters. Before adding a loose car on such a checkout, restore the complete original collection first. A partial set of originals selects only that set. To regenerate after changing the local collection, run the script again before committing.
- The mirror contains models and their matching JSON files. Retain any separate license and authoring files outside these archives. The script refuses to overwrite an unrecognized mirror or a manually edited cluster. Keep a backup of your source assets.

### Commands

| Command after `python3 -B tools/cluster_vehicles.py` | Action |
| --- | --- |
| `--preview` | Compute sizes and the proposed layout without publishing. |
| No arguments | Create or refresh the verified mirror. Leave Git staging alone. |
| `--stage` | Create the mirror, stage it and .gitignore in car-assets, and remove raw vehicle GLBs and ZIPs from that index only. Start with an empty staging area. |
| `--output ../export` | Write verified archives to a new external directory without changing the source or ignore rules. |
| `--audit --base origin/main` | Compare committed objects with the named local remote-tracking ref, including files deleted in later commits. Use your actual base branch. |

No mode fetches, commits, pushes or rewrites history. Run one packing job at a time. Avoid editing the assets during packing.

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

GitHub's [file limit](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-large-files-on-github) and [single-push limit](https://docs.github.com/en/get-started/using-git/troubleshooting-the-2-gb-push-limit) are separate. If the combined transfer could exceed 2 GiB, split the pending changes into multiple commits **before** making a giant commit. Push each batch separately. For example, ten 90 MiB files give a batch of at most 900 MiB before other changes. Consider a temporary remote branch for these batches, then merge the complete set once verified so main stays buildable. Include every volume and the final inventory. For frequent large updates consider Git LFS. Git history continues growing with revised ZIPs.

## ZIP archives

Leave the original ZIPs in the vehicle folder. A ZIP can contain multiple cars in nested folders. To override settings for a model inside an archive, include the matching JSON beside it in that archive. For example, `City.zip!/Cars/Urban.glb` uses `City.zip!/Cars/Urban.json`. The build lists archive members using `!/`. Keep a single copy of each vehicle ID across all ZIPs and loose files.

Use unencrypted Stored or Deflate ZIPs with standard forward-slash paths. The importer accepts archived GLBs up to 1 GiB and JSON files up to 8 MiB each. Runtime size limits still apply. It ignores Blender projects, macOS resource forks and other unrelated files. It does not open ZIPs within ZIPs. Every source ZIP needs at least one GLB. Absolute paths, parent traversal, symbolic links, duplicate member paths and damaged data stop the build.

Only the GLB and matching sidecar are extracted to temporary storage under the build directory. The source folder stays unchanged. After a successful build, unchanged ZIPs with valid compiled outputs skip extraction during conversion. Editing one car in a ZIP triggers a content comparison for that archive, so unchanged cars can reuse their compiled models. Deleting a ZIP removes its models from the next successful build while keeping their slot reservations.

## How the build works

CMake calls `tools/prebuild_cars.py` before compiling the game, vehicle library or vehicle pack. The loose and archived GLBs currently in the vehicle folder determine model membership. An optional same-stem JSON file can adjust an individual GLB. The slot registry preserves saved IDs and the generated manifest records the build outputs. Neither can bring a deleted vehicle back into the lineup. Reconfigure each build directory when sharing a checkout between presets.

The pre-build validates the batch and writes a header, manifest and vehicle GLBs under `<build>/glb-cars/`. The manifest records source and output fingerprints and, for new conversions, dimensions, triangle counts, lights and image counts. Only changed inputs or damaged outputs need a new conversion. The loose build and release pack read the same manifest. A failed conversion stops configuration before publishing any car from that batch.

Imported car identities come from the node's `extras.vehicle.id` or the file stem. IDs are normalized to lowercase ASCII slugs and prefixed with `glb-`. Names come from the vehicle node or file stem. Keep IDs unique and stable when changing artwork. The append-only `car-assets/glb-slots.json` keeps existing player IDs stable across reordering and renames that retain the same ID. Keep it with the source files, including across clean builds. Removing an input retires its slot from selection. Restore the same ID to reuse the slot. Back up saves before retiring a vehicle you own. Run one configure at a time when adding models to this shared registry.

To check the batch without compiling, run `python3 -B tools/prebuild_cars.py`. The default output is `build/glb-cars/`. CMake uses its own build directory. Use `python3 -B tests/test_glb_prebuild.py` for fixture tests. With tests enabled, the CTest cases are `relay-glb-prebuild` and `relay-glb-cars`. The latter loads each model through JSD and exercises fitted lights, wheels, registration and shadow casters.

## Source requirements

Use a static, self-contained glTF 2.0 binary with a default scene, uncompressed triangle meshes and four wheels. For best results export straight, separate wheels. Several nodes, indexed or unindexed triangles, interleaved buffers, parent transforms, vertex colors, normals and one UV set are supported. Embed PNG or JPEG maps. The renderer consumes base color, metallic and roughness, normal and emissive maps. Export without skinning, animation, morphs, Draco, meshopt, sparse accessors or texture transforms. Each cooked car must fit the engine's 128 MiB asset limit. Consolidate materials if the compiler reports too many batches. The catalog supports up to 190 reserved import slots.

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

The near level keeps all source triangles. Medium and far models cluster vertices with UV-aware grouping. The compiler extracts hub-local wheels for steering and suspension. It retains the punctual lights and their metadata and maps recognized head, tail, reverse and signal nodes to the game's circuits. For reliable mapping, use `extras.vehicleLight.role` with `headlight`, `taillight`, `reverse` or `indicator`, plus `end` with `front` or `rear`. Optional `onIntensityCd` sets the reference output. The runtime fits emitting patches to the body, normalizes brightness to the game's exposure and uses its own beam profiles. It estimates missing light positions, including reverse lamps on the Notchback.

Geometry provides dimensions, axles, tread and ride height. Imported cars reuse Quarry RS drivetrain, audio, tuning and price defaults with scaled aerodynamics. A visual GLB cannot establish real engine performance. Single-atlas vehicles keep their baked colors and share a body mesh. They do not gain individually authored doors, interior instruments or separate paint masks through conversion.
