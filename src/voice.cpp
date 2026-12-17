#include "voice.h"
#include <algorithm>
#include <cmath>

namespace nice_gfx_avatar {
namespace {
#include "voice_coefficients.inc"

constexpr int bands = sizeof(edges) / sizeof(edges[0]) - 2;
static_assert(bands + 1 == sizeof(discriminants[0]) / sizeof(float), "Filter bank and model must match");

// The last 48 samples at 4 kHz are compared with delays corresponding to
// 71-500 Hz. Normalizing both windows makes this independent of input gain.
bool periodic(const float (&signal)[112]) {
    const float* current = signal + 64;
    float energy = 0;
    for (int i = 0; i < 48; ++i) energy += current[i] * current[i];
    for (int lag = 8; lag <= 56; ++lag) {
        const float* delayed = current - lag;
        float cross = 0, delayedEnergy = 0;
        for (int i = 0; i < 48; ++i) {
            cross += current[i] * delayed[i];
            delayedEnergy += delayed[i] * delayed[i];
        }
        if (cross > 0 && cross * cross > .72f * .72f * energy * delayedEnergy) return true;
    }
    return false;
}

// Return the positive-frequency power bins of a 128-point radix-2 FFT.
// The same quarter-wave table supplies the Hann window and all twiddles.
void spectrum(const float* samples, float mean, float* real) {
    float imag[128]{};
    int reversed = 0;
    for (int i = 0; i < 128; ++i) {
        const int distance = std::min(i, 128-i);
        const float cosine = distance < 32 ? quarterSine[32-distance] : -quarterSine[distance-32];
        real[reversed] = (samples[i]-mean) * (.5f-.5f*cosine);
        int bit = 64;
        while (bit && (reversed & bit)) { reversed ^= bit; bit >>= 1; }
        reversed ^= bit;
    }
    for (int half = 1; half < 128; half *= 2) {
        for (int j = 0; j < half; ++j) {
            const int k = j * (64/half);
            const float wr = k < 32 ? quarterSine[32-k] : -quarterSine[k-32];
            const float wi = -quarterSine[std::min(k, 64-k)];
            for (int a = j; a < 128; a += 2*half) {
                const int b = a+half;
                const float r = wr*real[b] - wi*imag[b];
                const float s = wi*real[b] + wr*imag[b];
                real[b] = real[a]-r;
                imag[b] = imag[a]-s;
                real[a] += r;
                imag[a] += s;
            }
        }
    }
    for (int i = 0; i <= 64; ++i) real[i] = real[i]*real[i] + imag[i]*imag[i];
}

Viseme classify(const float* samples, float mean) {
    float power[128];
    spectrum(samples, mean, power);
    // The Hann window spreads a single tone across neighboring bins. A
    // sustained hum or whistle can be periodic but has no vowel envelope.
    float total = 0, outside = 0;
    const int strongest = static_cast<int>(std::max_element(power, power+65) - power);
    for (int k = 0; k <= 64; ++k) {
        total += power[k];
        if (k < strongest-3 || k > strongest+3) outside += power[k];
    }
    if (outside < .001f*total) return Viseme::Rest;

    float features[bands];
    float peak = 0, average = 0;
    for (int i = 0; i < bands; ++i) {
        const int left = edges[i], center = edges[i+1], right = edges[i+2];
        float rising = 0, falling = 0;
        for (int k = left+1; k < center; ++k) rising += power[k] * (k-left);
        for (int k = center; k < right; ++k) falling += power[k] * (right-k);
        features[i] = rising/(center-left) + falling/(right-center);
        peak = std::max(peak, features[i]);
    }
    for (float& value : features) {
        value = std::log2(std::max(value, peak*1e-7f + 1e-20f));
        average += value;
    }
    average /= bands;
    for (float& value : features) value -= average;

    float best = -1e30f;
    int winner = 0;
    for (int model = 0; model < 15; ++model) {
        const float* w = discriminants[model];
        float score = w[bands];
        for (int i = 0; i < bands; ++i) score += w[i]*features[i];
        if (score > best) { best = score; winner = model; }
    }
    return static_cast<Viseme>(1 + winner/3);
}
}  // namespace

void Voice::reset() { *this = Voice{}; }

Speech Voice::push(const std::int16_t* pcm) {
    if (!pcm) return {};
    // Accumulate the DC offset exactly before measuring the AC energy.
    int sum = 0;
    for (int i = 0; i < 256; ++i) sum += pcm[i];
    const float dc = sum / 256.f;
    float power = 0, difference = 0;
    for (int i = 0; i < 256; ++i) {
        const float s = pcm[i]-dc;
        const float d = pcm[i]-pcm[i ? i-1 : 0];
        power += s*s;
        difference += d*d;
    }
    const float rms = std::sqrt(power/256) / 32768;
    Speech out;
    out.energy = std::min(1.f, 5*rms);
    level_ = std::max({.025f, rms, level_*.985f});
    if (rms < .002f) {
        std::fill_n(history_, 48, 0.f);
        candidate_ = shape_ = Viseme::Rest;
        jaw_ = 0; round_ = .5f; missed_ = 0;
        return out;
    }

    float samples[128], signal[112];
    std::copy_n(history_, 48, signal);
    float mean = 0;
    for (int i = 0; i < 128; ++i) {
        const int j = 2*i;
        samples[i] = (pcm[std::max(0,j-1)] + 3*(pcm[j]+pcm[j+1]) + pcm[std::min(255,j+2)])*.125f - dc;
        mean += samples[i];
    }
    mean /= 128;
    for (int i = 0; i < 64; ++i) signal[48+i] = .5f*(samples[2*i]+samples[2*i+1])-mean;
    std::copy_n(signal+64, 48, history_);

    Viseme next = Viseme::Rest;
    if (difference <= 1.15f*power && periodic(signal)) next = classify(samples, mean);
    if (next != Viseme::Rest) {
        if (shape_ == Viseme::Rest || next == candidate_) shape_ = next;
        candidate_ = next;
        missed_ = 0;
        constexpr float aperture[] = {0, .96f, .34f, .38f, .62f, .70f};
        constexpr float rounding[] = {.5f, .35f, .12f, .94f, .24f, .84f};
        const int index = static_cast<int>(shape_);
        const float target = aperture[index]*(.28f+.72f*std::sqrt(rms/level_));
        jaw_ += (target-jaw_)*(target > jaw_ ? .65f : .40f);
        round_ += .5f*(rounding[index]-round_);
    } else {
        candidate_ = Viseme::Rest;
        if (shape_ == Viseme::Rest || ++missed_ >= 2) {
            shape_ = Viseme::Rest;
            jaw_ = 0; round_ = .5f;
            return out;
        }
        jaw_ *= .65f;
    }
    out.shape = shape_;
    out.open = jaw_;
    out.round = round_;
    return out;
}
}  // namespace nice_gfx_avatar
