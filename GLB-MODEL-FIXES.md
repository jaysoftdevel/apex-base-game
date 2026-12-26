# GLB model fixes

<!-- apex-vehicle-issues:start -->

## Import issues

| Input | Stage | Error | Suggested fix |
| --- | --- | --- | --- |
| Vehicle batch | catalog | Missing car model folder car-assets/assets/vehicles | Provide at least one playable car under car-assets/assets/vehicles as a GLB or complete ZIP. |

<!-- apex-vehicle-issues:end -->

## Notes

Add manual notes here. The build refreshes only the section between the markers.

## Error:
1. NPC/d-segment-02.glb [convert]
   Error  Cannot isolate wheel 1 (front +X): too little circular tread geometry | Cannot isolate wheel 2 (rear -X): too little circular tread geometry | Cannot isolate wheel 3 (rear +X): too little circular tread geometry
   Fix    Check metersPerUnit, upAxis and forwardAxis. Verify four wheel groups at ground level. Export separate wheels or supply measured wheels in the matching .json file. Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. For twin rear bus tyres use their combined envelope per side. See VEHICLES.md for the coordinate origin.
Full report  /media/done/Data/jsd/game-devel/apex-base-game/build/release/glb-cars/vehicle-report.txt
GLB model checklist  /media/done/Data/jsd/game-devel/apex-base-game/GLB-MODEL-FIXES.md
CMake Error at cmake/VehicleImport.cmake:38 (message):
  Vehicle import failed (1).  See the diagnostics above and
  /media/done/Data/jsd/game-devel/apex-base-game/build/release/glb-cars/vehicle-report.txt
Call Stack (most recent call first):
  CMakeLists.txt:75 (include)


-- Configuring incomplete, errors occurred!
