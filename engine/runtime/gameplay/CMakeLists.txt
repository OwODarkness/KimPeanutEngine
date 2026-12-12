add_library(Gameplay STATIC
    gameplay_module.cpp
    scene_transform_utils.cpp
    actor/actor.cpp
    component/actor_component.cpp
    component/scene_component.cpp
    component/camera_component.cpp
    controller/player_controller.cpp
    component/primitive_component.cpp
    component/mesh_component.cpp
    component/particle_emitter_component.cpp
    component/particle_simulation.cpp
    component/directional_light_component.cpp
    component/point_light_component.cpp
    component/spot_light_component.cpp
    factory/static_mesh_actor_factory.cpp
    factory/particle_emitter_actor_factory.cpp
    factory/directional_light_actor_factory.cpp
    factory/point_light_actor_factory.cpp
    factory/spot_light_actor_factory.cpp
    factory/camera_actor_factory.cpp
    world/gameplay_world.cpp
)

target_include_directories(Gameplay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)

# Gameplay consumes only the render-owned source contract. Graphics remains a
# private Render dependency, so gameplay cannot reach backend APIs.
target_link_libraries(Gameplay PUBLIC Core Render Input)

add_subdirectory(reflection)
add_subdirectory(editor_bridge)
add_subdirectory(editor)
