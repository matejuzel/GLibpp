// Kontrola prekladu dema s CUDA zarizenim: explicitni instanciace
// Renderer<DeviceCUDA, DemoGame> prelozi stavbu draw listu dema
// (DemoGame::buildDrawList) pro CUDA i tehdy, kdyz je aktivni backend DIB.
// Soubor se kompiluje jen kdyz je na stroji CUDA toolkit (podminka v vcxproj).
//
// Ze se s CUDA prelozi Renderer sam o sobe, hlida engine bez znalosti dema
// (Engine/Render/Backend/CUDA/InstantiateCUDA.cpp).

#include "Renderer.h"
#include "DeviceCUDA.h"
#include "DemoGame.h"

template class GLibpp::Render::Renderer<GLibpp::Render::DeviceCUDA, DemoGame>;
