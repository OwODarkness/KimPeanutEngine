add_executable(WebGL2Smoke main.cpp
    ../../../runtime/render/passes/fullscreen_pass_resources.cpp
    ../../../runtime/render/passes/unlit_mesh_pass.cpp)
target_link_libraries(WebGL2Smoke PRIVATE Graphics)
target_link_options(WebGL2Smoke PRIVATE
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH=1
    -sENVIRONMENT=web)
set_target_properties(WebGL2Smoke PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/www")
configure_file(index.html "${CMAKE_BINARY_DIR}/www/index.html" COPYONLY)
