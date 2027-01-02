cmake_minimum_required(VERSION 3.25)
if(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version")
endif()
project(FIZRDesktop VERSION 0.2.1 LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT APPLE AND NOT WIN32)
  message(FATAL_ERROR "The FIZR plug-in editor supports macOS and Windows")
endif()
if(MSVC)
  # The wrapper and both plugin formats must use the same C++ runtime.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
endif()
include(FetchContent)
FetchContent_Declare(clap GIT_REPOSITORY https://github.com/free-audio/clap.git GIT_TAG 1.2.10 GIT_SHALLOW TRUE)
FetchContent_Declare(steinberg GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
  GIT_TAG v3.8.0_build_66 GIT_SHALLOW TRUE GIT_SUBMODULES base cmake public.sdk pluginterfaces vstgui4
  SOURCE_SUBDIR unused)
FetchContent_Declare(wrapper GIT_REPOSITORY https://github.com/free-audio/clap-wrapper.git GIT_TAG v0.18.0 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(clap steinberg)
set(VST3_SDK_ROOT "${steinberg_SOURCE_DIR}")
FetchContent_MakeAvailable(wrapper)
set(VSTGUI_STANDALONE OFF CACHE BOOL "" FORCE)
set(VSTGUI_STANDALONE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(VSTGUI_TOOLS OFF CACHE BOOL "" FORCE)
set(VSTGUI_DISABLE_UNITTESTS ON CACHE BOOL "" FORCE)
add_subdirectory("${steinberg_SOURCE_DIR}/vstgui4" vstgui4 EXCLUDE_FROM_ALL)

find_package(Java 17 REQUIRED COMPONENTS Development)
set(thor "${CMAKE_CURRENT_SOURCE_DIR}/../src/com/s3g/fizr")
set(schema_sources "${CMAKE_CURRENT_SOURCE_DIR}/DesktopSchema.java")
foreach(component IN ITEMS State Clip Score Factory Project InsertRandomizer PatchProfile NodeSound)
  list(APPEND schema_sources "${thor}/Fizr${component}.java")
endforeach()
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/thor_schema.h" "${CMAKE_CURRENT_BINARY_DIR}/Hollow Exchange.fizr"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/classes"
  COMMAND "${Java_JAVAC_EXECUTABLE}" -encoding UTF-8 -d "${CMAKE_CURRENT_BINARY_DIR}/classes" ${schema_sources}
  COMMAND "${Java_JAVA_EXECUTABLE}" -cp "${CMAKE_CURRENT_BINARY_DIR}/classes" com.s3g.fizr.DesktopSchema "${CMAKE_CURRENT_BINARY_DIR}"
  DEPENDS ${schema_sources} VERBATIM)
add_library(fizr_project STATIC project.cpp "${CMAKE_CURRENT_BINARY_DIR}/thor_schema.h")
target_include_directories(fizr_project PUBLIC ../native "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
add_library(fizr_plugin STATIC plugin.cpp instrument.cpp editor.cpp surface.cpp)
target_compile_definitions(fizr_plugin PRIVATE FIZR_PLUGIN_VERSION="${PROJECT_VERSION}")
target_include_directories(fizr_plugin PRIVATE "${steinberg_SOURCE_DIR}/vstgui4")
target_link_libraries(fizr_plugin PUBLIC clap fizr_project PRIVATE vstgui)
if(WIN32)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

set(resources "${CMAKE_CURRENT_BINARY_DIR}/resources")
file(MAKE_DIRECTORY "${resources}/Licenses")
function(license_file source name)
  configure_file("${source}" "${resources}/Licenses/${name}.txt" COPYONLY)
endfunction()
license_file(../LICENSE FIZR)
license_file(../assets/fonts/OFL.txt IBM-Plex)
foreach(weight IN ITEMS Regular Medium)
  configure_file("../assets/fonts/IBMPlexMono-${weight}.ttf" "${resources}/Fonts/IBMPlexMono-${weight}.ttf" COPYONLY)
endforeach()
license_file(../assets/licenses/Thru-Reverb-LICENSE.txt Thru-Reverb)
license_file("${clap_SOURCE_DIR}/LICENSE" CLAP)
license_file("${wrapper_SOURCE_DIR}/LICENSE" clap-wrapper)
license_file("${steinberg_SOURCE_DIR}/LICENSE.txt" VST3)
license_file("${steinberg_SOURCE_DIR}/vstgui4/LICENSE" VSTGUI)
make_clapfirst_plugins(TARGET_NAME fizr IMPL_TARGET fizr_plugin OUTPUT_NAME "s3g FIZR"
  ENTRY_SOURCE entry.cpp BUNDLE_IDENTIFIER "com.s3g.fizr" BUNDLE_VERSION "${PROJECT_VERSION}"
  PLUGIN_FORMATS CLAP VST3 COPY_AFTER_BUILD FALSE WINDOWS_FOLDER_VST3 TRUE
  RESOURCE_DIRECTORY "${resources}" ASSET_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")
include(vst3_outputs.cmake)
if(APPLE)
  target_sources(fizr_plugin PRIVATE pen.mm)
  set_source_files_properties(native_touch.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  foreach(format IN ITEMS fizr_clap fizr_vst3)
    target_sources(${format} PRIVATE native_touch.mm)
    target_compile_definitions(${format} PRIVATE S3GTouchRecognizer=S3G_${format}_DirectTouch)
  endforeach()
else()
  target_sources(fizr_plugin PRIVATE native_touch_win.cpp)
  target_link_libraries(fizr_plugin PRIVATE comctl32)
endif()

if(APPLE)
  foreach(format IN ITEMS fizr_clap fizr_vst3)
    add_custom_command(TARGET ${format} POST_BUILD COMMAND codesign --force --sign -
      "$<TARGET_BUNDLE_DIR:${format}>" VERBATIM)
  endforeach()
elseif(WIN32)
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/VST3")
  add_custom_command(TARGET fizr_vst3 POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory
    "${resources}" "$<TARGET_FILE_DIR:fizr_vst3>/../Resources" VERBATIM)
  add_custom_command(TARGET fizr_clap POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory
    "${resources}/Licenses" "$<TARGET_FILE_DIR:fizr_clap>/Licenses"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${resources}/Fonts" "$<TARGET_FILE_DIR:fizr_clap>/Fonts" VERBATIM)
endif()

include(CTest)
if(BUILD_TESTING)
  add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/classes/com/s3g/fizr/ProjectOracle.class"
    COMMAND "${Java_JAVAC_EXECUTABLE}" -encoding UTF-8 -cp "${CMAKE_CURRENT_BINARY_DIR}/classes"
      -d "${CMAKE_CURRENT_BINARY_DIR}/classes" "${CMAKE_CURRENT_SOURCE_DIR}/tests/ProjectOracle.java"
    DEPENDS tests/ProjectOracle.java "${CMAKE_CURRENT_BINARY_DIR}/thor_schema.h" VERBATIM)
  add_executable(project_audio_test tests/project_audio.cpp "${CMAKE_CURRENT_BINARY_DIR}/classes/com/s3g/fizr/ProjectOracle.class")
  target_link_libraries(project_audio_test PRIVATE fizr_plugin)
  add_test(NAME thor_oracle
    COMMAND "${Java_JAVA_EXECUTABLE}" -cp "${CMAKE_CURRENT_BINARY_DIR}/classes"
      com.s3g.fizr.ProjectOracle
      "${CMAKE_CURRENT_BINARY_DIR}/Hollow Exchange.fizr" "${CMAKE_CURRENT_BINARY_DIR}/expected.bin")
  set_tests_properties(thor_oracle PROPERTIES FIXTURES_SETUP oracle)
  add_test(NAME project_audio COMMAND project_audio_test
    "${CMAKE_CURRENT_BINARY_DIR}/Hollow Exchange.fizr" "${CMAKE_CURRENT_BINARY_DIR}/expected.bin")
  set_tests_properties(project_audio PROPERTIES FIXTURES_REQUIRED oracle)
  add_test(NAME four_clip_oracle COMMAND "${Java_JAVA_EXECUTABLE}" -cp "${CMAKE_CURRENT_BINARY_DIR}/classes"
    com.s3g.fizr.ProjectOracle "${CMAKE_CURRENT_BINARY_DIR}/Four Clips.fizr" "${CMAKE_CURRENT_BINARY_DIR}/four.bin" --fixture)
  set_tests_properties(four_clip_oracle PROPERTIES FIXTURES_SETUP four)
  add_test(NAME four_clip_audio COMMAND project_audio_test "${CMAKE_CURRENT_BINARY_DIR}/Four Clips.fizr"
    "${CMAKE_CURRENT_BINARY_DIR}/four.bin")
  set_tests_properties(four_clip_audio PROPERTIES FIXTURES_REQUIRED four)
  add_executable(project_exchange_test tests/project_exchange.cpp)
  target_link_libraries(project_exchange_test PRIVATE fizr_plugin)
  add_test(NAME desktop_export COMMAND project_exchange_test author
    "${CMAKE_CURRENT_BINARY_DIR}/Four Clips.fizr" "${CMAKE_CURRENT_BINARY_DIR}/Desktop Exchange.fizr")
  set_tests_properties(desktop_export PROPERTIES FIXTURES_REQUIRED four FIXTURES_SETUP exported)
  add_test(NAME thor_read_edit_save COMMAND "${Java_JAVA_EXECUTABLE}" -cp "${CMAKE_CURRENT_BINARY_DIR}/classes"
    com.s3g.fizr.ProjectOracle "${CMAKE_CURRENT_BINARY_DIR}/Desktop Exchange.fizr"
    "${CMAKE_CURRENT_BINARY_DIR}/Thor Return.fizr" --roundtrip)
  set_tests_properties(thor_read_edit_save PROPERTIES FIXTURES_REQUIRED exported FIXTURES_SETUP returned)
  add_test(NAME desktop_reopen COMMAND project_exchange_test return
    "${CMAKE_CURRENT_BINARY_DIR}/Thor Return.fizr" "${CMAKE_CURRENT_BINARY_DIR}/unused")
  set_tests_properties(desktop_reopen PROPERTIES FIXTURES_REQUIRED returned)
  if(APPLE)
    set_source_files_properties(tests/desktop_host.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(desktop_host_test tests/desktop_host.cpp)
  target_link_libraries(desktop_host_test PRIVATE base-sdk-vst3 clap)
  if(APPLE)
    target_link_libraries(desktop_host_test PRIVATE "-framework AppKit" "-framework QuartzCore")
  endif()
  add_dependencies(desktop_host_test fizr_all)
  if(APPLE)
    target_sources(project_audio_test PRIVATE native_touch.mm)
    target_sources(project_exchange_test PRIVATE native_touch.mm)
  endif()
  add_test(NAME desktop_binaries COMMAND desktop_host_test "$<TARGET_FILE:fizr_vst3>" "$<TARGET_FILE:fizr_clap>"
    "${CMAKE_CURRENT_BINARY_DIR}/Hollow Exchange.fizr")
endif()
