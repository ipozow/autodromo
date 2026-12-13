cmake_minimum_required(VERSION 3.27)
set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Only Apple Silicon")
set(CMAKE_OSX_DEPLOYMENT_TARGET 26.0 CACHE STRING "Metal 4")
project(Autodromo VERSION 0.2.0 LANGUAGES CXX OBJCXX)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64"
    OR CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS 26.0 OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "Autódromo requires macOS 26+, arm64 and Clang")
endif()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)
set(CMAKE_OBJCXX_STANDARD 23)
set(CMAKE_OBJCXX_STANDARD_REQUIRED YES)
set(CMAKE_OBJCXX_EXTENSIONS NO)
set(CMAKE_XCODE_ATTRIBUTE_CLANG_CXX_LANGUAGE_STANDARD "c++23")
set(CMAKE_XCODE_GENERATE_SCHEME ON)
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Werror=return-type)
include(CTest)

add_library(apple_gpu STATIC src/render/Device.cpp)
target_include_directories(apple_gpu PUBLIC src)
target_include_directories(apple_gpu SYSTEM PUBLIC third_party/metal-cpp)
target_link_libraries(apple_gpu PUBLIC "-framework Foundation" "-framework QuartzCore"
    "-framework Metal" "-framework MetalFX")
add_executable(gpu_probe tools/gpu_probe.cpp)
target_link_libraries(gpu_probe PRIVATE apple_gpu)
if(BUILD_TESTING)
  add_test(NAME metal4.device COMMAND gpu_probe)
  set_tests_properties(metal4.device PROPERTIES LABELS gpu)
endif()

add_library(dynamics STATIC src/sim/Track.cpp src/sim/MountPanorama.cpp src/sim/Vehicle.cpp
    src/sim/Suspension.cpp src/sim/TimeTrial.cpp)
target_include_directories(dynamics PUBLIC src)
if(BUILD_TESTING)
  add_executable(sim_tests tests/sim_tests.cpp)
  target_link_libraries(sim_tests PRIVATE dynamics)
  add_test(NAME dynamics.drive COMMAND sim_tests)
  add_executable(tire_tests tests/tire_tests.cpp)
  target_link_libraries(tire_tests PRIVATE dynamics)
  add_test(NAME dynamics.contact COMMAND tire_tests)
  add_executable(ride_tests tests/ride_tests.cpp)
  target_link_libraries(ride_tests PRIVATE dynamics)
  add_test(NAME dynamics.suspension COMMAND ride_tests)
  add_executable(maneuver_tests tests/maneuver_tests.cpp)
  target_link_libraries(maneuver_tests PRIVATE dynamics)
  add_test(NAME dynamics.maneuvers COMMAND maneuver_tests)
  add_executable(keyboard_tests tests/keyboard_tests.cpp)
  target_link_libraries(keyboard_tests PRIVATE dynamics)
  add_test(NAME dynamics.keyboard COMMAND keyboard_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets")
  add_executable(panorama_tests tests/panorama_tests.cpp)
  target_link_libraries(panorama_tests PRIVATE dynamics)
  add_test(NAME dynamics.panorama COMMAND panorama_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets")
  add_executable(trial_tests tests/trial_tests.cpp)
  target_link_libraries(trial_tests PRIVATE dynamics)
  add_test(NAME dynamics.trial COMMAND trial_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets")
endif()

add_library(motor_audio STATIC src/audio/Synth.cpp src/audio/Output.cpp)
target_include_directories(motor_audio PUBLIC src)
target_link_libraries(motor_audio PUBLIC "-framework AudioToolbox" "-framework CoreAudio" "-framework AudioUnit")
if(BUILD_TESTING)
  add_executable(audio_tests tests/audio_tests.cpp)
  target_link_libraries(audio_tests PRIVATE motor_audio)
  add_test(NAME audio.synthesis COMMAND audio_tests)
endif()

add_library(mesh STATIC src/world/Mesh.cpp)
target_include_directories(mesh PUBLIC src)

add_executable(make_coupe tools/MakeCoupe.cpp tools/MakeDriver.cpp tools/BakeOcclusion.cpp)
target_link_libraries(make_coupe PRIVATE mesh dynamics)
set(GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GENERATED}")
set(COUPE "${GENERATED}/Bruma.admesh")
add_custom_command(OUTPUT "${COUPE}" COMMAND make_coupe "${COUPE}" DEPENDS make_coupe VERBATIM)
add_custom_target(car_asset ALL DEPENDS "${COUPE}")
add_executable(make_icon tools/MakeIcon.cpp)
target_link_libraries(make_icon PRIVATE "-framework CoreGraphics" "-framework ImageIO" "-framework CoreFoundation")
set(ICON "${GENERATED}/Autodromo.icns")
add_custom_command(OUTPUT "${ICON}"
    COMMAND make_icon "${GENERATED}/Autodromo.iconset"
    COMMAND /usr/bin/iconutil -c icns -o "${ICON}" "${GENERATED}/Autodromo.iconset"
    DEPENDS make_icon VERBATIM)
add_custom_target(icon_asset ALL DEPENDS "${ICON}")

add_library(scenery STATIC src/world/Foliage.cpp src/world/Textures.cpp src/world/Scenery.cpp
  src/world/Atmosphere.cpp src/world/Specular.cpp src/world/Ambient.cpp src/world/Bathurst.cpp src/world/BathurstLand.cpp src/world/MountDetails.cpp)
target_link_libraries(scenery PUBLIC mesh dynamics "-framework CoreFoundation" "-framework CoreGraphics" "-framework ImageIO")

add_executable(make_ambient tools/MakeAmbient.cpp tools/BakeOcclusion.cpp)
target_link_libraries(make_ambient PRIVATE scenery)
# The offline ray traversal also runs when building a Debug app.
target_compile_options(make_ambient PRIVATE -O3)
set(AMBIENT "${GENERATED}/Bathurst.ambient")
add_custom_command(OUTPUT "${AMBIENT}"
    COMMAND make_ambient "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${AMBIENT}"
    DEPENDS make_ambient assets/MountPanorama.bht assets/Bathurst.cover VERBATIM)
add_custom_target(track_asset ALL DEPENDS "${AMBIENT}")

if(BUILD_TESTING)
  add_executable(terrain_tests tests/terrain_tests.cpp)
  target_link_libraries(terrain_tests PRIVATE scenery)
  add_test(NAME world.terrain COMMAND terrain_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets")
  add_executable(mesh_tests tests/mesh_tests.cpp)
  add_executable(rig_tests tests/rig_tests.cpp)
  target_link_libraries(rig_tests PRIVATE mesh)
  add_test(NAME world.driver COMMAND rig_tests)
  add_dependencies(mesh_tests car_asset track_asset)
  target_link_libraries(mesh_tests PRIVATE scenery)
  add_test(NAME world.assets COMMAND mesh_tests "${COUPE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${AMBIENT}")
endif()

find_program(XCRUN xcrun REQUIRED)
set(AIR "${GENERATED}/Race.air")
set(METALLIB "${GENERATED}/Race.metallib")
add_custom_command(OUTPUT "${METALLIB}"
    COMMAND "${XCRUN}" --sdk macosx metal -std=metal4.0 -mmacosx-version-min=26.0
        "-I${CMAKE_CURRENT_SOURCE_DIR}/src" -c "${CMAKE_CURRENT_SOURCE_DIR}/shaders/Race.metal" -o "${AIR}"
    COMMAND "${XCRUN}" --sdk macosx metallib "${AIR}" -o "${METALLIB}"
    BYPRODUCTS "${AIR}"
    DEPENDS shaders/Race.metal src/render/Frame.h src/render/Materials.h src/render/Irradiance.h VERBATIM)
add_custom_target(race_shaders ALL DEPENDS "${METALLIB}")

add_library(visuals STATIC src/render/Renderer.cpp src/render/Pipelines.cpp src/render/Capture.cpp src/render/Hud.cpp src/render/Metrics.cpp src/render/View.cpp)
target_link_libraries(visuals PUBLIC scenery apple_gpu "-framework CoreText" "-framework CoreGraphics" "-framework ImageIO")

if(BUILD_TESTING)
  add_executable(specular_tests tests/specular_tests.cpp)
  target_link_libraries(specular_tests PRIVATE scenery)
  add_test(NAME world.specular COMMAND specular_tests)
  add_executable(irradiance_tests tests/irradiance_tests.cpp)
  target_include_directories(irradiance_tests PRIVATE src)
  add_test(NAME world.irradiance COMMAND irradiance_tests)
  add_executable(camera_tests tests/camera_tests.cpp)
  target_link_libraries(camera_tests PRIVATE visuals)
  add_test(NAME world.cameras COMMAND camera_tests "${CMAKE_CURRENT_SOURCE_DIR}/assets")
  add_executable(gpu_tests tests/gpu_tests.cpp)
  target_link_libraries(gpu_tests PRIVATE visuals)
  add_dependencies(gpu_tests car_asset race_shaders)
  add_test(NAME metal4.render COMMAND gpu_tests "${GENERATED}")
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/validation")
  add_test(NAME metal4.validation COMMAND gpu_tests "${GENERATED}")
  set_tests_properties(metal4.render metal4.validation PROPERTIES LABELS gpu TIMEOUT 120 RESOURCE_LOCK gpu)
  set_tests_properties(metal4.render PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=0")
  set_tests_properties(metal4.validation PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1"
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/validation")
  add_executable(fence_tests tests/fence_tests.cpp)
  target_link_libraries(fence_tests PRIVATE visuals)
  add_dependencies(fence_tests car_asset race_shaders track_asset)
  add_test(NAME metal4.fence COMMAND fence_tests "${GENERATED}")
  set_tests_properties(metal4.fence PROPERTIES LABELS gpu TIMEOUT 150 RESOURCE_LOCK gpu ENVIRONMENT "MTL_DEBUG_LAYER=0")
  add_executable(mountain_gpu_tests tests/mountain_gpu_tests.cpp)
  target_link_libraries(mountain_gpu_tests PRIVATE visuals)
  add_dependencies(mountain_gpu_tests car_asset race_shaders track_asset)
  add_test(NAME metal4.mount COMMAND mountain_gpu_tests "${GENERATED}")
  add_test(NAME metal4.ghost-validation COMMAND mountain_gpu_tests "${GENERATED}")
  set_tests_properties(metal4.mount metal4.ghost-validation PROPERTIES LABELS gpu TIMEOUT 150 RESOURCE_LOCK gpu)
  set_tests_properties(metal4.mount PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=0")
  set_tests_properties(metal4.ghost-validation PROPERTIES ENVIRONMENT "MTL_DEBUG_LAYER=1;MTL_SHADER_VALIDATION=1"
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/validation")
endif()

target_sources(dynamics PRIVATE src/sim/Simulation.cpp)
if(BUILD_TESTING)
  add_executable(worker_tests tests/worker_tests.cpp)
  target_link_libraries(worker_tests PRIVATE dynamics)
  add_test(NAME dynamics.worker COMMAND worker_tests)
endif()
add_library(game STATIC src/app/Drive.cpp src/app/Offscreen.cpp src/app/Options.cpp)
target_link_libraries(game PUBLIC visuals motor_audio)
if(BUILD_TESTING)
  add_executable(telemetry_tests tests/telemetry_tests.cpp)
  target_link_libraries(telemetry_tests PRIVATE game)
  add_test(NAME diagnostics.telemetry COMMAND telemetry_tests)
  add_executable(gamepad_tests tests/gamepad_tests.mm)
  target_compile_options(gamepad_tests PRIVATE -fobjc-arc)
  target_link_libraries(gamepad_tests PRIVATE dynamics "-framework Foundation" "-framework GameController")
  add_test(NAME input.extended COMMAND gamepad_tests)
  add_executable(session_tests tests/session_tests.mm)
  target_compile_options(session_tests PRIVATE -fobjc-arc)
  target_link_libraries(session_tests PRIVATE game "-framework Foundation" "-framework GameController")
  add_dependencies(session_tests car_asset race_shaders track_asset)
  add_test(NAME input.session COMMAND session_tests "${GENERATED}")
  set_tests_properties(input.session PROPERTIES LABELS gpu RESOURCE_LOCK gpu TIMEOUT 120 ENVIRONMENT "MTL_DEBUG_LAYER=0")
  add_test(NAME world.integrity COMMAND /usr/bin/shasum -a 256 --check SHA256SUMS)
  set_tests_properties(world.integrity PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets")
endif()

set(TEXTURES
    assets/MountPanorama.bht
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
foreach(resource IN LISTS TEXTURES)
  get_filename_component(filename "${resource}" NAME)
  configure_file("${resource}" "${GENERATED}/${filename}" COPYONLY)
endforeach()
set(RESOURCES ${TEXTURES} LICENSE NOTICE assets/NOTICE.md "${AMBIENT}" "${COUPE}" "${METALLIB}" "${ICON}" third_party/metal-cpp/LICENSE.txt)
set_source_files_properties(${RESOURCES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(Autodromo MACOSX_BUNDLE src/app/Main.mm ${RESOURCES})
add_dependencies(Autodromo race_shaders car_asset icon_asset track_asset)
target_compile_options(Autodromo PRIVATE -fobjc-arc)
target_link_libraries(Autodromo PRIVATE game "-framework AppKit" "-framework GameController")
# LaunchServices selects bundles by identifier, including when running through Instruments.
set(BUNDLE_ID local.autodromo.BahiaClara.simulator)
if(CMAKE_GENERATOR STREQUAL "Xcode")
  string(APPEND BUNDLE_ID ".xcode")
elseif(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
  string(APPEND BUNDLE_ID ".debug")
endif()
set_target_properties(Autodromo PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${BUNDLE_ID}"
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-"
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Manual)
if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
  foreach(item IN LISTS RESOURCES)
    get_filename_component(resource_path "${item}" ABSOLUTE)
    set_property(TARGET Autodromo APPEND PROPERTY LINK_DEPENDS "${resource_path}")
  endforeach()
  set_property(TARGET Autodromo APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in")
  add_custom_command(TARGET Autodromo POST_BUILD
    COMMAND /usr/bin/codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:Autodromo>"
    COMMAND /usr/bin/codesign --verify --strict "$<TARGET_BUNDLE_DIR:Autodromo>" VERBATIM)
endif()
install(TARGETS Autodromo BUNDLE DESTINATION .)

# Reconstruct identical driving poses and compare their pixels to native resolution.
add_executable(compare_scale EXCLUDE_FROM_ALL tools/CompareScale.cpp)
add_dependencies(compare_scale race_shaders car_asset track_asset)
target_link_libraries(compare_scale PRIVATE visuals)

# Optional offline capture. This target and its media frameworks stay outside the game.
add_executable(make_preview EXCLUDE_FROM_ALL tools/MakePreview.mm)
add_dependencies(make_preview race_shaders car_asset track_asset)
target_compile_options(make_preview PRIVATE -fobjc-arc)
target_link_libraries(make_preview PRIVATE visuals motor_audio "-framework AVFoundation"
    "-framework CoreMedia" "-framework CoreVideo" "-framework AVFAudio")

# Off-line social trailer. No editorial code or extra frameworks in the app.
add_executable(make_trailer EXCLUDE_FROM_ALL tools/spot/Trailer.cpp)
add_dependencies(make_trailer race_shaders car_asset track_asset)
target_link_libraries(make_trailer PRIVATE visuals motor_audio "-framework Accelerate")
