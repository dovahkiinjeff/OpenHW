#ifndef HW_MODERN_DLAA_CAMERA_H
#define HW_MODERN_DLAA_CAMERA_H

#include "MotionHistory.h"

#include <array>
#include <cmath>

namespace hwmodern::dlaacamera
{

// Match the non-reversed device depth written by the DXR guide shader.
constexpr float nearPlane = 0.05f;
constexpr float farPlane = 500000.0f;
constexpr float degreesToRadians = 0.01745329251994329577f;

using Matrix = std::array<double, 16>;

inline Matrix identity()
{
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

inline Matrix multiply(const Matrix &left, const Matrix &right)
{
    Matrix result = {};
    for (unsigned row = 0; row < 4; ++row)
        for (unsigned col = 0; col < 4; ++col)
            for (unsigned axis = 0; axis < 4; ++axis)
                result[4 * row + col] += left[4 * row + axis] * right[4 * axis + col];
    return result;
}

struct View
{
    Matrix worldToCamera = identity();
    Matrix cameraToWorld = identity();
    Matrix projection = identity();
    Matrix inverseProjection = identity();
    float fovRadians = 0.0f;
    float aspect = 1.0f;
};

inline void setProjection(View &view, float fovDegrees, float aspect)
{
    view.fovRadians = fovDegrees * degreesToRadians;
    view.aspect = aspect;
    const double y = 1.0 / std::tan(static_cast<double>(view.fovRadians) * 0.5);
    const double x = y / aspect;
    const double c = static_cast<double>(farPlane) / (static_cast<double>(farPlane) - nearPlane);
    const double d = -nearPlane * c;
    view.projection = {x, 0, 0, 0, 0, y, 0, 0, 0, 0, c, 1, 0, 0, d, 0};
    view.inverseProjection = {1 / x, 0, 0, 0, 0, 1 / y, 0, 0, 0, 0, 0, 1 / d, 0, 0, 1, -c / d};
}

inline bool readView(View &view, const float worldToView[16], float fovDegrees, float aspect)
{
    if (!worldToView || !std::isfinite(fovDegrees) || fovDegrees <= 0.0f || fovDegrees >= 180.0f ||
        !std::isfinite(aspect) || aspect <= 0.0f)
        return false;

    float viewToWorld[16];
    if (!motionhistory::inverseAffine(worldToView, viewToWorld))
        return false;

    // Game views are column-major with -Z forward. For row vectors they are
    // already laid out as row-major transposes. Flip the view-space Z once.
    for (unsigned row = 0; row < 4; ++row)
        for (unsigned col = 0; col < 4; ++col)
        {
            const unsigned index = 4 * row + col;
            view.worldToCamera[index] = worldToView[index] * (col == 2 ? -1.0 : 1.0);
            view.cameraToWorld[index] = viewToWorld[index] * (row == 2 ? -1.0 : 1.0);
        }

    // Preserve camera translation precision until after taking the frame delta.
    for (unsigned axis = 0; axis < 3; ++axis)
    {
        view.cameraToWorld[12 + axis] = 0.0;
        for (unsigned col = 0; col < 3; ++col)
            view.cameraToWorld[12 + axis] -= view.worldToCamera[12 + col] * view.cameraToWorld[4 * col + axis];
    }
    setProjection(view, fovDegrees, aspect);
    return true;
}

inline Matrix reproject(const View &from, const View &to)
{
    // Use a camera-relative world origin. This avoids mixing absolute world
    // coordinates with the small near plane while composing the matrices.
    Matrix fromWorld = from.cameraToWorld;
    Matrix worldTo = to.worldToCamera;
    for (unsigned col = 0; col < 3; ++col)
    {
        fromWorld[12 + col] -= to.cameraToWorld[12 + col];
        worldTo[12 + col] = 0.0;
    }
    const Matrix viewToView = multiply(fromWorld, worldTo);
    return multiply(multiply(from.inverseProjection, viewToView), to.projection);
}

}

#endif
