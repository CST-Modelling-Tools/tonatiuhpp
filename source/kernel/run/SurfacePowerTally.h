#pragma once
#include "libraries/simulation/SurfacePowerCounts.h"

class InstanceNode;
using SurfacePowerSelection = SurfacePowerSelectionFor<const InstanceNode*>;
using SurfacePowerTally = SurfacePowerTallyFor<const InstanceNode*>;
