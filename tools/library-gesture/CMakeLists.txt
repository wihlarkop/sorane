add_executable(library_gesture_fixture
    library_gesture_test.c
    ../../src/theme.c
    ../../src/platform/host_sdl.c
    ../../src/player.c
    ../../src/demo_library.c
    ../../src/library/demo_search.c
    ../../src/library/search.c
)
target_link_libraries(library_gesture_fixture PRIVATE lvgl)
target_include_directories(library_gesture_fixture PRIVATE ../../src)

add_test(NAME library_gesture_fixture COMMAND library_gesture_fixture)
add_test(NAME library_sdl_mouse_fixture COMMAND library_gesture_fixture --sdl)
set_tests_properties(library_sdl_mouse_fixture PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
