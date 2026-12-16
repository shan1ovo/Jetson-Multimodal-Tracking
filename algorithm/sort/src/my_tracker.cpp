#include "my_tracker.h"
#include <fstream>
#include <iostream>
#include <algorithm>
#include <cmath>
#include "yolo_datatype.h"
#include "data.h"
my_tracker::my_tracker() {}
my_tracker::~my_tracker() {}

bool my_tracker::init() {
    try {
        // Geometry tracking. The first two arguments retain the legacy API.
        this->_tracker = std::make_unique<tracker>(0.2f, 100);

        // Geometry baseline. No appearance feature extractor is enabled.
        // 初始化检测容器缓存
        this->_d1 = std::make_unique<DETECTIONS>();
        this->_d2 = std::make_unique<DETECTIONS>();
        return true;
    } catch (const std::exception& e) {
        std::cerr << "my_tracker init exception: " << e.what() << std::endl;
        return false;
    } catch (...) {
        std::cerr << "my_tracker init unknown error!" << std::endl;
        return false;
    }
}

void my_tracker::update(output_alo &input) {
    const int detection_count = static_cast<int>(input.yolo_output.size());
    const int color_count = input.dections_sums.empty() ? detection_count
        : std::clamp(input.dections_sums[0], 0, detection_count);
    input.sort_output.clear();
    if (input.dections_sums.size() < 3) input.dections_sums.resize(3, 0);
    input.dections_sums[0] = color_count;
    input.dections_sums[1] = detection_count - color_count;
    input.dections_sums[2] = 0;
    if (!this->_tracker || !this->_d1 || !this->_d2) return;

    this->_d1->clear();
    this->_d2->clear();

    const cv::Mat& depth = input.imgs.depth;
    int w = depth.cols;
    int h = depth.rows;
    // 检测框最终都要落到彩色坐标系（彩色原始检测或红外投影后），
    // 几何范围检查优先使用彩色图尺寸；彩色图缺失时再退回深度图尺寸。
    const int frame_w = input.imgs.color.cols > 0 ? input.imgs.color.cols : (w > 0 ? w : 640);
    const int frame_h = input.imgs.color.rows > 0 ? input.imgs.color.rows : (h > 0 ? h : 480);

    for (int i = 0; i < static_cast<int>(input.yolo_output.size()); ++i) {
        const auto& det = input.yolo_output[i];
        const int source_w = i >= color_count && input.imgs.infrared.cols > 0
            ? input.imgs.infrared.cols : frame_w;
        const int source_h = i >= color_count && input.imgs.infrared.rows > 0
            ? input.imgs.infrared.rows : frame_h;
        if (!std::isfinite(det.x) || !std::isfinite(det.y) ||
            !std::isfinite(det.w) || !std::isfinite(det.h) ||
            !std::isfinite(det.conf) || !std::isfinite(det.cls) ||
            det.w < 1.0f || det.h < 1.0f ||
            det.w > source_w * 4.0f || det.h > source_h * 4.0f ||
            det.x < -source_w || det.x > source_w * 2.0f ||
            det.y < -source_h || det.y > source_h * 2.0f) continue;

        // 初始值：默认使用红外原始坐标和大小
        float aligned_x = det.x;
        float aligned_y = det.y;
        float aligned_w = det.w;
        float aligned_h = det.h;

        // 仅对红外路进行处理；如果采集端已经把红外裁剪/缩放到彩色视野
        // （ir_fov_aligned == true），检测坐标本身已经近似是彩色坐标，
        // 此时再做一次 IR2->Color 投影会重复平移/缩放，导致框偏移且被放大。
        if (i >= color_count && !input.imgs.ir_fov_aligned) {
            // 1. 中值深度提取 (保持你现有的逻辑)
            int x0 = (int)(det.x - det.w * 0.5f);
            int y0 = (int)(det.y - det.h * 0.5f);
            int x1 = (int)(det.x + det.w * 0.5f);
            int y1 = (int)(det.y + det.h * 0.5f);

            std::vector<float> vals;
            vals.reserve(128);
            int step = std::max(1, (x1 - x0) / 20);
            int valid_count = 0;

            for (int yy = y0; yy <= y1; yy += step) {
                for (int xx = x0; xx <= x1; xx += step) {
                    if (depth.type() != CV_16UC1 ||
                        xx < 0 || xx >= w || yy < 0 || yy >= h) continue;
                    valid_count++;
                    unsigned short d = depth.at<unsigned short>(yy, xx);
                    if (d == 0) continue;
                    float depth_m = d * CameraConfig::DEPTH_SCALE;
                    if (depth_m > 0.1f && depth_m < 10.0f) vals.push_back(depth_m);
                }
            }

            float Z = -1.0f;
            if (!vals.empty() && valid_count >= 10) {
                size_t mid = vals.size() / 2;
                std::nth_element(vals.begin(), vals.begin() + mid, vals.end());
                Z = vals[mid];
            }

            // 2. 精确投影变换 + 动态缩放
            if (Z > 0.1f) {
                // --- A. 去畸变 ---
                std::vector<cv::Point2f> src_pts = { cv::Point2f(det.x, det.y) };
                std::vector<cv::Point2f> dst_pts;
                cv::undistortPoints(src_pts, dst_pts, CameraConfig::get_IR_K(), CameraConfig::get_IR_D(), cv::noArray(), CameraConfig::get_IR_K());
                float ux = dst_pts[0].x;
                float uy = dst_pts[0].y;

                // --- B. IR 2D -> 3D ---
                float X_ir = (ux - CameraConfig::IR2_PPX) * Z / CameraConfig::IR2_FX;
                float Y_ir = (uy - CameraConfig::IR2_PPY) * Z / CameraConfig::IR2_FY;

                // --- C. IR 3D -> Color 3D (应用 R, T) ---
                float Xc = CameraConfig::R[0]*X_ir + CameraConfig::R[1]*Y_ir + CameraConfig::R[2]*Z + CameraConfig::T_X;
                float Yc = CameraConfig::R[3]*X_ir + CameraConfig::R[4]*Y_ir + CameraConfig::R[5]*Z + CameraConfig::T_Y;
                float Zc = CameraConfig::R[6]*X_ir + CameraConfig::R[7]*Y_ir + CameraConfig::R[8]*Z + CameraConfig::T_Z;

                if (Zc > 0.001f) {
                    // --- D. 映射回彩色中心点 ---
                    aligned_x = (Xc * CameraConfig::COLOR_FX / Zc) + CameraConfig::COLOR_PPX;
                    aligned_y = (Yc * CameraConfig::COLOR_FY / Zc) + CameraConfig::COLOR_PPY;

                    // --- E. 动态计算缩放因子 (s_factor) ---
                    // 这里的计算比死写 1.56 更精确，因为它考虑了 Zc 的变化
                    float s_factor = (CameraConfig::COLOR_FX / CameraConfig::IR2_FX) * (Z / Zc);
                    if (!std::isfinite(s_factor) || s_factor < 0.2f || s_factor > 8.0f) {
                        // Zc 过小/深度异常时投影会放大成巨大框，回退到保守缩放
                        aligned_w = det.w * 1.56f;
                        aligned_h = det.h * 1.56f;
                    } else {
                        aligned_w = det.w * s_factor;
                        aligned_h = det.h * s_factor;
                    }
                }
            } else {
                // 如果拿不到深度，可以给一个保守的默认缩放 1.56
                // 这样即使深度丢失，框的位置可能会飘，但大小至少是对的
                aligned_w = det.w * 1.56f;
                aligned_h = det.h * 1.56f;
            }
        }

        // 3. 几何合法性检查：拒绝 NaN/Inf、零尺寸或明显越界的框，
        //    避免异常值污染卡尔曼滤波（可能卡死 Hungarian）以及后续 Qt 绘制
        if (!std::isfinite(aligned_x) || !std::isfinite(aligned_y) ||
            !std::isfinite(aligned_w) || !std::isfinite(aligned_h) ||
            aligned_w < 1.0f || aligned_h < 1.0f ||
            aligned_w > static_cast<float>(frame_w) * 4.0f ||
            aligned_h > static_cast<float>(frame_h) * 4.0f ||
            aligned_x < -static_cast<float>(frame_w) || aligned_x > static_cast<float>(frame_w) * 2.0f ||
            aligned_y < -static_cast<float>(frame_h) || aligned_y > static_cast<float>(frame_h) * 2.0f) {
            continue;
        }

        // 3. 封装到检测行 (核心：基于新中心和新宽高重新计算左上角)
        DETECTION_ROW row;
        float tl_x = aligned_x - aligned_w * 0.5f;
        float tl_y = aligned_y - aligned_h * 0.5f;

        row.tlwh = DETECTBOX(tl_x, tl_y, aligned_w, aligned_h);
        row.confidence = det.conf;
        row.cls = det.cls;
        row.conf = det.conf;
        row.sum = 0;
        row.feature.setZero();
        row.source = i >= color_count ? SOURCE_IR : SOURCE_RGB;
        // row.sum = det.sum;
        if(i>=color_count) {
            this->_d2->push_back(row);
        }else{
            this->_d1->push_back(row);
        }

    }

    // Both sources are processed on every frame, including empty frames.
    this->_tracker->predict();
    this->_tracker->update(*this->_d1, SOURCE_RGB);
    this->_tracker->update(*this->_d2, SOURCE_IR);
    this->_tracker->update2();
    int confirmed_count = 0;
    for (auto &track : this->_tracker->tracks) {
        if (track.is_confirmed() && track.time_since_update <= 1) {
            DETECTBOX box = track.to_tlwh();
            // 过滤掉非有限值/零尺寸/明显越界的轨迹，防止 UI 采样深度或 Qt 绘制时崩溃
            if (!std::isfinite(box(0)) || !std::isfinite(box(1)) ||
                !std::isfinite(box(2)) || !std::isfinite(box(3)) ||
                box(2) < 1.0f || box(3) < 1.0f ||
                box(2) > static_cast<float>(frame_w) * 4.0f ||
                box(3) > static_cast<float>(frame_h) * 4.0f ||
                box(0) + box(2) < -static_cast<float>(frame_w) || box(0) > static_cast<float>(frame_w) * 2.0f ||
                box(1) + box(3) < -static_cast<float>(frame_h) || box(1) > static_cast<float>(frame_h) * 2.0f) {
                continue;
            }
            yolo_dection out_det{};
            out_det.x = box(0) + box(2) / 2.0f;
            out_det.y = box(1) + box(3) / 2.0f;
            out_det.w = box(2);
            out_det.h = box(3);
            out_det.id = (float)track.track_id;
            out_det.cls = track.cls;
            out_det.conf = track.conf;
            input.sort_output.push_back(out_det);
            confirmed_count++;
        }
    }
    input.dections_sums[2] = confirmed_count;
}
std::vector<char> my_tracker::loadEngineFile(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) return {};
    file.seekg(0, file.end);
    size_t size = file.tellg();
    file.seekg(0, file.beg);
    std::vector<char> buffer(size);
    file.read(buffer.data(), size);
    return buffer;
}
