cmake_minimum_required(VERSION 3.22)
# macOS builds one universal binary for Apple Silicon and Intel. Both settings must
# exist before project(). Other platforms ignore them.
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Oldest macOS version supported")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
project(LuhGeekyTune VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
  add_compile_options(/utf-8 /bigobj)
  add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
set(JUCE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../deps/JUCE" CACHE PATH "JUCE 7.0.12")
if(APPLE)
  # JUCE configures its juceaide helper in a nested CMake run that only inherits the
  # environment. Without this it targets the SDK version, where macOS 15 SDKs make an
  # API used by JUCE 7 unavailable.
  set(ENV{MACOSX_DEPLOYMENT_TARGET} "${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
add_subdirectory("${JUCE_PATH}" JUCE)
file(GLOB dsp_sources CONFIGURE_DEPENDS source/dsp/*.cpp)
add_library(ytcore STATIC ${dsp_sources})
target_include_directories(ytcore PUBLIC source)
# Linked into the shared plug-in modules, so it must be position independent on
# ELF platforms. Windows ignores this and macOS already defaults to it.
set_target_properties(ytcore PROPERTIES POSITION_INDEPENDENT_CODE ON)
juce_add_binary_data(ytdata HEADER_NAME BankData.h NAMESPACE BankData SOURCES resources/presets/factory.json)
set(lgt_formats VST3 Standalone)
set(lgt_apple_options)
if(APPLE)
  # Audio Unit for Logic, GarageBand and other AU hosts. The standalone app reads the
  # microphone, which macOS only allows with a usage description. The hardened runtime
  # entitlement is used when the build is signed with a Developer ID for notarization.
  list(APPEND lgt_formats AU)
  list(APPEND lgt_apple_options
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Luh Geeky Tune processes the vocal from your microphone or audio interface in real time."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input)
endif()
juce_add_plugin(LuhGeekyTune
  COMPANY_NAME "Night Circuit" BUNDLE_ID audio.nightcircuit.luhgeekytune
  PLUGIN_MANUFACTURER_CODE Ngct PLUGIN_CODE LgTn
  FORMATS ${lgt_formats}
  ${lgt_apple_options}
  PRODUCT_NAME "Luh Geeky Tune" DESCRIPTION "Realtime vocal pitch correction and effects"
  IS_SYNTH FALSE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  VST3_CATEGORIES "Fx" "Pitch Shift"
  VST3_AUTO_MANIFEST FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
# JUCE 7 does not register its Info.txt as a dependency of the Windows
# resource compiler. Regenerate file properties on incremental version bumps.
if(WIN32 AND TARGET LuhGeekyTune_rc_lib)
  get_target_property(yt_generated LuhGeekyTune JUCE_GENERATED_SOURCES_DIRECTORY)
  get_target_property(yt_metadata LuhGeekyTune JUCE_INFO_FILE)
  add_custom_command(OUTPUT "${yt_generated}/LuhGeekyTune_resources.rc"
                     APPEND DEPENDS "${yt_metadata}")
endif()
file(GLOB plugin_sources CONFIGURE_DEPENDS source/plugin/*.cpp source/ui/*.cpp)
target_sources(LuhGeekyTune PRIVATE ${plugin_sources})
target_compile_definitions(LuhGeekyTune PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0
   JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0 JUCE_STRICT_REFCOUNTEDPOINTER=1)
target_link_libraries(LuhGeekyTune PRIVATE ytcore ytdata juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
if(MINGW)
  target_link_options(LuhGeekyTune_VST3 PRIVATE -static -static-libgcc -static-libstdc++)
endif()
include(CTest)
if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
  juce_add_console_app(WinHost PRODUCT_NAME "WinHost")
  target_sources(WinHost PRIVATE tests/WinHost.cpp)
  target_compile_definitions(WinHost PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  if(APPLE)
    # The macOS installer test also loads the installed Audio Unit through this host.
    target_compile_definitions(WinHost PRIVATE JUCE_PLUGINHOST_AU=1)
    target_link_libraries(WinHost PRIVATE "-framework CoreAudioKit")
  endif()
  target_link_libraries(WinHost PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)
  if(MSVC)
    target_link_options(WinHost PRIVATE /STACK:8388608)
  endif()
  add_executable(Preview tests/Preview.cpp)
  target_include_directories(Preview PRIVATE source "${JUCE_PATH}/modules")
  target_compile_definitions(Preview PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STRICT_REFCOUNTEDPOINTER=1)
  target_link_libraries(Preview PRIVATE LuhGeekyTune ytdata ytcore juce::juce_recommended_config_flags)
  if(MSVC)
    target_link_options(Preview PRIVATE /STACK:8388608)
  endif()
  add_test(NAME ui COMMAND Preview "${CMAKE_BINARY_DIR}/shots")
  add_test(NAME plugin COMMAND WinHost "$<TARGET_FILE:LuhGeekyTune_VST3>")
  foreach(tool IN ITEMS unit/test_fft unit/test_key unit/test_drive tools/render tools/render_full unit/validation)
    get_filename_component(name ${tool} NAME)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${tool}.cpp")
      add_executable(${name} tests/${tool}.cpp)
      target_link_libraries(${name} PRIVATE ytcore)
    endif()
  endforeach()
  add_test(NAME fft COMMAND test_fft)
  if(TARGET validation)
    add_test(NAME engine COMMAND validation)
  endif()
endif()

