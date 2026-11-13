add_library(SettingsPropertyFields STATIC
    settings_property_fields_view.cpp
)
target_include_directories(SettingsPropertyFields PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/engine
)
target_link_libraries(SettingsPropertyFields PUBLIC UIWidgets RuntimeSettings)

add_library(SettingsEditor STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/editor_settings_model.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/settings_editor_view.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/settings_editor.cpp
)

target_include_directories(SettingsEditor PUBLIC
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(SettingsEditor
    PUBLIC RuntimeSettings UIWidgets SettingsPropertyFields
)
