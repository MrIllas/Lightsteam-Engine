#pragma once

#include "../../Graphics.h"

namespace Graphics
{
	// Sampleable forward color and unbiased depth for the current display camera.
	Handle BeginEyeCapture(int width, int height);
	void EndEyeCapture();

	Handle PreviousProbe();
	Handle BeginProbe(int width, int height);
	void EndProbe();
}
