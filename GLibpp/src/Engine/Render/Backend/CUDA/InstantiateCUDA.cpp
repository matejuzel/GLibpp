// Explicitni instanciace Renderer<DeviceCUDA> - drzi CUDA vetev prubezne
// kompilovanou pod cl, i kdyz je aktivni backend DIB (zadny tichy rot).
// Soubor se kompiluje jen kdyz je na stroji CUDA toolkit (podminka v vcxproj).

#include "Renderer.h"
#include "DeviceCUDA.h"

template class GLibpp::Render::Renderer<GLibpp::Render::DeviceCUDA>;
