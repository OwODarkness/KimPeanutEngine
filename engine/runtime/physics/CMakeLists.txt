add_library(Physics STATIC
    water_tank_simulation.cpp
    water_tank_simulation.h
    ${CMAKE_SOURCE_DIR}/asset/shader/physics/water_step.frag
    ${CMAKE_SOURCE_DIR}/asset/shader/physics/water_step.shader
)
target_include_directories(Physics PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
