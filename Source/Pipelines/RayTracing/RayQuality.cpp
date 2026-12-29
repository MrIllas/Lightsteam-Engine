#include "RayQuality.h"

#include <cmath>
#include <stdexcept>

void RayQuality::Validate() const
{
	if (raySamples < 1 || raySamples > 8 || !std::isfinite(rayDistance) || rayDistance < .1f || rayDistance > 10000 ||
		!std::isfinite(raySunAngle) || raySunAngle < 0 || raySunAngle > 30)
		throw std::runtime_error("Invalid ray-tracing quality settings.");
}
