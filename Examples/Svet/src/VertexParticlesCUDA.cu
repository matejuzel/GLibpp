// Vertex shader castic pro backend CUDA (jen s toolkitem, viz Svet.vcxproj).

#include "VertexKernelCUDA.h"
#include "VertexParticles.h"

static const GLibpp::Render::VertexKernelCUDA<VertexParticles> kParticlesKernel;
