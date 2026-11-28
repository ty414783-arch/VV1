// Builds grounded Nevada pavement, shoulders and markings in local tile centimetres.
// Uses neighboring data to continue shoulders across seams. Owns no streaming state.
#pragma once

#include "VVNevadaMesh.h"

namespace VVNevadaMesh
{
	inline constexpr double ShoulderWidthCm = 155.0;
}
