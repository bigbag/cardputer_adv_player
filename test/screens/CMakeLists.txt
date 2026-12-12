cmake_minimum_required(VERSION 3.16)
project(cardputer-screens LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
set(M5GFX ${ROOT}/.pio/libdeps/cardputer-adv/M5GFX/src)
if(NOT EXISTS ${M5GFX}/M5GFX.h)
  message(FATAL_ERROR "M5GFX is missing. Run 'make build' once.")
endif()

file(GLOB GFX_SRC CONFIGURE_DEPENDS
  ${M5GFX}/lgfx/v1/*.cpp
  ${M5GFX}/lgfx/v1/misc/*.cpp
  ${M5GFX}/lgfx/v1/panel/Panel_Device.cpp
  ${M5GFX}/lgfx/v1/platforms/framebuffer/common.cpp
  ${M5GFX}/lgfx/utility/*.c
  ${M5GFX}/lgfx/Fonts/efont/*.c
  ${M5GFX}/lgfx/Fonts/IPA/*.c)
add_library(gfx STATIC ${GFX_SRC})
target_include_directories(gfx PUBLIC ${M5GFX})
target_compile_definitions(gfx PUBLIC LGFX_LINUX_FB)

add_executable(screens screens.cpp ${ROOT}/src/ui.cpp
  ${ROOT}/src/settings.cpp ${ROOT}/src/path_utils.cpp ${ROOT}/src/storage.cpp)
target_include_directories(screens PRIVATE stubs ${ROOT}/include ${ROOT}/src
  ${ROOT}/test/support ${ROOT}/test/support/ui)
target_compile_definitions(screens PRIVATE UNIT_TEST)
find_package(Threads REQUIRED)
target_link_libraries(screens PRIVATE gfx Threads::Threads)

enable_testing()
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
add_test(NAME screen-images COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/check_screens.py $<TARGET_FILE:screens>)
