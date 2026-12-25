# Shared native libraries and input assets for the two Apple app targets.
add_library(apple_gpu STATIC src/render/Device.cpp)
target_include_directories(apple_gpu PUBLIC src)
target_include_directories(apple_gpu SYSTEM PUBLIC third_party/metal-cpp)
target_link_libraries(apple_gpu PUBLIC "-framework Foundation" "-framework QuartzCore"
    "-framework Metal" "-framework MetalFX")

add_library(dynamics STATIC src/sim/Track.cpp src/sim/MountPanorama.cpp src/sim/Vehicle.cpp
    src/sim/Suspension.cpp src/sim/TimeTrial.cpp)
target_include_directories(dynamics PUBLIC src)

target_sources(dynamics PRIVATE src/sim/Simulation.cpp src/sim/Records.cpp src/sim/Race.cpp src/sim/RacingLine.cpp src/sim/Racecraft.cpp)
target_link_libraries(dynamics PUBLIC sqlite3)

add_library(motor_audio STATIC src/audio/Synth.cpp src/audio/Output.cpp)
target_include_directories(motor_audio PUBLIC src)
target_link_libraries(motor_audio PUBLIC "-framework AudioToolbox" "-framework CoreAudio")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  target_link_libraries(motor_audio PUBLIC "-framework AudioUnit")
endif()

add_library(mesh STATIC src/world/Mesh.cpp src/world/RivalGeometry.cpp)
target_include_directories(mesh PUBLIC src)

add_library(scenery STATIC src/world/Crowd.cpp src/world/Foliage.cpp src/world/Textures.cpp src/world/Scenery.cpp
  src/world/Atmosphere.cpp src/world/Specular.cpp src/world/Ambient.cpp src/world/Course.cpp src/world/Spa.cpp src/world/Bathurst.cpp src/world/BathurstLand.cpp src/world/MountDetails.cpp)
target_link_libraries(scenery PUBLIC mesh dynamics "-framework CoreFoundation" "-framework CoreGraphics" "-framework ImageIO")

add_library(visuals STATIC src/render/Renderer.cpp src/render/Pipelines.cpp src/render/Capture.cpp src/render/Hud.cpp src/render/GarageHud.cpp src/render/RaceHud.cpp src/render/Metrics.cpp src/render/View.cpp)
target_link_libraries(visuals PUBLIC scenery apple_gpu "-framework CoreText" "-framework CoreGraphics" "-framework ImageIO")

add_library(game STATIC src/app/Drive.cpp src/app/Garage.cpp)
target_link_libraries(game PUBLIC visuals motor_audio)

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
