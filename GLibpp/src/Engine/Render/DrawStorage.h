#pragma once

#include "DrawCommand.h"
#include "MeshDrawItem.h"

#include <cstddef>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>

namespace GLibpp::Render
{

    // Pamet na stavbu a prehrani jednoho snimku: draw list a arena davek
    // (souvisly run DrawMesh commandu se v ni rozbali do instanci pro jedno
    // volani backendu). Obe maji stejnou kapacitu, takze se kazdy run vejde
    // cely. Alokuje se jen pri vzniku; vetsi snimek = nova DrawStorage, a tu
    // vyrabi vlakno logiky (LogicSnapshot.h), nikdy ne vykreslovani za behu.
    struct DrawStorage
    {

        DrawList list;
        std::unique_ptr<MeshDrawItem[]> arena;

        // Nepovedena alokace vyhodi std::bad_alloc.
        explicit DrawStorage(size_t capacity)
            : list(capacity)
            , arena(std::make_unique_for_overwrite<MeshDrawItem[]>(capacity))   // plni se pri prehrani
        {
        }

        // Totez pri startu: selhani prostredi ma rict, co a kde selhalo
        // (CLAUDE.md), proto std::runtime_error s kapacitou.
        static std::unique_ptr<DrawStorage> createAtStart(size_t capacity)
        {
            try
            {
                return std::make_unique<DrawStorage>(capacity);
            }
            catch (const std::bad_alloc&)
            {
                throw std::runtime_error("vykreslovani: draw list pro " + std::to_string(capacity)
                                         + " commandu se nepodarilo alokovat"
                                         + " (RenderSettings::drawCommands, drawListCapacity hry)");
            }
        }
    };

}
