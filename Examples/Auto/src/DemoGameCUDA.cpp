// Kontrola prekladu dema s CUDA backendem: explicitni instanciace Renderer<GuardedBackendCUDA, DemoGame> prelozi stavbu draw
// listu dema (DemoGame::buildDrawList) pro CUDA a instanciace
// Host::run<GuardedBackendCUDA, DemoGame, HostPlatformWin32> cely beh dema nad hostitelem enginu.
// Soubor se kompiluje jen kdyz je na stroji CUDA toolkit (podminka v vcxproj).
// S toolkitem tutez instanci vytvori i main.cpp (Host::runWithBackend); tady
// zustava kvuli skillu glib-cuda-check, ktery tento soubor na stroji bez
// toolkitu prelozi s GuardedBackendDIB misto GuardedBackendCUDA.
//
// Ze se s CUDA prelozi Renderer sam o sobe, hlida engine bez znalosti dema
// (Engine/Render/Backend/CUDA/InstantiateCUDA.cpp).

#include "Host.h"
#include "HostPlatformWin32.h"
#include "GuardedBackendCUDA.h"
#include "DemoGame.h"

template class GLibpp::Render::Renderer<GLibpp::Render::GuardedBackendCUDA, DemoGame, GLibpp::Platform::PresenterGDI, GLibpp::Platform::SleeperWin32>;

template void GLibpp::Host::run<GLibpp::Render::GuardedBackendCUDA, DemoGame, GLibpp::Host::HostPlatformWin32>(DemoGame&, const GLibpp::Host::Settings&);
template void GLibpp::Host::run<GLibpp::Render::GuardedBackendCUDA, DemoGame, GLibpp::Host::HostPlatformWin32D3D11>(DemoGame&, const GLibpp::Host::Settings&);
