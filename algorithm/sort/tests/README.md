# 几何跟踪基线与回归测试

本版本保留每帧一次运动预测、RGB 与红外分别修正、帧末统一维护轨迹的结构。当前关联显式使用几何信息，尚未接入 ReID。

## 帧处理约定

标准调用顺序如下。空检测帧也执行同样的流程。

```cpp
tracker.predict();
tracker.update(rgb_detections, SOURCE_RGB);
tracker.update(ir_detections, SOURCE_IR);
tracker.update2();
```

每路在一帧内执行一次关联，同一条轨迹允许各接收一次 RGB 与红外观测。重复预测或重复提交同一路会抛出逻辑错误，以避免重复计数和重复修正。没有打开的帧时，update 会自动开始一帧。重复调用 update2 不会再次结算。

未匹配检测先暂存。新轨迹在 update2 中创建，因此 update 之后立即读取 tracks 不会看到本帧新建轨迹。

## 生命周期

- hits 统计包含观测的帧数，创建帧计一次。
- 两路同时命中仍只增加一次 hits。
- 新建轨迹从 hits 等于 1 开始。
- 默认连续 3 个有观测的帧后确认轨迹。
- 未确认轨迹在首次整帧丢失时删除。
- 已确认轨迹在 time_since_update 超过 30 时删除。
- 输出保持原有策略，只显示已确认且 time_since_update 不超过 1 的轨迹。
- is_match 为本帧来源位掩码，1 表示 RGB，2 表示红外，3 表示两路。下一次预测时清零。

## 几何关联

已确认轨迹优先通过匹配级联关联。先用四维马氏距离门控，再计算运动与 IoU 的加权代价。未确认轨迹及近期未匹配轨迹使用 IoU 回退。同帧已被另一路恢复的轨迹也可参加回退。

外观距离、固定假特征和外观库更新均不参与本版本。feature 字段和旧构造参数保留接口兼容，轨迹不积累这些特征。

| 参数 | 默认值 | 用途 |
|---|---|---|
| max_iou_distance | 0.7 | IoU 回退最大代价，代价为 1 减 IoU |
| motion_weight | 0.5 | 几何代价中归一化马氏距离的权重 |
| max_geometry_distance | 0.7 | 加权几何代价上限 |
| cross_source_iou | 0.5 | 跨路新建轨迹配对的最小 IoU |
| cross_source_margin | 0.1 | 最佳候选相对第二候选的最小 IoU 差 |

上述新增参数位于 tracker 构造函数的末尾。它们属于尚未经过实拍调优的初始值。

## 跨路建轨

RGB 与红外的未匹配检测只有同时满足类别一致、运动门控、IoU 门限、互为最佳候选及候选差距门限时才合并创建一条轨迹。配对后用另一观测继续修正，但创建帧的 hits 仍为 1。

无法明确配对的观测分别建轨，因此拥挤或对齐偏差较大时仍可能出现重复 ID。这一策略避免在证据不足时合并相邻目标。几何信息无法保证交叉和长遮挡后的真实身份一致。

## 独立构建与测试

在项目根目录执行以下命令。

```bash
cmake -S algorithm/sort/tests -B build/geometry-tests -DCMAKE_BUILD_TYPE=Debug
cmake --build build/geometry-tests --parallel 2
ctest --test-dir build/geometry-tests --output-on-failure
```

核心测试只依赖 Eigen3。应用接口测试还需要 OpenCV、Qt5 Core、TensorRT、CUDA 和 RealSense 头文件，缺失时会在配置阶段明确跳过。测试不启动相机或 GPU 推理。

开启内存与未定义行为检查可使用以下命令。

```bash
cmake -S algorithm/sort/tests -B build/geometry-sanitized -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON
cmake --build build/geometry-sanitized --parallel 2
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build/geometry-sanitized --output-on-failure
```

## 保留事项

相机的固定 1.5 米参考距离裁剪、标定参数、原有深度投影方式以及卡尔曼观测噪声均保留。对齐误差需要在实际工作距离验证。当前测试使用合成检测框，未评估真实视频上的 ID 切换、检测质量或端到端帧率。
