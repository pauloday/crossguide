cmake_minimum_required(VERSION 3.22)
project(crossguide_simulator C CXX)

# Builds the firmware and the desktop simulator's stand-in hardware as one
# Android library. Mirrors [env:simulator_metalio_eink4_plus] in
# platformio.simulator.ini: when flags or excluded files change there, change
# them here too.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_C_STANDARD 11)

get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(DEPS "${REPO}/android/.deps")
set(SDK "${REPO}/freeink-sdk/libs")
execute_process(COMMAND python3 "${REPO}/scripts/patch_freeink_sdk.py" COMMAND_ERROR_IS_FATAL ANY)
set(SIM "${DEPS}/simulator/src")
set(CROSSGUIDE_VERSION "android" CACHE STRING "Version shown on the boot and About screens")

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "${REPO}/src/*.cpp" "${REPO}/src/*.c")
list(FILTER SOURCES EXCLUDE REGEX
     "/src/(network/(FirmwareFlasher|OtaBootSwitch|OtaUpdater)|platform/(S31NimbleMemory|S31TlsMemory))\\.cpp$")
list(FILTER SOURCES EXCLUDE REGEX "/src/platform/skip_efuse_blk_check\\.c$")

# The simulator comes first: its WolfsslCrypto.h replaces the SDK's.
set(INCLUDES "${SIM}" "${REPO}/src" "${SDK}/network/BleKeyboardHost/include" "${SDK}/book/ContentProtection/include"
    "${SDK}/font/FreeInkFont/third_party/stb" "${SDK}/font/FreeInkFont/third_party/freetype/include")
foreach(lib AsciiText AudioCore/src BlePageTurner BmpToBmpConverter DeviceSecret EpdFont Epub FsHelpers GfxRenderer
            GifSupport GifToBmpConverter HttpHeader I18n ImageOps InflateReader JpegToBmpConverter KOReaderSync
            LibraryIndex Logging Memory MiniBidi Oido/src OtShaper PngToBmpConverter Serialization TrustedTime Txt
            Utf8 Xtc ZipFile expat miniz/src uzlib/src)
  file(GLOB_RECURSE lib_sources CONFIGURE_DEPENDS "${REPO}/lib/${lib}/*.cpp" "${REPO}/lib/${lib}/*.c"
       "${REPO}/lib/${lib}/*.cc")
  list(APPEND SOURCES ${lib_sources})
  foreach(dir "" /src /include)
    if(IS_DIRECTORY "${REPO}/lib/${lib}${dir}")
      list(APPEND INCLUDES "${REPO}/lib/${lib}${dir}")
    endif()
  endforeach()
endforeach()
foreach(lib assets/Icons font/FreeInkFont network/CatalogList network/JsonSax network/Opds ui/FreeInkUI)
  file(GLOB_RECURSE lib_sources CONFIGURE_DEPENDS "${SDK}/${lib}/src/*.cpp" "${SDK}/${lib}/src/*.c")
  list(APPEND SOURCES ${lib_sources})
  list(APPEND INCLUDES "${SDK}/${lib}" "${SDK}/${lib}/src" "${SDK}/${lib}/include")
endforeach()
# Test programs, sources other sources include, and the device's crypto binding.
list(FILTER SOURCES EXCLUDE REGEX "/lib/[^/]+/test/|/expat/xmltok_(impl|ns)\\.c$|/Epub/ContentProtection\\.cpp$")

file(GLOB_RECURSE SIM_SOURCES CONFIGURE_DEPENDS "${SIM}/*.cpp")
list(APPEND SOURCES ${SIM_SOURCES})
foreach(lib AnimatedGIF ArduinoJson QRCode)
  list(APPEND INCLUDES "${DEPS}/${lib}/src")
endforeach()
list(APPEND SOURCES "${DEPS}/AnimatedGIF/src/AnimatedGIF.cpp" "${DEPS}/QRCode/src/qrcode.c")

if(ANDROID)
  list(APPEND SOURCES src/main/cpp/android_host.cpp)
  add_library(main SHARED ${SOURCES})
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  add_subdirectory("${DEPS}/SDL2" SDL2)
  target_link_libraries(main PRIVATE SDL2::SDL2 android log)
else()
  # Only to check this file and the sources on a computer.
  add_executable(main ${SOURCES})
  find_package(SDL2 REQUIRED)
  target_link_libraries(main PRIVATE SDL2::SDL2 pthread)
  target_include_directories(main BEFORE PRIVATE ${SDL2_INCLUDE_DIRS})
endif()

list(REMOVE_DUPLICATES INCLUDES)
target_include_directories(main PRIVATE src/main/cpp/compat ${INCLUDES})
target_compile_options(main PRIVATE -w
  "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-Wno-c++11-narrowing -include ${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/compat/std_gaps.h>")
target_compile_definitions(main PRIVATE
  SIMULATOR
  SIMULATOR_DEVICE_METALIO_EINK4_PLUS
  FREEINK_DEVICE_METALIO_EINK4_PLUS=1
  CROSSPOINT_SIM_ZERO_INSETS
  CROSSPOINT_SIMULATOR_PROJECT_WEBSERVER
  CROSSPOINT_VERSION="${CROSSGUIDE_VERSION}"
  ARDUINOJSON_ENABLE_ARDUINO_STRING=1
  ENABLE_SERIAL_LOG
  LOG_LEVEL=2
  EINK_DISPLAY_SINGLE_BUFFER_MODE=1
  MINIZ_NO_ZLIB_COMPATIBLE_NAMES=1
  XML_GE=0
  XML_CONTEXT_BYTES=1024
  USE_UTF8_LONG_NAMES=1
  PNG_MAX_BUFFERED_PIXELS=16416
  DISABLE_FS_H_WARNING=1
  DESTRUCTOR_CLOSES_FILE=1
  BOARD_HAS_PSRAM
  CROSSFADE_AUDIO=1
  CROSSFADE_AAC=0
  CROSSFADE_AUDIO_SPEAKER=1
  CROSSPOINT_GRAY_UI=1
  CROSSPOINT_GRAY_UI_FULL_TONE=1
  CROSSPOINT_GRAY16_TUNING=0
  CROSSPOINT_HIRES_UI_ICONS=1
  CROSSPOINT_OFFLINE_MAPS=1
  CROSSPOINT_WIKI=1
  CROSSPOINT_VOICE_NOTES=1
  KAFT_NO_XTC=1)

# The libraries' own flags, from their library.json.
foreach(source ${SOURCES})
  if(source MATCHES "/lib/AudioCore/")
    set_source_files_properties(${source} PROPERTIES COMPILE_DEFINITIONS "MINIMP3_ONLY_MP3;MINIMP3_NO_SIMD")
  elseif(source MATCHES "/lib/Oido/")
    set_source_files_properties(${source} PROPERTIES
                                COMPILE_DEFINITIONS TASR_NO_RNNT COMPILE_OPTIONS "-O2;-ffp-contract=off")
  endif()
endforeach()
