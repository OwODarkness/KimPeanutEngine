cmake_minimum_required(VERSION 3.5.0)
project(KimPeanutEngine VERSION 1.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)

if(EMSCRIPTEN)
    if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
    endif()
    # Keep the desktop SDK and editor dependency graph out of the browser.
    add_subdirectory(engine/runtime/core/math)
    add_subdirectory(engine/runtime/graphics)
    add_subdirectory(engine/example/graphics/webgl2)
    return()
endif()


list(APPEND CMAKE_MODULE_PATH
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake
)

include(RuntimeDependencies)


add_subdirectory(third_party)

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
file(GLOB_RECURSE KPENGINE_COMMAND_SCHEMA_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/runtime/*.commands.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/editor/*.commands.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/module/*.commands.h")
file(GLOB KPENGINE_COMMAND_CATALOG_SHARDS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/mcp/command/*.json")
file(GLOB_RECURSE KPENGINE_COMMAND_AUDIT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/engine/*.cpp")
set(KPENGINE_COMMAND_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(KPENGINE_COMMAND_GENERATED_OUTPUTS
    "${KPENGINE_COMMAND_GENERATED_INCLUDE_DIR}/engine_command_catalog_identity.generated.h"
    "${KPENGINE_COMMAND_GENERATED_INCLUDE_DIR}/engine_commands.generated.manifest.json"
    "${KPENGINE_COMMAND_GENERATED_INCLUDE_DIR}/catalog/index.json")
foreach(_catalog_shard IN LISTS KPENGINE_COMMAND_CATALOG_SHARDS)
    get_filename_component(_catalog_name "${_catalog_shard}" NAME)
    if(NOT _catalog_name STREQUAL "index.json")
        list(APPEND KPENGINE_COMMAND_GENERATED_OUTPUTS
            "${KPENGINE_COMMAND_GENERATED_INCLUDE_DIR}/catalog/${_catalog_name}")
    endif()
endforeach()
foreach(_schema_header IN LISTS KPENGINE_COMMAND_SCHEMA_HEADERS)
    file(RELATIVE_PATH _schema_relative "${CMAKE_CURRENT_SOURCE_DIR}" "${_schema_header}")
    string(REGEX REPLACE "\\.commands\\.h$" ".commands.generated.h" _generated_relative "${_schema_relative}")
    list(APPEND KPENGINE_COMMAND_GENERATED_OUTPUTS
        "${KPENGINE_COMMAND_GENERATED_INCLUDE_DIR}/${_generated_relative}")
endforeach()
add_custom_command(
    OUTPUT ${KPENGINE_COMMAND_GENERATED_OUTPUTS}
    COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/command/generate_catalog.py"
        --generate
        --source-root "${CMAKE_CURRENT_SOURCE_DIR}"
        --cpp-dir "${KPENGINE_COMMAND_GENERATED_INCLUDE_DIR}"
        --catalog "${KPENGINE_COMMAND_GENERATED_INCLUDE_DIR}/catalog/index.json"
    DEPENDS
        ${KPENGINE_COMMAND_AUDIT_SOURCES}
        ${KPENGINE_COMMAND_SCHEMA_HEADERS}
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/command/generate_catalog.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Generating native command bindings and offline catalog"
    VERBATIM)
add_custom_target(GenerateEngineCommandMetadata DEPENDS ${KPENGINE_COMMAND_GENERATED_OUTPUTS})

add_subdirectory(engine)



add_executable(KimPeanutEngine 
    engine/editor/main.cpp
)

if(MSVC)
    target_compile_options(KimPeanutEngine PRIVATE /utf-8)
    # Keep the optimized editor GUI visible without creating a console window.
    set_property(TARGET KimPeanutEngine PROPERTY WIN32_EXECUTABLE
        "$<CONFIG:RelWithDebInfo>")
    set_property(TARGET KimPeanutEngine APPEND_STRING PROPERTY LINK_FLAGS_RELWITHDEBINFO
        " /ENTRY:mainCRTStartup")
endif()


target_link_libraries(KimPeanutEngine 
    EngineLib
)

#TEST
add_subdirectory(engine/test)
