// imgui_user.h — project-specific ImGui widgets (Curve editor / evaluator).
// Originally shipped as imgui_user.inl for ImGui 1.47; rewritten against the
// public ImGui 1.9x API (no internal headers or window struct access).
#pragma once
#include "imgui.h"

namespace ImGui
{
	// Interactive piecewise-linear curve editor. points[] holds up to maxpoints
	// control points in [0..1]x[0..1]; a point with x < 0 terminates the list.
	// Returns non-zero when the curve was modified this frame.
	IMGUI_API int Curve(const char* label, const ImVec2& size, int maxpoints, ImVec2* points);

	// Evaluates a Curve() point list at p. Used by CurveModifier::process(),
	// so the arithmetic here must stay bit-identical to the original 1.47
	// implementation.
	IMGUI_API float CurveValue(float p, int maxpoints, const ImVec2* points);
}
