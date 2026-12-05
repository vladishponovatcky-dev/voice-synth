#pragma once
#include "Types.h"

namespace vs
{
// Анализ напетого звука (моно, любая частота дискретизации). Долго (до пары секунд) — вызывать не из аудиопотока.
Profile analyse (const std::vector<float>& mono, double sampleRate, int type);

// Детектор высоты YIN (нужен и тестам)
struct Pitch { float hz = 0.0f; float conf = 0.0f; };
Pitch yin (const float* x, int n, double sr, float fmin, float fmax);
}
