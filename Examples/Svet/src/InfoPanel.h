#pragma once

// Okenko s udaji o kamere (klavesa I, "set infopanel on"): vyska, vzdalenost ke kurzoru
// nebo k mistu uprostred obrazu, smer, zorny uhel, rychlost a cas. Vyjede zleva dole.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

#include "Color.h"
#include "DrawCommand.h"
#include "Font.h"
#include "GameLogic.h"
#include "Viewport.h"

namespace InfoPanel
{

    // Cast stavu sveta. Namerene hodnoty plati, jen kdyz je okenko videt.
    struct State
    {
        bool shown = false;
        float open = 0.0f;                    // 0 = schovane, 1 = cele vyjete
        std::optional<float> aboveGround;     // m od kamery svisle k zemi
        std::optional<float> distance;        // m primo k cili
        float targetHeight = 0.0f;            // m, vyska cile

        bool visible() const
        {
            return shown || open > 0.0f;
        }

        void update(float dt)
        {
            constexpr float kSecondsToOpen = 0.25f;
            const float change = dt / kSecondsToOpen;
            open = std::clamp(open + (shown ? change : -change), 0.0f, 1.0f);
        }
    };

    // Jeden text bez haldy; co se nevejde, se urizne. Desetinna carka misto tecky.
    class Text
    {
    public:

        template <typename... Values>
        void add(std::format_string<Values...> format, Values&&... values)
        {
            const size_t free = m_characters.size() - m_size;
            const auto written = std::format_to_n(m_characters.data() + m_size, free, format, std::forward<Values>(values)...);
            m_size += std::min(free, static_cast<size_t>(written.size));
        }

        // delka: do 1 km v metrech, dal v kilometrech
        void addLength(float meters)
        {
            const float size = std::fabs(meters);
            if (size < 99.95f)
            {
                addDecimal(meters, 1);
                add(" m");
            }
            else if (size < 999.5f)
            {
                add("{:.0f} m", meters);
            }
            else
            {
                addDecimal(meters / 1000.0f, 2);
                add(" km");
            }
        }

        void addDecimal(double value, int digits)
        {
            const size_t from = m_size;
            add("{:.{}f}", value, digits);
            std::replace(m_characters.begin() + from, m_characters.begin() + m_size, '.', ',');
        }

        std::string_view view() const
        {
            return std::string_view(m_characters.data(), m_size);
        }

    private:

        std::array<char, 96> m_characters;
        size_t m_size = 0;
    };

    // Radky okenka pro jeden snimek.
    class Rows
    {
    public:

        // label musi prezit snimek (retezec v kodu)
        Text& add(std::string_view label)
        {
            const size_t row = std::min(m_count, kMost - 1);
            m_count = row + 1;
            m_labels[row] = label;
            m_values[row] = Text{};
            return m_values[row];
        }

        size_t count() const
        {
            return m_count;
        }

        std::string_view label(size_t row) const
        {
            return m_labels[row];
        }

        std::string_view value(size_t row) const
        {
            return m_values[row].view();
        }

    private:

        static constexpr size_t kMost = 12;
        std::array<std::string_view, kMost> m_labels;
        std::array<Text, kMost> m_values;
        size_t m_count = 0;
    };

    class Look
    {
    public:

        static constexpr size_t kCommands = 4;

        void setup(GLibpp::Host::SetupContext& context)
        {
            m_font = context.assets.font({ .family = "Segoe UI", .pixelHeight = 16 });
        }

        // Jako posledni, pres hotovy obraz.
        void draw(GLibpp::Render::DrawList& out, const Rows& rows, float open, const GLibpp::Render::Viewport& area) const
        {
            if (!m_font || open <= 0.0f || rows.count() == 0)
            {
                return;
            }
            const GLibpp::Core::Color background(12, 16, 24, 150);
            const GLibpp::Core::Color edge(255, 210, 60, 200);
            const GLibpp::Core::Color labelColor(170, 182, 198);
            const GLibpp::Core::Color valueColor(255, 255, 255);
            constexpr float kWidth = 300.0f;
            constexpr float kMargin = 12.0f;
            constexpr float kPadding = 10.0f;
            constexpr float kEdge = 3.0f;

            const float rowHeight = m_font->measure("X").height + 3.0f;
            const float height = rowHeight * float(rows.count()) + 2.0f * kPadding;
            const float eased = open * open * (3.0f - 2.0f * open);
            const float left = kMargin - (kWidth + kMargin) * (1.0f - eased);
            const float top = float(area.height) - height - kMargin;
            out.drawRect({ left, top, kWidth, height }, background);
            out.drawRect({ left, top, kEdge, height }, edge);
            for (size_t row = 0; row < rows.count(); ++row)
            {
                const float y = top + kPadding + rowHeight * float(row);
                const std::string_view value = rows.value(row);
                out.drawText(m_font, left + kEdge + kPadding, y, rows.label(row), labelColor);
                out.drawText(m_font, left + kWidth - kPadding - m_font->measure(value).width, y, value, valueColor);
            }
        }

    private:

        const GLibpp::Assets::Font* m_font = nullptr;
    };

}
