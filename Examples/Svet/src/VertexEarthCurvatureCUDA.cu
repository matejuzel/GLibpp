// Zakriveni Zeme pro backend CUDA (jen s toolkitem, viz Svet.vcxproj).

#include "VertexKernelCUDA.h"
#include "VertexEarthCurvature.h"

static const GLibpp::Render::VertexKernelCUDA<VertexEarthCurvature> kEarthCurvatureKernel;
static const GLibpp::Render::VertexKernelCUDA<VertexEarthCurvatureCaster> kEarthCurvatureCasterKernel;
