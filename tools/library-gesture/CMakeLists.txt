add_executable(library_gesture_fixture
    library_gesture_test.c
    ../../src/theme.c
    ../../src/player.c
    ../../src/demo_library.c
)
target_link_libraries(library_gesture_fixture PRIVATE lvgl)
target_include_directories(library_gesture_fixture PRIVATE ../../src)

add_test(NAME library_gesture_fixture COMMAND library_gesture_fixture)
