#pragma once

// The public contract is intentionally the sole declaration surface.  This
// private include exists to make the ownership boundary explicit to future
// native composition code without importing SDL or Vulkan types.
#include "arena/window_present_v1.h"
