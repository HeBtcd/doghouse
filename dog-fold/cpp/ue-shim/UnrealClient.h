#pragma once

struct FScreenshotRequest
{
	inline static int32 RequestCount = 0;

	static void RequestScreenshot(bool)
	{
		++RequestCount;
	}
};
