cmake_minimum_required(VERSION 3.22)

project(PrimoCSNam VERSION 2.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (MSVC)
    add_compile_options(/W4 /permissive-)
endif()

include(FetchContent)

set(JUCE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/JUCE" CACHE PATH "JUCE source")
if (EXISTS "${JUCE_SOURCE_DIR}/CMakeLists.txt")
    add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
else()
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        3fb5cbc0340758596dac39f7c8de47d562b4896e
    )
    FetchContent_MakeAvailable(JUCE)
    set(JUCE_SOURCE_DIR "${juce_SOURCE_DIR}")
endif()


if(WIN32)
  set(_primo_generated_rc "${CMAKE_CURRENT_BINARY_DIR}/PrimoCSNam_artefacts/JuceLibraryCode/PrimoCSNam_resources.rc")
  if(EXISTS "${_primo_generated_rc}")
    file(READ "${_primo_generated_rc}" _primo_rc_text)
    string(FIND "${_primo_rc_text}" "\"${PROJECT_VERSION}\\0\"" _primo_version_pos)
    string(FIND "${_primo_rc_text}" "PrimoCSNam" _primo_brand_pos)
    if(_primo_version_pos EQUAL -1 OR _primo_brand_pos EQUAL -1)
      file(REMOVE "${_primo_generated_rc}")
    endif()
  endif()
endif()

set(primo_formats VST3 Standalone)
if(APPLE)
    list(APPEND primo_formats AU)
endif()

option(PRIMO_ENABLE_AAX "Build the AAX candidate on Windows or macOS" OFF)
set(PRIMO_AAX_SDK "" CACHE PATH "Optional external AAX SDK")
if(PRIMO_ENABLE_AAX)
    if(NOT (WIN32 OR APPLE))
        message(FATAL_ERROR "PrimoCSNam AAX is configured for Windows and macOS")
    endif()
    if(PRIMO_AAX_SDK)
        juce_set_aax_sdk_path("${PRIMO_AAX_SDK}")
    endif()
    list(APPEND primo_formats AAX)
endif()

juce_add_plugin(PrimoCSNam
    VERSION ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "PrimoCSNam needs audio input to process and monitor the selected device."
    COMPANY_NAME "PrimoAudio"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE PrmA
    PLUGIN_CODE Prm1
    FORMATS ${primo_formats}
    PRODUCT_NAME "PrimoCSNam"
)

juce_generate_juce_header(PrimoCSNam)

# --- AGGIORNATO CON LE NUOVE SOTTOCARTELLE ---
target_sources(PrimoCSNam
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/GUI/PluginEditor.cpp
        Source/GUI/PluginEditor.h
        # Aggiungi qui eventuali futuri file in DSP o NAM, ad esempio:
        # Source/DSP/EngineDSP.cpp
        # Source/DSP/EngineDSP.h
        # Source/NAM/NamLoader.cpp
        # Source/NAM/NamLoader.h
)

option(PRIMO_DEMO_BUILD "Build Demo edition" OFF)

# Tone3000 OAuth device flow uses a *public* client ID (no secret involved);
# embedding it lets the distributed build sign in out of the box. The
# PRIMOCSNAM_TONE3000_CLIENT_ID environment variable still overrides it at
# runtime. Never configure a t3k_cs_... client secret here.
set(PRIMO_TONE3000_CLIENT_ID "t3k_pub_AE39NBxqHQo7xyQW1jLoT5izVe8ATpq_" CACHE STRING
    "Tone3000 public OAuth client ID for the device-authorization flow (empty disables Tone3000 sign-in)")
if(PRIMO_TONE3000_CLIENT_ID MATCHES "^t3k_cs_")
    message(FATAL_ERROR "PRIMO_TONE3000_CLIENT_ID looks like a Tone3000 client secret (t3k_cs_...). "
                        "Only the public client ID (t3k_pub_...) may be embedded in a build.")
endif()

target_compile_definitions(PrimoCSNam
    PUBLIC
        $<$<PLATFORM_ID:Windows>:JUCE_ASIO=1>
        PRIMO_DEMO_BUILD=$<BOOL:${PRIMO_DEMO_BUILD}>
        PRIMO_TONE3000_CLIENT_ID="${PRIMO_TONE3000_CLIENT_ID}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_include_directories(PrimoCSNam
    PRIVATE
        Source
        Source/GUI
        Source/DSP
        Source/NAM
)

target_link_libraries(PrimoCSNam
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_audio_basics
        juce::juce_core
        juce::juce_cryptography
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(PrimoCSNam PRIVATE juce::juce_opengl)
endif()

# Real NAM Core; legacy passthrough is preserved under Legacy/, never compiled.
set(NAM_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/NeuralAmpModelerCore" CACHE PATH "NAM Core source")
if(NOT EXISTS "${NAM_SOURCE_DIR}/NAM/get_dsp.h")
  FetchContent_Declare(namcore GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG 0b3d3c97b0859a3a8c92a8628c4dd89a25eb5842 GIT_SUBMODULES Dependencies/eigen
    SOURCE_SUBDIR primo-no-cmake)
  FetchContent_MakeAvailable(namcore)
  set(NAM_SOURCE_DIR "${namcore_SOURCE_DIR}")
endif()
file(GLOB NAM_CORE_SOURCES CONFIGURE_DEPENDS "${NAM_SOURCE_DIR}/NAM/*.cpp" "${NAM_SOURCE_DIR}/NAM/*/*.cpp")
# OBJECT preserves NAM's static model registry initializers when linking.
add_library(PrimoNAM OBJECT ${NAM_CORE_SOURCES})
target_compile_features(PrimoNAM PUBLIC cxx_std_20)
target_include_directories(PrimoNAM SYSTEM PUBLIC "${NAM_SOURCE_DIR}" "${NAM_SOURCE_DIR}/Dependencies/eigen" "${NAM_SOURCE_DIR}/Dependencies/nlohmann")
target_compile_definitions(PrimoNAM PUBLIC NAM_SAMPLE_FLOAT NOMINMAX)
set_target_properties(PrimoNAM PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(PrimoCSNam PUBLIC PrimoNAM)
option(PRIMO_BUILD_TESTS "Build processor integration tests" ON)
if(PRIMO_BUILD_TESTS)
  enable_testing()
  juce_add_console_app(PrimoTests PRODUCT_NAME "PrimoTests")
  juce_generate_juce_header(PrimoTests)
  target_sources(PrimoTests PRIVATE Tests/ProcessorTests.cpp)
  target_include_directories(PrimoTests PRIVATE Source Source/GUI)
  target_link_libraries(PrimoTests PRIVATE PrimoCSNam)
  if(MSVC)
    # AllocationProbe.h interposes the CRT allocator for malloc/Eigen coverage.
    target_link_options(PrimoTests PRIVATE /FORCE:MULTIPLE)
  endif()
  if(UNIX AND NOT APPLE)
    target_link_options(PrimoTests PRIVATE -Wl,--wrap,malloc -Wl,--wrap,free -Wl,--wrap,calloc -Wl,--wrap,realloc)
  endif()
  add_test(NAME processor COMMAND PrimoTests "${NAM_SOURCE_DIR}/example_models/lstm.nam")
endif()

# Force all registry translation units into final binaries.
foreach(t PrimoCSNam_VST3 PrimoCSNam_Standalone PrimoTests)
  if(TARGET ${t})
    target_link_libraries(${t} PRIVATE PrimoNAM)
  endif()
endforeach()


if(TARGET PrimoTests)
  target_include_directories(PrimoTests PRIVATE "$<TARGET_PROPERTY:PrimoCSNam,INCLUDE_DIRECTORIES>")
endif()


if(PRIMO_BUILD_TESTS)
  juce_add_console_app(PrimoRateTests PRODUCT_NAME "PrimoRateTests")
  juce_generate_juce_header(PrimoRateTests)
  target_sources(PrimoRateTests PRIVATE Tests/RateQualityTests.cpp)
  target_include_directories(PrimoRateTests PRIVATE Source Source/GUI "$<TARGET_PROPERTY:PrimoCSNam,INCLUDE_DIRECTORIES>")
  target_link_libraries(PrimoRateTests PRIVATE PrimoCSNam PrimoNAM)
  if(MSVC)
    # AllocationProbe.h interposes the CRT allocator for malloc/Eigen coverage.
    target_link_options(PrimoRateTests PRIVATE /FORCE:MULTIPLE)
  endif()
  if(UNIX AND NOT APPLE)
    target_link_options(PrimoRateTests PRIVATE -Wl,--wrap,malloc -Wl,--wrap,free -Wl,--wrap,calloc -Wl,--wrap,realloc)
  endif()
  add_test(NAME rate_quality COMMAND PrimoRateTests)
endif()

juce_add_binary_data(PrimoSkin NAMESPACE PrimoSkin HEADER_NAME PrimoSkin.h
  SOURCES Resources/Skin3D/PrimoPlaque.png Resources/Skin3D/knob_silver.png Resources/Skin3D/knob_black.png Resources/Skin3D/knob_blue.png Resources/Skin3D/knob_gold.png Resources/Skin3D/knob_red.png Resources/Presets/catalog.json Resources/Presets/library.json Resources/Presets/redirects.json)
target_sources(PrimoCSNam PRIVATE Source/Host/ReaperRouting.cpp)
target_link_libraries(PrimoCSNam PRIVATE PrimoSkin juce::juce_vst3_headers)

if(PRIMO_BUILD_TESTS)
  juce_add_console_app(PrimoRoutingTests PRODUCT_NAME "PrimoRoutingTests")
  juce_generate_juce_header(PrimoRoutingTests)
  target_sources(PrimoRoutingTests PRIVATE Tests/HardwareRoutingTests.cpp)
  target_include_directories(PrimoRoutingTests PRIVATE Source Source/GUI "$<TARGET_PROPERTY:PrimoCSNam,INCLUDE_DIRECTORIES>")
  target_link_libraries(PrimoRoutingTests PRIVATE PrimoCSNam PrimoNAM juce::juce_vst3_headers)
  add_test(NAME hardware_routing COMMAND PrimoRoutingTests)
endif()


if(PRIMO_BUILD_TESTS)
  juce_add_console_app(PrimoPresetTests PRODUCT_NAME "PrimoPresetTests")
  juce_generate_juce_header(PrimoPresetTests)
  target_sources(PrimoPresetTests PRIVATE Tests/PresetCatalogTests.cpp)
  target_include_directories(PrimoPresetTests PRIVATE Source Source/GUI "$<TARGET_PROPERTY:PrimoCSNam,INCLUDE_DIRECTORIES>")
  target_link_libraries(PrimoPresetTests PRIVATE PrimoCSNam PrimoNAM)
  # Depends on the external user NAM library; run explicitly, not on generic CI.
endif()

# Standalone test preferences are separate from previous installed builds.
if(TARGET PrimoCSNam_Standalone)
  target_sources(PrimoCSNam_Standalone PRIVATE Source/Standalone/Main.cpp)
  target_compile_definitions(PrimoCSNam_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
endif()

if(PRIMO_BUILD_TESTS)
  foreach(testName PrimoIRTests PrimoLibraryAudit PrimoDynamicsTests)
    juce_add_console_app(${testName} PRODUCT_NAME "${testName}")
    juce_generate_juce_header(${testName})
    target_include_directories(${testName} PRIVATE Source Source/GUI "$<TARGET_PROPERTY:PrimoCSNam,INCLUDE_DIRECTORIES>")
    target_link_libraries(${testName} PRIVATE PrimoCSNam PrimoNAM)
  endforeach()
  target_sources(PrimoIRTests PRIVATE Tests/IRTests.cpp)
  target_sources(PrimoLibraryAudit PRIVATE Tests/LibraryAudit.cpp)
  target_sources(PrimoDynamicsTests PRIVATE Tests/DynamicsMeterTests.cpp)
  add_test(NAME dynamics_meter COMMAND PrimoDynamicsTests)
  add_test(NAME ir_stage COMMAND PrimoIRTests "${CMAKE_BINARY_DIR}/ir-tests")
endif()

if(PRIMO_BUILD_TESTS)
 juce_add_console_app(PrimoModuleTests PRODUCT_NAME "PrimoModuleTests")
 juce_generate_juce_header(PrimoModuleTests)
 target_sources(PrimoModuleTests PRIVATE Tests/ModuleTests.cpp)
 target_include_directories(PrimoModuleTests PRIVATE Source Source/GUI "$<TARGET_PROPERTY:PrimoCSNam,INCLUDE_DIRECTORIES>")
 target_link_libraries(PrimoModuleTests PRIVATE PrimoCSNam PrimoNAM)
 add_test(NAME modules COMMAND PrimoModuleTests)
endif()

# Keep a vendored copy of the JUCE 9 wrapper (upstream TU excluded below)
# to support main-only bus requests in SSL Link. The JUCE tree itself is
# never patched; the local +76/-7 delta is recorded as a patch in
# Source/Host/Vst3Patch/ (see its README for regeneration on JUCE bumps).
set_source_files_properties(
    "${JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp"
    PROPERTIES HEADER_FILE_ONLY TRUE)
if(APPLE)
    enable_language(OBJCXX)
    target_sources(PrimoCSNam PRIVATE Source/Standalone/MicrophonePermission.mm)
    target_link_libraries(PrimoCSNam PRIVATE "-framework AVFoundation")
    set_source_files_properties("${JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.mm" PROPERTIES HEADER_FILE_ONLY TRUE)
    set_source_files_properties(Source/Host/JuceVst3Compatibility.cpp PROPERTIES LANGUAGE OBJCXX)
endif()
target_sources(PrimoCSNam_VST3 PRIVATE Source/Host/JuceVst3Compatibility.cpp)

if(PRIMO_DEMO_BUILD AND (APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    target_sources(PrimoCSNam PRIVATE Source/PortableTrial.cpp)
    if(APPLE)
        target_link_libraries(PrimoCSNam PRIVATE "-framework Security" "-framework CoreFoundation")
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(PRIMO_SECRET REQUIRED IMPORTED_TARGET libsecret-1)
        target_link_libraries(PrimoCSNam PRIVATE PkgConfig::PRIMO_SECRET)
    endif()
endif()
