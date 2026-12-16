# NVIDIA Jetson AGX Orin 部署指南

本指南对应已连接验证的 **NVIDIA Jetson AGX Orin Developer Kit（L4T R36.5、CUDA 12.6、TensorRT 10.7）** 和 Intel RealSense D435i。本地 CMake 默认以 CUDA `sm_87` 构建。应用需在 Linux 图形桌面启动。

> 本文档用 Orin 工作环境重写了用户提供的部署步骤。仓库 `docs/AI_INFRA_PROJECT.md` 与性能表中的旧数据来自 Thor；它们不是本 Orin 的性能保证。

## 系统依赖

- JetPack 6 / L4T R36、CUDA Toolkit、与 JetPack 匹配的 TensorRT 开发包（含 `nvinfer`、`nvonnxparser`、`trtexec`）
- CMake 3.18 或更新版本、GCC/C++17、Eigen3、OpenCV、Qt5 Core/Widgets
- Intel librealsense2 SDK 与开发头文件；现有机器通过 ROS 2 Humble 安装在 `/opt/ros/humble`
- D435i，相机应能被当前用户访问

检查当前机器：

```bash
uname -m
cat /etc/nv_tegra_release
nvcc --version
/usr/src/tensorrt/bin/trtexec --version
rs-enumerate-devices
```

ROS 仅在用它提供的 RealSense SDK/CMake 包时需要；应用本身不是 ROS 节点。

## ONNX 模型要求

准备 YOLOv8n ONNX 模型，尺寸 640、静态 Batch=2、未嵌入 NMS，并确认模型输出为 `[2, 84, 8400]`。应用的 CUDA 后处理按 COCO 80 类解释输出。模型权重、ONNX 与 TensorRT 引擎均不分发在本 Git 仓库中。

```bash
mkdir -p models
cp /path/to/yolov8n.onnx models/yolov8n.onnx
bash tools/build_engine.sh
```

脚本使用 `/usr/src/tensorrt/bin/trtexec`、FP16 和 2048 MiB workspace，在目标 Jetson 本机创建 `models/yolov8n.engine`。可用 `TRTEXEC=/完整路径/trtexec` 指定不同位置。脚本也接受显式输入、输出路径：

```bash
bash tools/build_engine.sh /path/to/yolov8n.onnx /path/to/yolov8n.engine
```

若使用自定义模型目录，后续启动也必须使用同一 `YOLO_MODEL_DIR`：

```bash
YOLO_MODEL_DIR=/data/yolo-models bash tools/build_engine.sh
YOLO_MODEL_DIR=/data/yolo-models bash run.sh
```

引擎为设备和 TensorRT 版本相关产物；更换设备、JetPack 或 TensorRT 后请重新构建。

## 在 Orin 上编译和运行

首次配置建议使用干净的系统包搜索环境。Conda 的 Qt 或 `libstdc++` 路径可能覆盖 Jetson 系统库；若使用过 Conda，先退出环境并清理相关变量：

```bash
conda deactivate 2>/dev/null || true
unset LD_LIBRARY_PATH CMAKE_PREFIX_PATH
/usr/bin/cmake -S . -B build_orin -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH='/usr;/opt/ros/humble' \
  -DQt5_DIR=/usr/lib/aarch64-linux-gnu/cmake/Qt5
/usr/bin/cmake --build build_orin --parallel 4
```

CMake 默认选 `TRT_CUDA_ARCH=87`。Humble SDK 包路径如有差异，请把 `/opt/ros/humble` 替换成含 `realsense2Config.cmake` 的系统路径。可在 CMake 首次配置后检查 `build_orin/CMakeCache.txt`，确认 Qt、CUDA 和 librealsense 并未指向非预期的 Conda 副本。

在接有 D435i、已登录图形桌面的终端运行：

```bash
bash run.sh
```

`run.sh` 默认启动 `build_orin/my_app`，若构建到其他目录，可用 `BUILD_DIR=build bash run.sh`。不要在无桌面的 SSH 会话中假设 `DISPLAY=:1` 可用。界面启动后将 CAM 01 设为 Color、CAM 02 设为 Infrared，选相机支持的 640×480 模式；程序会请求 640×480 Z16 深度流，IR 使用传感器 index=2。

## 不连接相机的跟踪测试

几何跟踪回归测试只需要 CMake、C++17 和 Eigen3：

```bash
/usr/bin/cmake -S algorithm/sort/tests -B build/geometry-tests \
  -DCMAKE_BUILD_TYPE=Debug -DBUILD_WRAPPER_TESTS=OFF
/usr/bin/cmake --build build/geometry-tests --parallel 2
ctest --test-dir build/geometry-tests --output-on-failure
```

已安装应用所需头文件时可去掉 `-DBUILD_WRAPPER_TESTS=OFF`，并运行同一 `ctest` 命令执行包装层测试。

## 常见故障

| 现象 | 排查方向 |
|---|---|
| 找不到 `realsense2Config.cmake` | 安装 SDK 开发包，或将 `CMAKE_PREFIX_PATH`/`realsense2_DIR` 指向系统包；不要选不匹配的 ROS/Conda 库。 |
| CUDA 架构报错 | 检查 `nvcc --version` 与 `CMAKE_CUDA_COMPILER`；此 Orin 配置目标是 `sm_87`，不是 Thor 的 `sm_110`。 |
| `GLIBCXX_* not found` 或 Qt 插件载入失败 | 从干净的系统环境重新配置、编译和启动，检查 `LD_LIBRARY_PATH`、CMake 的 Qt 包路径、`ldd build_orin/my_app`。 |
| TensorRT engine 无法载入 | 在该 Orin 上用当前 TensorRT 的 `trtexec` 重新生成；确认 ONNX 的批次、输入输出形状及读权限。 |
| 相机或图形窗口无法启动 | 检查 D435i 是否被系统识别/占用；从已登录桌面启动并验证当前 X11/Wayland 环境。 |

## 来源资料

本目录保留了用户提供的四份技术文档、两张图片和演示视频。性能记录的平台边界说明见[技术报告](PROJECT_REPORT.md)和[CUDA 优化记录](AI_INFRA_PROJECT.md)。

[返回项目首页](../README.md)
