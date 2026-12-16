#ifndef TRACKER_H
#define TRACKER_H
#include <vector>
#include "kalmanfilter.h"
#include "track.h"
#include "model.h"

class NearNeighborDisMetric;

class tracker
{
public:
    // Kept for source compatibility. The geometry baseline never queries it.
    NearNeighborDisMetric* metric;
    float max_iou_distance;
    int max_age;
    int n_init;
    KalmanFilter* kf;
    int _next_idx;
    bool is_first;
    std::vector<Track> tracks;

    // Legacy appearance arguments are accepted but do not affect association.
    tracker(float max_cosine_distance, int nn_budget,
            float max_iou_distance = 0.7f, int max_age = 30, int n_init = 3,
            float motion_weight = 0.5f, float max_geometry_distance = 0.7f,
            float cross_source_iou = 0.5f, float cross_source_margin = 0.1f);
    ~tracker();
    tracker(const tracker&) = delete;
    tracker& operator=(const tracker&) = delete;

    void predict();
    void update(const DETECTIONS& detections, int source);
    void update2();
    typedef DYNAMICM (tracker::*GATED_METRIC_FUNC)(
        std::vector<Track>& tracks, const DETECTIONS& dets,
        const std::vector<int>& track_indices,
        const std::vector<int>& detection_indices);

    DYNAMICM gated_matric(std::vector<Track>& tracks, const DETECTIONS& dets,
                         const std::vector<int>& track_indices,
                         const std::vector<int>& detection_indices);
    DYNAMICM iou_cost(std::vector<Track>& tracks, const DETECTIONS& dets,
                     const std::vector<int>& track_indices,
                     const std::vector<int>& detection_indices);
    Eigen::VectorXf iou(DETECTBOX& bbox, DETECTBOXSS& candidates);

private:
    void _match(const DETECTIONS& detections, int source, TRACHER_MATCHD& res);
    void _initiate_track(const DETECTION_ROW& detection, int source);
    void _create_pending_tracks();
    float _motion_weight;
    float _max_geometry_distance;
    float _cross_source_iou;
    float _cross_source_margin;
    bool _frame_open;
    int _sources_processed;
    DETECTIONS _pending_rgb;
    DETECTIONS _pending_ir;
};
#endif // TRACKER_H
