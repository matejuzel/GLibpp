// Vertex shader Tater pro backend CUDA (jen s toolkitem, viz Tatry.vcxproj).

#include "VertexKernelCUDA.h"
#include "VertexEarthCurvature.h"

static const GLibpp::Render::VertexKernelCUDA<VertexEarthCurvature> kEarthCurvatureKernel;
