# The native part of Feditor for Android: libfeditor.so with the NDK, and the same code as a test program on Linux.
#   Android: android/build.sh          Linux: cmake -S android/native -B build-host -G Ninja && ctest
cmake_minimum_required(VERSION 3.22)
project(feditor_android LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
get_filename_component(R "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(N "${CMAKE_CURRENT_SOURCE_DIR}")
find_package(Threads REQUIRED)

# What the PC editor reads and writes the maps with, unchanged
set(CORE
  cfg/cfg_parser core/fs_cow core/vfs_overlay
  map/editor_map_workspace map/map_attachment map/map_create map/map_restore_points map/map_tile_editor map/map_tile_layout map/omsi_map_loader
  o3d/o3d_loader o3d/o3d_writer x/x_mesh_loader model/model_cfg_loader
  sco/crossing_height_deform sco/oft_font sco/sco_loader
  spline/sli_loader spline/spline_geometry spline/spline_memory_pool
  editor/editor_ground editor/terrain_polycut editor/terrain_restamp
  tt/tt_loader vehicle/bus_loader world/world_height proton/files)
list(TRANSFORM CORE PREPEND "${R}/src/")
list(TRANSFORM CORE APPEND ".cpp")

# The vehicle library (Rust, built by cargo before: build.sh), linked in so that its files go through the same calls
set(FEDITOR_SIM "" CACHE FILEPATH "libomsi_vehicle_ffi.a")

file(GLOB OWN CONFIGURE_DEPENDS ${N}/core/*.cpp ${N}/vfs/*.cpp ${N}/engine/*.cpp ${N}/app/app.cpp)
if(FEDITOR_SIM)
  file(GLOB DRIVE CONFIGURE_DEPENDS ${N}/drive/*.cpp)
  list(APPEND OWN ${DRIVE} ${R}/src/vehicle/collision.cpp)
endif()
add_library(feditor_core STATIC ${CORE} ${OWN} ${R}/third_party/miniz/miniz.c)
target_include_directories(feditor_core PUBLIC ${N} ${N}/compat ${R}/include ${R}/src ${R}/third_party)
target_compile_options(feditor_core PUBLIC $<$<COMPILE_LANGUAGE:CXX>:-include ${N}/compat/posix_compat.hpp>)
target_compile_options(feditor_core PRIVATE -ffunction-sections -fdata-sections -Wno-unknown-pragmas)
target_compile_definitions(feditor_core PUBLIC MINIZ_NO_TIME _FILE_OFFSET_BITS=64)
target_link_libraries(feditor_core PUBLIC Threads::Threads)

set(WRAPPED open openat __open_2 __openat_2 fopen stat lstat fstatat access faccessat opendir fdopendir readdir closedir dirfd mkdir rmdir unlink unlinkat remove rename
    realpath utimensat chmod truncate open64 openat64 stat64 lstat64 fstatat64)
if(NOT ANDROID)
  list(APPEND WRAPPED fopen64 readdir64 statx)
endif()
foreach(f ${WRAPPED})
  list(APPEND WRAP "-Wl,--wrap=${f}")
endforeach()

if(ANDROID)
  add_library(feditor SHARED ${N}/app/jni.cpp ${N}/app/saf.cpp ${N}/app/surface.cpp)
  target_link_libraries(feditor PRIVATE feditor_core EGL GLESv3 android log OpenSLES ${WRAP} -Wl,--gc-sections -Wl,-z,max-page-size=16384)
  if(FEDITOR_SIM)
    target_compile_definitions(feditor_core PUBLIC FEDITOR_SIM=1)
    target_link_libraries(feditor PRIVATE ${FEDITOR_SIM} aaudio dl m)
  endif()
else()
  enable_testing()
  find_library(EGL_LIB EGL)
  find_library(GLES_LIB GLESv2)
  add_executable(feditor_tests ${N}/tests/tests.cpp)
  target_link_libraries(feditor_tests PRIVATE feditor_core ${WRAP} -static-libstdc++ ${EGL_LIB} ${GLES_LIB})
  add_executable(feditor_shot ${N}/tests/shot.cpp)
  target_link_libraries(feditor_shot PRIVATE feditor_core ${WRAP} -static-libstdc++ ${EGL_LIB} ${GLES_LIB})
  if(FEDITOR_SIM)
    target_compile_definitions(feditor_core PUBLIC FEDITOR_SIM=1)
    target_link_libraries(feditor_tests PRIVATE ${FEDITOR_SIM} asound udev dl m)
    target_link_libraries(feditor_shot PRIVATE ${FEDITOR_SIM} asound udev dl m)
    add_executable(feditor_drive ${N}/tests/drive_shot.cpp)
    target_link_libraries(feditor_drive PRIVATE feditor_core ${WRAP} -static-libstdc++ ${FEDITOR_SIM} asound udev dl m ${EGL_LIB} ${GLES_LIB})
  endif()
  add_test(NAME feditor_tests COMMAND feditor_tests ${CMAKE_BINARY_DIR}/sample)
endif()
