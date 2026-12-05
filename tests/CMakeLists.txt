# The tests run without a host, so they compile xScal's JSON interface and the yyjson it wraps
# into the executable and bind that table in main().
if(NOT XSCAL_ROOT)
    message(FATAL_ERROR "Set XSCAL_ROOT to an xScal source checkout to build the tests.")
endif()
set(JSON_HOST_SOURCES
    "${XSCAL_ROOT}/src/api/json_interface.cpp"
    "${XSCAL_ROOT}/third_party/yyjson/yyjson.c")
set(JSON_HOST_INCLUDES "${XSCAL_ROOT}/src" "${XSCAL_ROOT}/third_party/yyjson")
set(JSON_HOST_DEFINITIONS yyjson_inline=inline YYJSON_DISABLE_INCR_READER=1 YYJSON_DISABLE_UTILS=1)

add_executable(mod_browser_tests
    mod_browser_tests.cpp
    image_tests.cpp
    install_tests.cpp
    network_tests.cpp
    oauth_tests.cpp
    test_support.cpp
    ${JSON_HOST_SOURCES})
target_include_directories(mod_browser_tests PRIVATE ${JSON_HOST_INCLUDES})
target_compile_definitions(mod_browser_tests PRIVATE ${JSON_HOST_DEFINITIONS})
target_compile_options(mod_browser_tests PRIVATE
    /W4
    /WX
    /permissive-
    /Zc:__cplusplus
    /EHsc)
target_link_libraries(mod_browser_tests PRIVATE mod_browser_core)
set_property(TARGET mod_browser_tests PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# The tests read data\\mods_page_3.json next to the executable.
add_custom_command(TARGET mod_browser_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/data"
        "$<TARGET_FILE_DIR:mod_browser_tests>/data"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../ModBrowser.json"
        "$<TARGET_FILE_DIR:mod_browser_tests>/data/ModBrowser.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/../ModBrowser_lang.json"
        "$<TARGET_FILE_DIR:mod_browser_tests>/data/ModBrowser_lang.json"
    VERBATIM)
add_test(NAME mod_browser_tests
    COMMAND mod_browser_tests)
set_tests_properties(mod_browser_tests PROPERTIES
    TIMEOUT 30)

# Manual network check: wine64 live_request.exe
add_executable(mod_browser_live_request EXCLUDE_FROM_ALL
    live_request.cpp
    ${JSON_HOST_SOURCES})
target_include_directories(mod_browser_live_request PRIVATE ${JSON_HOST_INCLUDES})
target_compile_definitions(mod_browser_live_request PRIVATE ${JSON_HOST_DEFINITIONS})
target_compile_options(mod_browser_live_request PRIVATE /W4 /WX /permissive- /Zc:__cplusplus /EHsc)
target_link_libraries(mod_browser_live_request PRIVATE mod_browser_core)
set_property(TARGET mod_browser_live_request PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
