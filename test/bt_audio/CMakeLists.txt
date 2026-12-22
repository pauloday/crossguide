# Classic Bluetooth audio (src/btaudio): the part without a radio, the SBC encoder in the firmware and, for these tests
# only, Bluedroid's SBC decoder (sbc_decoder/: ESP-IDF, components/bt/host/bluedroid/external/sbc/decoder, Apache-2.0; its
# 32-bit types are int here, not long, which is 64 bits on a 64-bit host).
file(GLOB BT_SBC_ENCODER ${REPO_ROOT}/lib/SbcEncoder/src/*.c)
file(GLOB BT_SBC_DECODER ${CMAKE_CURRENT_SOURCE_DIR}/sbc_decoder/*.c)
add_library(bt_sbc_codecs STATIC ${BT_SBC_ENCODER} ${BT_SBC_DECODER})
target_include_directories(bt_sbc_codecs PUBLIC ${REPO_ROOT}/lib/SbcEncoder/src ${CMAKE_CURRENT_SOURCE_DIR}/sbc_decoder)
target_compile_definitions(bt_sbc_codecs PUBLIC BUILDCFG)
target_compile_options(bt_sbc_codecs PRIVATE -w)

add_executable(BtAudioTest SbcStreamTest.cpp ${REPO_ROOT}/src/btaudio/SbcStream.cpp)
target_include_directories(BtAudioTest PRIVATE ${REPO_ROOT}/src)
target_compile_definitions(BtAudioTest PRIVATE CROSSFADE_AUDIO_CLASSIC=1)
target_link_libraries(BtAudioTest PRIVATE bt_sbc_codecs GTest::gtest_main)
gtest_discover_tests(BtAudioTest)
