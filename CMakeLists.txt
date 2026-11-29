cmake_minimum_required(VERSION 3.16)

# 裁判系统串口协议库（纯 C11）
#   作为子目录：add_subdirectory(<路径>) + target_link_libraries(<目标> referee)
#   单独构建（主机单元测试）：cmake -S . -B build && cmake --build build && ctest --test-dir build
project(referee LANGUAGES C)

add_library(referee STATIC
    src/referee.c
    src/referee_crc.c
    src/referee_ui.c
)
target_include_directories(referee PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
set_target_properties(referee PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(referee PRIVATE
    $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wshadow -Wstrict-prototypes -Wmissing-prototypes>
)

# 覆盖 referee_conf.h 里的宏必须 PUBLIC（宏决定 referee_t 的大小），例如：
#   target_compile_definitions(referee PUBLIC REFEREE_RX_RING_SIZE=0)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    option(REFEREE_BUILD_TESTS "构建主机单元测试" ON)
    if(REFEREE_BUILD_TESTS)
        enable_testing()
        add_executable(referee_test tests/test_referee.c)
        target_link_libraries(referee_test PRIVATE referee)
        set_target_properties(referee_test PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
        target_compile_options(referee_test PRIVATE -Wall -Wextra -Wshadow)
        add_test(NAME referee_test COMMAND referee_test)
    endif()
endif()
