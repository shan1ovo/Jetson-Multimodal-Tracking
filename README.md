# Jetson Orin RGB–红外双模态目标检测与跟踪

面向 **NVIDIA Jetson AGX Orin Developer Kit** 的 C++17 / CUDA / TensorRT 桌面应用。RealSense D435i 同步采集彩色、右红外（IR2）和深度；YOLOv8n + TensorRT 对彩色与红外图像做 Batch=2 检测。

> 目标设备已在 Orin 上确认。默认 CUDA 架构为 **sm_87**。仓库不含模型权重、ONNX 文件或 TensorRT 引擎。请在目标机器用匹配的 TensorRT 版本生成引擎。
>
> **性能数据范围：** `docs/PROJECT_REPORT.md` 和 `docs/AI_INFRA_PROJECT.md` 中的性能数据对应本项目在 Jetson AGX Orin 上的运行与测试记录。

[![Orin 系统数据流架构](docs/images/pipeline.jpeg)](docs/images/architecture.jpeg)

## 运行画面与演示视频

[![点击界面截图查看 MP4 演示视频](docs/images/interface.png)](docs/media/demo.mp4)

[打开演示视频（MP4）](docs/media/demo.mp4)

- [部署与依赖](docs/DEPENDENCIES.md)
- [技术报告与性能数据出处](docs/PROJECT_REPORT.md)
- [CUDA 推理优化说明](docs/AI_INFRA_PROJECT.md)

## 项目结构

```text
.
├── algorithm/                         # 检测、预处理、后处理与跟踪算法
│   ├── alg_pipeline/
│   │   ├── include/algorithm.h        # 算法流水线接口与数据交接定义
│   │   └── src/alglorithm.cpp         # 双路检测和跟踪的处理流程
│   ├── yolo/                          # YOLOv8n / TensorRT 推理
│   │   ├── common/
│   │   │   ├── trt_utils.h            # TensorRT 辅助定义
│   │   │   └── yolo_datatype.h        # 检测输入、输出等数据结构
│   │   ├── include/
│   │   │   ├── yolov8.h               # YOLO 推理接口
│   │   │   └── yolov8cu.h             # CUDA 预处理/后处理接口
│   │   └── src/
│   │       ├── yolov8.cpp             # TensorRT engine 加载与推理
│   │       └── postscope.cu           # CUDA 图像预处理与检测后处理
│   ├── sort/                          # RGB/IR 双源几何跟踪
│   │   ├── include/my_tracker.h       # 跟踪器封装接口
│   │   ├── src/my_tracker.cpp         # 双源检测关联与轨迹管理
│   │   └── 3rdparty/deepsort/         # DeepSORT 跟踪基础组件
│   │       ├── include/               # 卡尔曼滤波、匹配及轨迹类型
│   │       ├── src/                   # 关联、滤波与跟踪实现
│   │       └── GPL-2.0.txt            # 第三方组件许可证
│   └── common/logg.h                 # 算法日志定义
├── common/include/                   # 应用共享数据与帧分发
│   ├── FrameDispatcher.h              # 线程间最新帧/结果分发
│   └── data.h                         # 应用共享参数与类型定义
├── d453i/                             # Intel RealSense D435i 采集控制
│   ├── include/RealSenseController.h  # 相机控制接口
│   └── src/realsensecontroller.cpp    # 彩色、IR2、深度帧采集
├── include/mainwindow.h               # Qt 主窗口声明
├── src/                               # 桌面应用与界面
│   ├── main.cpp                       # 程序入口
│   └── mainwindow.cpp                 # 线程管理、图像显示与结果绘制
├── tools/build_engine.sh              # 用本机 TensorRT trtexec 生成 FP16 engine
├── docs/                              # 部署说明、项目报告、图片和演示视频
│   ├── DEPENDENCIES.md                # Orin 环境与部署指南
│   ├── PROJECT_REPORT.md              # 系统流程及性能数据说明
│   ├── AI_INFRA_PROJECT.md            # CUDA/TensorRT 推理优化说明
│   ├── JUSHEN_INTELLIGENCE.md         # 应用操作说明
│   ├── images/                        # 架构图与界面截图
│   │   ├── architecture.jpeg
│   │   ├── pipeline.jpeg
│   │   └── interface.png
│   └── media/demo.mp4                 # 演示视频
├── CMakeLists.txt                     # CUDA/C++、TensorRT、Qt 与相机库构建配置
├── run.sh                             # 启动桌面应用
├── .gitignore                         # 忽略构建产物、模型和本地录屏等
└── GITHUB_PUBLISHING.md               # GitHub 发布检查与上传说明
```

**主要数据流：** D435i 采集彩色、IR2 和深度帧 → `FrameDispatcher` 在线程间传递 → `alg_pipeline` 调用 YOLOv8n/TensorRT 完成彩色与红外双路检测，再进行几何关联跟踪 → Qt 界面显示检测框、轨迹 ID 和距离。深度图用于辅助投影和测距，不作为网络输入。

## 硬件与依赖

| 项目 | Orin 工作环境 |
|---|---|
| 开发套件 | NVIDIA Jetson AGX Orin Developer Kit |
| JetPack / L4T | JetPack 6 系列 / L4T R36（目标设备系统报告 R36.5） |
| CUDA / TensorRT | CUDA 12.6 / TensorRT 10.7 |
| CUDA 编译目标 | `sm_87` |
| 其他 | CMake、GCC/C++17、OpenCV、Eigen3、Qt5 Widgets、librealsense2 |
| 相机 | Intel RealSense D435i |

## 构建

在 Orin 上安装 CUDA、TensorRT、OpenCV、Eigen3、Qt5、librealsense2 和 CMake 等依赖后，在仓库根目录执行：

```bash
cmake -S . -B build_orin -DCMAKE_BUILD_TYPE=Release
cmake --build build_orin --parallel 4
```

默认 CUDA 编译目标为 Orin 的 `sm_87`。建议在 Jetson 系统环境构建，避免 Conda 中不匹配的库影响编译或运行。

## 准备模型并启动

模型不随 Git 仓库分发。准备 `imgsz=640`、固定 Batch=2、未嵌入 NMS 的 YOLOv8n ONNX 模型，输出应为 `[2, 84, 8400]`。将模型放入默认的 `models/` 目录并在 Orin 本机生成 TensorRT FP16 引擎：

```bash
mkdir -p models
cp /path/to/yolov8n.onnx models/yolov8n.onnx
bash tools/build_engine.sh
```

连接 D435i 后，在登录的 Jetson 图形桌面终端启动：

```bash
bash run.sh
```

`run.sh` 默认使用 `build_orin/my_app`。请勿将 `.engine` 跨 Jetson 型号或 TensorRT 版本复用。

[GitHub 上传说明](GITHUB_PUBLISHING.md)
