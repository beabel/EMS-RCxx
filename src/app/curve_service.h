/**
 * @file curve_service.h
 * Vorschlag der lernenden Heizkurve für Display und Weboberfläche.
 */
#pragma once

#include "HeatCurveLearner.h"

namespace app {

class CurveService {
  public:
    virtual ~CurveService()              = default;
    virtual core::CurveAdvice advice() = 0; ///< Kopie, aus jedem Task erlaubt
};

} // namespace app
