cmake_minimum_required(VERSION 3.18)
# Jetson AGX Orin: sm_87. Override with -DTRT_CUDA_ARCH=... for other GPUs.
set(TRT_CUDA_ARCH "87" CACHE STRING "CUDA architecture for the detection kernels")
set(CMAKE_CUDA_ARCHITECTURES "${TRT_CUDA_ARCH}")
project(my_app LANGUAGES CXX CUDA)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CUDA_STANDARD 17)
set(CMAKE_CUDA_STANDARD_REQUIRED ON)

find_package(CUDAToolkit REQUIRED)
find_package(Eigen3 REQUIRED)
find_package(OpenCV REQUIRED)
find_package(Qt5 REQUIRED COMPONENTS Core Widgets)
find_package(realsense2 REQUIRED CONFIG PATHS
    /opt/ros/humble/lib/aarch64-linux-gnu/cmake/realsense2
    /opt/ros/jazzy/lib/aarch64-linux-gnu/cmake/realsense2)

# Detection and tracking. Public headers also expose Qt and RealSense types.
set(DEEPSORT_ROOT algorithm/sort/3rdparty/deepsort)
file(GLOB TRACKER_SOURCES CONFIGURE_DEPENDS "${DEEPSORT_ROOT}/src/*.cpp")
add_library(alo SHARED
    algorithm/alg_pipeline/src/alglorithm.cpp
    algorithm/yolo/src/yolov8.cpp
    algorithm/yolo/src/postscope.cu
    algorithm/sort/src/my_tracker.cpp
    ${TRACKER_SOURCES})
target_include_directories(alo PUBLIC
    algorithm/alg_pipeline/include
    algorithm/yolo/include
    algorithm/yolo/common
    algorithm/sort/include
    ${DEEPSORT_ROOT}/include
    algorithm/common
    common/include
    ${OpenCV_INCLUDE_DIRS})
target_link_libraries(alo PUBLIC
    Eigen3::Eigen ${OpenCV_LIBS} CUDA::cudart nvinfer nvonnxparser
    Qt5::Core Qt5::Widgets realsense2::realsense2)

# Keep the original target names for existing Jetson deployments.
add_library(d45i SHARED d453i/src/realsensecontroller.cpp)
target_include_directories(d45i PUBLIC d453i/include)
target_link_libraries(d45i PUBLIC alo)

add_executable(my_app src/main.cpp src/mainwindow.cpp include/mainwindow.h)
set_target_properties(my_app PROPERTIES AUTOMOC ON)
target_include_directories(my_app PRIVATE include)
target_link_libraries(my_app PRIVATE d45i)
