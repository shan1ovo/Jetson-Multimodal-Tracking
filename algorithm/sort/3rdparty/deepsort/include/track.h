#ifndef TRACK_H
#define TRACK_H

#include "dataType.h"
#include "kalmanfilter.h"
#include "model.h"

class Track
{
public:
    enum TrackState { Tentative = 1, Confirmed, Deleted };
    Track(KAL_MEAN& mean, KAL_COVA& covariance, int track_id,
          int n_init, int max_age, const FEATURE& feature,
          float cls, float conf, int source);
    void predit(KalmanFilter* kf);
    void update(KalmanFilter* kf, const DETECTION_ROW& detection,
                int source = SOURCE_RGB);
    void finish_frame();
    void mark_missed();
    bool is_confirmed() const;
    bool is_deleted() const;
    bool is_tentative() const;
    DETECTBOX to_tlwh() const;

    int time_since_update;
    int track_id;
    // Empty in the geometry baseline. No placeholder feature accumulation.
    FEATURESS features;
    KAL_MEAN mean;
    KAL_COVA covariance;
    float cls;
    float conf;
    int hits; // Number of frames with observations, including the creation frame.
    int age;
    int _n_init;
    int _max_age;
    TrackState state;
    // Per-frame source mask. 0 = no hit, 1 = RGB, 2 = IR, 3 = both.
    int is_match;

private:
    bool _created_this_frame;
};
#endif // TRACK_H
