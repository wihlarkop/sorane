cmake_minimum_required(VERSION 3.16)
project(sorane_stock_ipc_fixture LANGUAGES C)

enable_testing()

add_executable(stock_ipc_fixture
    "${CMAKE_CURRENT_LIST_DIR}/../../src/player_stock_ipc_parser.c"
    "${CMAKE_CURRENT_LIST_DIR}/../../src/player_stock_ipc_parser_test.c")
target_include_directories(stock_ipc_fixture PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../src")
target_compile_features(stock_ipc_fixture PRIVATE c_std_99)

add_test(NAME stock_ipc_fixture COMMAND stock_ipc_fixture)
