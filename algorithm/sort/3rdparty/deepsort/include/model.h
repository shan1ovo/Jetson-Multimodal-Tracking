#ifndef MODEL_H
#define MODEL_H
#include "dataType.h"

enum DetectionSource { SOURCE_RGB = 1, SOURCE_IR = 2 };

class DETECTION_ROW
{
public:
    DETECTBOX tlwh = DETECTBOX::Zero();
    float confidence = 0.0f;
    // Retained for model compatibility. Geometry tracking does not use features.
    FEATURE feature = FEATURE::Zero();
    DETECTBOX to_xyah() const;
    DETECTBOX to_tlbr() const;
    float cls = 0.0f;
    float conf = 0.0f;
    int sum = 0;
    int source = 0;
};

typedef std::vector<DETECTION_ROW> DETECTIONS;
#endif // MODEL_H
