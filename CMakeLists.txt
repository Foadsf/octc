cmake_minimum_required(VERSION 3.21)
project(octc VERSION 0.13.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(OCTC_STATIC "Link octc statically (monolithic, portable binary)" ON)
set(OCTC_EMBED_TOOLCHAIN_PAYLOAD "" CACHE FILEPATH "Optional OCTCTC01 payload file to embed as a Mach-O section on macOS")

set(RT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/runtime)
file(GLOB RT_GUI_SOURCES CONFIGURE_DEPENDS ${RT_DIR}/gui/*.c ${RT_DIR}/gui/*.h ${RT_DIR}/gui/*.def ${RT_DIR}/gui/*.inc)
file(GLOB RT_IO_SOURCES CONFIGURE_DEPENDS ${RT_DIR}/io_*.c)
set(RT_SOURCES ${RT_DIR}/octrt.h ${RT_DIR}/builtins.def ${RT_DIR}/octrt_core.c
               ${RT_DIR}/octrt_ops.c ${RT_DIR}/octrt_gemm.c ${RT_DIR}/gemm_kernel.inc ${RT_DIR}/octrt_svd.c ${RT_DIR}/octrt_lib.c ${RT_DIR}/octrt_str.c
               ${RT_DIR}/octrt_sys.c ${RT_DIR}/octrt_num.c ${RT_DIR}/num_builtins.def
               ${RT_DIR}/octrt_io.c ${RT_DIR}/io_builtins.def ${RT_IO_SOURCES} ${RT_DIR}/octrt_lang.c ${RT_DIR}/octrt_lang.h
               ${RT_DIR}/octrt_gui.c ${RT_GUI_SOURCES}
               ${RT_DIR}/octrt_sci.c ${RT_DIR}/octrt_sci.h ${RT_DIR}/sci_core.c ${RT_DIR}/sci_disp.c
               ${RT_DIR}/sci_poly.c ${RT_DIR}/sci_str.c ${RT_DIR}/sci_lib.c ${RT_DIR}/sci_builtins.def ${RT_DIR}/sci_gui.def)
set(EMBED_INC ${CMAKE_CURRENT_BINARY_DIR}/gen/runtime_embed.inc)

add_custom_command(
  OUTPUT ${EMBED_INC}
  COMMAND ${CMAKE_COMMAND} -DRT_DIR=${RT_DIR} -DOUT=${EMBED_INC}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_runtime.cmake
  DEPENDS ${RT_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_runtime.cmake
  COMMENT "Embedding the octc C runtime")

set(STD_DIR ${CMAKE_CURRENT_SOURCE_DIR}/stdlib)
file(GLOB STD_SOURCES CONFIGURE_DEPENDS ${STD_DIR}/*.m ${STD_DIR}/+*/*.m)
set(STD_INC ${CMAKE_CURRENT_BINARY_DIR}/gen/stdlib_embed.inc)
add_custom_command(
  OUTPUT ${STD_INC}
  COMMAND ${CMAKE_COMMAND} -DSTD_DIR=${STD_DIR} -DOUT=${STD_INC}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_stdlib.cmake
  DEPENDS ${STD_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_stdlib.cmake
  COMMENT "Embedding the octc .m library")
file(GLOB SCISTD_SOURCES CONFIGURE_DEPENDS ${STD_DIR}/scilab/*.sci)
set(SCISTD_INC ${CMAKE_CURRENT_BINARY_DIR}/gen/stdlib_sci_embed.inc)
add_custom_command(
  OUTPUT ${SCISTD_INC}
  COMMAND ${CMAKE_COMMAND} -DSTD_DIR=${STD_DIR}/scilab -DOUT=${SCISTD_INC} -DPATTERN=*.sci
          -DTABLE_NAME=kOctcSciStdlib -DPREFIX=kSci_
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_stdlib.cmake
  DEPENDS ${SCISTD_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_stdlib.cmake
  COMMENT "Embedding the octc .sci library")

add_executable(octc src/main.cpp src/lexer.cpp src/parser.cpp src/scilab.cpp src/codegen.cpp src/toolchain_bundle.cpp src/pe_resources.cpp ${EMBED_INC} ${STD_INC} ${SCISTD_INC})
find_package(Threads REQUIRED)
target_link_libraries(octc PRIVATE Threads::Threads)
target_include_directories(octc PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen src)
if(WIN32)
  target_compile_definitions(octc PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

if(OCTC_STATIC AND (MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
  # MSVC or clang targeting the MSVC ABI: static C/C++ runtime (no VC++ redistributable needed)
  set_property(TARGET octc PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
if(MSVC)
  target_compile_options(octc PRIVATE /W3 /utf-8 /bigobj /guard:cf)
  target_link_options(octc PRIVATE /guard:cf)
else()
  target_compile_options(octc PRIVATE -Wall -Wextra -Wno-unused-parameter -fstack-protector-strong)
  if(OCTC_STATIC AND NOT APPLE AND NOT CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS -fPIE)
    set(CMAKE_REQUIRED_LINK_OPTIONS -static-pie)
    check_cxx_source_compiles("int main() { return 0; }" OCTC_HAS_STATIC_PIE)  # not in every libc, e.g. Debian armhf
    unset(CMAKE_REQUIRED_FLAGS)
    unset(CMAKE_REQUIRED_LINK_OPTIONS)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND OCTC_HAS_STATIC_PIE)  # static, yet loaded at a random address
      target_compile_options(octc PRIVATE -fPIE)
      target_link_options(octc PRIVATE -static-pie)
    else()
      target_link_options(octc PRIVATE -static)
    endif()
  endif()
endif()
if(APPLE AND OCTC_EMBED_TOOLCHAIN_PAYLOAD)
  target_link_options(octc PRIVATE "LINKER:-sectcreate,__DATA,__octc_tc,${OCTC_EMBED_TOOLCHAIN_PAYLOAD}")
endif()

install(TARGETS octc RUNTIME DESTINATION bin)

enable_testing()
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME octc-conformance
           COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_tests.py
                   --octc $<TARGET_FILE:octc>)
endif()
