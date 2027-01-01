
#include "Mtx4.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>


    // identity
    Mtx4::Mtx4() : data{
            1,0,0,0,
            0,1,0,0,
            0,0,1,0,
            0,0,0,1
    } {}

    // from 16 floats
    Mtx4::Mtx4(
        float m00, float m01, float m02, float m03,
        float m10, float m11, float m12, float m13,
        float m20, float m21, float m22, float m23,
        float m30, float m31, float m32, float m33
    )
    {
        data[0] = m00;
        data[1] = m01;
        data[2] = m02;
        data[3] = m03;
        data[4] = m10;
        data[5] = m11;
        data[6] = m12;
        data[7] = m13;
        data[8] = m20;
        data[9] = m21;
        data[10] = m22;
        data[11] = m23;
        data[12] = m30;
        data[13] = m31;
        data[14] = m32;
        data[15] = m33;
    }

    float& Mtx4::at(int r, int c)
    {
        return data[r * 4 + c];
    }

    float  Mtx4::at(int r, int c) const
    {
        return data[r * 4 + c];
    }


    // Soucin a * b primo nad poli, out nesmi byt a ani b.
    // Zamerne bez at(): to je funkce z tohoto souboru a v Debugu (/Od) se
    // nevklada, takze jeden soucin delal 48 volani. Nasobeni matic je pritom
    // nejcastejsi operace snimku (tri na kazdy draw) - zmereno pri ~470 draw
    // callech 0,6 ms z 5 ms rozpoctu snimku. Poradi scitani je stejne jako
    // driv (zleva doprava), vysledek je bitove shodny.
    static void mulInto(const float* a, const float* b, float* out)
    {
        for (int row = 0; row < 4; row++)
        {
            const float a0 = a[row * 4];
            const float a1 = a[row * 4 + 1];
            const float a2 = a[row * 4 + 2];
            const float a3 = a[row * 4 + 3];
            out[row * 4]     = a0 * b[0] + a1 * b[4] + a2 * b[8]  + a3 * b[12];
            out[row * 4 + 1] = a0 * b[1] + a1 * b[5] + a2 * b[9]  + a3 * b[13];
            out[row * 4 + 2] = a0 * b[2] + a1 * b[6] + a2 * b[10] + a3 * b[14];
            out[row * 4 + 3] = a0 * b[3] + a1 * b[7] + a2 * b[11] + a3 * b[15];
        }
    }

    Mtx4 Mtx4::operator*(const Mtx4& m) const
    {
        Mtx4 product;
        mulInto(data, m.data, product.data);
        return product;
    }

    Vec4 Mtx4::operator*(const Vec4& v) const
    {
        return Vec4(
            at(0, 0) * v.x + at(0, 1) * v.y + at(0, 2) * v.z + at(0, 3) * v.w,
            at(1, 0) * v.x + at(1, 1) * v.y + at(1, 2) * v.z + at(1, 3) * v.w,
            at(2, 0) * v.x + at(2, 1) * v.y + at(2, 2) * v.z + at(2, 3) * v.w,
            at(3, 0) * v.x + at(3, 1) * v.y + at(3, 2) * v.z + at(3, 3) * v.w
        );

    }

    Mtx4& Mtx4::translate(float x, float y, float z)
    {
        *this = *this * Mtx4::Translation(x, y, z);
        return *this;
    }

    Mtx4& Mtx4::scale(float x, float y, float z)
    {
        *this = *this * Mtx4::Scaling(x, y, z);
        return *this;
    }

    Mtx4& Mtx4::scale(float factor)
    {
        *this = *this * Mtx4::Scaling(factor);
        return *this;
    }

    Mtx4& Mtx4::rotateX(float a)
    {
        *this = *this * Mtx4::RotationX(a);
        return *this;
    }

    Mtx4& Mtx4::rotateY(float a)
    {
        *this = *this * Mtx4::RotationY(a);
        return *this;
    }

    Mtx4 Mtx4::Identity()
    {
        return Mtx4(
            1, 0, 0, 0,
            0, 1, 0, 0,
            0, 0, 1, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::Translation(float x, float y, float z)
    {
        return Mtx4(
            1, 0, 0, x,
            0, 1, 0, y,
            0, 0, 1, z,
            0, 0, 0, 1
        );
    }


    Mtx4 Mtx4::Scaling(float x, float y, float z)
    {
        return Mtx4(
            x, 0, 0, 0,
            0, y, 0, 0,
            0, 0, z, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::Scaling(float factor)
    {
        return Mtx4(
            factor, 0, 0, 0,
            0, factor, 0, 0,
            0, 0, factor, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::RotationX(float a)
    {
        const float c = cos(a);
        const float s = sin(a);
        return Mtx4(
            1, 0, 0, 0,
            0, c, -s, 0,
            0, s, c, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::RotationY(float a)
    {
        const float c = cos(a);
        const float s = sin(a);
        return Mtx4(
            c, 0, s, 0,
            0, 1, 0, 0,
            -s, 0, c, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::RotationZ(float a)
    {
        const float c = cos(a);
        const float s = sin(a);
        return Mtx4(
            c, -s, 0, 0,
            s, c, 0, 0,
            0, 0, 1, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::LookAt(const Vec4& eye, const Vec4& target, const Vec4& up)
    {
        return LookAlong(eye, target - eye, up);
    }

    Mtx4 Mtx4::LookAlong(const Vec4& eye, const Vec4& direction, const Vec4& up)
    {
        const Vec4 forward = Vec4::normalize(direction);
        const Vec4 side = Vec4::normalize(Vec4::cross(forward, up));   // doprava
        const Vec4 above = Vec4::cross(side, forward);

        return Mtx4(
            side.x, side.y, side.z, -Vec4::dot(side, eye),
            above.x, above.y, above.z, -Vec4::dot(above, eye),
            -forward.x, -forward.y, -forward.z, Vec4::dot(forward, eye),
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::Perspective(float fovRad, float aspect, float nearZ, float farZ)
    {
        const float scaleY = 1.0f / tan(fovRad * 0.5f);
        const float scaleX = scaleY / aspect;
        const float depth = nearZ - farZ;
        return Mtx4(
            scaleX, 0, 0, 0,
            0, scaleY, 0, 0,
            0, 0, (farZ + nearZ) / depth, (2 * farZ * nearZ) / depth,
            0, 0, -1, 0
        );
    }

    Mtx4 Mtx4::Orthographic(float height, float aspect, float nearZ, float farZ)
    {
        const float scaleY = 2.0f / height;
        const float scaleX = scaleY / aspect;
        const float depth = nearZ - farZ;
        return Mtx4(
            scaleX, 0, 0, 0,
            0, scaleY, 0, 0,
            0, 0, 2.0f / depth, (farZ + nearZ) / depth,
            0, 0, 0, 1
        );
    }

    float Mtx4::determinant() const
    {
        const float* m = data;

        float det =
            m[0] * (m[5] * (m[10] * m[15] - m[11] * m[14]) -
                m[6] * (m[9] * m[15] - m[11] * m[13]) +
                m[7] * (m[9] * m[14] - m[10] * m[13])) -

            m[1] * (m[4] * (m[10] * m[15] - m[11] * m[14]) -
                m[6] * (m[8] * m[15] - m[11] * m[12]) +
                m[7] * (m[8] * m[14] - m[10] * m[12])) +

            m[2] * (m[4] * (m[9] * m[15] - m[11] * m[13]) -
                m[5] * (m[8] * m[15] - m[11] * m[12]) +
                m[7] * (m[8] * m[13] - m[9] * m[12])) -

            m[3] * (m[4] * (m[9] * m[14] - m[10] * m[13]) -
                m[5] * (m[8] * m[14] - m[10] * m[12]) +
                m[6] * (m[8] * m[13] - m[9] * m[12]));

        return det;
    }


    std::string Mtx4::toStringDetail() const
    {
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(3);

        // 1) Najdi nejdelší formátovanou hodnotu v matici
        int maxWidth = 0;
        for (int r = 0; r < 4; r++)
        {
            for (int c = 0; c < 4; c++)
            {
                std::ostringstream tmp;
                tmp << std::fixed << std::setprecision(3) << at(r, c);
                maxWidth = std::max<int>(maxWidth, static_cast<int>(tmp.str().length()));
            }
        }

        // 2) Spočítej délky sloupců
        float colLen[4];
        for (int c = 0; c < 4; c++)
        {
            float x = at(0, c);
            float y = at(1, c);
            float z = at(2, c);
            float w = at(3, c);
            colLen[c] = std::sqrt(x * x + y * y + z * z + w * w);
        }

        // 3) Najdi max šířku i pro normy
        int maxNormWidth = 0;
        for (int c = 0; c < 4; c++)
        {
            std::ostringstream tmp;
            tmp << std::fixed << std::setprecision(3) << colLen[c];
            maxNormWidth = std::max<int>(maxNormWidth, static_cast<int>(tmp.str().length()));
        }

        // 4) Vypiš matici
        for (int r = 0; r < 4; r++)
        {
            ss << "[ ";
            for (int c = 0; c < 4; c++)
            {
                ss << std::setw(maxWidth) << at(r, c);
                if (c < 3)
                {
                    ss << ", ";
                }
            }
            ss << " ]\n";
        }

        ss << std::endl;

        // 5) Vypiš normy sloupců
        ss << "  ";
        for (int c = 0; c < 4; c++)
        {
            ss << std::setw(maxWidth) << colLen[c];
            if (c < 3)
            {
                ss << "  ";
            }
        }
        ss << "   <- column lengths\n";

        // 6) Determinant
        float det = determinant();
        std::ostringstream tmp;
        tmp << std::fixed << std::setprecision(3) << det;
        //int detWidth = tmp.str().length();

        ss << "  " << std::setw(maxWidth) << det << "   <- determinant\n";

        return ss.str();
    }



