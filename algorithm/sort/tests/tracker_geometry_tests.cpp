#include "tracker.h"
#include "linear_assignment.h"
#include <algorithm>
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
DETECTION_ROW detection(float x = 100.0f, float y = 100.0f,
                        float width = 40.0f, float height = 100.0f, float cls = 0.0f)
{
    DETECTION_ROW result;
    result.tlwh << x, y, width, height;
    result.cls = cls;
    result.conf = result.confidence = 0.9f;
    return result;
}
void frame(tracker& value, const DETECTIONS& rgb = {}, const DETECTIONS& ir = {})
{
    value.predict();
    value.update(rgb, SOURCE_RGB);
    value.update(ir, SOURCE_IR);
    value.update2();
}
void one_source(int source)
{
    tracker value(0.2f, 100);
    for (int index = 1; index <= 4; ++index) {
        frame(value, source == SOURCE_RGB ? DETECTIONS{detection()} : DETECTIONS{},
                     source == SOURCE_IR ? DETECTIONS{detection()} : DETECTIONS{});
        require(value.tracks.size() == 1, "Single-source track disappeared");
        const Track& track = value.tracks.front();
        require(track.track_id == 1 && track.hits == index && track.age == index,
                "Frame accounting is inconsistent");
        require(track.is_confirmed() == (index >= 3), "Incorrect confirmation frame");
        require(track.is_match == source && track.time_since_update == 0,
                "Incorrect source or recency");
        require(track.features.rows() == 0, "Geometry track cached features");
    }
}
}

int main()
{
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"RGB-only lifecycle", [] { one_source(SOURCE_RGB); }},
        {"IR-only lifecycle", [] { one_source(SOURCE_IR); }},
        {"paired birth and one hit per frame", [] {
            tracker value(0.2f, 100);
            frame(value, {detection()}, {detection(102)});
            require(value.tracks.size() == 1 && value.tracks[0].hits == 1,
                    "Paired birth duplicated the track or hit");
            require(value.tracks[0].is_match == 3, "Birth ignored one source");
            frame(value, {detection()}, {detection(102)});
            require(value.tracks.size() == 1 && value.tracks[0].hits == 2,
                    "Two sensors counted as two frames");
            require(value.tracks[0].is_tentative(), "Track confirmed too early");
            frame(value, {detection()}, {detection(102)});
            require(value.tracks[0].hits == 3 && value.tracks[0].is_confirmed(),
                    "Track did not confirm on the third observed frame");
        }},
        {"birth is independent of source call order", [] {
            tracker value(0.2f, 100);
            value.predict(); value.update({detection(102)}, SOURCE_IR);
            value.update({detection()}, SOURCE_RGB); value.update2();
            require(value.tracks.size() == 1 && value.tracks[0].hits == 1 &&
                    value.tracks[0].is_match == 3, "Reversed sources duplicated birth");
        }},
        {"both observations correct the same existing track", [] {
            tracker value(0.2f, 100, 0.7f, 30, 1);
            frame(value, {detection()});
            value.predict(); value.update({detection()}, SOURCE_RGB);
            const float after_rgb = value.tracks[0].covariance.trace();
            value.update({detection(101)}, SOURCE_IR);
            require(value.tracks[0].is_match == 3, "IR correction was skipped");
            require(value.tracks[0].covariance.trace() < after_rgb,
                    "Second observation did not update covariance");
            value.update2();
            require(value.tracks.size() == 1 && value.tracks[0].hits == 2,
                    "Existing track was duplicated");
        }},
        {"IR track later receives RGB", [] {
            tracker value(0.2f, 100);
            frame(value, {}, {detection()}); frame(value, {}, {detection()});
            frame(value, {detection(101)}, {detection()});
            require(value.tracks.size() == 1 && value.tracks[0].track_id == 1 &&
                    value.tracks[0].is_confirmed(), "Source transition changed identity");
        }},
        {"confirmed track expires across empty frames", [] {
            tracker value(0.2f, 100, 0.7f, 2, 1);
            frame(value, {detection()});
            for (int miss = 1; miss <= 2; ++miss) {
                frame(value);
                require(value.tracks.size() == 1 && value.tracks[0].time_since_update == miss &&
                        value.tracks[0].age == miss + 1, "Empty frame did not age the track");
            }
            frame(value); require(value.tracks.empty(), "Expired track survived");
        }},
        {"tentative track is deleted after a miss", [] {
            tracker value(0.2f, 100); frame(value, {detection()}); frame(value);
            require(value.tracks.empty(), "Tentative miss was ignored");
        }},
        {"n_init one confirms a new track", [] {
            tracker value(0.2f, 100, 0.7f, 30, 1); frame(value, {detection()});
            require(value.tracks.size() == 1 && value.tracks[0].is_confirmed() &&
                    value.tracks[0].hits == 1, "n_init=1 was not respected");
        }},
        {"detection indices cannot change lifecycle", [] {
            tracker value(0.2f, 100);
            DETECTIONS input{detection(20), detection(200), detection(380), detection(560)};
            frame(value, input); require(value.tracks.size() == 4, "Birth depends on detection index");
            std::reverse(input.begin(), input.end()); frame(value, input);
            require(value.tracks.size() == 4, "Input order duplicated tracks");
            for (int i = 0; i < 4; ++i) {
                require(value.tracks[i].track_id == i + 1 && value.tracks[i].hits == 2 &&
                        std::abs(value.tracks[i].to_tlwh()(0) - (20.0f + 180.0f * i)) < 0.1f,
                        "Input order changed identity or accounting");
            }
        }},
        {"features do not influence geometry association", [] {
            tracker value(0.2f, 100, 0.7f, 30, 1);
            auto input = detection();
            input.feature.setConstant(std::numeric_limits<float>::quiet_NaN());
            frame(value, {input}); frame(value, {input}, {input});
            require(value.tracks.size() == 1 && value.tracks[0].features.rows() == 0 &&
                    value.tracks[0].mean.allFinite(), "Unused features polluted the baseline");
        }},
        {"recovery after multiple missed frames", [] {
            tracker value(0.2f, 100, 0.7f, 5, 1); frame(value, {detection()});
            frame(value); frame(value); frame(value);
            frame(value, {detection()}, {detection(101)});
            require(value.tracks.size() == 1 && value.tracks[0].track_id == 1 &&
                    value.tracks[0].hits == 2 && value.tracks[0].is_match == 3,
                    "Older confirmed track could not recover with both sources");
        }},
        {"geometry cost discriminates candidate positions", [] {
            tracker value(0.2f, 100, 0.7f, 30, 1);
            frame(value, {detection(100), detection(150)}); value.predict();
            const DETECTIONS input{detection(101), detection(149)};
            const DYNAMICM cost = value.gated_matric(value.tracks, input, {0, 1}, {0, 1});
            require(cost(0, 0) < cost(0, 1) && cost(1, 1) < cost(1, 0),
                    "Geometry costs are not discriminative");
            value.update(input, SOURCE_RGB); value.update2();
        }},
        {"different classes cannot match", [] {
            tracker value(0.2f, 100, 0.7f, 30, 1); frame(value, {detection()});
            frame(value, {detection(100, 100, 40, 100, 1)});
            require(value.tracks.size() == 2 && value.tracks[0].cls == 0 &&
                    value.tracks[1].cls == 1, "Different classes shared an identity");
        }},
        {"separated RGB and IR births remain separate", [] {
            tracker value(0.2f, 100); frame(value, {detection(20)}, {detection(400)});
            require(value.tracks.size() == 2 && value.tracks[0].is_match == SOURCE_RGB &&
                    value.tracks[1].is_match == SOURCE_IR, "Distinct births were merged");
        }},
        {"ambiguous cross-source births are not forced together", [] {
            tracker value(0.2f, 100);
            frame(value, {detection(100), detection(104)}, {detection(102)});
            require(value.tracks.size() == 3, "Ambiguous observations were force-merged");
        }},
        {"one paired birth plus an IR-only birth", [] {
            tracker value(0.2f, 100);
            frame(value, {detection(100)}, {detection(101), detection(400)});
            require(value.tracks.size() == 2 && value.tracks[0].is_match == 3 &&
                    value.tracks[1].is_match == SOURCE_IR, "Cross-source pairing is not one-to-one");
        }},
        {"invalid detections are rejected", [] {
            tracker value(0.2f, 100);
            auto nan = detection(); nan.tlwh(0) = std::numeric_limits<float>::quiet_NaN();
            auto zero = detection(); zero.tlwh(2) = 0;
            auto inf = detection(); inf.conf = std::numeric_limits<float>::infinity();
            frame(value, {nan, zero, inf, detection()});
            require(value.tracks.size() == 1 && value.tracks[0].mean.allFinite(),
                    "Invalid detections reached the filter");
        }},
        {"long run does not accumulate placeholder features", [] {
            tracker value(0.2f, 100, 0.7f, 5, 1);
            for (int i = 0; i < 500; ++i) {
                frame(value, {detection(100 + i * 0.5f)}, {detection(101 + i * 0.5f)});
                require(value.tracks.size() == 1 && value.tracks[0].hits == i + 1 &&
                        value.tracks[0].features.rows() == 0 &&
                        value.tracks[0].mean.allFinite() && value.tracks[0].covariance.allFinite(),
                        "Long-run state or memory invariant failed");
            }
        }},
        {"frame finalization is idempotent", [] {
            tracker value(0.2f, 100); frame(value, {detection()}); value.update2();
            require(value.tracks.size() == 1 && value.tracks[0].hits == 1,
                    "Repeated finalization changed accounting");
        }},
        {"duplicate prediction and source calls are rejected", [] {
            tracker value(0.2f, 100); value.predict();
            bool rejected_prediction = false;
            try { value.predict(); } catch (const std::logic_error&) { rejected_prediction = true; }
            value.update({detection()}, SOURCE_RGB);
            bool rejected_source = false;
            try { value.update({detection()}, SOURCE_RGB); }
            catch (const std::logic_error&) { rejected_source = true; }
            value.update2();
            require(rejected_prediction && rejected_source && value.tracks[0].hits == 1,
                    "Duplicate per-frame operations were accepted");
        }},
        {"Mahalanobis distance agrees with covariance solve", [] {
            KalmanFilter filter;
            const DETECTBOX measurement = detection().to_xyah();
            KAL_DATA initial = filter.initiate(measurement);
            initial.second(0, 1) = initial.second(1, 0) = 30.0f;
            DETECTBOX observed = measurement; observed(0) += 5; observed(1) += 3;
            const KAL_HDATA projected = filter.project(initial.first, initial.second);
            const Eigen::Vector4f residual = (observed - projected.first).transpose();
            const float expected = residual.dot(projected.second.ldlt().solve(residual));
            const auto actual = filter.gating_distance(initial.first, initial.second, {observed});
            require(std::abs(actual(0) - expected) < 1e-5f, "Incorrect Cholesky solve direction");
            const auto xy = filter.gating_distance(initial.first, initial.second, {observed}, true);
            require(std::abs(xy(0) - expected) < 1e-5f, "Position-only gate is incorrect");
            require(filter.gating_distance(initial.first, initial.second, {}).size() == 0,
                    "Empty measurements returned non-empty distances");
            initial.second = -KAL_COVA::Identity() * 1000.0f;
            const auto invalid = filter.gating_distance(initial.first, initial.second, {observed});
            require(std::isinf(invalid(0)), "Invalid covariance was accepted");
        }},
        {"cascade respects explicit detection subsets", [] {
            tracker value(0.2f, 100, 0.7f, 30, 1);
            frame(value, {detection(100), detection(400)}); value.predict();
            const DETECTIONS input{detection(100), detection(400)};
            std::vector<int> indices{0, 1};
            const auto result = linear_assignment::getInstance()->matching_cascade(
                &value, &tracker::gated_matric, 0.7f, 30, value.tracks, input, indices, {1});
            require(result.matches.size() == 1 && result.matches[0].second == 1,
                    "Cascade appended detections outside its requested subset");
            value.update2();
        }},
        {"latest observation refreshes confidence", [] {
            tracker value(0.2f, 100); frame(value, {detection()});
            auto observed = detection(); observed.conf = observed.confidence = 0.75f;
            frame(value, {observed});
            require(std::abs(value.tracks[0].conf - 0.75f) < 1e-6f, "Confidence was never refreshed");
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
