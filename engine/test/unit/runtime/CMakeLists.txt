add_executable(RuntimeScreenshotServiceTest
    runtime_screenshot_service_test.cpp
)

target_include_directories(RuntimeScreenshotServiceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(RuntimeScreenshotServiceTest PRIVATE RuntimeScreenshot KP::GoogleTest)

include(GoogleTest)
gtest_discover_tests(RuntimeScreenshotServiceTest PROPERTIES LABELS "runtime")

add_executable(ScreenshotCommandProviderTest
    screenshot_command_provider_test.cpp
)

target_include_directories(ScreenshotCommandProviderTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(ScreenshotCommandProviderTest PRIVATE RuntimeScreenshotCommand KP::GoogleTest)

include(GoogleTest)
gtest_discover_tests(ScreenshotCommandProviderTest PROPERTIES LABELS "runtime")

add_executable(PerformanceStatsCommandProviderTest
    performance_stats_command_provider_test.cpp
)

target_include_directories(PerformanceStatsCommandProviderTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(PerformanceStatsCommandProviderTest PRIVATE
    RuntimePerformanceStatsCommand KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(PerformanceStatsCommandProviderTest PROPERTIES LABELS "runtime")

add_executable(RuntimeStartupTest
    runtime_startup_test.cpp
)

target_include_directories(RuntimeStartupTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(RuntimeStartupTest PRIVATE RuntimeLib KP::GoogleTest)

# RuntimeLib contains AssetManager's Assimp loader even though these tests use
# synthetic LevelResources. Keep test discovery runnable on Windows.
add_custom_command(TARGET RuntimeStartupTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:RuntimeStartupTest>
)

include(GoogleTest)
gtest_discover_tests(RuntimeStartupTest PROPERTIES LABELS "runtime")

add_executable(RenderAssetPreparerTest
    render_asset_preparer_test.cpp
)

target_include_directories(RenderAssetPreparerTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(RenderAssetPreparerTest PRIVATE RuntimeLib KP::GoogleTest)

add_custom_command(TARGET RenderAssetPreparerTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:RenderAssetPreparerTest>
)

include(GoogleTest)
gtest_discover_tests(RenderAssetPreparerTest PROPERTIES LABELS "runtime")

add_executable(RuntimeLaunchOptionsTest
    launch_options_test.cpp
)

target_include_directories(RuntimeLaunchOptionsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(RuntimeLaunchOptionsTest PRIVATE RuntimeLib KP::GoogleTest)

add_custom_command(TARGET RuntimeLaunchOptionsTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:RuntimeLaunchOptionsTest>
)

include(GoogleTest)
gtest_discover_tests(RuntimeLaunchOptionsTest PROPERTIES LABELS "runtime")

add_executable(WindowCommandProviderTest
    window_command_provider_test.cpp
)

target_include_directories(WindowCommandProviderTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(WindowCommandProviderTest PRIVATE
    RuntimeWindowCommand KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(WindowCommandProviderTest PROPERTIES LABELS "runtime")

add_executable(RenderCommandProviderTest render_command_provider_test.cpp)
target_link_libraries(RenderCommandProviderTest PRIVATE RuntimeRenderCommand KP::GoogleTest)
gtest_discover_tests(RenderCommandProviderTest PROPERTIES LABELS "runtime")

add_executable(GameplayCommandProviderTest
    gameplay_command_provider_test.cpp
)

target_include_directories(GameplayCommandProviderTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)

target_link_libraries(GameplayCommandProviderTest PRIVATE
    RuntimeGameplayCommand KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(GameplayCommandProviderTest PROPERTIES LABELS "runtime")
