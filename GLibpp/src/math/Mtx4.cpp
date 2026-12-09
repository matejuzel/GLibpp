
#include "Mtx4.h"


    // identity
    Mtx4::Mtx4() : data{
            1,0,0,0, 
            0,1,0,0, 
            0,0,1,0, 
            0,0,0,1
    } {}

    Mtx4::Mtx4(const float* src) {
        std::memcpy(data, src, sizeof(data));
    }

    /*
    Mtx4::Mtx4(const float(&src)[16]) {
        std::memcpy(data, src, sizeof(data));
    }*/

    // from 16 floats
    Mtx4::Mtx4(
        float m00, float m01, float m02, float m03,
        float m10, float m11, float m12, float m13,
        float m20, float m21, float m22, float m23,
        float m30, float m31, float m32, float m33
    ) {
        data[0] = m00; data[1] = m01; data[2] = m02; data[3] = m03;
        data[4] = m10; data[5] = m11; data[6] = m12; data[7] = m13;
        data[8] = m20; data[9] = m21; data[10] = m22; data[11] = m23;
        data[12] = m30; data[13] = m31; data[14] = m32; data[15] = m33;
    }

    float& Mtx4::at(int r, int c) { return data[r * 4 + c]; }
    float  Mtx4::at(int r, int c) const { return data[r * 4 + c]; }


    static Mtx4 multiply(const Mtx4& a, const Mtx4& b) {
        Mtx4 r;
        for (int row = 0; row < 4; row++) {
            for (int col = 0; col < 4; col++) {
                r.at(row, col) =
                    a.at(row, 0) * b.at(0, col) +
                    a.at(row, 1) * b.at(1, col) +
                    a.at(row, 2) * b.at(2, col) +
                    a.at(row, 3) * b.at(3, col);
            }
        }
        return r;
    }

    // Soucin a * b primo nad poli, out nesmi byt a ani b.
    // Zamerne bez at(): to je funkce z tohoto souboru a v Debugu (/Od) se
    // nevklada, takze jeden soucin delal 48 volani. Nasobeni matic je pritom
    // nejcastejsi operace snimku (tri na kazdy draw) - zmereno pri ~470 draw
    // callech 0,6 ms z 5 ms rozpoctu snimku. Poradi scitani je stejne jako
    // driv (zleva doprava), vysledek je bitove shodny.
    static void mulInto(const float* a, const float* b, float* out)
    {
        for (int row = 0; row < 4; row++) {
            const float a0 = a[row * 4], a1 = a[row * 4 + 1], a2 = a[row * 4 + 2], a3 = a[row * 4 + 3];
            out[row * 4]     = a0 * b[0] + a1 * b[4] + a2 * b[8]  + a3 * b[12];
            out[row * 4 + 1] = a0 * b[1] + a1 * b[5] + a2 * b[9]  + a3 * b[13];
            out[row * 4 + 2] = a0 * b[2] + a1 * b[6] + a2 * b[10] + a3 * b[14];
            out[row * 4 + 3] = a0 * b[3] + a1 * b[7] + a2 * b[11] + a3 * b[15];
        }
    }

    Mtx4 Mtx4::operator*(const Mtx4& m) const {
        Mtx4 r;
        mulInto(data, m.data, r.data);
        return r;
    }

    Vec4 Mtx4::operator*(const Vec4& v) const {
        return Vec4(
            at(0, 0) * v.x + at(0, 1) * v.y + at(0, 2) * v.z + at(0, 3) * v.w,
            at(1, 0) * v.x + at(1, 1) * v.y + at(1, 2) * v.z + at(1, 3) * v.w,
            at(2, 0) * v.x + at(2, 1) * v.y + at(2, 2) * v.z + at(2, 3) * v.w,
            at(3, 0) * v.x + at(3, 1) * v.y + at(3, 2) * v.z + at(3, 3) * v.w
        );

    }

    Mtx4 Mtx4::operator+(const Mtx4& m) const {
        Mtx4 r;
        for (int i = 0; i < 16; i++) r.data[i] = data[i] + m.data[i];
        return r;
    }

    Mtx4 Mtx4::operator-(const Mtx4& m) const {
        Mtx4 r;
        for (int i = 0; i < 16; i++) r.data[i] = data[i] - m.data[i];
        return r;
    }

    Mtx4& Mtx4::operator*=(const Mtx4& m)
    {
        // pres docasne pole: m smi byt i *this
        float r[16];
        mulInto(data, m.data, r);
        std::memcpy(data, r, sizeof(r));
        return *this;
    }

    Mtx4& Mtx4::operator+=(const Mtx4& m) {
        for (int i = 0; i < 16; i++) data[i] += m.data[i];
        return *this;
    }

    Mtx4& Mtx4::operator-=(const Mtx4& m) {
        for (int i = 0; i < 16; i++) data[i] -= m.data[i];
        return *this;
    }

    Mtx4& Mtx4::transpose() {
        for (int r = 0; r < 4; r++) {
            for (int c = r + 1; c < 4; c++) {
                std::swap(at(r, c), at(c, r));
            }
        }
        return *this;
    }

    Mtx4& Mtx4::setIdentity()
    {
        *this = Mtx4();
        return *this;
    }

    Mtx4& Mtx4::inverse()
    {
        Mtx4 inv;
        const float* m = data;

        inv.data[0] =
            m[5] * m[10] * m[15] -
            m[5] * m[11] * m[14] -
            m[9] * m[6] * m[15] +
            m[9] * m[7] * m[14] +
            m[13] * m[6] * m[11] -
            m[13] * m[7] * m[10];

        inv.data[4] =
            -m[4] * m[10] * m[15] +
            m[4] * m[11] * m[14] +
            m[8] * m[6] * m[15] -
            m[8] * m[7] * m[14] -
            m[12] * m[6] * m[11] +
            m[12] * m[7] * m[10];

        inv.data[8] =
            m[4] * m[9] * m[15] -
            m[4] * m[11] * m[13] -
            m[8] * m[5] * m[15] +
            m[8] * m[7] * m[13] +
            m[12] * m[5] * m[11] -
            m[12] * m[7] * m[9];

        inv.data[12] =
            -m[4] * m[9] * m[14] +
            m[4] * m[10] * m[13] +
            m[8] * m[5] * m[14] -
            m[8] * m[6] * m[13] -
            m[12] * m[5] * m[10] +
            m[12] * m[6] * m[9];

        inv.data[1] =
            -m[1] * m[10] * m[15] +
            m[1] * m[11] * m[14] +
            m[9] * m[2] * m[15] -
            m[9] * m[3] * m[14] -
            m[13] * m[2] * m[11] +
            m[13] * m[3] * m[10];

        inv.data[5] =
            m[0] * m[10] * m[15] -
            m[0] * m[11] * m[14] -
            m[8] * m[2] * m[15] +
            m[8] * m[3] * m[14] +
            m[12] * m[2] * m[11] -
            m[12] * m[3] * m[10];

        inv.data[9] =
            -m[0] * m[9] * m[15] +
            m[0] * m[11] * m[13] +
            m[8] * m[1] * m[15] -
            m[8] * m[3] * m[13] -
            m[12] * m[1] * m[11] +
            m[12] * m[3] * m[9];

        inv.data[13] =
            m[0] * m[9] * m[14] -
            m[0] * m[10] * m[13] -
            m[8] * m[1] * m[14] +
            m[8] * m[2] * m[13] +
            m[12] * m[1] * m[10] -
            m[12] * m[2] * m[9];

        inv.data[2] =
            m[1] * m[6] * m[15] -
            m[1] * m[7] * m[14] -
            m[5] * m[2] * m[15] +
            m[5] * m[3] * m[14] +
            m[13] * m[2] * m[7] -
            m[13] * m[3] * m[6];

        inv.data[6] =
            -m[0] * m[6] * m[15] +
            m[0] * m[7] * m[14] +
            m[4] * m[2] * m[15] -
            m[4] * m[3] * m[14] -
            m[12] * m[2] * m[7] +
            m[12] * m[3] * m[6];

        inv.data[10] =
            m[0] * m[5] * m[15] -
            m[0] * m[7] * m[13] -
            m[4] * m[1] * m[15] +
            m[4] * m[3] * m[13] +
            m[12] * m[1] * m[7] -
            m[12] * m[3] * m[5];

        inv.data[14] =
            -m[0] * m[5] * m[14] +
            m[0] * m[6] * m[13] +
            m[4] * m[1] * m[14] -
            m[4] * m[2] * m[13] -
            m[12] * m[1] * m[6] +
            m[12] * m[2] * m[5];

        inv.data[3] =
            -m[1] * m[6] * m[11] +
            m[1] * m[7] * m[10] +
            m[5] * m[2] * m[11] -
            m[5] * m[3] * m[10] -
            m[9] * m[2] * m[7] +
            m[9] * m[3] * m[6];

        inv.data[7] =
            m[0] * m[6] * m[11] -
            m[0] * m[7] * m[10] -
            m[4] * m[2] * m[11] +
            m[4] * m[3] * m[10] +
            m[8] * m[2] * m[7] -
            m[8] * m[3] * m[6];

        inv.data[11] =
            -m[0] * m[5] * m[11] +
            m[0] * m[7] * m[9] +
            m[4] * m[1] * m[11] -
            m[4] * m[3] * m[9] -
            m[8] * m[1] * m[7] +
            m[8] * m[3] * m[5];

        inv.data[15] =
            m[0] * m[5] * m[10] -
            m[0] * m[6] * m[9] -
            m[4] * m[1] * m[10] +
            m[4] * m[2] * m[9] +
            m[8] * m[1] * m[6] -
            m[8] * m[2] * m[5];

        float det =
            m[0] * inv.data[0] +
            m[1] * inv.data[4] +
            m[2] * inv.data[8] +
            m[3] * inv.data[12];

        if (det == 0.0f) {
            // singularni matice inverzi nema - fallback: nulova matice
            // (early return: bez nej by se fallback vzapeti prepsal deleni-nulou vysledkem)
            (*this) = Mtx4(
                        0.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 0.0f, 0.0f
                      );
            return *this;
        }

        float invDet = 1.0f / det;
        for (int i = 0; i < 16; i++)
            inv.data[i] *= invDet;

        (*this) = inv;

        return *this;
    }

    Mtx4& Mtx4::inverseAffine()
    {
        Mtx4 r;

        // Invert 3x3 rotation/scale block (upper-left)
        float r00 = at(0, 0), r01 = at(0, 1), r02 = at(0, 2);
        float r10 = at(1, 0), r11 = at(1, 1), r12 = at(1, 2);
        float r20 = at(2, 0), r21 = at(2, 1), r22 = at(2, 2);

        // Compute determinant of 3x3
        float det =
            r00 * (r11 * r22 - r12 * r21) -
            r01 * (r10 * r22 - r12 * r20) +
            r02 * (r10 * r21 - r11 * r20);

        // singularni 3x3 blok inverzi nema - fallback stejny jako u inverse():
        // nulova matice. Bez guardu tady vznikalo inf/NaN, ktere se tise sirilo dal.
        // (Presna nula, ne epsilon: legitimne male skalovani ma male det a invertovat
        //  se da - prah by musel byt normalizovany velikosti matice.)
        if (det == 0.0f) {
            (*this) = Mtx4(
                        0.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 0.0f, 0.0f,
                        0.0f, 0.0f, 0.0f, 0.0f
                      );
            return *this;
        }

        float invDet = 1.0f / det;

        // Inverse of 3x3 block
        r.at(0, 0) = (r11 * r22 - r12 * r21) * invDet;
        r.at(0, 1) = -(r01 * r22 - r02 * r21) * invDet;
        r.at(0, 2) = (r01 * r12 - r02 * r11) * invDet;

        r.at(1, 0) = -(r10 * r22 - r12 * r20) * invDet;
        r.at(1, 1) = (r00 * r22 - r02 * r20) * invDet;
        r.at(1, 2) = -(r00 * r12 - r02 * r10) * invDet;

        r.at(2, 0) = (r10 * r21 - r11 * r20) * invDet;
        r.at(2, 1) = -(r00 * r21 - r01 * r20) * invDet;
        r.at(2, 2) = (r00 * r11 - r01 * r10) * invDet;

        // Invert translation: -T * R^-1
        float tx = at(0, 3);
        float ty = at(1, 3);
        float tz = at(2, 3);

        r.at(0, 3) = -(tx * r.at(0, 0) + ty * r.at(0, 1) + tz * r.at(0, 2));
        r.at(1, 3) = -(tx * r.at(1, 0) + ty * r.at(1, 1) + tz * r.at(1, 2));
        r.at(2, 3) = -(tx * r.at(2, 0) + ty * r.at(2, 1) + tz * r.at(2, 2));

        // Last row stays the same
        r.at(3, 0) = 0;
        r.at(3, 1) = 0;
        r.at(3, 2) = 0;
        r.at(3, 3) = 1;

        *this = r;
        return *this;
    }


    Mtx4& Mtx4::translate(float x, float y, float z) {
        *this = *this * Mtx4::Translation(x, y, z);
        return *this;
    }

    Mtx4& Mtx4::scale(float x, float y, float z) {
        *this = *this * Mtx4::Scaling(x, y, z);
        return *this;
    }

    Mtx4& Mtx4::scale(float factor) {
        *this = *this * Mtx4::Scaling(factor);
        return *this;
    }

    Mtx4& Mtx4::rotateX(float a) {
        *this = *this * Mtx4::RotationX(a);
        return *this;
    }

    Mtx4& Mtx4::rotateY(float a) {
        *this = *this * Mtx4::RotationY(a);
        return *this;
    }

    Mtx4& Mtx4::rotateZ(float a) {
        *this = *this * Mtx4::RotationZ(a);
        return *this;
    }

    Mtx4& Mtx4::multiply(const Mtx4& m)
    {
        (*this) *= m;
        return *this;
    }

    Mtx4& Mtx4::add(const Mtx4& m)
    {
        (*this) += m;
        return *this;
    }

    Mtx4& Mtx4::subtract(const Mtx4& m)
    {
        (*this) -= m;
        return *this;
    }

    Mtx4& Mtx4::multiply(float k)
    {
        for (int i = 0; i < 16; i++)
            data[i] *= k;

        return *this;
    }

    Mtx4 Mtx4::transposed() const
    {
        Mtx4 r = *this;
        r.transpose();
        return r;
    }

    Mtx4 Mtx4::inverted() const
    {
        Mtx4 r = *this;
        r.inverse();
        return r;
    }

    Mtx4 Mtx4::invertedAffine() const
    {
        Mtx4 r = *this;
        r.inverseAffine();
        return r;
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

    Mtx4 Mtx4::Translation(float x, float y, float z) {
        return Mtx4(
            1, 0, 0, x,
            0, 1, 0, y,
            0, 0, 1, z,
            0, 0, 0, 1
        );
    }


    Mtx4 Mtx4::Scaling(float x, float y, float z) {
        return Mtx4(
            x, 0, 0, 0,
            0, y, 0, 0,
            0, 0, z, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::Scaling(float factor) {
        return Mtx4(
            factor, 0, 0, 0,
            0, factor, 0, 0,
            0, 0, factor, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::RotationX(float a) {
        float c = cos(a), s = sin(a);
        return Mtx4(
            1, 0, 0, 0,
            0, c, -s, 0,
            0, s, c, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::RotationY(float a) {
        float c = cos(a), s = sin(a);
        return Mtx4(
            c, 0, s, 0,
            0, 1, 0, 0,
            -s, 0, c, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::RotationZ(float a) {
        float c = cos(a), s = sin(a);
        return Mtx4(
            c, -s, 0, 0,
            s, c, 0, 0,
            0, 0, 1, 0,
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::LookAt(const Vec4& eye, const Vec4& target, const Vec4& up) {
        Vec4 f = Vec4::normalize(target - eye);
        Vec4 s = Vec4::normalize(Vec4::cross(f, up));
        Vec4 u = Vec4::cross(s, f);

        return Mtx4(
            s.x, s.y, s.z, -Vec4::dot(s, eye),
            u.x, u.y, u.z, -Vec4::dot(u, eye),
            -f.x, -f.y, -f.z, Vec4::dot(f, eye),
            0, 0, 0, 1
        );
    }

    Mtx4 Mtx4::Perspective(float fovRad, float aspect, float nearZ, float farZ) {
        float f = 1.0f / tan(fovRad * 0.5f);
        return Mtx4(
            f / aspect, 0, 0, 0,
            0, f, 0, 0,
            0, 0, (farZ + nearZ) / (nearZ - farZ), (2 * farZ * nearZ) / (nearZ - farZ),
            0, 0, -1, 0
        );
    }

    Mtx4 Mtx4::Orthographic(float left, float right, float bottom, float top, float nearZ, float farZ) {
        // Stejna konvence jako Perspective: kamera hledi po -Z a rozsah
        // [nearZ, farZ] se mapuje na NDC z v [-1, +1].
        // Drive tady bylo 1/(farZ-nearZ) bez negace, tedy mapovani na [0, 1]
        // a bez otoceni znamenka - prepnuti projekce by obratilo depth test.
        return Mtx4(
            2 / (right - left), 0, 0, -(right + left) / (right - left),
            0, 2 / (top - bottom), 0, -(top + bottom) / (top - bottom),
            0, 0, -2 / (farZ - nearZ), -(farZ + nearZ) / (farZ - nearZ),
            0, 0, 0, 1
        );
    }

    float Mtx4::determinant() const {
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


    std::string Mtx4::toString() const {
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(3);

        // 1) Najdi nejdelší řetězec mezi všemi hodnotami
        int maxWidth = 0;
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                std::ostringstream tmp;
                tmp << std::fixed << std::setprecision(3) << at(r, c);
                int len = (int)tmp.str().length();
                if (len > maxWidth)
                    maxWidth = len;
            }
        }

        // 2) Vypiš matici se zarovnáním
        std::ostringstream out;
        out << std::fixed << std::setprecision(3);

        for (int r = 0; r < 4; r++) {
            out << "[ ";
            for (int c = 0; c < 4; c++) {
                out << std::setw(maxWidth) << at(r, c);
                if (c < 3) out << ", ";
            }
            out << " ]\n";
        }

        return out.str();
    }

    std::string Mtx4::toStringDetail() const {
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(3);

        // 1) Najdi nejdelší formátovanou hodnotu v matici
        int maxWidth = 0;
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                std::ostringstream tmp;
                tmp << std::fixed << std::setprecision(3) << at(r, c);
                maxWidth = std::max<int>(maxWidth, static_cast<int>(tmp.str().length()));
            }
        }

        // 2) Spočítej délky sloupců
        float colLen[4];
        for (int c = 0; c < 4; c++) {
            float x = at(0, c);
            float y = at(1, c);
            float z = at(2, c);
            float w = at(3, c);
            colLen[c] = std::sqrt(x * x + y * y + z * z + w * w);
        }

        // 3) Najdi max šířku i pro normy
        int maxNormWidth = 0;
        for (int c = 0; c < 4; c++) {
            std::ostringstream tmp;
            tmp << std::fixed << std::setprecision(3) << colLen[c];
            maxNormWidth = std::max<int>(maxNormWidth, static_cast<int>(tmp.str().length()));
        }

        // 4) Vypiš matici
        for (int r = 0; r < 4; r++) {
            ss << "[ ";
            for (int c = 0; c < 4; c++) {
                ss << std::setw(maxWidth) << at(r, c);
                if (c < 3) ss << ", ";
            }
            ss << " ]\n";
        }

        ss << std::endl;

        // 5) Vypiš normy sloupců
        ss << "  ";
        for (int c = 0; c < 4; c++) {
            ss << std::setw(maxWidth) << colLen[c];
            if (c < 3) ss << "  ";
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



