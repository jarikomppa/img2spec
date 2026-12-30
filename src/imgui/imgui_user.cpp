// imgui_user.cpp — project-specific ImGui widgets (Curve editor / evaluator).
#include "imgui.h"
#include "imgui_user.h"
#include <math.h>

namespace ImGui
{
	float CurveValue(float p, int maxpoints, const ImVec2* points)
	{
		if (maxpoints < 2 || points == 0)
			return 0;
		if (p < 0) return points[0].y;

		int left = 0;
		while (left < maxpoints && points[left].x < p && points[left].x != -1) left++;
		if (left) left--;

		if (left == maxpoints - 1)
			return points[maxpoints - 1].y;

		float d = (p - points[left].x) / (points[left + 1].x - points[left].x);

		return points[left].y + (points[left + 1].y - points[left].y) * d;
	}

	int Curve(const char* label, const ImVec2& size, int maxpoints, ImVec2* points)
	{
		int modified = 0;
		int i;
		if (maxpoints < 2 || points == 0)
			return 0;

		if (points[0].x < 0)
		{
			points[0].x = 0;
			points[0].y = 0;
			points[1].x = 1;
			points[1].y = 1;
			if (maxpoints > 2)
				points[2].x = -1;
		}

		ImGuiIO& io = ImGui::GetIO();
		const ImGuiStyle& style = ImGui::GetStyle();

		// Reserve the widget rect and provide click/drag bookkeeping.
		ImGui::InvisibleButton(label, size);
		ImVec2 bbMin = ImGui::GetItemRectMin();
		ImVec2 bbMax = ImGui::GetItemRectMax();
		bool hovered = ImGui::IsItemHovered();
		ImDrawList* dl = ImGui::GetWindowDrawList();

		int max = 0;
		while (max < maxpoints && points[max].x >= 0) max++;

		// Remove points that collapsed onto each other in x/a.
		int kill = 0;
		do
		{
			if (kill)
			{
				modified = 1;
				for (i = kill + 1; i < max; i++)
				{
					points[i - 1] = points[i];
				}
				max--;
				points[max].x = -1;
				kill = 0;
			}

			for (i = 1; i < max - 1; i++)
			{
				if (fabs(points[i].x - points[i - 1].x) < 1 / 128.0)
				{
					kill = i;
				}
			}
		}
		while (kill);

		dl->AddRectFilled(bbMin, bbMax, ImGui::GetColorU32(ImGuiCol_FrameBg), style.FrameRounding);
		dl->AddRect(bbMin, bbMax, ImGui::GetColorU32(ImGuiCol_Border), style.FrameRounding);

		float ht = bbMax.y - bbMin.y;
		float wd = bbMax.x - bbMin.x;

		if (hovered)
		{
			if (io.MouseDown[0])
			{
				modified = 1;
				ImVec2 pos;
				pos.x = (io.MousePos.x - bbMin.x) / (bbMax.x - bbMin.x);
				pos.y = 1.0f - (io.MousePos.y - bbMin.y) / (bbMax.y - bbMin.y);

				int left = 0;
				while (left < max && points[left].x < pos.x) left++;
				if (left) left--;

				float p1dx = points[left].x - pos.x;
				float p1dy = points[left].y - pos.y;
				float p1d = sqrtf(p1dx * p1dx + p1dy * p1dy);
				float p2dx = points[left + 1].x - pos.x;
				float p2dy = points[left + 1].y - pos.y;
				float p2d = sqrtf(p2dx * p2dx + p2dy * p2dy);
				int sel = -1;
				if (p1d < (1 / 16.0)) sel = left;
				if (p2d < (1 / 16.0)) sel = left + 1;

				if (sel != -1)
				{
					points[sel] = pos;
				}
				else
				{
					if (max < maxpoints)
					{
						max++;
						for (i = max; i > left; i--)
						{
							points[i] = points[i - 1];
						}
						points[left + 1] = pos;
					}
					if (max < maxpoints)
						points[max].x = -1;
				}

				// snap first/last to min/max
				points[0].x = 0;
				points[max - 1].x = 1;
			}
		}

		// bg grid
		ImU32 gridCol = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		dl->AddLine(ImVec2(bbMin.x, bbMin.y + ht / 2), ImVec2(bbMax.x, bbMin.y + ht / 2), gridCol, 3);
		dl->AddLine(ImVec2(bbMin.x, bbMin.y + ht / 4), ImVec2(bbMax.x, bbMin.y + ht / 4), gridCol);
		dl->AddLine(ImVec2(bbMin.x, bbMin.y + ht / 4 * 3), ImVec2(bbMax.x, bbMin.y + ht / 4 * 3), gridCol);
		for (i = 0; i < 9; i++)
		{
			dl->AddLine(ImVec2(bbMin.x + (wd / 10) * (i + 1), bbMin.y),
				ImVec2(bbMin.x + (wd / 10) * (i + 1), bbMax.y), gridCol);
		}

		// lines
		ImU32 lineCol = ImGui::GetColorU32(ImGuiCol_PlotLines);
		for (i = 1; i < max; i++)
		{
			ImVec2 a = points[i - 1];
			ImVec2 b = points[i];
			a.y = 1 - a.y;
			b.y = 1 - b.y;
			a.x = a.x * wd + bbMin.x;
			a.y = a.y * ht + bbMin.y;
			b.x = b.x * wd + bbMin.x;
			b.y = b.y * ht + bbMin.y;
			dl->AddLine(a, b, lineCol);
		}

		if (hovered)
		{
			// control points
			for (i = 0; i < max; i++)
			{
				ImVec2 p = points[i];
				p.y = 1 - p.y;
				p.x = p.x * wd + bbMin.x;
				p.y = p.y * ht + bbMin.y;
				ImVec2 a(p.x - 2, p.y - 2);
				ImVec2 b(p.x + 2, p.y + 2);
				dl->AddRect(a, b, lineCol);
			}
		}

		if (label && label[0])
		{
			ImVec2 ts = ImGui::CalcTextSize(label);
			dl->AddText(ImVec2(bbMin.x + (wd - ts.x) * 0.5f, bbMin.y + style.FramePadding.y),
				ImGui::GetColorU32(ImGuiCol_Text), label);
		}
		return modified;
	}
}
