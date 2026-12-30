// Vertex shader vetru pro backend CUDA (jen s toolkitem, viz Svet.vcxproj).

#include "VertexKernelCUDA.h"
#include "VertexWind.h"

static const GLibpp::Render::VertexKernelCUDA<VertexWind> kWindKernel;
