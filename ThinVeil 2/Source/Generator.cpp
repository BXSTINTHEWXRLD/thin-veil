#include "Generator.h"
#include <algorithm>
#include <cmath>

namespace veil
{
const char* vibeNames[kNumVibes] = { "soulful", "dark", "dreamy", "lifted", "tense" };

namespace
{
struct Vibe
{
    float density, sync, vel, len;
    int ext;                          // 0 triads, 1 sevenths, 2 sevenths + 9th
    std::vector<int> majorScale, minorScale;
};

const Vibe& vibeParams (int i)
{
    static const std::vector<Vibe> v = {
        { 0.45f, 0.60f,  92.0f, 0.85f, 1, { 0, 2, 4, 7, 9 },          { 0, 2, 3, 5, 7, 9, 10 } },  // soulful
        { 0.35f, 0.35f, 100.0f, 1.00f, 0, { 0, 2, 4, 5, 7, 9, 11 },   { 0, 1, 3, 5, 7, 8, 10 } },  // dark
        { 0.25f, 0.30f,  78.0f, 1.10f, 2, { 0, 2, 4, 6, 7, 9, 11 },   { 0, 2, 3, 5, 7, 9, 10 } },  // dreamy
        { 0.60f, 0.50f, 100.0f, 0.70f, 1, { 0, 2, 4, 5, 7, 9, 11 },   { 0, 3, 5, 7, 10 } },        // lifted
        { 0.55f, 0.75f, 105.0f, 0.50f, 0, { 0, 2, 4, 5, 7, 9, 11 },   { 0, 2, 3, 5, 7, 8, 11 } }   // tense
    };
    return v[(size_t) std::clamp (i, 0, kNumVibes - 1)];
}

// Turns 16th-note step numbers (0..15) into beat positions inside one 4-beat bar.
std::vector<double> barPositions (const std::vector<int>& steps, int feel)
{
    std::vector<double> p;
    if (feel == 0)
    {
        for (int s : steps) if (s < 8) p.push_back (s * 0.5);              // half-time: stretch, keep first half
    }
    else if (feel == 2)
    {
        for (int r = 0; r < 2; ++r)
            for (int s : steps) p.push_back (s * 0.125 + r * 2.0);         // double-time: squash, repeat twice
    }
    else
    {
        for (int s : steps) p.push_back (s * 0.25);
    }
    std::sort (p.begin(), p.end());
    p.erase (std::unique (p.begin(), p.end()), p.end());
    return p;
}

int velocityFor (const Vibe& v, juce::Random& rng, float scale, int spread)
{
    const int jitter = rng.nextInt (spread * 2 + 1) - spread;
    return std::clamp ((int) (v.vel * scale) + jitter, 25, 127);
}

// ------------------------------------------------------------------ bass
void makeBass (Pattern& p, const std::vector<Chord>& chords, const Vibe& v, juce::Random& rng, int feel, int bars)
{
    static const int syncSteps[] = { 3, 6, 10, 11, 14 };
    std::vector<int> steps;
    for (int s = 0; s < 16; ++s)
    {
        float prob;
        if (s == 0) prob = 1.0f;
        else if (s == 8) prob = 0.55f + 0.3f * v.density;
        else if (std::find (std::begin (syncSteps), std::end (syncSteps), s) != std::end (syncSteps))
            prob = v.density * 0.3f + v.sync * 0.35f;
        else if (s % 4 == 0) prob = v.density * 0.8f;
        else if (s % 2 == 0) prob = v.density * 0.35f;
        else prob = v.density * 0.12f;
        if (rng.nextFloat() < prob) steps.push_back (s);
    }
    if (steps.size() < 2) steps.push_back (8);
    std::sort (steps.begin(), steps.end());
    steps.erase (std::unique (steps.begin(), steps.end()), steps.end());

    for (int b = 0; b < bars; ++b)
    {
        auto pos = barPositions (steps, feel);
        if (b % 4 == 3 && pos.size() > 1)                       // small fill at the end of each 4-bar phrase
            pos.push_back (3.5), std::sort (pos.begin(), pos.end()), pos.erase (std::unique (pos.begin(), pos.end()), pos.end());

        const Chord& ch = chords[(size_t) std::min (b, (int) chords.size() - 1)];
        const Chord& nx = chords[(size_t) ((b + 1) % (int) chords.size())];

        for (size_t j = 0; j < pos.size(); ++j)
        {
            const double start = b * 4.0 + pos[j];
            const double next  = (j + 1 < pos.size()) ? b * 4.0 + pos[j + 1] : (b + 1) * 4.0;

            int semis = ch.root;
            if (j > 0)
            {
                const float r = rng.nextFloat();
                if (r < 0.50f) semis = ch.root;
                else if (r < 0.70f) semis = ch.root + 7;
                else if (r < 0.85f) semis = ch.root + 12;
                else semis = ch.root + (ch.minor ? 10 : 7);
            }
            if (j == pos.size() - 1 && nx.root != ch.root && rng.nextFloat() < 0.45f)
                semis = nx.root + (rng.nextBool() ? 1 : -1);    // chromatic approach into the next chord

            int note = 36 + semis;
            if (note >= 60) note -= 12;

            Note nt;
            nt.start = start;
            nt.length = std::max (0.1, (next - start) * v.len);
            nt.note = note;
            nt.velocity = velocityFor (v, rng, j == 0 ? 1.1f : 0.95f, 8);
            p.notes.push_back (nt);
        }
    }
}

// ------------------------------------------------------------------ chords
std::vector<int> voice (const Chord& c, int ext, double prevMean, double& meanOut)
{
    std::vector<int> iv = { 0, c.minor ? 3 : 4, 7 };
    if (ext >= 1) iv.push_back (c.minor ? 10 : 11);
    if (ext >= 2) iv.push_back (14);

    const int base = 48 + c.root;
    std::vector<int> best;
    double bestCost = 1.0e9;

    for (int inv = 0; inv < (int) iv.size(); ++inv)
    {
        std::vector<int> n;
        for (int k = 0; k < (int) iv.size(); ++k)
            n.push_back (base + iv[(size_t) k] + (k < inv ? 12 : 0));

        double mean = 0.0;
        for (int x : n) mean += x;
        mean /= (double) n.size();

        const int shift = (int) std::lround ((62.0 - mean) / 12.0) * 12;
        for (auto& x : n) x += shift;
        mean += shift;

        double cost = std::abs (mean - 62.0);
        if (prevMean > 0.0) cost += 0.6 * std::abs (mean - prevMean);
        if (cost < bestCost) { bestCost = cost; best = n; meanOut = mean; }
    }
    return best;
}

void makeChords (Pattern& p, const std::vector<Chord>& chords, const Vibe& v, juce::Random& rng, int feel, int bars, int rhythmIndex)
{
    static const std::vector<std::vector<int>> rhythms = { { 0 }, { 0, 6, 10 }, { 0, 3, 8, 11 }, { 2, 7, 10, 14 } };
    const auto& steps = rhythms[(size_t) (rhythmIndex % 4)];
    double prevMean = -1.0;

    for (int b = 0; b < bars; ++b)
    {
        const Chord& ch = chords[(size_t) std::min (b, (int) chords.size() - 1)];
        double mean = 0.0;
        const auto notes = voice (ch, v.ext, prevMean, mean);
        prevMean = mean;

        const auto pos = barPositions (steps, feel);
        for (size_t j = 0; j < pos.size(); ++j)
        {
            const double start = b * 4.0 + pos[j];
            const double next  = (j + 1 < pos.size()) ? b * 4.0 + pos[j + 1] : (b + 1) * 4.0;
            const double len   = std::max (0.12, (next - start) * (steps.size() == 1 ? 0.98 : v.len));
            for (int pitch : notes)
            {
                Note nt;
                nt.start = start;
                nt.length = len;
                nt.note = pitch;
                nt.velocity = velocityFor (v, rng, 0.78f, 6);
                p.notes.push_back (nt);
            }
        }
    }
}

// ------------------------------------------------------------------ melody
bool isChordTone (int pitch, const Chord& c)
{
    const int d = (((pitch - c.root) % 12) + 12) % 12;
    return d == 0 || d == (c.minor ? 3 : 4) || d == 7;
}

// Phrase-based melody: a motif with long, singing notes, an answering phrase, and a landing on the chord root.
void makeMelody (Pattern& p, const std::vector<Chord>& chords, const Vibe& v, juce::Random& rng, int feel, int bars, int tonic, bool minor)
{
    const auto& scale = minor ? v.minorScale : v.majorScale;
    std::vector<int> pool;
    for (int pitch = 60; pitch <= 88; ++pitch)
    {
        const int d = (((pitch - tonic) % 12) + 12) % 12;
        if (std::find (scale.begin(), scale.end(), d) != scale.end()) pool.push_back (pitch);
    }
    if (pool.size() < 5) return;
    const int last = (int) pool.size() - 1;

    auto chordAt = [&] (double beat) -> const Chord&
    {
        return chords[(size_t) std::clamp ((int) (beat / 4.0), 0, (int) chords.size() - 1)];
    };
    auto nearestIndex = [&] (int target)
    {
        int bi = 0, bd = 1000;
        for (int i = 0; i <= last; ++i)
            if (std::abs (pool[(size_t) i] - target) < bd) { bd = std::abs (pool[(size_t) i] - target); bi = i; }
        return bi;
    };
    auto snapToChordTone = [&] (int idx, const Chord& ch)
    {
        for (int d = 0; d <= 4; ++d)
        {
            const int up = idx + d, dn = idx - d;
            if (up <= last && isChordTone (pool[(size_t) up], ch)) return up;
            if (dn >= 0 && isChordTone (pool[(size_t) dn], ch)) return dn;
        }
        return idx;
    };
    auto snapToRoot = [&] (int idx, const Chord& ch)
    {
        int best = idx, bd = 1000;
        for (int i = 0; i <= last; ++i)
            if ((((pool[(size_t) i] - ch.root) % 12) + 12) % 12 == 0 && std::abs (i - idx) < bd) { bd = std::abs (i - idx); best = i; }
        return best;
    };

    // Rhythm templates in beats, each one fills 2 bars. Mostly long notes so the line can breathe.
    static const std::vector<std::vector<double>> templates = {
        { 1.5, 0.5, 1.0, 1.0, 4.0 },
        { 2.0, 1.0, 1.0, 1.0, 1.0, 2.0 },
        { 1.0, 0.5, 0.5, 2.0, 1.0, 3.0 },
        { 3.0, 1.0, 2.0, 2.0 },
        { 0.5, 0.5, 1.0, 2.0, 0.5, 0.5, 1.0, 2.0 },
        { 2.0, 2.0, 1.0, 1.0, 2.0 }
    };
    static const int lowSet[] = { 3, 0, 5 }, midSet[] = { 0, 1, 2, 5 }, highSet[] = { 1, 2, 4 };
    int pick;
    if (v.density < 0.35f) pick = lowSet[rng.nextInt (3)];
    else if (v.density < 0.5f) pick = midSet[rng.nextInt (4)];
    else pick = highSet[rng.nextInt (3)];

    const auto& tmpl = templates[(size_t) pick];
    const int n = (int) tmpl.size();

    // Contour in scale steps: mostly stepwise, an arch that rises then falls, leaps are followed by a step back.
    std::vector<int> deltas ((size_t) n, 0);
    for (int i = 1; i < n; ++i)
    {
        const int bias = (i < (n + 1) / 2) ? 1 : -1;
        const float r = rng.nextFloat();
        int d;
        if (r < 0.10f) d = 0;
        else if (r < 0.70f) d = (rng.nextFloat() < 0.7f ? bias : -bias);
        else if (r < 0.92f) d = 2 * (rng.nextFloat() < 0.6f ? bias : -bias);
        else d = 3 * (rng.nextFloat() < 0.6f ? bias : -bias);
        if (std::abs (deltas[(size_t) i - 1]) >= 3) d = (deltas[(size_t) i - 1] > 0 ? -1 : 1);
        deltas[(size_t) i] = d;
    }

    const double f = feel == 0 ? 2.0 : (feel == 2 ? 0.5 : 1.0);
    const double phraseLen = 8.0 * f;
    const double total = bars * 4.0;
    const double legato = std::clamp (0.75 + 0.25 * (double) v.len, 0.8, 1.0);

    int idx = nearestIndex (72);
    for (int ph = 0; (double) ph * phraseLen < total - 0.01; ++ph)
    {
        const bool answer = (ph % 2 == 1);
        const double t0 = ph * phraseLen;
        idx = snapToChordTone (idx, chordAt (t0));
        double t = t0;

        for (int i = 0; i < n; ++i)
        {
            const double dur = tmpl[(size_t) i] * f;
            if (t >= total - 0.01) break;

            int d = deltas[(size_t) i];
            if (answer && i == n / 2) d += (rng.nextBool() ? 1 : -1);   // answer phrase bends the motif slightly
            idx = std::clamp (idx + d, 0, last);

            const bool lastOfPhrase = (i == n - 1);
            const bool lastOfLoop = (t + dur >= total - 0.01);
            const bool downbeat = std::fmod (t, 2.0) < 0.001;
            if (downbeat || lastOfPhrase) idx = snapToChordTone (idx, chordAt (t));
            if (lastOfLoop) idx = snapToRoot (idx, chordAt (t));

            Note nt;
            nt.start = t;
            nt.length = lastOfPhrase ? dur - 0.06 : std::max (0.25, dur * legato);
            nt.note = pool[(size_t) idx];
            nt.velocity = std::clamp ((int) (v.vel * ((downbeat || dur >= 2.0) ? 1.1f : 0.98f)) + rng.nextInt (13) - 6, 70, 127);
            p.notes.push_back (nt);
            t += dur;
        }
    }
}

void fit (Pattern& p, int transpose, int lo, int hi)
{
    if (p.notes.empty()) return;
    int mn = 127, mx = 0;
    for (auto& n : p.notes) { mn = std::min (mn, n.note); mx = std::max (mx, n.note); }
    int s = transpose;
    if (mn + s < lo) s += 12;
    else if (mx + s > hi) s -= 12;
    for (auto& n : p.notes) n.note = std::clamp (n.note + s, 0, 127);
}
} // namespace

Pattern generate (const Analysis& a, const std::vector<Chord>& chords, const Request& r)
{
    Pattern p;
    if (! a.valid || chords.empty()) return p;

    const Vibe& v = vibeParams (r.vibe);
    juce::Random rng ((juce::int64) (r.candidate * 7919 + r.variation * 104729 + r.vibe * 31 + (int) r.part * 17 + 1));
    p.lengthBeats = a.bars * 4.0;

    switch (r.part)
    {
        case Part::Bass:   makeBass (p, chords, v, rng, r.feel, a.bars);                                   fit (p, r.transpose, 28, 60); break;
        case Part::Chords: makeChords (p, chords, v, rng, r.feel, a.bars, r.candidate + r.variation);     fit (p, r.transpose, 45, 84); break;
        case Part::Melody: makeMelody (p, chords, v, rng, r.feel, a.bars, r.tonic, r.minor);               fit (p, r.transpose, 60, 90); break;
    }

    for (auto& n : p.notes)
        n.length = std::max (0.08, std::min (n.length, p.lengthBeats - n.start - 0.01));

    return p;
}
}
