# Edition-neutral FastWindow v5 runtime and isolation infrastructure.
# Keep these static libraries free of Full-only targets (such as snow_shot_storage)
# so both snow_shot and snow_shot_mini can link them cleanly.

add_library(snow_shot_fastwindow_core STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/fw_args.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/launch_config.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/atomic_io.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/single_instance_state.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/control_server.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/window_bounds.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/pre_qt_bootstrap.h"
    src/fastwindow/fw_args.cpp
    src/fastwindow/launch_config_parse.h
    src/fastwindow/launch_config_parse.cpp
    src/fastwindow/launch_config.cpp
    src/fastwindow/atomic_io.cpp
    src/fastwindow/single_instance_state.cpp
    src/fastwindow/control_http.h
    src/fastwindow/control_http.cpp
    src/fastwindow/control_server.cpp
    src/fastwindow/window_bounds.cpp
    src/fastwindow/pre_qt_bootstrap.cpp
)
target_include_directories(snow_shot_fastwindow_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(snow_shot_fastwindow_core PUBLIC
    snow_shot_distribution
    Qt6::Core
    Qt6::Network
)
if(WIN32)
    target_link_libraries(snow_shot_fastwindow_core PRIVATE
        winhttp
        user32
        shell32
    )
endif()
if(SNOW_SHOT_ENABLE_STRICT_COMPILE)
    snow_apply_strict_warnings(snow_shot_fastwindow_core)
endif()
if(SNOW_SHOT_ENABLE_AGGRESSIVE_RELEASE_OPTIMIZATION OR SNOW_SHOT_RELEASE_STATIC)
    snow_apply_release_options(snow_shot_fastwindow_core POLICY size)
endif()

add_library(snow_shot_fastwindow_host STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/win32_window_host.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/override_badge.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/snow_shot/fastwindow/runtime_host.h"
    src/fastwindow/win32_native_ops.h
    src/fastwindow/win32_native_ops.cpp
    src/fastwindow/win32_window_host.cpp
    src/fastwindow/override_badge.cpp
    src/fastwindow/runtime_host.cpp
)
target_include_directories(snow_shot_fastwindow_host PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(snow_shot_fastwindow_host PUBLIC
    snow_shot_fastwindow_core
    Qt6::Widgets
)
if(WIN32)
    target_link_libraries(snow_shot_fastwindow_host PRIVATE
        ole32
        shell32
        uuid
        user32
    )
endif()
if(SNOW_SHOT_ENABLE_STRICT_COMPILE)
    snow_apply_strict_warnings(snow_shot_fastwindow_host)
endif()
if(SNOW_SHOT_ENABLE_AGGRESSIVE_RELEASE_OPTIMIZATION OR SNOW_SHOT_RELEASE_STATIC)
    snow_apply_release_options(snow_shot_fastwindow_host POLICY size)
endif()

target_link_libraries(snow_shot PRIVATE snow_shot_fastwindow_host)

if(SNOW_SHOT_BUILD_TESTS)
    add_executable(snow-shot-fastwindow-runtime-tests
        tests/fastwindow_test_support.h
        tests/fastwindow_runtime_tests.cpp
        tests/fastwindow_control_server_tests.cpp
    )
    target_link_libraries(snow-shot-fastwindow-runtime-tests PRIVATE
        snow_shot_fastwindow_core
        Qt6::Core
        Qt6::Network
    )
    if(SNOW_SHOT_ENABLE_STRICT_COMPILE)
        snow_apply_strict_warnings(snow-shot-fastwindow-runtime-tests)
    endif()
    add_test(NAME snow-shot-fastwindow-runtime-tests
        COMMAND snow-shot-fastwindow-runtime-tests)
    set_tests_properties(snow-shot-fastwindow-runtime-tests PROPERTIES
        LABELS "unit"
        SNOW_TEST_CROSS_PLATFORM TRUE
        TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
