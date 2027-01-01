#pragma once

#include "MeshData.h"
#include "Mtx4.h"
#include "Vec4.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace GLibpp::Core
{
    class TaskSystem;
}

namespace GLibpp::Physics
{

    // Na kolik kratkych kousku se deli jeden pohyb (moveCharacter, moveSphere);
    // co se do nich nevejde, se zahodi.
    inline constexpr int kMaxMotionSteps = 256;

    // Trojuhelnik pevneho sveta ve svetovych souradnicich. Narazi se do obou stran.
    struct CollisionTriangle
    {
        Vec4 a;
        Vec4 b;
        Vec4 c;
    };

    // Osove zarovnany kvadr ve svetovych souradnicich.
    struct CollisionBox
    {
        Vec4 min;
        Vec4 max;
    };

    // Prida do out trojuhelniky meshe umisteneho do sveta matici transform.
    // Co je pevne, rozhoduje aplikace: listi, travu ani vodu sem neda, a misto
    // podrobneho modelu muze dat jednodussi. Neplatny mesh je chyba programatora
    // (Core/Contract.h) a neprida nic. Muze alokovat, patri do setup; do tehoz
    // pole smi prijit i tisice malych kusu.
    void appendTriangles(std::vector<CollisionTriangle>& out, const Geometry::MeshData& mesh, const Mtx4& transform);

    // Nemenny svet z trojuhelniku, ve kterem se rychle najde, co je blizko
    // (strom obalek). Postavi se jednou v setup; potom ho smi cist kolik vlaken
    // chce, dotazy nealokuji. Prazdny je platny a nic v nem neni.
    class CollisionWorld
    {
    public:

        CollisionWorld() = default;

        // Trojuhelniky bez plochy a s nekonecnymi souradnicemi vynecha.
        explicit CollisionWorld(const std::vector<CollisionTriangle>& triangles);

        // Totez na vice vlaknech; vysledek je stejny na kazdem poctu.
        CollisionWorld(const std::vector<CollisionTriangle>& triangles, Core::TaskSystem& tasks);

        size_t triangleCount() const noexcept
        {
            return m_triangles.size();
        }

        // Zavola visit(const CollisionTriangle&) pro kazdy trojuhelnik, jehoz
        // obalka se kvadru dotyka, prave jednou a v libovolnem poradi. Trojuhelnik
        // sam se kvadru dotykat nemusi, to si overi volajici.
        template <typename Visit>
        void visitNear(const CollisionBox& box, Visit&& visit) const
        {
            if (m_nodes.empty())
            {
                return;
            }
            // strom puli pocet trojuhelniku, 32bitovy pocet dal nez na 32 urovni nedojde
            uint32_t waiting[kMaxDepth];
            int waitingCount = 0;
            waiting[waitingCount++] = 0;
            while (waitingCount > 0)
            {
                --waitingCount;
                const uint32_t index = waiting[waitingCount];
                const Node& node = m_nodes[index];
                if (!touches(node, box))
                {
                    continue;
                }
                if (node.count == 0)
                {
                    waiting[waitingCount++] = node.first;
                    waiting[waitingCount++] = index + 1;
                    continue;
                }
                for (uint32_t i = node.first; i < node.first + node.count; ++i)
                {
                    if (touches(m_triangles[i], box))
                    {
                        visit(unpacked(m_triangles[i]));
                    }
                }
            }
        }

    private:

        static constexpr int kMaxDepth = 64;
        static constexpr uint32_t kLeafSize = 4;

        // Rohy bez w, svet jich ma miliony.
        struct PackedTriangle
        {
            float corners[3][3];
        };

        // List: count trojuhelniku od first. Vnitrni uzel: count = 0, levy
        // potomek lezi hned za nim, pravy je first.
        struct Node
        {
            float min[3];
            float max[3];
            uint32_t first;
            uint32_t count;
        };

        static bool touches(const Node& node, const CollisionBox& box) noexcept
        {
            return node.min[0] <= box.max.x && node.max[0] >= box.min.x
                && node.min[1] <= box.max.y && node.max[1] >= box.min.y
                && node.min[2] <= box.max.z && node.max[2] >= box.min.z;
        }

        static bool touches(const PackedTriangle& triangle, const CollisionBox& box) noexcept;
        static CollisionTriangle unpacked(const PackedTriangle& triangle) noexcept;

        // kolik uzlu ma podstrom nad count trojuhelniky (count > 0)
        static uint32_t nodeCount(uint32_t count) noexcept;

        // Do uzlu index a dalsich nodeCount(count) - 1 postavi podstrom nad
        // trojuhelniky first az first + count. tasks smi byt nullptr.
        void build(uint32_t index, uint32_t first, uint32_t count, Core::TaskSystem* tasks);
        void buildAll(const std::vector<CollisionTriangle>& triangles, Core::TaskSystem* tasks);

        std::vector<PackedTriangle> m_triangles;
        std::vector<Node> m_nodes;   // prvni je koren
    };

    // Jak daleko je od bodu nejblizsi trojuhelnik sveta; dal nez maxDistance se
    // nehleda a vrati se maxDistance. Smi se volat z kterehokoli vlakna,
    // nealokuje. Bod musi byt konecny a maxDistance konecne a nezaporne, jinak
    // je to chyba programatora a vrati se 0.
    float distanceToNearest(const CollisionWorld& world, const Vec4& point, float maxDistance) noexcept;

}
