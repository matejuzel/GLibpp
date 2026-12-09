// Kontrola prekladu dema s CUDA zarizenim, i kdyz je aktivni backend DIB:
// explicitni instanciace Renderer<DeviceCUDA, DemoGame> prelozi stavbu draw
// listu dema (DemoGame::buildDrawList) pro CUDA a instanciace
// Host::run<DeviceCUDA, DemoGame> cely beh dema nad hostitelem enginu.
// Soubor se kompiluje jen kdyz je na stroji CUDA toolkit (podminka v vcxproj).
//
// Ze se s CUDA prelozi Renderer sam o sobe, hlida engine bez znalosti dema
// (Engine/Render/Backend/CUDA/InstantiateCUDA.cpp).

#include "Host.h"
#include "DeviceCUDA.h"
#include "DemoGame.h"

template class GLibpp::Render::Renderer<GLibpp::Render::DeviceCUDA, DemoGame>;

template void GLibpp::Host::run<GLibpp::Render::DeviceCUDA, DemoGame>(DemoGame&, const GLibpp::Host::Settings&);
