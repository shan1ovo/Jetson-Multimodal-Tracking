# GitHub 上传说明（Orin 仓库）

待上传项目目录：`Jetson-Multimodal-Tracking-Orin/`。该目录已经初始化为 `main` 分支并准备 Git 跟踪；**尚未提交、尚未设置 remote、尚未推送**。

## 先做隐私与权利检查

1. 检查 `docs/images/interface.png` 和 `docs/media/demo.mp4` 是否含有不宜公开的办公室、人员或电脑屏幕内容；若需移除文件，同时更新 README 与 `docs/JUSHEN_INTELLIGENCE.md` 中的引用。
2. 核实代码及标定参数可公开。DeepSORT 第三方代码的 GPL 标示和许可证副本位于 `algorithm/sort/3rdparty/deepsort/`。这不代表仓库所有文件具有统一许可证；其他代码的权属仍应先确认。
3. 检查暂存清单：确认源码、四份文档、两张源图片、一张首页架构裁剪图和视频都在；不得出现模型、`.engine`、`.onnx`、`build*` 或设备私有配置。

## 在首页显示可播放视频

首页已嵌入 `docs/images/interface.png`，点击封面可以打开仓库中的 MP4 文件。若希望视频播放器直接嵌在 README：首页首次推送后，在 GitHub 网页打开仓库根目录的 `README.md` 并点编辑，把 `docs/media/demo.mp4` 拖入 Markdown 编辑区，等待 GitHub 上传并插入视频预览，再保存该网页提交。GitHub 支持在网页编辑 Markdown 文件时附加视频；当前演示文件约 1.2 MB，低于免费计划 10 MB 的视频附件上限。若该网页提交与本地分支产生分叉，回到本地继续推送前先同步：`git pull --rebase origin main`。

## 创建首个提交

在此项目目录打开终端。以下姓名和邮箱用于提交署名，由你自行设置：

```bash
git status --short
git diff --cached --stat
git config user.name "你的署名"
git config user.email "你的 GitHub 邮箱"
git diff --cached --check
git commit -m "Prepare Orin RGB-IR tracking project for GitHub"
```

在 GitHub 创建一个名为 `Jetson-Multimodal-Tracking-Orin` 的空仓库。只在确认账号和仓库名无误后执行：

```bash
git remote add origin <你创建的仓库 HTTPS 或 SSH 地址>
git remote -v
git push -u origin main
```

不要在公开仓库中提交相机录制数据、模型、认证信息或其他不具备发布许可的材料。
