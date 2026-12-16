# Jetson Orin RGB–红外双模态目标检测与跟踪

面向 **NVIDIA Jetson AGX Orin Developer Kit** 的 C++17 / CUDA / TensorRT 桌面应用。RealSense D435i 同步采集彩色、右红外（IR2）和深度；YOLOv8n + TensorRT 对彩色与红外图像做 Batch=2 检测，再通过几何关联维护轨迹。深度图用于辅助投影和测距，不是神经网络输入。

> 目标设备已在 Orin 上确认。默认 CUDA 架构为 **sm_87**。仓库不含模型权重、ONNX 文件或 TensorRT 引擎。请在目标机器用匹配的 TensorRT 版本生成引擎。
>
> **性能数据边界：** `docs/PROJECT_REPORT.md` 保留了用户提供资料中的 Jetson AGX Thor 性能记录；这些数字不是本 Orin 的实测。本仓库只验证了 Orin 上的 Release 编译和回归测试，尚未连接相机运行端到端 FPS 测试。

[![Orin 系统数据流架构](docs/images/pipeline.jpeg)](docs/images/architecture.jpeg)

- [运行界面截图](docs/images/interface.png) · [应用操作说明](docs/JUSHEN_INTELLIGENCE.md) · [部署与依赖](docs/DEPENDENCIES.md)
- [技术报告与性能数据出处](docs/PROJECT_REPORT.md) · [CUDA 推理优化说明](docs/AI_INFRA_PROJECT.md) · [几何跟踪回归测试](algorithm/sort/tests/README.md)

## 硬件与依赖

| 项目 | Orin 工作环境 |
|---|---|
| 开发套件 | NVIDIA Jetson AGX Orin Developer Kit |
| JetPack / L4T | JetPack 6 系列 / L4T R36（目标设备系统报告 R36.5） |
| CUDA / TensorRT | CUDA 12.6 / TensorRT 10.7 |
| CUDA 编译目标 | `sm_87` |
| 其他 | CMake、GCC/C++17、OpenCV、Eigen3、Qt5 Widgets、librealsense2 |
| 相机 | Intel RealSense D435i |

CUDA、TensorRT、相机 SDK 和系统库应使用 Jetson 对应的系统安装。使用 Conda 创建的 `LD_LIBRARY_PATH` 或 CMake 包搜索路径可能使链接或程序运行误用不匹配的 C++/Qt 库；首次构建建议在未激活 Conda 的系统环境执行。

## 构建

先安装系统级构建依赖及 RealSense D435i 的开发包。检查设备环境：

```bash
uname -m
cat /etc/nv_tegra_release
nvcc --version
/usr/src/tensorrt/bin/trtexec --version
rs-enumerate-devices
```

清理 Conda 搜索路径后，使用随 JetPack 安装的 CUDA、TensorRT 及系统 Qt/ROS 包。示例按 R36/Humble 编写；若你的依赖来自其他 ROS 发行版，调整 `/opt/ros/humble`：

```bash
conda deactivate 2>/dev/null || true
unset LD_LIBRARY_PATH
unset CMAKE_PREFIX_PATH
/usr/bin/cmake -S . -B build_orin \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH='/usr;/opt/ros/humble' \
  -DQt5_DIR=/usr/lib/aarch64-linux-gnu/cmake/Qt5
/usr/bin/cmake --build build_orin --parallel 4
```

默认 CMake 参数为 `TRT_CUDA_ARCH=87`，即 Orin。需要从其他设备交叉编译时，应显式选择该 GPU 支持的目标架构，并仍在目标设备重新生成 TensorRT engine。

## 准备模型并启动

模型不随 Git 仓库分发。准备 `imgsz=640`、固定 Batch=2、未嵌入 NMS 的 YOLOv8n ONNX 模型，输出应为 `[2, 84, 8400]`。默认放在仓库下被 Git 忽略的 `models/` 目录：

```bash
mkdir -p models
cp /path/to/yolov8n.onnx models/yolov8n.onnx
bash tools/build_engine.sh
```

脚本用 Orin 本机的 TensorRT `trtexec` 生成 FP16 引擎。随后连接 D435i，在登录的 Jetson 图形桌面终端运行：

```bash
bash run.sh
```

替换模型位置时，构建和启动都设置相同的目录：

```bash
YOLO_MODEL_DIR=/data/yolo-models bash tools/build_engine.sh
YOLO_MODEL_DIR=/data/yolo-models bash run.sh
```

`run.sh` 默认使用 `build_orin/my_app`；如采用其他构建目录，可设置 `BUILD_DIR=build`。请勿将 `.engine` 跨 Jetson 型号或 TensorRT 版本复用。请勿将 `DISPLAY` 设置为一个猜测值；从已登录的图形会话启动应用。

## 运行回归测试

核心几何跟踪测试只需 GCC/CMake/Eigen，不需要相机、CUDA 或模型：

```bash
/usr/bin/cmake -S algorithm/sort/tests -B build/geometry-tests \
  -DCMAKE_BUILD_TYPE=Debug -DBUILD_WRAPPER_TESTS=OFF
/usr/bin/cmake --build build/geometry-tests --parallel 2
ctest --test-dir build/geometry-tests --output-on-failure
```

若本机已具备桌面应用依赖，移除 `BUILD_WRAPPER_TESTS=OFF` 还可编译并测试应用的跟踪包装层。

## GitHub 发布内容和限制

- 仓库忽略构建目录、依赖安装包、模型、engine、数据集和本地录屏，避免提交设备/版本专属产物。
- `docs/` 保留了用户指定的桌面资料。原始架构图及报告含 Thor 测试性能，正文已明确其平台边界；首页另用不带性能横幅的架构裁剪图。
- 发布前请确认 `docs/images/interface.png` 和 `docs/media/demo.mp4` 所示办公室/人员画面可以公开；如果不适合公开，应先移除并更新对应文档引用。
- DeepSORT 子目录内若干第三方文件声明 GPL-2.0-or-later；随仓库保留其版权声明和 GPL-2.0 全文。`LICENSE` 未对整个混合来源仓库作统一授权，请发布前核实其他代码的权利归属；请勿误称整仓 GPL 或 MIT。
- 硬件标定参数位于 `common/include/data.h`；更换相机后应校准，并验证 IR/RGB 对齐。

[GitHub 上传说明](GITHUB_PUBLISHING.md)
