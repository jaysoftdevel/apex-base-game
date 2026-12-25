# GLB model fixes

<!-- apex-vehicle-issues:start -->

The latest vehicle import passed. No model changes are pending.

<!-- apex-vehicle-issues:end -->

## Notes

Add manual notes here. The build refreshes only the section between the markers.

## Error:
Vehicle report  /media/done/Data/jsd/game-devel/apex-base-game/build/release/glb-cars/vehicle-report.txt
GLB vehicle build failed. Apex vehicle import FAILED  0 prepared, 0 cached, 22 reused, 6 errors

1. 18 - Berlinetta.glb [convert]
   Error  Cannot isolate wheel 0 (front -X): unreliable tyre diameter, estimated 4.0438 m (required 0.26 < diameter < 1.58 m, chord 1.2558 m, rise 0.1000 m)
   Fix    Check metersPerUnit, upAxis and forwardAxis. Verify four tyres at ground level. Export separate wheels or supply measured wheels in the matching .json file. Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. See VEHICLES.md for the coordinate origin.

2. 22 - Track Widebody.glb [convert]
   Error  Cannot isolate wheel 0 (front -X): unreliable tyre diameter, estimated 1.6906 m (required 0.26 < diameter < 1.58 m, chord 0.8214 m, rise 0.1065 m) | Cannot isolate wheel 1 (front +X): unreliable tyre diameter, estimated 1.6549 m (required 0.26 < diameter < 1.58 m, chord 0.8100 m, rise 0.1059 m)
   Fix    Check metersPerUnit, upAxis and forwardAxis. Verify four tyres at ground level. Export separate wheels or supply measured wheels in the matching .json file. Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. See VEHICLES.md for the coordinate origin.

3. 26 - Time Attack.glb [convert]
   Error  Cannot isolate wheel 0 (front -X): unreliable tyre diameter, estimated 8.0870 m (required 0.26 < diameter < 1.58 m, chord 1.7359 m, rise 0.0942 m) | Cannot isolate wheel 1 (front +X): unreliable tyre diameter, estimated 8.0985 m (required 0.26 < diameter < 1.58 m, chord 1.7386 m, rise 0.0944 m) | Cannot isolate wheel 2 (rear -X): unreliable tyre diameter, estimated 2.8644 m (required 0.26 < diameter < 1.58 m, chord 1.0221 m, rise 0.0943 m) | Cannot isolate wheel 3 (rear +X): unreliable tyre diameter, estimated 2.8591 m (required 0.26 < diameter < 1.58 m, chord 1.0218 m, rise 0.0944 m)
   Fix    Check metersPerUnit, upAxis and forwardAxis. Verify four tyres at ground level. Export separate wheels or supply measured wheels in the matching .json file. Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. See VEHICLES.md for the coordinate origin.

4. 27 - Gt3 Endurance.glb [convert]
   Error  Cannot isolate wheel 0 (front -X): unreliable tyre diameter, estimated 8.1685 m (required 0.26 < diameter < 1.58 m, chord 1.7886 m, rise 0.0991 m) | Cannot isolate wheel 1 (front +X): unreliable tyre diameter, estimated 8.1793 m (required 0.26 < diameter < 1.58 m, chord 1.7890 m, rise 0.0990 m) | Cannot isolate wheel 2 (rear -X): unreliable tyre diameter, estimated 3.3990 m (required 0.26 < diameter < 1.58 m, chord 1.1437 m, rise 0.0991 m) | Cannot isolate wheel 3 (rear +X): unreliable tyre diameter, estimated 3.3936 m (required 0.26 < diameter < 1.58 m, chord 1.1425 m, rise 0.0991 m)
   Fix    Check metersPerUnit, upAxis and forwardAxis. Verify four tyres at ground level. Export separate wheels or supply measured wheels in the matching .json file. Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. See VEHICLES.md for the coordinate origin.

5. 29 - Mid Gt.glb [convert]
   Error  Cannot isolate wheel 0 (front -X): unreliable tyre diameter, estimated 7.7829 m (required 0.26 < diameter < 1.58 m, chord 1.7526 m, rise 0.0999 m) | Cannot isolate wheel 1 (front +X): unreliable tyre diameter, estimated 7.7866 m (required 0.26 < diameter < 1.58 m, chord 1.7517 m, rise 0.0998 m)
   Fix    Check metersPerUnit, upAxis and forwardAxis. Verify four tyres at ground level. Export separate wheels or supply measured wheels in the matching .json file. Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. See VEHICLES.md for the coordinate origin.

6. 30 - Ultimate Aero.glb [convert]
   Error  Cannot isolate wheel 0 (front -X): unreliable tyre footprint | Cannot isolate wheel 1 (front +X): unreliable tyre footprint | Cannot isolate wheel 2 (rear -X): unreliable tyre footprint | Cannot isolate wheel 3 (rear +X): unreliable tyre footprint
   Fix    Check metersPerUnit, upAxis and forwardAxis. Verify four tyres at ground level. Export separate wheels or supply measured wheels in the matching .json file. Use [hubX, hubY, hubZ, radius, treadWidth] in metres, ordered front -X, front +X, rear -X, rear +X. See VEHICLES.md for the coordinate origin.
Full report  /media/done/Data/jsd/game-devel/apex-base-game/build/release/glb-cars/vehicle-report.txt
GLB model checklist  /media/done/Data/jsd/game-devel/apex-base-game/GLB-MODEL-FIXES.md
CMake Error at cmake/VehicleImport.cmake:33 (message):
  Vehicle import failed (1).  See the diagnostics above and
  /media/done/Data/jsd/game-devel/apex-base-game/build/release/glb-cars/vehicle-report.txt
Call Stack (most recent call first):
  CMakeLists.txt:68 (include)


-- Configuring incomplete, errors occurred!
