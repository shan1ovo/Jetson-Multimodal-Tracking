#!/usr/bin/env bash
set -euo pipefail

# Resolve the default model and build directories relative to this checkout.
cd -- "$(dirname -- "$0")"
app="${BUILD_DIR:-build_orin}/my_app"
engine="${YOLO_MODEL_DIR:-models}/yolov8n.engine"

if [[ ! -x "$app" ]]; then
    echo "找不到可执行文件 $app，请先按 README.md 编译。" >&2
    exit 1
fi
if [[ ! -r "$engine" || ! -s "$engine" || ! -f "$engine" ]]; then
    echo "找不到可读取的引擎 $engine，请先运行 bash tools/build_engine.sh 或设置 YOLO_MODEL_DIR。" >&2
    exit 1
fi
if [[ -z "${DISPLAY:-}" && -z "${WAYLAND_DISPLAY:-}" && -z "${QT_QPA_PLATFORM:-}" ]]; then
    echo "请在 Jetson 的图形桌面终端中启动，或配置可用的 Qt 显示环境。" >&2
    exit 1
fi
exec "$app" "$@"
