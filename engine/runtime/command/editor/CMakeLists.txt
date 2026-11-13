add_library(RuntimeCommandEditor STATIC command_console_model.cpp)
target_include_directories(RuntimeCommandEditor PUBLIC "${CMAKE_SOURCE_DIR}/engine")
target_link_libraries(RuntimeCommandEditor PUBLIC RuntimeCommand)
