#include "track.h"

Track::Track(KAL_MEAN& mean, KAL_COVA& covariance, int track_id,
             int n_init, int max_age, const FEATURE& /*feature*/,
             float cls, float conf, int source)
    : time_since_update(0), track_id(track_id), features(0, k_feature_dim),
      mean(mean), covariance(covariance), cls(cls), conf(conf), hits(1), age(1),
      _n_init(n_init), _max_age(max_age),
      state(n_init <= 1 ? Confirmed : Tentative), is_match(source),
      _created_this_frame(true)
{
}

void Track::predit(KalmanFilter* kf)
{
    is_match = 0;
    _created_this_frame = false;
    kf->predict(mean, covariance);
    ++age;
    ++time_since_update;
}

void Track::update(KalmanFilter* kf, const DETECTION_ROW& detection, int source)
{
    const KAL_DATA corrected = kf->update(mean, covariance, detection.to_xyah());
    mean = corrected.first;
    covariance = corrected.second;
    cls = detection.cls;
    conf = detection.conf;
    is_match |= source;
    // Defer recency and hit accounting until both sources have been processed.
}

void Track::finish_frame()
{
    if (is_match != 0) {
        if (!_created_this_frame) ++hits;
        time_since_update = 0;
        if (state == Tentative && hits >= _n_init) state = Confirmed;
    } else {
        mark_missed();
    }
    _created_this_frame = false;
}

void Track::mark_missed()
{
    if (state == Tentative || time_since_update > _max_age) state = Deleted;
}

bool Track::is_confirmed() const { return state == Confirmed; }
bool Track::is_deleted() const { return state == Deleted; }
bool Track::is_tentative() const { return state == Tentative; }

DETECTBOX Track::to_tlwh() const
{
    DETECTBOX box = mean.leftCols(4);
    box(2) *= box(3);
    box.leftCols(2) -= box.rightCols(2) / 2.0f;
    return box;
}
