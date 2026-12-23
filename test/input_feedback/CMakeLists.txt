add_executable(InputFeedbackTest FeedbackStateTest.cpp PublishedHitTest.cpp
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/src/FreeInkUI.cpp)

target_include_directories(InputFeedbackTest PRIVATE
  ../../src
  ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI/include
)

target_link_libraries(InputFeedbackTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(InputFeedbackTest)
