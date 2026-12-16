#include "RealSenseController.h"
#include <iostream>
#include <algorithm>
#include <cmath>

// 构造函数：初始化状态
RealSenseController::RealSenseController()
    : _is_streaming(false), _has_valid_roi(false)
{
}

// 析构函数：对象销毁前检查是否关闭
RealSenseController::~RealSenseController()
{
    stop();
}

bool RealSenseController::init(queque_mutex<input_alo>* _input_queue)
{
    this->_input_queue = _input_queue;
    auto list = _ctx.query_devices();
    if (list.size() == 0) {
        std::cerr << "❌ 未检测到RealSense设备！" << std::endl;
        return false;
    }
    _active_device = list.front(); // 获取第一个连接的相机
    return true;
}

bool RealSenseController::start(StreamGroup &currentGroup1, StreamGroup &currentGroup2)
{
    try {
        _cfg.disable_all_streams();
        auto configure_stream = [this](const StreamGroup &group) -> bool
        {
            if (group.options.empty())
                return false;
            StreamOption opt = group.options[0];
            if (group.streamType == RS2_STREAM_INFRARED)
            {
                // 配置右红外流 (index = 2)
                this->_cfg.enable_stream(group.streamType, 2, opt.width, opt.height, opt.format, opt.fps);
            }
            else
            {
                this->_cfg.enable_stream(group.streamType, -1, opt.width, opt.height, opt.format, opt.fps);
            }
            return true;
        };

        _cfg.enable_stream(RS2_STREAM_DEPTH, 640, 480, RS2_FORMAT_Z16, 60);
        configure_stream(currentGroup1);
        configure_stream(currentGroup2);

        rs2::pipeline_profile profile = this->_pipe.start(_cfg);
        rs2::device dev = profile.get_device();

        // 1. 关闭红外激光散斑投射器，保证右红外图像纯净无散斑干扰
        auto depth_sensor = dev.first<rs2::depth_sensor>();
        if (depth_sensor && depth_sensor.supports(RS2_OPTION_EMITTER_ENABLED)) {
            depth_sensor.set_option(RS2_OPTION_EMITTER_ENABLED, 0.0f);
        }

        // 2. 禁止暗光自动降帧，确保 60 FPS 满帧输出
        auto color_sensor = dev.first<rs2::color_sensor>();
        if (color_sensor && color_sensor.supports(RS2_OPTION_AUTO_EXPOSURE_PRIORITY)) {
            color_sensor.set_option(RS2_OPTION_AUTO_EXPOSURE_PRIORITY, 0.0f);
        }

        // 3. 基于出厂内参与外参计算 IR2 -> Color 的视野匹配裁剪框 (ROI)
        try {
            auto c_prof = profile.get_stream(RS2_STREAM_COLOR).as<rs2::video_stream_profile>();
            auto i_prof = profile.get_stream(RS2_STREAM_INFRARED, 2).as<rs2::video_stream_profile>();

            auto c_intrin = c_prof.get_intrinsics();
            auto i_intrin = i_prof.get_intrinsics();
            auto color_to_ir2 = c_prof.get_extrinsics_to(i_prof);

            // 参考对齐工作距离（单位：米），可根据实际目标距离微调
            const float ref_dist_m = 1.5f;

            float u_min_norm = (0.0f - c_intrin.ppx) / c_intrin.fx;
            float u_max_norm = (static_cast<float>(c_intrin.width) - c_intrin.ppx) / c_intrin.fx;
            float v_min_norm = (0.0f - c_intrin.ppy) / c_intrin.fy;
            float v_max_norm = (static_cast<float>(c_intrin.height) - c_intrin.ppy) / c_intrin.fy;

            float dx_norm = (ref_dist_m > 0.0f) ? (color_to_ir2.translation[0] / ref_dist_m) : 0.0f;
            float dy_norm = (ref_dist_m > 0.0f) ? (color_to_ir2.translation[1] / ref_dist_m) : 0.0f;

            int x1 = static_cast<int>(std::round((u_min_norm + dx_norm) * i_intrin.fx + i_intrin.ppx));
            int x2 = static_cast<int>(std::round((u_max_norm + dx_norm) * i_intrin.fx + i_intrin.ppx));
            int y1 = static_cast<int>(std::round((v_min_norm + dy_norm) * i_intrin.fy + i_intrin.ppy));
            int y2 = static_cast<int>(std::round((v_max_norm + dy_norm) * i_intrin.fy + i_intrin.ppy));

            x1 = std::max(0, std::min(i_intrin.width - 2, x1));
            x2 = std::max(x1 + 1, std::min(i_intrin.width, x2));
            y1 = std::max(0, std::min(i_intrin.height - 2, y1));
            y2 = std::max(y1 + 1, std::min(i_intrin.height, y2));

            this->_ir_crop_roi = cv::Rect(x1, y1, x2 - x1, y2 - y1);
            this->_target_color_size = cv::Size(c_intrin.width, c_intrin.height);
            this->_has_valid_roi = true;

            std::cout << "✅ 已计算 IR2 匹配 Color 的裁剪框 ROI: [x=" << _ir_crop_roi.x
                      << ", y=" << _ir_crop_roi.y
                      << ", w=" << _ir_crop_roi.width
                      << ", h=" << _ir_crop_roi.height << "]" << std::endl;
        }
        catch (const rs2::error &e) {
            std::cerr << "⚠️ 计算裁剪 ROI 失败，将退回原始红外全画面: " << e.what() << std::endl;
            this->_has_valid_roi = false;
        }

        this->_is_streaming = true;
        this->_worker_thread = std::thread(&RealSenseController::capture_loop, this);

        return true;
    }
    catch (const rs2::error &e)
    {
        std::cerr << "❌ RealSense错误: " << e.what() << std::endl;
        return false;
    }
}

// 停止摄像机逻辑
void RealSenseController::stop()
{
    if (_is_streaming)
    {
        try
        {
            _is_streaming = false;
            _pipe.stop();
            if (_worker_thread.joinable())
            {
                _worker_thread.join(); // 等待后台线程安全退出
            }
            std::cout << "RealSense 摄像机已安全关闭。" << std::endl;
        }
        catch (const std::exception &e)
        {
            std::cerr << "关闭摄像机时出错: " << e.what() << std::endl;
        }
    }
}

void RealSenseController::capture_loop()
{
    while (_is_streaming)
    {
        try
        {
            rs2::frameset fs = _pipe.wait_for_frames(100);
            if (!fs) continue;

            // 保存最新 frameset 供外部 get_latest_frameset 查询
            {
                std::lock_guard<std::mutex> lock(_data_mutex);
                _current_frames = fs;
            }

            // 获取各视频流帧 (右红外 index = 2)
            rs2::video_frame color_f = fs.get_color_frame();
            rs2::video_frame ir_f    = fs.get_infrared_frame(2);
            rs2::depth_frame depth_f = fs.get_depth_frame();

            if (!color_f || !ir_f || !depth_f) continue;

            input_alo input;

            // 1. 处理彩色图 (RGB / BGR)
            input.color = cv::Mat(cv::Size(color_f.get_width(), color_f.get_height()),
                                  CV_8UC3, (void *)color_f.get_data(), cv::Mat::AUTO_STEP).clone();

            // 2. 处理右红外图：按计算好的 ROI 裁剪并缩放到与彩色图相同尺寸
            cv::Mat ir_single(cv::Size(ir_f.get_width(), ir_f.get_height()),
                              CV_8UC1, (void *)ir_f.get_data(), cv::Mat::AUTO_STEP);

            bool used_roi = false;
            if (_has_valid_roi &&
                _ir_crop_roi.x >= 0 && _ir_crop_roi.y >= 0 &&
                _ir_crop_roi.x + _ir_crop_roi.width <= ir_single.cols &&
                _ir_crop_roi.y + _ir_crop_roi.height <= ir_single.rows)
            {
                cv::Mat ir_cropped = ir_single(_ir_crop_roi);
                cv::Mat ir_resized;
                cv::resize(ir_cropped, ir_resized, _target_color_size, 0, 0, cv::INTER_LINEAR);
                cv::cvtColor(ir_resized, input.infrared, cv::COLOR_GRAY2BGR);
                used_roi = true;
            }
            else
            {
                // ROI 不可用时退回原始红外全画面，下游仍按原始 IR2 坐标做投影
                cv::cvtColor(ir_single, input.infrared, cv::COLOR_GRAY2BGR);
            }

            // 把红外视野对齐状态和裁剪参数传给算法线程：
            // - ir_fov_aligned == true：红外检测框坐标已经近似是彩色坐标，无需再做 IR2->Color 投影
            // - ir_fov_aligned == false：红外仍是原始全画面，需要保留原始 IR2->Color 投影
            input.ir_fov_aligned = used_roi;
            input.ir_crop_roi = used_roi ? _ir_crop_roi : cv::Rect();
            input.ir_raw_size = ir_single.size();

            // 3. 处理深度图 (16位)
            input.depth = cv::Mat(cv::Size(depth_f.get_width(), depth_f.get_height()),
                                  CV_16UC1, (void *)depth_f.get_data(), cv::Mat::AUTO_STEP).clone();

            // 4. 推送到输入队列供算法线程使用
            if (this->_input_queue) {
                this->_input_queue->push(std::move(input));
            }
        }
        catch (const std::exception &e) {
            continue;
        }
    }
}

bool RealSenseController::get_latest_frameset(rs2::frameset& outFs, int& imgid)
{
    std::lock_guard<std::mutex> lock(_data_mutex);
    if (!_current_frames) {
        return false;
    }
    outFs = _current_frames;
    imgid = static_cast<int>(_current_frames.get_frame_number());
    return true;
}

// 状态检查
bool RealSenseController::is_active() const
{
    return _is_streaming;
}

bool RealSenseController::get_supported_streams(std::vector<StreamGroup>& result)
{
    result.clear();
    std::map<rs2_stream, std::vector<StreamOption>> temp_map;

    for (auto&& sensor : _active_device.query_sensors()) {
        for (auto&& profile : sensor.get_stream_profiles()) {

            auto video = profile.as<rs2::video_stream_profile>();
            if (!video) continue;

            rs2_stream streamType = video.stream_type();
            if (video.fps() != 60) { continue; }
            if (video.width() != 640) { continue; }
            if (streamType == RS2_STREAM_DEPTH) { continue; }

            StreamOption opt;
            opt.width  = video.width();
            opt.height = video.height();
            opt.fps    = video.fps();
            opt.format = video.format();

            temp_map[streamType].push_back(opt);
        }
    }

    for (auto& [type, opts] : temp_map) {
        std::set<std::string> seen;
        std::vector<StreamOption> unique_opts;

        for (auto& o : opts) {
            std::string key = std::to_string(o.width) + "_" +
                              std::to_string(o.height) + "_" +
                              std::to_string(o.fps) + "_" +
                              rs2_format_to_string(o.format);

            if (seen.insert(key).second) {
                unique_opts.push_back(o);
            }
        }

        StreamGroup group;
        group.streamType = type;
        group.options = unique_opts;

        result.push_back(group);
    }
    return true;
}
