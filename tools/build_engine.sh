#!/usr/bin/env bash
# Usage: bash tools/build_engine.sh [input.onnx] [output.engine]
set -euo pipefail

root="$(cd -- "$(dirname -- "$0")/.." && pwd)"
model_dir="${YOLO_MODEL_DIR:-$root/models}"
onnx="${1:-$model_dir/yolov8n.onnx}"
engine="${2:-$model_dir/yolov8n.engine}"
trtexec="${TRTEXEC:-/usr/src/tensorrt/bin/trtexec}"

if [[ ! -f "$onnx" || ! -s "$onnx" || ! -r "$onnx" ]]; then
    echo "请准备可读取的 YOLOv8n ONNX 模型 [2,3,640,640]：$onnx" >&2
    exit 1
fi
if [[ ! -x "$trtexec" ]]; then
    echo "找不到可执行的 trtexec：$trtexec。可用 TRTEXEC 指定绝对路径。" >&2
    exit 1
fi
if [[ "$onnx" -ef "$engine" ]]; then
    echo "输入模型和输出引擎不能是同一文件。" >&2
    exit 1
fi
mkdir -p -- "$(dirname -- "$engine")"
"$trtexec" --onnx="$onnx" --saveEngine="$engine" --fp16 --memPoolSize=workspace:2048
echo "已生成 TensorRT 引擎：$engine"
