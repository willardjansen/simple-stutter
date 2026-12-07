/*
    Simple Stutter -- tempo-synced beat repeat and stutter for audio.
    Copyright (C) 2026 Willard Jansen

    This program is free software: you can redistribute it and/or modify it under the
    terms of the GNU Affero General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later version.

    This program is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
    PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

    You should have received a copy of the GNU Affero General Public License along with
    this program. If not, see <https://www.gnu.org/licenses/>.
*/

/*
    Headless harness: drives the engine directly, and the processor through a fake play
    head for triggering (quantize snap, Auto windows, MIDI notes, transport stops). Run
    the StutterTest target; exit code 0 == pass.

    Unless a test says otherwise: 48 kHz, 120 BPM, so a quarter is 24000 samples and a
    1/16 is 6000. Input is noise, so a match can only come from the right slice.
*/

#include "../Source/BrakeEngine.h"
#include "../Source/WobbleEngine.h"
#include "../Source/PluginProcessor.h"
#include "../Source/StutterEngine.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <functional>
#include <iostream>
#include <vector>

//==============================================================================
namespace
{

constexpr double testSampleRate = 48000.0;
constexpr int sixteenth = 6000;
constexpr int fade = 96;            // engine tests
constexpr int processorFade = 144;  // the plug-in's default 3 ms

int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  [ok]   " : "  [FAIL] ") << what << std::endl;

    if (! condition)
        ++failures;
}

void section (const char* name)
{
    std::cout << std::endl << name << std::endl;
}

using Signal = std::array<std::vector<float>, 2>;

Signal noise (int length, int seed = 1)
{
    Signal s;
    juce::Random random (seed);

    for (auto& channel : s)
    {
        channel.resize ((size_t) length);

        for (auto& x : channel)
            x = random.nextFloat() * 2.0f - 1.0f;
    }

    return s;
}

Signal sine (int length, double hz)
{
    Signal s;

    for (int ch = 0; ch < 2; ++ch)
    {
        s[(size_t) ch].resize ((size_t) length);

        for (int i = 0; i < length; ++i)
            s[(size_t) ch][(size_t) i] = (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / testSampleRate + ch);
    }

    return s;
}

/** out[at + k] == expected[from + k] * gain for k in [begin, end), on both channels. */
bool matches (const Signal& out, int at, const Signal& expected, int from, int begin, int end, float gain = 1.0f)
{
    for (int ch = 0; ch < 2; ++ch)
        for (int k = begin; k < end; ++k)
            if (std::abs (out[(size_t) ch][(size_t) (at + k)] - expected[(size_t) ch][(size_t) (from + k)] * gain) > 1.0e-5f)
                return false;

    return true;
}

bool silent (const Signal& out, int begin, int end)
{
    for (const auto& channel : out)
        for (int i = begin; i < end; ++i)
            if (channel[(size_t) i] != 0.0f)
                return false;

    return true;
}

bool sameSignal (const Signal& a, const Signal& b, float tolerance = 1.0e-6f)
{
    for (int ch = 0; ch < 2; ++ch)
        for (size_t i = 0; i < a[(size_t) ch].size(); ++i)
            if (std::abs (a[(size_t) ch][i] - b[(size_t) ch][i]) > tolerance)
                return false;

    return true;
}

bool finite (const Signal& s)
{
    for (const auto& channel : s)
        for (auto x : channel)
            if (! std::isfinite (x) || std::abs (x) > 4.0f)
                return false;

    return true;
}

float largestStep (const Signal& s, int begin, int end)
{
    auto largest = 0.0f;

    for (const auto& channel : s)
        for (int i = juce::jmax (1, begin); i < end; ++i)
            largest = juce::jmax (largest, std::abs (channel[(size_t) i] - channel[(size_t) i - 1]));

    return largest;
}

//==============================================================================
// Engine harness

struct Action
{
    enum class Type { engage, release, settings };

    int sample = 0;
    Type type = Type::engage;
    int samplesBack = 0;
    StutterEngine::Settings settings {};
};

StutterEngine::Settings defaults()
{
    StutterEngine::Settings s;
    s.sliceSamples = sixteenth;
    s.fadeSamples = fade;
    return s;
}

/** Runs the input through an engine in blocks, applying the actions at their samples. */
Signal runEngine (const Signal& in, StutterEngine::Settings settings, std::vector<Action> actions, int blockSize = 512)
{
    StutterEngine engine;
    engine.prepare (2, (int) (testSampleRate * 8.0));

    Signal out = in;
    const auto length = (int) in[0].size();
    size_t next = 0;

    for (int block = 0; block < length; block += blockSize)
    {
        const auto blockEnd = juce::jmin (length, block + blockSize);
        auto pos = block;

        while (pos < blockEnd)
        {
            while (next < actions.size() && actions[next].sample <= pos)
            {
                const auto& a = actions[next++];

                if (a.type == Action::Type::engage)
                    engine.engage (a.samplesBack, settings);
                else if (a.type == Action::Type::release)
                    engine.release();
                else
                    settings = a.settings;
            }

            auto until = blockEnd;

            if (next < actions.size())
                until = juce::jmin (until, actions[next].sample);

            float* channels[] = { out[0].data() + pos, out[1].data() + pos };
            engine.process (channels, 2, until - pos, settings);
            pos = until;
        }
    }

    return out;
}

Action engageAt (int sample, int back = 0)  { return { sample, Action::Type::engage, back, {} }; }
Action releaseAt (int sample)               { return { sample, Action::Type::release, 0, {} }; }

//==============================================================================
void testIdleIsTransparent()
{
    section ("Idle is transparent");

    const auto in = noise (20000);
    check (runEngine (in, defaults(), {}) == in, "bit-exact with nothing engaged");
}

void testFirstPassAndRepeats()
{
    section ("The first pass is live, then the slice repeats");

    const auto in = noise (60000);
    const auto out = runEngine (in, defaults(), { engageAt (10000) });

    check (matches (out, 0, in, 0, 0, 10000), "dry before engaging");
    check (matches (out, 10000, in, 10000, 0, sixteenth - fade), "repeat 0 is the live input, no dip at the start");
    check (matches (out, 16000, in, 10000, fade, sixteenth - fade), "repeat 1 replays the slice");
    check (matches (out, 28000, in, 10000, fade, sixteenth - fade), "repeat 3 replays the slice");
    check (largestStep (out, 15990, 16010) < 0.2f, "the boundary is faded, not a jump");
}

void testSamplesBack()
{
    section ("A slice can start in the past");

    const auto in = noise (40000);
    const auto out = runEngine (in, defaults(), { engageAt (10000, 4000) });

    check (matches (out, 0, in, 0, 0, 12000 - fade), "everything up to the first repeat is dry");
    check (matches (out, 12000, in, 6000, fade, sixteenth - fade), "repeat 1 starts on the grid line, with audio from it");
}

void testGate()
{
    section ("Gate");

    auto s = defaults();
    s.gate = 0.5f;

    const auto in = noise (40000);
    const auto out = runEngine (in, s, { engageAt (10000) });

    check (matches (out, 10000, in, 10000, 0, 3000 - fade), "first half of repeat 0 plays");
    check (silent (out, 13000, 16000), "second half of repeat 0 is silent");
    check (matches (out, 16000, in, 10000, fade, 3000 - fade), "first half of repeat 1 plays");
    check (silent (out, 19000, 22000), "second half of repeat 1 is silent");
}

void testDecay()
{
    section ("Decay");

    auto s = defaults();
    s.decay = 0.5f;

    const auto in = noise (40000);
    const auto out = runEngine (in, s, { engageAt (10000) });

    check (matches (out, 16000, in, 10000, fade, sixteenth - fade, 0.5f), "repeat 1 at half level");
    check (matches (out, 22000, in, 10000, fade, sixteenth - fade, 0.25f), "repeat 2 at a quarter");
}

void testDirection()
{
    section ("Direction");

    const auto in = noise (40000);

    Signal reversed = in;

    for (int ch = 0; ch < 2; ++ch)
        for (int k = 0; k < sixteenth; ++k)
            reversed[(size_t) ch][(size_t) (10000 + k)] = in[(size_t) ch][(size_t) (10000 + sixteenth - 1 - k)];

    auto s = defaults();
    s.direction = StutterEngine::Direction::reverse;
    auto out = runEngine (in, s, { engageAt (10000) });

    check (matches (out, 10000, in, 10000, 0, sixteenth - fade), "repeat 0 still plays forward (it's live)");
    check (matches (out, 16000, reversed, 10000, fade, sixteenth - fade), "Reverse: repeat 1 backwards");
    check (matches (out, 22000, reversed, 10000, fade, sixteenth - fade), "Reverse: repeat 2 backwards");

    s.direction = StutterEngine::Direction::alternate;
    out = runEngine (in, s, { engageAt (10000) });

    check (matches (out, 16000, reversed, 10000, fade, sixteenth - fade), "Alternate: repeat 1 backwards");
    check (matches (out, 22000, in, 10000, fade, sixteenth - fade), "Alternate: repeat 2 forwards");
}

void testPitch()
{
    section ("Pitch");

    const auto in = noise (40000);

    auto s = defaults();
    s.pitchSemitones = -12.0f;
    auto out = runEngine (in, s, { engageAt (10000) });

    auto halfSpeed = true;
    auto quarterSpeed = true;

    for (int ch = 0; ch < 2; ++ch)
    {
        for (int k = fade; k < sixteenth - fade; k += 2)
            halfSpeed = halfSpeed && std::abs (out[(size_t) ch][(size_t) (16000 + k)] - in[(size_t) ch][(size_t) (10000 + k / 2)]) < 1.0e-5f;

        for (int k = fade; k < sixteenth - fade; k += 4)
            quarterSpeed = quarterSpeed && std::abs (out[(size_t) ch][(size_t) (22000 + k)] - in[(size_t) ch][(size_t) (10000 + k / 4)]) < 1.0e-5f;
    }

    check (halfSpeed, "-12 per repeat: repeat 1 at half speed");
    check (quarterSpeed, "and repeat 2 at a quarter");

    s.pitchSemitones = 12.0f;
    out = runEngine (in, s, { engageAt (10000) });

    auto doubleSpeed = true;

    for (int ch = 0; ch < 2; ++ch)
        for (int k = fade; k < sixteenth / 2 - fade; ++k)
            doubleSpeed = doubleSpeed && std::abs (out[(size_t) ch][(size_t) (16000 + k)] - in[(size_t) ch][(size_t) (10000 + 2 * k)]) < 1.0e-5f;

    check (doubleSpeed, "+12: repeat 1 at double speed");
    check (silent (out, 16000 + sixteenth / 2, 22000), "and silent once the slice has played");
    check (finite (out), "everything finite");
}

void testMix()
{
    section ("Mix mode");

    auto s = defaults();
    s.mix = true;

    const auto in = noise (40000);
    const auto out = runEngine (in, s, { engageAt (10000) });

    check (matches (out, 0, in, 0, 0, 16000), "dry untouched through repeat 0, fade and all");

    auto sum = true;

    for (int ch = 0; ch < 2; ++ch)
        for (int k = fade; k < sixteenth - fade; ++k)
            sum = sum && std::abs (out[(size_t) ch][(size_t) (16000 + k)]
                                   - (in[(size_t) ch][(size_t) (16000 + k)] + in[(size_t) ch][(size_t) (10000 + k)])) < 1.0e-5f;

    check (sum, "repeat 1 plays on top of the dry signal");
}

void testRelease()
{
    section ("Release");

    const auto in = noise (40000);
    const auto out = runEngine (in, defaults(), { engageAt (10000), releaseAt (20000) });

    check (matches (out, 20000 + fade, in, 20000 + fade, 0, 10000), "dry once the crossfade is over");
    check (largestStep (out, 19990, 20000 + fade + 10) < 2.1f && finite (out), "the crossfade stays in range");

    // Releasing during repeat 0 at full gate changes nothing: wet and dry are the same.
    const auto early = runEngine (in, defaults(), { engageAt (10000), releaseAt (12000) });
    check (early == in, "engaged and released within repeat 0 is bit-exact dry");
}

void testRestartDeclicks()
{
    section ("Restarting declicks");

    const auto in = sine (60000, 110.0);
    const auto natural = largestStep (in, 1, 60000);

    // Mid-repeat-1 the output is the old slice; a restart jumps to the live input.
    const auto out = runEngine (in, defaults(), { engageAt (10000), engageAt (19000) });

    check (largestStep (out, 18990, 19000 + fade + 10) < natural * 3.0f, "no jump at the restart");
    check (matches (out, 25000, in, 19000, fade, sixteenth - fade), "the new slice repeats");

    // Release and engage on the same sample, as back-to-back Auto windows do.
    const auto again = runEngine (in, defaults(), { engageAt (10000), releaseAt (19000), engageAt (19000) });
    check (largestStep (again, 18990, 19000 + fade + 10) < natural * 3.0f, "release then engage on one sample: no jump");
}

void testGridChangeWaitsForBoundary()
{
    section ("A grid change takes effect at the next repeat");

    const auto in = noise (40000);

    auto shorter = defaults();
    shorter.sliceSamples = 1500;

    const auto out = runEngine (in, defaults(), { engageAt (0), { 9000, Action::Type::settings, 0, shorter } });

    check (matches (out, 6000, in, 0, fade, sixteenth - fade), "repeat 1 keeps its length");
    check (matches (out, 12000, in, 0, fade, 1500 - fade), "repeat 2 is the shorter one");
    check (matches (out, 13500, in, 0, fade, 1500 - fade), "and repeat 3 follows on 1500 later");
}

void testBlockSizeIndependence()
{
    section ("Block size independence");

    auto s = defaults();
    s.gate = 0.7f;
    s.decay = 0.2f;
    s.pitchSemitones = -5.0f;
    s.direction = StutterEngine::Direction::alternate;

    const auto in = noise (60000);
    const std::vector<Action> actions { engageAt (10000, 3000), releaseAt (40000), engageAt (41000) };
    const auto reference = runEngine (in, s, actions, 512);

    for (auto size : { 1, 7, 64, 333, 4096 })
        check (sameSignal (runEngine (in, s, actions, size), reference), "block size " + juce::String (size));
}

void testLongStutter()
{
    section ("A long stutter keeps its slice");

    const auto length = (int) testSampleRate * 30;
    const auto in = noise (length);
    const auto out = runEngine (in, defaults(), { engageAt (10000) }, 4096);

    const auto lastRepeat = 10000 + ((length - 10000) / sixteenth - 1) * sixteenth;
    check (matches (out, lastRepeat, in, 10000, fade, sixteenth - fade), "30 s later, still the original slice");
}

//==============================================================================
// Brake

/** Runs the input through a brake that engages at engageAt and releases at releaseAt.
    Blocks are split at those points, as the processor's events split them. */
Signal runBrake (const Signal& in, double length, int engageAt, int releaseAt, int blockSize = 512)
{
    BrakeEngine brake;
    brake.prepare (2, 96000);

    Signal out = in;
    const auto total = (int) in[0].size();

    for (int start = 0; start < total;)
    {
        auto end = juce::jmin (total, start + blockSize);

        for (auto edge : { engageAt, releaseAt })
            if (edge > start && edge < end)
                end = edge;

        if (start == engageAt)
            brake.engage (length, fade);

        if (start == releaseAt)
            brake.release();

        float* channels[] = { out[0].data() + start, out[1].data() + start };
        brake.process (channels, 2, end - start);
        start = end;
    }

    return out;
}

/** Each sample's value is its own index (scaled), so the output shows where the tape is. */
Signal ramp (int length)
{
    Signal s;

    for (int ch = 0; ch < 2; ++ch)
    {
        s[(size_t) ch].resize ((size_t) length);

        for (int i = 0; i < length; ++i)
            s[(size_t) ch][(size_t) i] = (ch == 0 ? 1.0e-5f : -1.0e-5f) * (float) i;
    }

    return s;
}

void testBrake()
{
    section ("Brake");

    const auto in = noise (60000);
    check (runBrake (in, 24000.0, -1, -1) == in, "idle is transparent");

    const auto r = ramp (60000);
    const auto out = runBrake (r, 24000.0, 10000, 50000);

    check (matches (out, 0, r, 0, 0, 10001), "dry up to the brake, and its first sample is the input itself");

    // Speed falls in a straight line, so k samples in the tape has moved k - k(k-1)/2L.
    const auto k = 12000.0;
    const auto expected = 10000.0 + k - k * (k - 1.0) / (2.0 * 24000.0);
    check (std::abs (out[0][22000] - (float) (expected * 1.0e-5)) < 1.0e-5f
               && std::abs (out[1][22000] + (float) (expected * 1.0e-5)) < 1.0e-5f,
           "halfway through, the tape has covered three quarters of the distance");

    check (silent (out, 34000, 50000), "silent from the standstill until released");
    check (matches (out, 50000 + fade, r, 50000 + fade, 0, 10000 - fade), "dry once released");

    const auto early = runBrake (r, 24000.0, 10000, 20000);
    check (matches (early, 20000 + fade, r, 20000 + fade, 0, 40000 - fade), "released before the standstill: dry again");

    // A 220 Hz sine moves at most 0.029 per sample and the fades add at most 2/96 on top.
    // A click is a jump of the order of the signal itself, so 0.08 tells them apart.
    const auto tone = sine (60000, 220.0);
    check (largestStep (runBrake (tone, 24000.0, 10000, 50000), 0, 60000) < 0.08f, "no clicks from start to release");
    check (largestStep (runBrake (tone, 24000.0, 10000, 20000), 0, 60000) < 0.08f, "no click releasing mid-brake");

    check (sameSignal (runBrake (in, 24000.0, 10000, 40000, 64), runBrake (in, 24000.0, 10000, 40000, 4096)),
           "block size makes no difference");
}

//==============================================================================
// Wobble

/** Runs the input through a wobble triggered at each of the given samples. */
Signal runWobble (const Signal& in, double length, float depth, std::vector<int> triggers, int blockSize = 512,
                  float dirt = 0.0f, float bend = -1.0f, int source = WobbleEngine::vhs)
{
    WobbleEngine wobble;
    wobble.prepare (2, testSampleRate);
    wobble.setBend (bend);

    Signal out = in;
    const auto total = (int) in[0].size();

    for (int start = 0; start < total;)
    {
        auto end = juce::jmin (total, start + blockSize);

        for (auto edge : triggers)
            if (edge > start && edge < end)
                end = edge;

        for (auto edge : triggers)
            if (start == edge)
                wobble.trigger (length, depth, dirt, source);

        float* channels[] = { out[0].data() + start, out[1].data() + start };
        wobble.process (channels, 2, end - start);
        start = end;
    }

    return out;
}

/** RMS of channel 0 over [from, to). */
float rmsOf (const Signal& s, int from, int to)
{
    double sum = 0.0;

    for (auto i = (size_t) from; i < (size_t) to; ++i)
        sum += (double) s[0][i] * s[0][i];

    return (float) std::sqrt (sum / (double) (to - from));
}

void testWobbleSources()
{
    section ("Wobble sources");

    const juce::StringArray names { "VHS", "Camcorder", "Wire" };
    const auto tone = sine (60000, 220.0);
    const auto in = noise (60000);
    const auto backAt = 10000 + 24000 + 2000;

    Signal silence;
    silence[0].assign (60000, 0.0f);
    silence[1].assign (60000, 0.0f);

    for (int source = 0; source < WobbleEngine::numSources; ++source)
    {
        const auto& name = names[source];
        const auto dirty = runWobble (tone, 24000.0, 1.0f, { 10000 }, 512, 1.0f, -1.0f, source);

        check (matches (dirty, 0, tone, 0, 0, 10001), name + ": dry up to the wobble and seamless at its start");
        check (matches (dirty, backAt, tone, backAt, 0, 60000 - backAt), name + ": dry again once it has played out");
        check (largestStep (dirty, 0, 60000) < 0.08f && finite (dirty), name + ": no clicks (ticks included)");
        check (silent (runWobble (silence, 24000.0, 1.0f, { 10000 }, 512, 1.0f, -1.0f, source), 0, 60000),
               name + ": silence stays silent, no hiss, buzz or crackle");
        check (sameSignal (runWobble (in, 24000.0, 1.0f, { 10000 }, 64, 1.0f, -1.0f, source),
                           runWobble (in, 24000.0, 1.0f, { 10000 }, 4096, 1.0f, -1.0f, source)),
               name + ": block size makes no difference");
        check (runWobble (in, 24000.0, 0.0f, { 10000 }, 512, 0.0f, -1.0f, source) == in, name + ": Depth 0 and Dirt 0 is transparent");
    }

    // The futz band: in the hold of the wobble, how much of a tone gets through.
    const auto through = [] (double hz, int source)
    {
        const auto t = sine (60000, hz);
        return rmsOf (runWobble (t, 24000.0, 0.0f, { 10000 }, 512, 1.0f, -1.0f, source), 16000, 24000)
               / rmsOf (t, 16000, 24000);
    };

    const auto vhsHigh = through (7000.0, WobbleEngine::vhs), wireHigh = through (7000.0, WobbleEngine::wire);
    check (wireHigh < 0.5f * vhsHigh, "Wire cuts the highs far more than VHS (7 kHz: "
           + juce::String (wireHigh, 2) + " vs " + juce::String (vhsHigh, 2) + ")");

    const auto vhsLow = through (150.0, WobbleEngine::vhs), camLow = through (150.0, WobbleEngine::camcorder);
    check (camLow < 0.7f * vhsLow, "Camcorder cuts the lows more than VHS (150 Hz: "
           + juce::String (camLow, 2) + " vs " + juce::String (vhsLow, 2) + ")");

    // Against 600 Hz on the same source, so the crunch's level loss cancels out.
    const auto camBump = through (2200.0, WobbleEngine::camcorder) / through (600.0, WobbleEngine::camcorder);
    check (camBump > 1.15f, "Camcorder's small-speaker bump lifts 2.2 kHz over 600 Hz (" + juce::String (camBump, 2) + "x)");

    check (! sameSignal (runWobble (tone, 24000.0, 1.0f, { 10000 }, 512, 1.0f, -1.0f, WobbleEngine::vhs),
                         runWobble (tone, 24000.0, 1.0f, { 10000 }, 512, 1.0f, -1.0f, WobbleEngine::wire), 0.01f),
           "the sources sound different");

    // A source change mid-wobble glides rather than steps.
    WobbleEngine wobble;
    wobble.prepare (2, testSampleRate);
    wobble.setBend (-1.0f);
    Signal out = tone;
    float* a[] = { out[0].data(), out[1].data() };
    wobble.trigger (24000.0, 1.0f, 1.0f, WobbleEngine::vhs);
    wobble.process (a, 2, 15000);
    wobble.trigger (24000.0, 1.0f, 1.0f, WobbleEngine::wire);
    float* b[] = { out[0].data() + 15000, out[1].data() + 15000 };
    wobble.process (b, 2, 45000);
    check (largestStep (out, 0, 60000) < 0.08f, "switching source mid-wobble: no click");
}

void testWobble()
{
    section ("Wobble");

    const auto in = noise (60000);
    check (runWobble (in, 24000.0, 1.0f, {}) == in, "idle is transparent");
    check (runWobble (in, 24000.0, 0.0f, { 10000 }) == in, "Depth 0 is transparent");

    // 24000 samples is half a second. The ramp shows where the tape is.
    const auto r = ramp (60000);
    const auto out = runWobble (r, 24000.0, 1.0f, { 10000 });

    check (matches (out, 0, r, 0, 0, 10001), "dry up to the wobble, and its first sample is the input itself");

    // In the middle of the dip a 1 kHz tone comes out lower: count its zero crossings.
    // The dip is 6% to 11% at full depth, so the pitch sits between 89% and 94%.
    const auto kHz = sine (60000, 1000.0);
    const auto dipped = runWobble (kHz, 24000.0, 1.0f, { 10000 });
    auto crossings = 0;

    for (size_t i = 16001; i < 25000; ++i)
        if ((dipped[0][i - 1] < 0.0f) != (dipped[0][i] < 0.0f))
            ++crossings;

    const auto pitch = (float) crossings / (2.0f * 1000.0f * 9000.0f / (float) testSampleRate);
    check (pitch > 0.87f && pitch < 0.96f, "in the dip the pitch sags (to " + juce::String (pitch * 100.0f, 1) + "%), the sound keeps playing");

    const auto backAt = 10000 + 24000 + 2000;   // the end plus the 40 ms crossfade
    check (matches (out, backAt, r, backAt, 0, 60000 - backAt), "dry again once it has played out");

    // A 220 Hz sine moves at most 0.029 per sample; a click is a jump the size of the signal.
    const auto tone = sine (60000, 220.0);
    check (largestStep (runWobble (tone, 24000.0, 1.0f, { 10000 }), 0, 60000) < 0.08f, "no clicks");
    check (largestStep (runWobble (tone, 24000.0, 1.0f, { 10000, 22000, 33500 }), 0, 60000) < 0.08f,
           "no clicks retriggering mid-wobble and while fading back");

    // Retriggering again and again never falls further behind than the history holds.
    std::vector<int> many;

    for (int t = 1000; t < 300000; t += 6000)
        many.push_back (t);

    check (finite (runWobble (noise (310000), 96000.0, 1.0f, many)), "endless retriggers stay finite");

    check (sameSignal (runWobble (in, 24000.0, 1.0f, { 10000 }, 64), runWobble (in, 24000.0, 1.0f, { 10000 }, 4096)),
           "block size makes no difference");

    // Dirt: VHS character on top, over the same stretch.
    const auto clean = runWobble (tone, 24000.0, 1.0f, { 10000 });
    const auto dirty = runWobble (tone, 24000.0, 1.0f, { 10000 }, 512, 1.0f);
    check (! sameSignal (clean, dirty, 0.01f), "Dirt changes the sound");
    check (matches (dirty, 0, tone, 0, 0, 10001), "Dirt: still dry up to the wobble and seamless at its start");
    check (matches (dirty, backAt, tone, backAt, 0, 60000 - backAt), "Dirt: dry again once it has played out");
    check (largestStep (dirty, 0, 60000) < 0.08f && finite (dirty), "Dirt: no clicks");
    check (runWobble (in, 24000.0, 0.0f, { 10000 }, 512, 1.0f) != in, "Dirt works without any pitch dip");

    // The hiss follows the level of the sound, so on silence there is none at all.
    Signal silence;
    silence[0].assign (60000, 0.0f);
    silence[1].assign (60000, 0.0f);
    check (silent (runWobble (silence, 24000.0, 1.0f, { 10000 }, 512, 1.0f), 0, 60000), "Dirt on silence: no hiss");

    check (sameSignal (runWobble (in, 24000.0, 1.0f, { 10000 }, 64, 1.0f), runWobble (in, 24000.0, 1.0f, { 10000 }, 4096, 1.0f)),
           "Dirt: block size makes no difference");

    // Bend: +1 jitters up, 0 wavers around the true pitch. Pitch from zero crossings again.
    const auto pitchIn = [] (const Signal& s, int from, int to)
    {
        auto n = 0;

        for (auto i = (size_t) from + 1; i < (size_t) to; ++i)
            if ((s[0][i - 1] < 0.0f) != (s[0][i] < 0.0f))
                ++n;

        return (float) n / (2.0f * 1000.0f * (float) (to - from) / (float) testSampleRate);
    };

    const auto up = runWobble (kHz, 24000.0, 1.0f, { 10000 }, 512, 0.0f, 1.0f);
    const auto upPitch = pitchIn (up, 16000, 25000);
    check (upPitch > 1.03f && upPitch < 1.13f, "Bend +100%: the pitch goes up (to " + juce::String (upPitch * 100.0f, 1) + "%)");
    check (matches (up, 0, kHz, 0, 0, 10001), "Bend +100%: still seamless at the start");
    check (matches (up, backAt, kHz, backAt, 0, 60000 - backAt), "Bend +100%: dry again once it has played out");

    const auto upTone = runWobble (tone, 24000.0, 1.0f, { 10000 }, 512, 0.0f, 1.0f);
    check (largestStep (upTone, 0, 60000) < 0.08f && finite (upTone), "Bend +100%: no clicks, splices included");

    const auto middle = pitchIn (runWobble (kHz, 24000.0, 1.0f, { 10000 }, 512, 0.0f, 0.0f), 14000, 25000);
    check (middle > 0.97f && middle < 1.03f, "Bend 0: wavers around the true pitch (" + juce::String (middle * 100.0f, 1) + "%)");

    check (sameSignal (runWobble (in, 24000.0, 1.0f, { 10000 }, 64, 1.0f, 1.0f), runWobble (in, 24000.0, 1.0f, { 10000 }, 4096, 1.0f, 1.0f)),
           "Bend +100%: block size makes no difference");

    // A long sag at full depth falls further behind than the history holds: it splices
    // forward and keeps sagging rather than giving up.
    const std::vector<int> keepGoing { 5000, 60000, 115000 };
    const auto longSag = runWobble (sine (200000, 1000.0), 96000.0, 1.0f, keepGoing);
    check (pitchIn (longSag, 150000, 160000) < 0.96f && largestStep (runWobble (sine (200000, 220.0), 96000.0, 1.0f, keepGoing), 0, 200000) < 0.08f,
           "a sag held for 4 s keeps sagging, splicing forward without a click");
}

//==============================================================================
// Processor harness

struct FakeHead final : juce::AudioPlayHead
{
    PositionInfo info;
    juce::Optional<PositionInfo> getPosition() const override  { return info; }
};

void setParam (SimpleStutterAudioProcessor& p, const juce::String& id, float value)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

struct Note
{
    int sample;
    int note;
    bool on;
};

/** Runs the input through a processor at 120 BPM. beforeBlock(start) runs before each
    block; stopAt stops the transport from that sample. */
Signal runProcessor (SimpleStutterAudioProcessor& p, const Signal& in, int blockSize,
                     std::vector<Note> notes = {},
                     std::function<void (int)> beforeBlock = nullptr,
                     int stopAt = std::numeric_limits<int>::max())
{
    FakeHead head;
    head.info.setBpm (120.0);
    head.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });

    p.setPlayHead (&head);
    p.setRateAndBufferSizeDetails (testSampleRate, blockSize);   // as a host does first
    p.prepareToPlay (testSampleRate, blockSize);

    Signal out = in;
    const auto length = (int) in[0].size();

    for (int block = 0; block < length; block += blockSize)
    {
        const auto n = juce::jmin (blockSize, length - block);
        const auto ppq = block / 24000.0;

        head.info.setIsPlaying (block < stopAt);
        head.info.setPpqPosition (ppq);
        head.info.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);

        if (beforeBlock)
            beforeBlock (block);

        juce::AudioBuffer<float> buffer (2, n);
        buffer.copyFrom (0, 0, in[0].data() + block, n);
        buffer.copyFrom (1, 0, in[1].data() + block, n);

        juce::MidiBuffer midi;

        for (const auto& note : notes)
            if (note.sample >= block && note.sample < block + n)
                midi.addEvent (note.on ? juce::MidiMessage::noteOn (1, note.note, (juce::uint8) 100)
                                       : juce::MidiMessage::noteOff (1, note.note),
                               note.sample - block);

        p.processBlock (buffer, midi);

        std::copy (buffer.getReadPointer (0), buffer.getReadPointer (0) + n, out[0].data() + block);
        std::copy (buffer.getReadPointer (1), buffer.getReadPointer (1) + n, out[1].data() + block);
    }

    p.setPlayHead (nullptr);
    return out;
}

void testRepeatParameterSnapsToGrid()
{
    section ("The Repeat parameter snaps back to the grid line");

    const auto in = noise (48000);

    // Repeat switches on at the block starting at 9216, 3216 samples after the line at 6000.
    SimpleStutterAudioProcessor p;
    const auto out = runProcessor (p, in, 512, {}, [&p] (int block) { if (block == 9216) setParam (p, "repeat", 1.0f); });

    check (matches (out, 0, in, 0, 0, 12000 - processorFade), "dry up to the first repeat");
    check (matches (out, 12000, in, 6000, processorFade, sixteenth - processorFade), "repeat 1 replays from the grid line");
    check (matches (out, 18000, in, 6000, processorFade, sixteenth - processorFade), "and stays on the grid");

    SimpleStutterAudioProcessor unquantized;
    setParam (unquantized, "quantize", 0.0f);
    const auto exact = runProcessor (unquantized, in, 512, {},
                                     [&unquantized] (int block) { if (block == 9216) setParam (unquantized, "repeat", 1.0f); });

    check (matches (exact, 15216, in, 9216, processorFade, sixteenth - processorFade), "Quantize off: starts where triggered");
}

void testAutoWindows()
{
    section ("Auto");

    const auto in = noise (4 * 96000);   // four bars

    // Defaults: every bar, opening on the last beat (16th 12) for 4 16ths.
    SimpleStutterAudioProcessor p;
    setParam (p, "auto", 1.0f);
    const auto out = runProcessor (p, in, 512);

    check (matches (out, 0, in, 0, 0, 72000), "dry until the window");
    check (matches (out, 78000, in, 72000, processorFade, sixteenth - processorFade), "repeats the 16th at beat 4");
    check (matches (out, 90000, in, 72000, processorFade, sixteenth - processorFade), "for the whole window");
    check (matches (out, 96000 + processorFade, in, 96000 + processorFade, 0, 72000 - processorFade), "dry once it closes");
    check (matches (out, 174000, in, 168000, processorFade, sixteenth - processorFade), "next bar: a fresh slice");

    SimpleStutterAudioProcessor never;
    setParam (never, "auto", 1.0f);
    setParam (never, "chance", 0.0f);
    check (runProcessor (never, in, 512) == in, "Chance 0: never repeats");

    // A window as long as the interval: back to back, each one recaptures.
    SimpleStutterAudioProcessor full;
    setParam (full, "auto", 1.0f);
    setParam (full, "interval", 0.0f);   // 1/4
    setParam (full, "offset", 0.0f);
    setParam (full, "length", 4.0f);
    const auto backToBack = runProcessor (full, in, 512);

    check (matches (backToBack, 30000, in, 24000, processorFade, sixteenth - processorFade), "beat 2 repeats its own 16th");
    check (matches (backToBack, 54000, in, 48000, processorFade, sixteenth - processorFade), "and beat 3 its own");

    // A window opening exactly on a block boundary fires once.
    SimpleStutterAudioProcessor aligned;
    setParam (aligned, "auto", 1.0f);
    const auto onBoundary = runProcessor (aligned, in, 1000);
    check (matches (onBoundary, 78000, in, 72000, processorFade, sixteenth - processorFade), "edge on a block boundary");
}

void testMidiNotes()
{
    section ("MIDI notes");

    const auto in = noise (96000);

    // F#3 (66) is 1/16. Grid itself is set to 1/4 to show the note wins.
    SimpleStutterAudioProcessor p;
    setParam (p, "grid", 2.0f);
    const auto out = runProcessor (p, in, 512, { { 24100, 66, true }, { 48000, 66, false } });

    check (matches (out, 0, in, 0, 0, 30000 - processorFade), "dry up to the first repeat");
    check (matches (out, 30000, in, 24000, processorFade, sixteenth - processorFade), "the note's grid, snapped to the line at 24000");
    check (matches (out, 48000 + processorFade, in, 48000 + processorFade, 0, 20000), "dry after note-off");

    SimpleStutterAudioProcessor q;
    const auto quarter = runProcessor (q, in, 512, { { 24000, 62, true }, { 72000, 62, false } });
    check (matches (quarter, 48000, in, 24000, processorFade, 24000 - processorFade), "D3 is 1/4");

    SimpleStutterAudioProcessor other;
    const auto ignored = runProcessor (other, in, 512, { { 24000, 59, true }, { 48000, 59, false } });
    check (ignored == in, "notes outside C3 to A#3 are ignored");
}

void testBrakeTriggers()
{
    section ("Brake triggers");

    const auto in = noise (144000);

    // B3 brakes over the default 1/2, two beats: 48000 samples at 120 BPM.
    SimpleStutterAudioProcessor p;
    const auto out = runProcessor (p, in, 512, { { 24000, 71, true }, { 120000, 71, false } });

    check (matches (out, 0, in, 0, 0, 24001), "B3: dry up to the note, then seamless");
    check (! silent (out, 24000, 71000) && silent (out, 72000, 120000), "stopped after the brake time");
    check (matches (out, 120000 + processorFade, in, 120000 + processorFade, 0, 20000), "dry after note-off");

    SimpleStutterAudioProcessor q;
    const auto byParam = runProcessor (q, in, 512, {}, [&q] (int block) { if (block == 24064) setParam (q, "brake", 1.0f); });
    check (silent (byParam, 72064, 144000), "the Brake parameter stops it too");

    SimpleStutterAudioProcessor quick;
    setParam (quick, "braketime", 0.0f);   // 1/16
    const auto sixteenthBrake = runProcessor (quick, in, 512, { { 24000, 71, true }, { 72000, 71, false } });
    check (! silent (sixteenthBrake, 24000, 29000) && silent (sixteenthBrake, 30000, 72000), "Brake time 1/16 stops in 6000 samples");
}

void testWobbleTriggers()
{
    section ("Wobble triggers");

    const auto in = noise (144000);

    // C4 wobbles for the default 750 ms: 36000 samples, then a 40 ms crossfade.
    SimpleStutterAudioProcessor p;
    const auto out = runProcessor (p, in, 512, { { 24000, 72, true }, { 24100, 72, false } });

    check (matches (out, 0, in, 0, 0, 24001), "C4: dry up to the note, then seamless");
    check (! matches (out, 30000, in, 30000, 0, 1000), "wobbling after the note, though the note is long gone");
    check (matches (out, 24000 + 36000 + 2000, in, 24000 + 36000 + 2000, 0, 20000), "dry once it has played out");

    SimpleStutterAudioProcessor q;
    const auto byParam = runProcessor (q, in, 512, {}, [&q] (int block) { if (block == 24064) setParam (q, "wobble", 1.0f); });
    check (matches (byParam, 0, in, 0, 0, 24064) && ! matches (byParam, 30000, in, 30000, 0, 1000),
           "the Wobble parameter fires it too");
    check (matches (byParam, 100000, in, 100000, 0, 20000), "and plays out once, though the parameter stays on");

    SimpleStutterAudioProcessor shallow;
    setParam (shallow, "wobbledepth", 0.0f);
    setParam (shallow, "wobbledirt", 0.0f);
    check (runProcessor (shallow, in, 512, { { 24000, 72, true }, { 24100, 72, false } }) == in, "Depth 0 and Dirt 0: no change");

    SimpleStutterAudioProcessor vhs, wire;
    setParam (wire, "wobblesource", 2.0f);
    const std::vector<Note> c4 { { 24000, 72, true }, { 24100, 72, false } };
    check (! matches (runProcessor (vhs, in, 512, c4), 30000, runProcessor (wire, in, 512, c4), 30000, 0, 2000),
           "the Wobble Source parameter changes the sound");
}

void testWobbleBendLive()
{
    section ("Wobble Bend is live");

    const auto in = noise (96000);
    const auto runWith = [&in] (bool flip)
    {
        SimpleStutterAudioProcessor p;
        return runProcessor (p, in, 512, { { 24000, 72, true }, { 24100, 72, false } },
                             [&p, flip] (int block) { if (flip && block == 35840) setParam (p, "wobblebend", 100.0f); });
    };

    const auto steady = runWith (false);
    const auto flipped = runWith (true);
    check (matches (flipped, 0, steady, 0, 0, 35840), "the same until Bend moves");
    check (! matches (flipped, 40000, steady, 40000, 0, 2000), "moving Bend mid-wobble changes it straight away");
}

void testProcessorBlockSizeIndependence()
{
    section ("Processor block size independence");

    const auto in = noise (3 * 96000);
    const std::vector<Note> notes { { 100000, 68, true }, { 130000, 68, false } };

    const auto run = [&] (int blockSize)
    {
        SimpleStutterAudioProcessor p;
        setParam (p, "auto", 1.0f);
        setParam (p, "pitch", -3.0f);
        setParam (p, "gate", 80.0f);
        return runProcessor (p, in, blockSize, notes);
    };

    const auto reference = run (512);

    for (auto size : { 64, 500, 2048 })
        check (sameSignal (run (size), reference), "block size " + juce::String (size));
}

void testStopEndsAuto()
{
    section ("Stopping the transport ends an Auto window");

    const auto in = noise (96000);

    SimpleStutterAudioProcessor p;
    setParam (p, "auto", 1.0f);
    const auto out = runProcessor (p, in, 512, {}, nullptr, 80384);   // a block start inside the window

    check (matches (out, 78000, in, 72000, processorFade, 2000), "repeating before the stop");
    check (matches (out, 80384 + processorFade, in, 80384 + processorFade, 0, 10000), "dry after it");
}

void testBypassDropsTheSlice()
{
    section ("Bypass");

    const auto in = noise (48000);

    SimpleStutterAudioProcessor p;
    setParam (p, "repeat", 1.0f);
    runProcessor (p, in, 512);

    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    buffer.copyFrom (0, 0, in[0].data(), 512);
    buffer.copyFrom (1, 0, in[1].data(), 512);
    p.processBlockBypassed (buffer, midi);
    check (std::equal (in[0].begin(), in[0].begin() + 512, buffer.getReadPointer (0)), "bypassed: dry");

    // Back from bypass with Repeat off: nothing stale comes out.
    setParam (p, "repeat", 0.0f);
    buffer.copyFrom (0, 0, in[0].data() + 512, 512);
    buffer.copyFrom (1, 0, in[1].data() + 512, 512);
    p.processBlock (buffer, midi);
    check (std::equal (in[0].begin() + 512, in[0].begin() + 1024, buffer.getReadPointer (0)), "un-bypassed: dry");
}

void testStateRoundTrip()
{
    section ("State");

    SimpleStutterAudioProcessor a;
    setParam (a, "grid", 8.0f);
    setParam (a, "gate", 40.0f);
    setParam (a, "pitch", -7.0f);
    setParam (a, "direction", 2.0f);
    setParam (a, "auto", 1.0f);
    setParam (a, "offset", 30.0f);

    juce::MemoryBlock state;
    a.getStateInformation (state);

    SimpleStutterAudioProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());

    auto same = true;

    for (auto* param : a.getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (param))
            same = same && std::abs (withId->getValue() - b.apvts.getParameter (withId->paramID)->getValue()) < 1.0e-6f;

    check (same, "every parameter survives a save and load");
}

void testDecayBecomesTail()
{
    section ("Decay becomes Tail");

    // Projects saved before the rename hold the level lost per repeat as "decay".
    SimpleStutterAudioProcessor a;
    auto xml = a.apvts.copyState().createXml();
    auto* tail = xml->getChildByAttribute ("id", "tail");
    tail->setAttribute ("id", "decay");
    tail->setAttribute ("value", 30.0);

    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (*xml, state);

    SimpleStutterAudioProcessor b;
    b.setStateInformation (state.getData(), (int) state.getSize());

    check (std::abs (b.apvts.getRawParameterValue ("tail")->load() - 70.0f) < 1.0e-3f, "an old Decay of 30% loads as Tail 70%");
}

} // namespace

//==============================================================================
int main()
{
    juce::ScopedJuceInitialiser_GUI juce;

    testIdleIsTransparent();
    testFirstPassAndRepeats();
    testSamplesBack();
    testGate();
    testDecay();
    testDirection();
    testPitch();
    testMix();
    testRelease();
    testRestartDeclicks();
    testGridChangeWaitsForBoundary();
    testBlockSizeIndependence();
    testLongStutter();
    testBrake();
    testWobble();
    testWobbleSources();

    testRepeatParameterSnapsToGrid();
    testAutoWindows();
    testMidiNotes();
    testBrakeTriggers();
    testWobbleTriggers();
    testWobbleBendLive();
    testProcessorBlockSizeIndependence();
    testStopEndsAuto();
    testBypassDropsTheSlice();
    testStateRoundTrip();
    testDecayBecomesTail();

    std::cout << std::endl << (failures == 0 ? "All tests passed." : juce::String (failures) + " test(s) FAILED.")
              << std::endl;

    return failures == 0 ? 0 : 1;
}
