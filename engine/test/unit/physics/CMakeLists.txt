add_executable(
    PhysicsUnitTest
    water_tank_simulation_test.cpp
)

target_link_libraries(PhysicsUnitTest PRIVATE Physics KP::GoogleTest)

include(GoogleTest)
gtest_discover_tests(PhysicsUnitTest PROPERTIES LABELS "physics")
