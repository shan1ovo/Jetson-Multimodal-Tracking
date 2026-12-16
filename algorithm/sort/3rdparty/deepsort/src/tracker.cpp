#include "tracker.h"
#include "nn_matching.h"
#include "linear_assignment.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
bool valid_detection(const DETECTION_ROW& detection)
{
    return detection.tlwh.allFinite() && detection.tlwh(2) >= 1.0f &&
           detection.tlwh(3) >= 1.0f && detection.to_xyah().allFinite() &&
           std::isfinite(detection.cls) && std::isfinite(detection.conf) &&
           std::isfinite(detection.confidence);
}

float box_iou(const DETECTBOX& a, const DETECTBOX& b)
{
    if (!a.allFinite() || !b.allFinite() || a(2) <= 0.0f || a(3) <= 0.0f ||
        b(2) <= 0.0f || b(3) <= 0.0f) return 0.0f;
    const double width = std::max(0.0, std::min(double(a(0)) + a(2), double(b(0)) + b(2)) -
                                      std::max(double(a(0)), double(b(0))));
    const double height = std::max(0.0, std::min(double(a(1)) + a(3), double(b(1)) + b(3)) -
                                       std::max(double(a(1)), double(b(1))));
    const double intersection = width * height;
    const double total = double(a(2)) * a(3) + double(b(2)) * b(3) - intersection;
    return total > 0.0 ? static_cast<float>(intersection / total) : 0.0f;
}
}

tracker::tracker(float max_cosine_distance, int nn_budget,
                 float max_iou_distance, int max_age, int n_init,
                 float motion_weight, float max_geometry_distance,
                 float cross_source_iou, float cross_source_margin)
    : metric(nullptr), max_iou_distance(max_iou_distance), max_age(max_age),
      n_init(n_init), kf(nullptr), _next_idx(1), is_first(true),
      _motion_weight(motion_weight), _max_geometry_distance(max_geometry_distance),
      _cross_source_iou(cross_source_iou), _cross_source_margin(cross_source_margin),
      _frame_open(false), _sources_processed(0)
{
    if (max_age < 0 || n_init < 1 ||
        !std::isfinite(max_iou_distance) || max_iou_distance < 0.0f || max_iou_distance > 1.0f ||
        !std::isfinite(motion_weight) || motion_weight < 0.0f || motion_weight > 1.0f ||
        !std::isfinite(max_geometry_distance) || max_geometry_distance < 0.0f || max_geometry_distance > 1.0f ||
        !std::isfinite(cross_source_iou) || cross_source_iou <= 0.0f || cross_source_iou > 1.0f ||
        !std::isfinite(cross_source_margin) || cross_source_margin < 0.0f || cross_source_margin > 1.0f)
        throw std::invalid_argument("Invalid geometry tracker parameters");
    // This object stays empty. No appearance distances or dummy galleries are used.
    metric = new NearNeighborDisMetric(NearNeighborDisMetric::cosine,
                                      max_cosine_distance, nn_budget);
    try { kf = new KalmanFilter(); }
    catch (...) { delete metric; throw; }
}

tracker::~tracker()
{
    delete metric;
    delete kf;
}

void tracker::predict()
{
    if (_frame_open) throw std::logic_error("Finish the current tracking frame before predicting again");
    _frame_open = true;
    _sources_processed = 0;
    _pending_rgb.clear();
    _pending_ir.clear();
    for (Track& track : tracks) track.predit(kf);
}

void tracker::update(const DETECTIONS& detections, int source)
{
    if (source != SOURCE_RGB && source != SOURCE_IR)
        throw std::invalid_argument("Unknown detection source");
    if (!_frame_open) predict();
    if ((_sources_processed & source) != 0)
        throw std::logic_error("A source may be associated only once per frame");
    _sources_processed |= source;

    DETECTIONS valid;
    valid.reserve(detections.size());
    for (const DETECTION_ROW& input : detections) {
        if (!valid_detection(input)) continue;
        valid.push_back(input);
        valid.back().source = source;
    }
    TRACHER_MATCHD result;
    _match(valid, source, result);
    for (const MATCH_DATA& match : result.matches)
        tracks[match.first].update(kf, valid[match.second], source);

    DETECTIONS& pending = source == SOURCE_RGB ? _pending_rgb : _pending_ir;
    for (int index : result.unmatched_detections) pending.push_back(valid[index]);
}

void tracker::update2()
{
    if (!_frame_open) return;
    _create_pending_tracks();
    for (Track& track : tracks) track.finish_frame();
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(),
                 [](const Track& track) { return track.is_deleted(); }), tracks.end());
    if (!tracks.empty()) is_first = false;
    _pending_rgb.clear();
    _pending_ir.clear();
    _frame_open = false;
}

void tracker::_match(const DETECTIONS& detections, int source, TRACHER_MATCHD& result)
{
    std::vector<int> confirmed;
    std::vector<int> tentative;
    for (int i = 0; i < static_cast<int>(tracks.size()); ++i) {
        if (tracks[i].is_deleted() || (tracks[i].is_match & source) != 0) continue;
        (tracks[i].is_confirmed() ? confirmed : tentative).push_back(i);
    }
    TRACHER_MATCHD motion = linear_assignment::getInstance()->matching_cascade(
        this, &tracker::gated_matric, _max_geometry_distance,
        std::max(1, max_age + 1), tracks, detections, confirmed);

    std::vector<int> iou_candidates = tentative;
    std::vector<int> older_unmatched;
    for (int index : motion.unmatched_tracks) {
        // A track recovered by the other source is current within this frame.
        if (tracks[index].time_since_update == 1 || tracks[index].is_match != 0)
            iou_candidates.push_back(index);
        else older_unmatched.push_back(index);
    }
    TRACHER_MATCHD overlap = linear_assignment::getInstance()->min_cost_matching(
        this, &tracker::iou_cost, max_iou_distance, tracks, detections,
        iou_candidates, motion.unmatched_detections);
    result.matches = motion.matches;
    result.matches.insert(result.matches.end(), overlap.matches.begin(), overlap.matches.end());
    result.unmatched_tracks = older_unmatched;
    result.unmatched_tracks.insert(result.unmatched_tracks.end(),
                                   overlap.unmatched_tracks.begin(), overlap.unmatched_tracks.end());
    result.unmatched_detections = overlap.unmatched_detections;
}

void tracker::_initiate_track(const DETECTION_ROW& detection, int source)
{
    KAL_DATA initial = kf->initiate(detection.to_xyah());
    tracks.emplace_back(initial.first, initial.second, _next_idx++, n_init, max_age,
                        detection.feature, detection.cls, detection.conf, source);
}

void tracker::_create_pending_tracks()
{
    const int rgb_count = static_cast<int>(_pending_rgb.size());
    const int ir_count = static_cast<int>(_pending_ir.size());
    std::vector<int> rgb_best(rgb_count, -1), ir_best(ir_count, -1);
    std::vector<float> rgb_score(rgb_count, 0.0f), rgb_second(rgb_count, 0.0f);
    std::vector<float> ir_score(ir_count, 0.0f), ir_second(ir_count, 0.0f);
    std::vector<DETECTBOX> ir_measurements;
    for (const DETECTION_ROW& detection : _pending_ir)
        ir_measurements.push_back(detection.to_xyah());
    const float gate = static_cast<float>(KalmanFilter::chi2inv95[4]);
    for (int i = 0; i < rgb_count && ir_count > 0; ++i) {
        KAL_DATA initial = kf->initiate(_pending_rgb[i].to_xyah());
        const auto distance = kf->gating_distance(initial.first, initial.second, ir_measurements);
        for (int j = 0; j < ir_count; ++j) {
            if (_pending_rgb[i].cls != _pending_ir[j].cls ||
                !std::isfinite(distance(j)) || distance(j) > gate) continue;
            const float score = box_iou(_pending_rgb[i].tlwh, _pending_ir[j].tlwh);
            if (score > rgb_score[i]) {
                rgb_second[i] = rgb_score[i]; rgb_score[i] = score; rgb_best[i] = j;
            } else rgb_second[i] = std::max(rgb_second[i], score);
            if (score > ir_score[j]) {
                ir_second[j] = ir_score[j]; ir_score[j] = score; ir_best[j] = i;
            } else ir_second[j] = std::max(ir_second[j], score);
        }
    }
    std::vector<bool> used_ir(ir_count, false);
    for (int i = 0; i < rgb_count; ++i) {
        _initiate_track(_pending_rgb[i], SOURCE_RGB);
        const int j = rgb_best[i];
        // Merge only mutually best, sufficiently separated candidates.
        if (j >= 0 && ir_best[j] == i && rgb_score[i] >= _cross_source_iou &&
            rgb_score[i] - rgb_second[i] + 1e-6f >= _cross_source_margin &&
            ir_score[j] - ir_second[j] + 1e-6f >= _cross_source_margin) {
            tracks.back().update(kf, _pending_ir[j], SOURCE_IR);
            used_ir[j] = true;
        }
    }
    for (int j = 0; j < ir_count; ++j)
        if (!used_ir[j]) _initiate_track(_pending_ir[j], SOURCE_IR);
}

DYNAMICM tracker::gated_matric(std::vector<Track>& current_tracks,
                              const DETECTIONS& detections,
                              const std::vector<int>& track_indices,
                              const std::vector<int>& detection_indices)
{
    DYNAMICM cost = DYNAMICM::Constant(track_indices.size(), detection_indices.size(), INFTY_COST);
    std::vector<DETECTBOX> measurements;
    for (int index : detection_indices) measurements.push_back(detections[index].to_xyah());
    const float gate = static_cast<float>(KalmanFilter::chi2inv95[4]);
    for (int row = 0; row < static_cast<int>(track_indices.size()); ++row) {
        const Track& track = current_tracks[track_indices[row]];
        if (!track.mean.allFinite() || !track.covariance.allFinite()) continue;
        const auto distance = kf->gating_distance(track.mean, track.covariance, measurements);
        const DETECTBOX predicted = track.to_tlwh();
        for (int col = 0; col < static_cast<int>(detection_indices.size()); ++col) {
            const DETECTION_ROW& detection = detections[detection_indices[col]];
            if (track.cls != detection.cls || !std::isfinite(distance(col)) ||
                distance(col) < 0.0f || distance(col) > gate) continue;
            const float motion_cost = distance(col) / gate;
            const float overlap_cost = 1.0f - box_iou(predicted, detection.tlwh);
            cost(row, col) = _motion_weight * motion_cost + (1.0f - _motion_weight) * overlap_cost;
        }
    }
    return cost;
}

DYNAMICM tracker::iou_cost(std::vector<Track>& current_tracks,
                          const DETECTIONS& detections,
                          const std::vector<int>& track_indices,
                          const std::vector<int>& detection_indices)
{
    DYNAMICM cost = DYNAMICM::Constant(track_indices.size(), detection_indices.size(), INFTY_COST);
    for (int row = 0; row < static_cast<int>(track_indices.size()); ++row) {
        const Track& track = current_tracks[track_indices[row]];
        if ((track.time_since_update > 1 && track.is_match == 0) ||
            !track.mean.allFinite() || !track.covariance.allFinite()) continue;
        const DETECTBOX predicted = track.to_tlwh();
        for (int col = 0; col < static_cast<int>(detection_indices.size()); ++col) {
            const DETECTION_ROW& detection = detections[detection_indices[col]];
            if (track.cls == detection.cls)
                cost(row, col) = 1.0f - box_iou(predicted, detection.tlwh);
        }
    }
    return cost;
}

Eigen::VectorXf tracker::iou(DETECTBOX& bbox, DETECTBOXSS& candidates)
{
    Eigen::VectorXf overlap(candidates.rows());
    for (int i = 0; i < candidates.rows(); ++i) overlap(i) = box_iou(bbox, candidates.row(i));
    return overlap;
}
