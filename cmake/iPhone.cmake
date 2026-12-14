# Compile for a physical arm64 iPhone. Content bakers run on the build Mac.
if(NOT CMAKE_GENERATOR STREQUAL "Xcode" OR NOT CMAKE_OSX_SYSROOT MATCHES "[iI][pP]hone[oO][sS]")
  message(FATAL_ERROR "Use tools/iphone.sh project with a physical-device SDK")
endif()
set(IPHONE_BUNDLE_ID "org.autodromo.iphone" CACHE STRING "Bundle identifier for local development")
set(IPHONE_TEAM "" CACHE STRING "Optional Apple development team")
set(HOST_BUILD "${CMAKE_SOURCE_DIR}/build/release" CACHE PATH "Native content tools and generated assets")
set(BAKED "${HOST_BUILD}/generated")
foreach(file Cala.admesh Filo.admesh Bruma.admesh Bathurst.ambient Spa.ambient)
  if(NOT EXISTS "${BAKED}/${file}")
    message(FATAL_ERROR "Generate the Mac-side assets first with tools/iphone.sh project")
  endif()
endforeach()
find_program(XCRUN xcrun REQUIRED)
set(METALLIB "${CMAKE_CURRENT_BINARY_DIR}/Race.metallib")
set(AIR "${CMAKE_CURRENT_BINARY_DIR}/Race.air")
add_custom_command(OUTPUT "${METALLIB}"
    COMMAND "${XCRUN}" --sdk iphoneos metal -std=metal4.0 -target air64-apple-ios26.0
      "-I${CMAKE_SOURCE_DIR}/src" -c "${CMAKE_SOURCE_DIR}/shaders/Race.metal" -o "${AIR}"
    COMMAND "${XCRUN}" --sdk iphoneos metallib "${AIR}" -o "${METALLIB}"
    BYPRODUCTS "${AIR}"
    DEPENDS shaders/Race.metal shaders/Studio.h src/render/Frame.h src/render/Materials.h src/render/Irradiance.h VERBATIM)
add_custom_target(phone_shaders DEPENDS "${METALLIB}")

set(CATALOG "${CMAKE_CURRENT_BINARY_DIR}/Autodromo.xcassets")
set(ICONS "${CATALOG}/AppIcon.appiconset")
file(MAKE_DIRECTORY "${ICONS}")
file(WRITE "${CATALOG}/Contents.json" [=[{"info":{"author":"xcode","version":1}}]=])
file(WRITE "${ICONS}/Contents.json" [=[{
  "images":[{"filename":"AppIcon.png","idiom":"universal","platform":"ios","size":"1024x1024"}],
  "info":{"author":"xcode","version":1}
}]=])
execute_process(COMMAND "${HOST_BUILD}/make_icon" --iphone "${ICONS}/AppIcon.png" COMMAND_ERROR_IS_FATAL ANY)
set(PHONE_RESOURCES ${TEXTURES} LICENSE NOTICE assets/NOTICE.md third_party/metal-cpp/LICENSE.txt
    "${BAKED}/Cala.admesh" "${BAKED}/Bruma.admesh" "${BAKED}/Filo.admesh"
    "${BAKED}/Bathurst.ambient" "${BAKED}/Spa.ambient" "${METALLIB}" "${CATALOG}")
set_source_files_properties(${PHONE_RESOURCES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
add_executable(Autodromo MACOSX_BUNDLE src/iphone/Main.mm ${PHONE_RESOURCES})
add_dependencies(Autodromo phone_shaders)
target_compile_options(Autodromo PRIVATE -fobjc-arc)
target_link_libraries(Autodromo PRIVATE game "-framework UIKit" "-framework CoreMotion" "-framework AVFAudio")
set_target_properties(Autodromo PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/cmake/iPhone.plist.in"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${IPHONE_BUNDLE_ID}"
    XCODE_ATTRIBUTE_SUPPORTED_PLATFORMS iphoneos
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY 1
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
    XCODE_ATTRIBUTE_SUPPORTS_MACCATALYST NO)
if(IPHONE_TEAM)
  set_target_properties(Autodromo PROPERTIES XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${IPHONE_TEAM}")
endif()
