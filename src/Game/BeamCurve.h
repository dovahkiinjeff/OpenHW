#ifndef OPENHW_BEAM_CURVE_H
#define OPENHW_BEAM_CURVE_H

#include <math.h>
#include "Vector.h"

typedef struct BeamCurve
{
    real32 bend;              /* Sideways deflection as a fraction of the beam span. */
    real32 angle;             /* Radians along the entire span. */
    real32 lengthToWidth;     /* Converts longitudinal distances into mesh-width units. */
} BeamCurve;

static inline void beamCurveWarp(vector *position, const BeamCurve *curve)
{
    const real32 t = position->z;
    if (t > 0.0f && t < 1.0f)
    {
        const real32 pi = 3.14159265358979323846f;
        /* Moving a wide cross-section along Z can invert it on the inside
           of a tight bend. Shift it sideways while keeping the width and
           longitudinal position of the animated ribbon. */
        position->x += curve->lengthToWidth * curve->bend *
                       sinf(pi * t) * sinf(curve->angle * t);
    }
}

#endif
