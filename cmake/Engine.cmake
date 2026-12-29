# Shared native libraries and input assets for the two Apple app targets.
add_library(apple_gpu STATIC src/render/Device.cpp)
target_include_directories(apple_gpu PUBLIC src)
target_include_directories(apple_gpu SYSTEM PUBLIC third_party/metal-cpp)
target_link_libraries(apple_gpu PUBLIC "-framework Foundation" "-framework QuartzCore"
    "-framework Metal" "-framework MetalFX")

# Asset baking needs the surveyed roads but never the race engine.
# Keep edits to strategy and dynamics from rebaking both terrain atlases.
add_library(roads STATIC src/sim/Track.cpp src/sim/MountPanorama.cpp)
target_include_directories(roads PUBLIC src)
add_library(dynamics STATIC src/sim/Vehicle.cpp
    src/sim/Suspension.cpp src/sim/Collision.cpp src/sim/TimeTrial.cpp src/sim/Rehearsal.cpp src/sim/ProvingGround.cpp)
target_include_directories(dynamics PUBLIC src)

target_sources(dynamics PRIVATE src/online/Protocol.cpp src/sim/Simulation.cpp src/sim/Broadcast.cpp src/sim/Highlights.cpp src/sim/Records.cpp src/sim/Workshop.cpp src/sim/Race.cpp src/sim/Weekend.cpp src/sim/RacingLine.cpp src/sim/Racecraft.cpp)
target_link_libraries(dynamics PUBLIC roads sqlite3)

add_library(motor_audio STATIC src/audio/Synth.cpp src/audio/Output.cpp)
target_include_directories(motor_audio PUBLIC src)
target_link_libraries(motor_audio PUBLIC "-framework AudioToolbox" "-framework CoreAudio")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  target_link_libraries(motor_audio PUBLIC "-framework AudioUnit")
endif()

add_library(mesh STATIC src/world/Mesh.cpp src/world/RivalGeometry.cpp)
target_include_directories(mesh PUBLIC src)

add_library(scenery STATIC src/world/Venue.cpp src/world/Podium.cpp src/world/TeamBay.cpp src/world/Pit.cpp src/world/Crowd.cpp src/world/Foliage.cpp src/world/Textures.cpp src/world/Scenery.cpp
  src/world/Atmosphere.cpp src/world/Specular.cpp src/world/Ambient.cpp src/world/Course.cpp src/world/Spa.cpp src/world/Bathurst.cpp src/world/BathurstLand.cpp src/world/MountDetails.cpp)
target_link_libraries(scenery PUBLIC mesh roads "-framework CoreFoundation" "-framework CoreGraphics" "-framework ImageIO")

add_library(visuals STATIC src/render/Renderer.cpp src/render/Pipelines.cpp src/render/Capture.cpp src/render/Hud.cpp src/render/GarageHud.cpp src/render/PaddockHud.cpp src/render/RaceHud.cpp src/render/BroadcastHud.cpp src/render/Metrics.cpp src/render/View.cpp src/render/Photography.cpp)
target_link_libraries(visuals PUBLIC scenery dynamics apple_gpu "-framework CoreText" "-framework CoreGraphics" "-framework ImageIO")

set(LEAGUE_SOURCES src/online/Transport.mm src/online/League.mm src/online/Client.mm)
set_source_files_properties(${LEAGUE_SOURCES} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
add_library(game STATIC src/app/Drive.cpp src/app/Photos.cpp src/app/Clips.cpp src/app/Garage.cpp src/app/Paddock.cpp src/app/LeagueMenu.cpp src/app/DuelSession.cpp ${LEAGUE_SOURCES})
target_link_libraries(game PUBLIC visuals motor_audio)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  target_sources(game PRIVATE src/app/ClipExport.mm)
  set_source_files_properties(src/app/ClipExport.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(game PUBLIC "-framework AVFoundation" "-framework CoreMedia"
      "-framework CoreVideo" "-framework AVFAudio")
endif()

set(TEXTURES
    assets/MountPanorama.bht
    assets/Spa.bht
    assets/Bathurst.cover
    assets/rock_face_diff_1k.jpg
    assets/rock_face_nor_gl_1k.jpg
    assets/concrete_wall_005_diff_1k.jpg
    assets/aerial_asphalt_01_diff_1k.jpg
    assets/aerial_grass_rock_diff_1k.jpg
    assets/asphalt_track_diff_1k.jpg
    assets/asphalt_track_nor_gl_1k.jpg
    assets/asphalt_track_rough_1k.jpg
    assets/gravel_concrete_diff_1k.jpg
    assets/kloofendal_38d_partly_cloudy_puresky_2k.hdr
    assets/qwantani_late_afternoon_puresky_2k.hdr
    assets/lonely_road_afternoon_puresky_2k.hdr
    assets/sandy_gravel_diff_1k.jpg)

# Both apps use the identical Metal library and header dependencies.
set(RACE_SHADER_SOURCES shaders/Race.metal shaders/Contact.h shaders/Aperture.h shaders/Shutter.h shaders/Studio.h shaders/Podium.h src/render/Podium.h shaders/Grandstand.h shaders/Coast.h shaders/Guidance.h shaders/Weather.h shaders/Cloudscape.h shaders/Damage.h
    shaders/Finishes.h shaders/Fracture.h shaders/Instruments.h shaders/Cabin.h shaders/Lamps.h shaders/Projectors.h shaders/Filtering.h
    src/render/Frame.h src/render/Optics.h src/render/Headlight.h src/render/Materials.h src/render/Irradiance.h src/render/BladePath.h src/render/RearGlass.h src/render/WaterDrop.h
    src/sim/Flags.h src/sim/RoadFilm.h src/sim/Spray.h src/sim/Wipers.h)
