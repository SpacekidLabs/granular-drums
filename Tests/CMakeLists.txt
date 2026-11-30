juce_add_console_app(GranularDrumsTests PRODUCT_NAME "GranularDrumsTests")

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/*.h")
target_sources(GranularDrumsTests PRIVATE ${TEST_SOURCES})

# The plugin's own objects, so the tests run the code that ships
target_link_libraries(GranularDrumsTests PRIVATE GranularDrums)
target_compile_definitions(GranularDrumsTests PRIVATE
    $<TARGET_PROPERTY:GranularDrums,COMPILE_DEFINITIONS>
    GD_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
target_include_directories(GranularDrumsTests PRIVATE
    $<TARGET_PROPERTY:GranularDrums,INCLUDE_DIRECTORIES>
)

add_test(NAME GranularDrumsTests COMMAND GranularDrumsTests)
