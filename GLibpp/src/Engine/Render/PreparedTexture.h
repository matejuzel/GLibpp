#pragma once

#include "TextureData.h"
#include "RipMap.h"

#include <utility>

namespace GLibpp::Render
{

    // Textura pripravena k nahrani za behu (backlog Streaming-12): kanonicka
    // data a jejich filtracni urovne (RIP-map). Stavi ji pracovni vlakno
    // streamingu, ne render vlakno - nahrani do backendu pak uz je jen kopie
    // (stavba urovni velke textury trva desitky ms, v Debug i sekundy).
    struct PreparedTexture
    {
        Assets::TextureData data;
        RipLevels levels;
    };

    // Postavi filtracni urovne pro statickou texturu (jako upload walk pri
    // startu). Volat mimo render vlakno; data musi byt platna (isValid).
    inline PreparedTexture prepareTexture(Assets::TextureData data)
    {
        PreparedTexture prepared;
        prepared.levels = buildRipMap(data.pixels.data(), data.width, data.height);
        prepared.data = std::move(data);
        return prepared;
    }

}
