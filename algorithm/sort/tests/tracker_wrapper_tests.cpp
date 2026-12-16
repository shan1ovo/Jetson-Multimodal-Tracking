#include "my_tracker.h"
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}
yolo_dection detection(float x = 120.0f)
{
    yolo_dection result{};
    result.x = x; result.y = 160; result.w = 40; result.h = 100;
    result.conf = 0.9f; result.cls = 0;
    return result;
}
output_alo input(const std::vector<yolo_dection>& rgb = {},
                 const std::vector<yolo_dection>& ir = {})
{
    output_alo result;
    result.imgs.ir_fov_aligned = true;
    result.imgs.color = cv::Mat::zeros(480, 640, CV_8UC3);
    result.imgs.infrared = cv::Mat::zeros(480, 640, CV_8UC3);
    result.yolo_output = rgb;
    result.yolo_output.insert(result.yolo_output.end(), ir.begin(), ir.end());
    result.dections_sums = {static_cast<int>(rgb.size()), static_cast<int>(ir.size())};
    return result;
}
void warm_up(my_tracker& adapter, output_alo& frame)
{
    for (int i = 0; i < 3; ++i) adapter.update(frame);
}
}

int main()
{
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"first frame processes RGB and IR", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({detection(120)}, {detection(420)});
            warm_up(adapter, frame);
            require(frame.sort_output.size() == 2 && frame.dections_sums[2] == 2,
                    "IR confirmation was delayed by skipping its first frame");
        }},
        {"paired observations produce one output", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({detection()}, {detection(122)}); warm_up(adapter, frame);
            require(frame.sort_output.size() == 1 && frame.dections_sums[2] == 1,
                    "Same target was output twice");
        }},
        {"IR-only frames can confirm a target", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({}, {detection()}); warm_up(adapter, frame);
            require(frame.sort_output.size() == 1, "IR-only target never confirmed");
        }},
        {"empty frames age tracks and clear stale outputs", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({detection()}); warm_up(adapter, frame);
            require(frame.sort_output.size() == 1, "Warm-up did not confirm the target");
            frame.yolo_output.clear(); frame.dections_sums.clear();
            adapter.update(frame);
            require(frame.sort_output.size() == 1, "First missed frame prediction policy changed");
            adapter.update(frame);
            require(frame.sort_output.empty() && frame.dections_sums.size() >= 3 &&
                    frame.dections_sums[2] == 0, "Empty input retained stale output");
        }},
        {"empty input is safe with no count vector", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            output_alo frame; frame.sort_output.push_back(detection()); adapter.update(frame);
            require(frame.sort_output.empty() && frame.dections_sums.size() == 3 &&
                    frame.dections_sums[2] == 0, "Empty count vector was not initialized");
        }},
        {"short count vector is resized", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({detection()}); frame.dections_sums = {1}; warm_up(adapter, frame);
            require(frame.dections_sums.size() >= 3 && frame.sort_output.size() == 1,
                    "Short count vector was unsafe");
        }},
        {"missing counts default to RGB", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({detection()}); frame.dections_sums.clear(); warm_up(adapter, frame);
            require(frame.dections_sums[0] == 1 && frame.dections_sums[1] == 0 &&
                    frame.sort_output.size() == 1, "Missing count fallback changed");
        }},
        {"invalid detections do not prevent empty-frame aging", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({detection()}); warm_up(adapter, frame);
            auto invalid = detection(); invalid.x = std::numeric_limits<float>::quiet_NaN();
            frame.yolo_output = {invalid}; frame.dections_sums = {1, 0};
            adapter.update(frame); adapter.update(frame);
            require(frame.sort_output.empty() && frame.dections_sums[2] == 0,
                    "Rejected detections kept stale outputs alive");
        }},
        {"long absence expires the old identity", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({detection()}); warm_up(adapter, frame);
            const float old_id = frame.sort_output.at(0).id;
            auto empty = input(); for (int i = 0; i < 31; ++i) adapter.update(empty);
            warm_up(adapter, frame);
            require(frame.sort_output.size() == 1 && frame.sort_output[0].id != old_id,
                    "Expired identity survived empty frames");
        }},
        {"unexpected depth type does not read uint16 pixels", [] {
            my_tracker adapter; require(adapter.init(), "Tracker initialization failed");
            auto frame = input({}, {detection()}); frame.imgs.ir_fov_aligned = false;
            frame.imgs.depth = cv::Mat::zeros(480, 640, CV_8UC1);
            warm_up(adapter, frame);
            require(frame.sort_output.size() == 1 && std::isfinite(frame.sort_output[0].w),
                    "Unexpected depth type corrupted tracking");
        }},
        {"uninitialized adapter clears its output safely", [] {
            my_tracker adapter; auto frame = input({detection()});
            frame.sort_output.push_back(detection()); adapter.update(frame);
            require(frame.sort_output.empty() && frame.dections_sums[2] == 0,
                    "Uninitialized adapter retained output");
        }}
    };
    int failures = 0;
    for (const auto& test : tests) {
        try { test.second(); std::cout << "PASS " << test.first << '\n'; }
        catch (const std::exception& error) {
            ++failures; std::cerr << "FAIL " << test.first << " -- " << error.what() << '\n';
        }
    }
    std::cout << "TOTAL " << tests.size() << " FAILED " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
