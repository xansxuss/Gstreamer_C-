cmake_minimum_required(VERSION 3.10)
project(gst_cpp_test)

add_compile_options(-save-temps)

message(STATUS "Host processor: ${CMAKE_HOST_SYSTEM_PROCESSOR}")
message(STATUS "Processor: ${CMAKE_SYSTEM_PROCESSOR}")

if (CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm|aarch64)")
    message(STATUS "Detected ARM platform")
elseif (CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|i.86)")
    message(STATUS "Detected x86 platform")
else()
    message(WARNING "Unknown architecture: ${CMAKE_SYSTEM_PROCESSOR}")
endif()

set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")

# 設定輸出目錄
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/lib)

find_package(OpenCV REQUIRED)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED gstreamer-1.0 gstreamer-app-1.0)

# 加入 Git submodule 的 spdlog 專案
add_subdirectory(${CMAKE_SOURCE_DIR}/external/spdlog)
# 讓 spdlog 所有 target 支援 position-independent code（fPIC）
set_target_properties(spdlog PROPERTIES POSITION_INDEPENDENT_CODE ON)

message(STATUS "GStreamer include dirs: ${GST_INCLUDE_DIRS}")
message(STATUS "GStreamer library dirs: ${GST_LIBRARY_DIRS}")
message(STATUS "GStreamer libraries: ${GST_LIBRARIES}")

# 手動指定 TensorRT,CUDA,deepstream 的位置
set(CUDA_TOOLKIT_ROOT_DIR $ENV{CUDA_ROOT})
set(TENSORRT_ROOT $ENV{TENSORRT_ROOT})
set(DEEPSTREAM_ROOT $ENV{DEEPSTREAM_ROOT})
# include 路徑
include_directories(
    ${CUDA_TOOLKIT_ROOT_DIR}/include
    ${TENSORRT_ROOT}/include
    ${OpenCV_INCLUDE_DIRS}/include
    ${CMAKE_SOURCE_DIR}/include
    ${DEEPSTREAM_ROOT}/sources/includes
    ${GST_INCLUDE_DIRS}
)

# lib 路徑
link_directories(
    ${CUDA_TOOLKIT_ROOT_DIR}/lib64
    ${TENSORRT_ROOT}/lib
    ${DEEPSTREAM_ROOT}/lib
)
# message(STATUS "deepstreamer root dirs: ${DEEPSTREAM_ROOT}")
# message(STATUS "deepstreamer include dirs: ${DEEPSTREAM_ROOT}/sources/includes")

# # DeepStream SDK 根路徑
# set(DEEPSTREAM_ROOT /opt/nvidia/deepstream/deepstream-7.1)

# # Include 路徑
# set(DST_INCLUDE_DIRS ${DEEPSTREAM_ROOT}/sources/includes)
# message(STATUS "deepstream include dirs: ${DST_INCLUDE_DIRS}")
# set(DST_LIB_DIRS ${DEEPSTREAM_ROOT}/lib)
# message(STATUS "deepstream library dirs: ${DST_LIB_DIRS}")

# 建立共享庫 logger
add_library(logger SHARED src/logger.cpp)
target_link_libraries(logger PRIVATE spdlog::spdlog ${OpenCV_LIBS})

# add_library(gstNVloader SHARED src/gstNVloader.cpp)
# target_link_libraries(gstNVloader PRIVATE ${GST_LIBRARIES} ${OpenCV_LIBS} cudart)

# add_executable(gst_nv_show gst_nv_show.cpp)
# # target_include_directories(gst_nv_show PRIVATE ${GST_INCLUDE_DIRS} ${OpenCV_LIBS} ${DST_INCLUDE_DIRS})
# target_link_libraries(gst_nv_show PRIVATE ${GST_LIBRARIES} ${OpenCV_LIBS})

add_executable(gst_tocvGPUMat src/gst_tocvGPUMat.cpp)
# target_include_directories(gst_tocvGPUMat PRIVATE ${GST_INCLUDE_DIRS} ${OpenCV_LIBS} ${DST_INCLUDE_DIRS})
target_link_libraries(gst_tocvGPUMat PRIVATE ${GST_LIBRARIES} ${OpenCV_LIBS} cudart)