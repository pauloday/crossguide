set(WIKI_DIR "${REPO_ROOT}/src/activities/wiki")

add_executable(WikiTest
  WikiTest.cpp
  ${WIKI_DIR}/PwaReader.cpp
  ${WIKI_DIR}/WikiHtml.cpp
  ${WIKI_DIR}/WikiMarks.cpp
  ${REPO_ROOT}/lib/miniz/src/InflateStream.cpp
  ${REPO_ROOT}/lib/miniz/src/miniz_impl.c
  ${REPO_ROOT}/lib/Memory/BuildScratch.cpp
  ${REPO_ROOT}/lib/hal/HalMemory.cpp
  ${REPO_ROOT}/lib/expat/xmlparse.c
  ${REPO_ROOT}/lib/expat/xmlrole.c
  ${REPO_ROOT}/lib/expat/xmltok.c
)
target_include_directories(WikiTest PRIVATE
  ${WIKI_DIR}
  ${REPO_ROOT}/test/inflate_stream/stubs
  ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/lib/hal
  ${REPO_ROOT}/lib/miniz/src
  ${REPO_ROOT}/lib/expat
)
target_compile_definitions(WikiTest PRIVATE WIKI_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
target_compile_definitions(WikiTest PRIVATE XML_CONTEXT_BYTES=0 XML_GE=0)
target_link_libraries(WikiTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(WikiTest)
