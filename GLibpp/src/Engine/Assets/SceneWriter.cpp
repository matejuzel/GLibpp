#include "SceneWriter.h"

#include "Json.h"
#include "Log.h"
#include "Mathematics.h"
#include "Utf8Path.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <fstream>
#include <ios>
#include <iterator>
#include <system_error>

namespace GLibpp::Assets
{

    namespace
    {

        constexpr int kMeterDecimals = 3;    // milimetry
        constexpr int kAngleDecimals = 3;
        constexpr int kScaleDecimals = 5;
        constexpr int kMatrixDecimals = 6;

        float degrees(float radians)
        {
            return static_cast<float>(radians * 180.0 / Math::pi);
        }

        // nejvetsi rozdil clenu 3x3
        float largestDifference(const Mtx4& a, const Mtx4& b)
        {
            float largest = 0.0f;
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                {
                    largest = std::max(largest, std::fabs(a.at(row, column) - b.at(row, column)));
                }
            }
            return largest;
        }

        std::string placeText(const Mtx4& matrix)
        {
            const std::optional<SceneTransform> transform = sceneTransformOf(matrix);
            if (!transform)
            {
                float numbers[12] = {};
                for (int i = 0; i < 12; ++i)
                {
                    numbers[i] = matrix.at(i / 4, i % 4);
                }
                return "\"matrix\": " + Core::jsonNumbers(numbers, kMatrixDecimals);
            }
            std::string text = "\"position\": " + Core::jsonNumbers(transform->position, kMeterDecimals);
            const std::string rotation = Core::jsonNumbers(transform->rotation, kAngleDecimals);
            if (rotation != "[0, 0, 0]")
            {
                text += ", \"rotation\": " + rotation;
            }
            const std::string scale = Core::jsonNumber(transform->scale[0], kScaleDecimals);
            const bool uniform = scale == Core::jsonNumber(transform->scale[1], kScaleDecimals)
                && scale == Core::jsonNumber(transform->scale[2], kScaleDecimals);
            if (!uniform)
            {
                text += ", \"scale\": " + Core::jsonNumbers(transform->scale, kScaleDecimals);
            }
            else if (scale != "1")
            {
                text += ", \"scale\": " + scale;
            }
            return text;
        }

        std::string lightText(const SceneLight& light)
        {
            const float offset[3] = { light.offset.x, light.offset.y, light.offset.z };
            return "{ \"offset\": " + Core::jsonNumbers(offset, kMeterDecimals)
                + ", \"color\": " + Core::jsonNumbers(light.color, kMeterDecimals)
                + ", \"range\": " + Core::jsonNumber(light.range, kMeterDecimals)
                + ", \"flicker\": " + Core::jsonNumber(light.flicker, kMeterDecimals) + " }";
        }

        std::string startText(const SceneStart& start)
        {
            const float position[3] = { start.position.x, start.position.y, start.position.z };
            return "{ \"position\": " + Core::jsonNumbers(position, kMeterDecimals)
                + ", \"yaw\": " + Core::jsonNumber(degrees(start.yaw), kAngleDecimals)
                + ", \"pitch\": " + Core::jsonNumber(degrees(start.pitch.value_or(0.0f)), kAngleDecimals) + " }";
        }

        std::string listText(const std::vector<std::string>& objects)
        {
            std::string text = "[";
            for (size_t i = 0; i < objects.size(); ++i)
            {
                text += i == 0 ? "\n    " : ",\n    ";
                text += objects[i];
            }
            text += objects.empty() ? "]" : "\n  ]";
            return text;
        }

        // objekty sceny, ktere program menit nesmi
        std::vector<std::string> fixedObjects(const Core::JsonDocument& document)
        {
            std::vector<std::string> fixed;
            const Core::JsonValue objects = document.root().find("objects");
            if (!objects)
            {
                return fixed;
            }
            for (const Core::JsonValue object : objects.items())
            {
                const Core::JsonValue isStatic = object.find("static");
                if (!isStatic || isStatic.flag())
                {
                    fixed.emplace_back(object.source());
                }
            }
            return fixed;
        }

    }

    std::optional<SceneTransform> sceneTransformOf(const Mtx4& matrix)
    {
        SceneTransform out;
        float largestScale = 0.0f;
        for (int column = 0; column < 3; ++column)
        {
            const float x = matrix.at(0, column);
            const float y = matrix.at(1, column);
            const float z = matrix.at(2, column);
            out.position[column] = matrix.at(column, 3);
            out.scale[column] = std::sqrt(x * x + y * y + z * z);
            if (!(out.scale[column] > 0.0f))
            {
                return std::nullopt;
            }
            largestScale = std::max(largestScale, out.scale[column]);
        }

        const float sinX = -matrix.at(1, 2) / out.scale[2];
        const float cosX = std::hypot(matrix.at(0, 2), matrix.at(2, 2)) / out.scale[2];
        const float x = std::atan2(sinX, cosX);   // presnejsi nez asin u +-90 stupnu
        float y = 0.0f;
        float z = 0.0f;
        constexpr float kStraight = 1e-4f;   // pohled kolmo: Y a Z toci kolem teze osy
        if (cosX > kStraight)
        {
            y = std::atan2(matrix.at(0, 2) / out.scale[2], matrix.at(2, 2) / out.scale[2]);
            z = std::atan2(matrix.at(1, 0) / out.scale[0], matrix.at(1, 1) / out.scale[1]);
        }
        else
        {
            y = std::atan2(-matrix.at(2, 0) / out.scale[0], matrix.at(0, 0) / out.scale[0]);
        }
        out.rotation[0] = degrees(x);
        out.rotation[1] = degrees(y);
        out.rotation[2] = degrees(z);

        // zkosenou nebo zrcadlenou matici uhly nepopisi
        constexpr float kTolerance = 1e-3f;
        if (largestDifference(out.matrix(), matrix) > kTolerance * largestScale)
        {
            return std::nullopt;
        }
        return out;
    }

    std::string sceneObjectText(std::string_view model, const Mtx4& transform, const std::optional<SceneLight>& light)
    {
        std::string text = "{ \"model\": " + Core::jsonText(model) + ", " + placeText(transform);
        if (light)
        {
            text += ", \"light\": " + lightText(*light);
        }
        return text + ", \"static\": false }";
    }

    std::string sceneTextWith(const SceneDescription& scene, std::string_view name, const SceneStart& start,
        const std::vector<std::string>& objects)
    {
        if (scene.editable)
        {
            std::vector<std::string> all = fixedObjects(*scene.document);
            all.insert(all.end(), objects.begin(), objects.end());
            return scene.document->withMembers({
                { "name", Core::jsonText(name) },
                { "start", startText(start) },
                { "objects", listText(all) },
            });
        }
        return "{\n  \"version\": 1,\n  \"name\": " + Core::jsonText(name)
            + ",\n  // tuto scenu smi program prepsat\n  \"editable\": true"
            + ",\n  \"include\": [" + Core::jsonText(Core::pathToUtf8(scene.file.filename())) + "]"
            + ",\n  \"start\": " + startText(start)
            + ",\n  \"objects\": " + listText(objects) + "\n}\n";
    }

    bool writeSceneFile(const std::filesystem::path& file, std::string_view text) noexcept
    {
        try
        {
            std::filesystem::path temporary = file;
            temporary += ".tmp";
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            out.close();
            std::error_code error;
            if (out)
            {
                std::filesystem::rename(temporary, file, error);
                if (!error)
                {
                    return true;
                }
            }
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            Core::Log::warning("scena: soubor %s nejde zapsat", Core::pathToUtf8(file).c_str());
        }
        catch (const std::exception& error)
        {
            Core::Log::warning("scena: soubor nejde zapsat: %s", error.what());
        }
        return false;
    }

}
