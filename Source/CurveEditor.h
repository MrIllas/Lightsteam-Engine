#pragma once
#include "ScriptRuntime.h"

// Edits an AnimationCurve in the form that scenes store: Keys, PreWrapMode and PostWrapMode.
namespace CurveEditor
{
	using Scripts::Json;

	// Draws a preview that opens the editor. Returns true when it changed the value, which can be null.
	bool Field(const char* label, const Json& shape, Json& value);
}
