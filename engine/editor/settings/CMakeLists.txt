target_sources(EditorUILib PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/editor_layout_settings.cpp
)

add_library(EditorSettingsConfigLib STATIC editor_settings.cpp)
target_include_directories(EditorSettingsConfigLib PUBLIC ${CMAKE_SOURCE_DIR}/engine)
target_link_libraries(EditorSettingsConfigLib PRIVATE Config Log KP::NlohmannJson)
