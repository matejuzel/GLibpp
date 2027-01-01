#pragma once

#include "Color.h"
#include "DrawCommand.h"
#include "DrawingState.h"
#include "Font.h"
#include "Overlay.h"
#include "TargetHandle.h"
#include "Viewport.h"

#include <cstddef>
#include <cstdio>
#include <string_view>

namespace GLibpp::Render
{

    // Pocet snimku za sekundu vlevo nahore pres hotovy obraz (Host::Settings::
    // fpsCounter). Ma vlastni pamet, hre z draw listu nic nebere. Cely objekt
    // patri vlaknu vykreslovani; alokuje jen v konstruktoru.
    class FpsCounter
    {
        static constexpr size_t kQuads = 32;
        static constexpr size_t kCommands = 4;
        static constexpr float kMargin = 8.0f;    // od okraje obrazu
        static constexpr float kPadding = 6.0f;   // podkladu kolem textu

        const Assets::Font* font;
        OverlayBuffer quads{ kQuads };
        DrawList list{ kCommands };

    public:

        // font musi pocitadlo prezit
        explicit FpsCounter(const Assets::Font& font) : font(&font)
        {
            list.useOverlay(&quads);
        }

        FpsCounter(const FpsCounter&) = delete;
        FpsCounter& operator=(const FpsCounter&) = delete;

        template <typename Backend>
        void draw(Backend& backend, TargetHandle target, const Viewport& area, double fps)
        {
            const Core::Color kPanelColor(12, 16, 24, 170);
            const Core::Color kTextColor(255, 255, 255);
            char buffer[24];
            std::snprintf(buffer, sizeof(buffer), "%.0f FPS", fps);
            const std::string_view text(buffer);
            const Assets::TextSize size = font->measure(text);

            list.reset();
            list.drawRect({ kMargin, kMargin, size.width + 2.0f * kPadding, size.height + 2.0f * kPadding }, kPanelColor);
            list.drawText(font, kMargin + kPadding, kMargin + kPadding, text, kTextColor);

            DrawingState state = backend.createDrawingState();
            state.framebufferHandle = target;
            state.setViewport(area);
            for (const DrawCommand& command : list)
            {
                state.texture = command.quads.texture;
                backend.drawQuads(state, command.quads.first, command.quads.count);
            }
        }
    };

}
