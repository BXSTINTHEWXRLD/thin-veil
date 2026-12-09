#include "Analysis.h"
#include <algorithm>
#include <cmath>

namespace veil
{
static const char* kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

juce::String noteName (int pc) { return kNames[((pc % 12) + 12) % 12]; }
juce::String keyName (int tonic, bool minor) { return noteName (tonic) + (minor ? " minor" : " major"); }

bool pcInScale (int pc, int tonic, bool minor)
{
    static const int maj[12] = { 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1 };
    static const int min[12] = { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 1 };
    const int d = (((pc - tonic) % 12) + 12) % 12;
    return (minor ? min[d] : maj[d]) != 0;
}

static float correlate (const float* a, const float* b)
{
    float ma = 0.f, mb = 0.f;
    for (int i = 0; i < 12; ++i) { ma += a[i]; mb += b[i]; }
    ma /= 12.f; mb /= 12.f;
    float num = 0.f, da = 0.f, db = 0.f;
    for (int i = 0; i < 12; ++i)
    {
        const float x = a[i] - ma, y = b[i] - mb;
        num += x * y; da += x * x; db += y * y;
    }
    return num / (std::sqrt (da * db) + 1.0e-9f);
}

Analysis analyseFile (const juce::File& file)
{
    Analysis out;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 4096 || reader->sampleRate < 8000.0)
        return out;

    const double sr = reader->sampleRate;
    const int n = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (sr * 90.0));

    juce::AudioBuffer<float> buf ((int) juce::jmax (1u, reader->numChannels), n);
    reader->read (&buf, 0, n, 0, true, true);

    std::vector<float> mono ((size_t) n, 0.f);
    for (int c = 0; c < buf.getNumChannels(); ++c)
    {
        const float* p = buf.getReadPointer (c);
        for (int i = 0; i < n; ++i) mono[(size_t) i] += p[i];
    }

    const double dur = (double) n / sr;

    // ---------------------------------------------------------------- chroma frames
    const int fftOrder = 12, fftSize = 1 << fftOrder, hop = fftSize / 2;
    juce::dsp::FFT fft (fftOrder);
    juce::dsp::WindowingFunction<float> window ((size_t) fftSize, juce::dsp::WindowingFunction<float>::hann);
    std::vector<float> fftData ((size_t) fftSize * 2);

    std::vector<int> binPc ((size_t) fftSize / 2, -1);
    for (int k = 1; k < fftSize / 2; ++k)
    {
        const double f = (double) k * sr / fftSize;
        if (f >= 65.0 && f <= 2100.0)
        {
            const int midi = (int) std::lround (12.0 * std::log2 (f / 440.0) + 69.0);
            binPc[(size_t) k] = ((midi % 12) + 12) % 12;
        }
    }

    struct Frame { double t; std::array<float, 12> c; };
    std::vector<Frame> frames;
    for (int start = 0; start + fftSize <= n; start += hop)
    {
        std::fill (fftData.begin(), fftData.end(), 0.f);
        std::copy (mono.begin() + start, mono.begin() + start + fftSize, fftData.begin());
        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        Frame fr;
        fr.t = ((double) start + fftSize * 0.5) / sr;
        fr.c.fill (0.f);
        for (int k = 1; k < fftSize / 2; ++k)
            if (binPc[(size_t) k] >= 0)
                fr.c[(size_t) binPc[(size_t) k]] += std::sqrt (fftData[(size_t) k]);
        frames.push_back (fr);
    }
    if (frames.empty()) return out;

    // ---------------------------------------------------------------- key guesses
    std::array<float, 12> global;
    global.fill (0.f);
    for (auto& f : frames)
        for (size_t i = 0; i < 12; ++i) global[i] += f.c[i];

    static const float majP[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
    static const float minP[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };

    for (int t = 0; t < 12; ++t)
    {
        float rmaj[12], rmin[12];
        for (int i = 0; i < 12; ++i)
        {
            rmaj[i] = majP[((i - t) + 12) % 12];
            rmin[i] = minP[((i - t) + 12) % 12];
        }
        KeyGuess a; a.tonic = t; a.minor = false; a.score = correlate (global.data(), rmaj);
        KeyGuess b; b.tonic = t; b.minor = true;  b.score = correlate (global.data(), rmin);
        out.keys.push_back (a);
        out.keys.push_back (b);
    }
    std::sort (out.keys.begin(), out.keys.end(), [] (const KeyGuess& x, const KeyGuess& y) { return x.score > y.score; });
    out.keys.resize (6);

    // ---------------------------------------------------------------- tempo (onset autocorrelation)
    const int tOrder = 10, tSize = 1 << tOrder, tHop = tSize / 2;
    juce::dsp::FFT tfft (tOrder);
    juce::dsp::WindowingFunction<float> twin ((size_t) tSize, juce::dsp::WindowingFunction<float>::hann);
    std::vector<float> tdata ((size_t) tSize * 2), prev ((size_t) tSize / 2, 0.f), env;
    const int maxBin = juce::jmin (tSize / 2 - 1, (int) (5000.0 * tSize / sr));

    for (int start = 0; start + tSize <= n; start += tHop)
    {
        std::fill (tdata.begin(), tdata.end(), 0.f);
        std::copy (mono.begin() + start, mono.begin() + start + tSize, tdata.begin());
        twin.multiplyWithWindowingTable (tdata.data(), (size_t) tSize);
        tfft.performFrequencyOnlyForwardTransform (tdata.data());
        float flux = 0.f;
        for (int k = 1; k <= maxBin; ++k)
        {
            const float m = std::log1p (10.f * tdata[(size_t) k]);
            const float d = m - prev[(size_t) k];
            if (d > 0.f) flux += d;
            prev[(size_t) k] = m;
        }
        env.push_back (flux);
    }

    double estBpm = 100.0;
    if (env.size() > 64)
    {
        double mean = 0.0;
        for (float v : env) mean += v;
        mean /= (double) env.size();
        for (auto& v : env) v -= (float) mean;

        const double envRate = sr / tHop;
        auto acf = [&] (double lag)
        {
            const int l0 = (int) lag;
            const double fr = lag - l0;
            if (l0 + 1 >= (int) env.size() - 1) return 0.0;
            double s0 = 0.0, s1 = 0.0;
            const int cnt = (int) env.size() - l0 - 1;
            for (int i = 0; i < cnt; ++i)
            {
                s0 += (double) env[(size_t) i] * env[(size_t) (i + l0)];
                s1 += (double) env[(size_t) i] * env[(size_t) (i + l0 + 1)];
            }
            return ((1.0 - fr) * s0 + fr * s1) / cnt;
        };

        double best = -1.0e30;
        for (double bpm = 60.0; bpm <= 200.0; bpm += 0.5)
        {
            const double lag = envRate * 60.0 / bpm;
            const double prior = std::exp (-0.5 * std::pow (std::log2 (bpm / 100.0) / 0.9, 2.0));
            const double s = (acf (lag) + 0.5 * acf (2.0 * lag)) * prior;
            if (s > best) { best = s; estBpm = bpm; }
        }
    }

    // Loops and chops usually span a whole number of bars, which gives an exact tempo.
    static const int barOptions[] = { 1, 2, 4, 8, 16 };
    int bestBars = -1;
    double bestDist = 1.0e9, bestBpm = estBpm;
    for (int b : barOptions)
    {
        const double bpmN = b * 240.0 / dur;
        if (bpmN < 55.0 || bpmN > 210.0) continue;
        const double dist = std::abs (std::log2 (bpmN / estBpm));
        if (dist < bestDist) { bestDist = dist; bestBars = b; bestBpm = bpmN; }
    }

    if (bestBars > 0 && bestDist < 0.12)
    {
        out.bpm = bestBpm;
        out.bars = bestBars;
    }
    else
    {
        out.bpm = estBpm;
        out.bars = juce::jlimit (1, 16, (int) std::lround (dur * estBpm / 240.0));
    }

    out.durationSec = dur;
    out.fileName = file.getFileName();

    // ---------------------------------------------------------------- per-bar chroma
    out.barChroma.assign ((size_t) out.bars, std::array<float, 12>());
    for (auto& c : out.barChroma) c.fill (0.f);
    const double barSec = dur / out.bars;
    for (auto& f : frames)
    {
        const int idx = juce::jlimit (0, out.bars - 1, (int) (f.t / barSec));
        for (size_t i = 0; i < 12; ++i) out.barChroma[(size_t) idx][i] += f.c[i];
    }

    out.valid = true;
    return out;
}

std::vector<Chord> chordsForKey (const Analysis& a, int tonic, bool minor)
{
    std::vector<Chord> out;
    for (const auto& c : a.barChroma)
    {
        float norm = 0.f;
        for (float v : c) norm += v * v;
        norm = std::sqrt (norm);

        Chord bestChord;
        bestChord.root = tonic;
        bestChord.minor = minor;

        if (norm > 1.0e-6f)
        {
            float best = -1.0e9f;
            for (int root = 0; root < 12; ++root)
                for (int m = 0; m < 2; ++m)
                {
                    const int third = (root + (m ? 3 : 4)) % 12;
                    const int fifth = (root + 7) % 12;
                    float score = (c[(size_t) root] * 1.0f + c[(size_t) third] * 0.8f + c[(size_t) fifth] * 0.9f) / (norm * 1.73f);
                    if (pcInScale (root, tonic, minor) && pcInScale (third, tonic, minor) && pcInScale (fifth, tonic, minor))
                        score += 0.1f;
                    if (score > best)
                    {
                        best = score;
                        bestChord.root = root;
                        bestChord.minor = (m == 1);
                    }
                }
        }
        out.push_back (bestChord);
    }
    return out;
}
}
