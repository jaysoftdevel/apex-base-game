# Apex Relay vehicle inputs

## Change the fleet

1. Place one self-contained car per GLB in `car-assets/assets/vehicles/`. The build searches subdirectories, accepts mixed-case extensions and spaces, and allows gaps in numbered filenames. Keep at least one playable car.
2. Run `python3 -B tools/update_car.py --list` from the checkout root to see the inputs. On Windows use `py -3` in place of `python3`.
3. Install NumPy and SciPy in the Python environment that CMake uses for new cars. Run the normal game build with `./build.sh` or `build.bat`. Rebuild after adding, replacing, renaming or deleting GLBs.

In free play, open **Garage → Car model** or enter a workshop. Use Left and Right or the on-screen arrows to cycle through the playable fleet. The counter shows your position in performance order. Each model retains its own setup. Career uses its existing ownership rules. Traffic-only models stay in traffic.

The entire lineup can be replaced. The build ignores the earlier sample folder `car-assets/input/`, any old `APEX_CAR_INPUT` cache entry and Blender projects. If you have an earlier sample you still want, copy it once into the vehicle folder. Keep backups outside that folder. Existing calibrated player and traffic GLBs are optional and retain their original settings when present.

If the usual starter or default vehicle is missing, the game uses the first installed player car. For new imports the order follows the relative filename. When dedicated traffic models are missing, traffic uses installed player cars. A career with an unavailable active car uses another owned car or receives the installed starter. Unavailable vehicles stay hidden, and the career keeps their ownership records for when they return.

## How the build works

CMake calls `tools/prebuild_cars.py` before compiling the game, vehicle library or vehicle pack. Only the GLBs currently in the vehicle folder determine model membership. An optional same-stem JSON file can adjust an individual GLB. The slot registry preserves saved IDs and the generated manifest records the build outputs. Neither can bring a deleted vehicle back into the lineup. Reconfigure each build directory when sharing a checkout between presets.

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
