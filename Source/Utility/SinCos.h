#pragma once

#include <array>

namespace Ark::Utility
{
    struct SinCos
    {
        float sine;
        float cosine;
    };

    // 1度の回転を繰り返して第1象限を作り、90度ごとに成分を入れ替える
    inline constexpr auto SIN_COS_TABLE = []()
    {
        constexpr double SIN_ONE      = 0.01745240643728351;
        constexpr double COS_ONE      = 0.9998476951563913;
        std::array<SinCos, 360> table = {};
        double sine                   = 0.0;
        double cosine                 = 1.0;
        for(int degree = 0; degree < 90; ++degree)
        {
            const float s = static_cast<float>(sine);
            const float c = static_cast<float>(cosine);
            table[degree] = {s, c};
            table[degree + 90]  = {c, -s};
            table[degree + 180] = {-s, -c};
            table[degree + 270] = {-c, s};

            const double nextSine = sine * COS_ONE + cosine * SIN_ONE;
            cosine = cosine * COS_ONE - sine * SIN_ONE;
            sine   = nextSine;
        }
        return table;
    }();

    // -------------------------------------------------------------------
    // 負の角度や複数周の角度も0～359度に収める
    // -------------------------------------------------------------------
    constexpr SinCos sinCosDegrees(int degrees)
    {
        const int index = degrees % 360;
        return SIN_COS_TABLE[index < 0 ? index + 360 : index];
    }
}
