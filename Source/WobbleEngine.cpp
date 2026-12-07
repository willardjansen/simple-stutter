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

#include "WobbleEngine.h"

namespace
{
    constexpr double maxLengthSeconds = 2.0;
    constexpr double fadeSeconds = 0.04;     // back to the live input once the tape is up to speed
    constexpr double attack = 0.15;          // share of the length spent sagging down
    constexpr double decay = 0.35;           // and coming back up to speed
    constexpr double brightHz = 6000.0;      // the low-pass at the bottom of the dip
    constexpr double dropoutSmoothSeconds = 0.003;
    constexpr float hissBelowSignal = 0.01f;  // hiss sits about 40 dB under the sound...
    constexpr float hissCeiling = 0.006f;     // ...but never above about -45 dB
    constexpr double maxRise = 0.12;          // the highest jitter at Bend +100%: about two semitones up
    constexpr double spliceSeconds = 0.05;    // how far back the tape jumps to find room to run fast
    constexpr double spliceFadeSeconds = 0.01;
    constexpr double bendSmoothSeconds = 0.02;
    constexpr double characterGlideSeconds = 0.02;

    // The waver wanders: wow between 3.2 and 5.8 Hz, flutter between 6 and 10 Hz, each
    // picking a new rate every 0.25 to 0.7 s, and a slow drift on top, as a tired
    // transport (or a deck's pitch control being nudged) never holds one speed.
    constexpr double wowLowHz = 3.2, wowSpanHz = 2.6;
    constexpr double flutterLowHz = 6.0, flutterSpanHz = 4.0;
    constexpr double rateGlideSeconds = 0.15;
    constexpr double driftGlideSeconds = 0.05;
    constexpr double sourceFlutter = 0.012;   // the source's own flutter, only ever slowing

    constexpr double buzzHz = 50.0;           // PAL head switching, once per field
    constexpr double rumbleHz = 70.0;

    // At full Dirt. Bands follow the article's idea of one futz chain per playback source:
    // VHS linear audio (about 100 Hz to 10 kHz), a camcorder's tiny mic and speaker, and a
    // 1920s wire recording that is narrow and crackly but still intelligible.
    const WobbleEngine::Character characters[WobbleEngine::numSources] =
    {
        //  low   high   bump Hz  dB   Q    crunch hiss  ticks/s Hz    size  decay    buzz rumble drops flutter
        { 110.0, 9000.0, 1800.0, 2.5, 0.9, 1.0,   1.0,  1.2,  2500.0, 0.12, 0.0015, 1.0, 0.6,  2.5,  0.15 },  // VHS
        { 300.0, 5500.0, 2200.0, 5.0, 1.2, 1.3,   1.4,  2.5,  1800.0, 0.15, 0.0020, 0.3, 1.0,  3.5,  0.30 },  // Camcorder
        { 400.0, 3200.0, 1300.0, 4.0, 1.4, 1.6,   0.5,  30.0, 3500.0, 0.10, 0.0006, 0.0, 0.0,  1.0,  0.60 },  // Wire
    };
}

const WobbleEngine::Character& WobbleEngine::character (int source) noexcept
{
    return characters[juce::jlimit (0, (int) numSources - 1, source)];
}

void WobbleEngine::Coeffs::set (double hz, double q, double sampleRate) noexcept
{
    const auto g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (10.0, sampleRate * 0.45, hz) / sampleRate);
    const auto kk = 1.0 / q;
    const auto b1 = 1.0 / (1.0 + g * (g + kk));
    a1 = (float) b1;
    a2 = (float) (g * b1);
    a3 = (float) (g * g * b1);
    k = (float) kk;
}

//==============================================================================
void WobbleEngine::prepare (int numChannels, double sampleRate)
{
    channels = juce::jlimit (1, maxChannels, numChannels);
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;

    // The lag never exceeds maxLag: past it the speed stays at 1. Retriggering again and
    // again would otherwise keep falling further behind.
    maxLag = rate * maxLengthSeconds * maxDrop;
    spliceJump = rate * spliceSeconds;
    spliceLength = juce::jmax (32, (int) (rate * spliceFadeSeconds));

    // Running fast during a splice's crossfade eats into the lag; keep enough that neither
    // head ever reaches the input.
    minLag = spliceLength * (maxRise + maxDrop) + 16.0;
    historySize = (int) std::ceil (maxLag + spliceLength * 2.0) + 64;

    history.setSize (channels, historySize);
    fadeStep = 1.0 / juce::jmax (32.0, rate * fadeSeconds);
    reset();
}

void WobbleEngine::reset()
{
    history.clear();
    written = 0;
    state = State::idle;
    elapsed = 0;
    wetGain = 0.0;
    lowpass.fill (0.0f);
    hiss.fill (0.0f);
    level.fill (0.0f);

    for (auto* bank : { &lowCut, &highCutA, &highCutB, &bump })
        for (auto& f : *bank)
            f.clear();

    dropGain = 1.0;
    dropLeft = 0;
    spliceLeft = 0;
    bendNow = bendTarget;
    jitter = jitterTarget = 0.0;
    jitterLeft = 0;
    tickEnv = 0.0;
    rumble = rumble2 = 0.0f;
    characterSet = false;
}

void WobbleEngine::setBend (float bend) noexcept
{
    bendTarget = juce::jlimit (-1.0, 1.0, (double) bend);
}

//==============================================================================
void WobbleEngine::trigger (double lengthSamples, float depth, float dirt, int source)
{
    target = character (source);

    if (state == State::idle)
    {
        // From dry the tape starts on the sample just written, so the start is the input
        // itself and needs no crossfade.
        readPos = (double) written;
        wetGain = 1.0;
        spliceLeft = 0;
        bendNow = bendTarget;
        now = target;

        for (auto* bank : { &lowCut, &highCutA, &highCutB, &bump })
            for (auto& f : *bank)
                f.clear();

        lowpass.fill (0.0f);
        tickEnv = 0.0;
    }
    else if (! characterSet)
    {
        now = target;
    }

    characterSet = true;

    const auto newLength = juce::jlimit (64.0, rate * maxLengthSeconds, lengthSamples);

    if (state == State::wobbling)
    {
        // Mid-wobble: carry on from the dip it is in now, so the pitch doesn't jump back
        // up. Pick the point in the new sag that has the same envelope.
        const auto e = juce::jlimit (0.0, 1.0, envelope());
        elapsed = (long long) (attack * std::acos (1.0 - 2.0 * e) / juce::MathConstants<double>::pi * newLength);
    }
    else
    {
        // From dry or while fading back, the tape stays where it is and fades back in.
        elapsed = 0;
        phaseA = random.nextDouble();
        phaseB = random.nextDouble();
        wowRate = wowTarget = wowLowHz + wowSpanHz * random.nextDouble();
        flutterRate = flutterTarget = flutterLowHz + flutterSpanHz * random.nextDouble();
        drift = driftTarget = 0.0;
        rateLeft = driftLeft = 0;
    }

    length = newLength;
    amount = juce::jlimit (0.0f, 1.0f, depth);
    dirtAmount = juce::jlimit (0.0f, 1.0f, dirt);
    state = State::wobbling;
}

double WobbleEngine::envelope() const noexcept
{
    // Sags down, holds, then comes back up, each with a smooth half-cosine.
    const auto p = (double) elapsed / length;

    if (p >= 1.0)
        return 0.0;

    if (p < attack)
        return 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * p / attack);

    if (p > 1.0 - decay)
        return 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * (p - (1.0 - decay)) / decay);

    return 1.0;
}

void WobbleEngine::glideCharacter() noexcept
{
    const auto c = 1.0 / juce::jmax (1.0, rate * characterGlideSeconds);
    const auto glide = [c] (double& x, double t) { x += (t - x) * c; };

    glide (now.lowCutHz, target.lowCutHz);
    glide (now.highCutHz, target.highCutHz);
    glide (now.bumpHz, target.bumpHz);
    glide (now.bumpDb, target.bumpDb);
    glide (now.bumpQ, target.bumpQ);
    glide (now.crunch, target.crunch);
    glide (now.hiss, target.hiss);
    glide (now.ticksPerSecond, target.ticksPerSecond);
    glide (now.tickHz, target.tickHz);
    glide (now.tickSize, target.tickSize);
    glide (now.tickDecaySeconds, target.tickDecaySeconds);
    glide (now.buzz, target.buzz);
    glide (now.rumble, target.rumble);
    glide (now.dropoutsPerSecond, target.dropoutsPerSecond);
    glide (now.flutter, target.flutter);
}

float WobbleEngine::read (int channel, double position) const noexcept
{
    // 4-point Hermite. At a whole-sample position it returns that sample exactly.
    const auto* d = history.getReadPointer (channel);
    const auto newest = written - 1;
    const auto oldest = juce::jmax (0LL, written - historySize);

    const auto i = (long long) std::floor (position);
    const auto t = (float) (position - (double) i);

    const auto at = [this, d, newest, oldest] (long long index)
    {
        return d[juce::jlimit (oldest, newest, index) % historySize];
    };

    const auto x0 = at (i - 1), x1 = at (i), x2 = at (i + 1), x3 = at (i + 2);

    const auto c1 = 0.5f * (x2 - x0);
    const auto c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const auto c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);

    return ((c3 * t + c2) * t + c1) * t + x1;
}

//==============================================================================
void WobbleEngine::process (float* const* data, int numChannels, int numSamples)
{
    const auto numCh = juce::jmin (numChannels, channels);
    const auto twoPi = juce::MathConstants<double>::twoPi;

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numCh; ++ch)
            history.setSample (ch, (int) (written % historySize), data[ch][i]);

        ++written;

        if (state == State::idle)
            continue;

        glideCharacter();

        const auto env = state == State::wobbling ? envelope() : 0.0;
        const auto shape = env * (double) amount;

        // The rates wander: a new wow and flutter rate every so often, glided into.
        if (--rateLeft <= 0)
        {
            wowTarget = wowLowHz + wowSpanHz * random.nextDouble();
            flutterTarget = flutterLowHz + flutterSpanHz * random.nextDouble();
            rateLeft = (int) (rate * (0.25 + 0.45 * random.nextDouble()));
        }

        if (--driftLeft <= 0)
        {
            driftTarget = 2.0 * random.nextDouble() - 1.0;
            driftLeft = (int) (rate * (0.08 + 0.2 * random.nextDouble()));
        }

        wowRate += (wowTarget - wowRate) / (rate * rateGlideSeconds);
        flutterRate += (flutterTarget - flutterRate) / (rate * rateGlideSeconds);
        drift += (driftTarget - drift) / (rate * driftGlideSeconds);

        // The waver, 0..1: wow, flutter and drift, weighted to sum to at most 1.
        const auto waver = 0.5 + 0.5 * (0.6 * std::sin (twoPi * phaseA)
                                         + 0.25 * std::sin (twoPi * phaseB)
                                         + 0.15 * drift);

        // Bend, smoothed so dragging it never steps: -1 sags down, 0 wavers around the true
        // pitch, +1 jitters up.
        bendNow += (bendTarget - bendNow) / juce::jmax (1.0, rate * bendSmoothSeconds);
        const auto down = juce::jmax (0.0, -bendNow);
        const auto up = juce::jmax (0.0, bendNow);
        const auto centre = 1.0 - std::abs (bendNow);

        // The jitter: a random level held for 40 to 100 ms, smoothed over 4 ms.
        if (up > 0.0)
        {
            if (--jitterLeft <= 0)
            {
                jitterTarget = random.nextDouble();
                jitterLeft = (int) (rate * (0.04 + 0.06 * random.nextDouble()));
            }

            jitter += (jitterTarget - jitter) / juce::jmax (1.0, rate * 0.004);
        }

        // Dirt: the source's character, following the same envelope so it is absent at the edges.
        const auto dirt = env * (double) dirtAmount;

        const auto sag = down * maxDrop * (0.55 + 0.45 * waver);
        const auto rise = up * maxRise * (0.4 + 0.6 * (0.3 * waver + 0.7 * jitter));
        const auto sway = centre * maxDrop * 0.6 * (2.0 * waver - 1.0);

        // The source's own flutter only ever slows the tape, so on its own it never runs
        // ahead of the input.
        const auto flutter = dirt * now.flutter * sourceFlutter * (0.5 + 0.5 * std::sin (twoPi * phaseB * 1.6));
        const auto speed = 1.0 + shape * (rise - sag + sway) - flutter;

        // The tape only ever reads behind the input. Running fast eats into the lag, so when
        // it is nearly gone the tape splices back to find room; sagging too far behind
        // splices forward. Either way the jump is crossfaded.
        const auto lag = (double) written - 1.0 - readPos;

        if (spliceLeft == 0 && ((lag < minLag && speed > 1.0) || lag > maxLag))
        {
            oldPos = readPos;
            readPos += lag > maxLag ? spliceJump : -spliceJump;
            spliceLeft = spliceLength;
        }

        // Tone of the dip: duller and a little saturated at the bottom.
        const auto cutoff = 20000.0 + (brightHz - 20000.0) * shape;
        const auto coeff = (float) (1.0 - std::exp (-twoPi * juce::jmin (cutoff, rate * 0.45) / rate));
        const auto saturation = 0.5f * (float) shape;

        // The futz band: it narrows towards the source's band as Dirt comes in, and blends
        // in over the first quarter so it never steps in at the start.
        const auto w = dirt;
        Coeffs lc, hcA, hcB, bell;
        lc.set (20.0 * std::pow (now.lowCutHz / 20.0, w), 0.7071, rate);
        const auto highCut = 20000.0 * std::pow (now.highCutHz / 20000.0, w);
        hcA.set (highCut, 0.5412, rate);
        hcB.set (highCut, 1.3066, rate);
        const auto bumpA = std::pow (10.0, now.bumpDb * w / 40.0);
        bell.set (now.bumpHz, now.bumpQ * bumpA, rate);
        const auto bellGain = (float) (bumpA * bumpA - 1.0);
        const auto futz = (float) juce::jmin (1.0, 4.0 * dirt);

        const auto crunch = (float) juce::jmin (1.0, dirt * now.crunch);
        const auto drive = 1.0f + 5.0f * crunch;
        const auto bias = 0.15f * crunch;                 // asymmetric, like a tired tape head
        const auto biasOffset = std::tanh (drive * bias);
        const auto levelAttack = (float) (1.0 - std::exp (-1.0 / (0.005 * rate)));
        const auto levelRelease = (float) (1.0 - std::exp (-1.0 / (0.15 * rate)));
        const auto mix = (float) wetGain;

        // Ticks: now and then a pop or, for wire, a dense crackle. One event for both sides,
        // a short decaying burst that starts from zero so it is a tick, not a click.
        if (dirt > 0.0 && random.nextDouble() < dirt * now.ticksPerSecond / rate)
        {
            tickEnv = now.tickSize * (0.4 + 0.6 * random.nextDouble()) * (random.nextBool() ? 1.0 : -1.0);
            tickPhase = 0.0;
            tickFreq = now.tickHz * (0.7 + 0.6 * random.nextDouble());
            tickDecay = std::exp (-1.0 / juce::jmax (1.0, now.tickDecaySeconds * rate));
        }

        const auto tick = (float) (tickEnv * std::sin (twoPi * tickPhase));
        tickPhase += tickFreq / rate;
        tickEnv *= tickDecay;

        if (std::abs (tickEnv) < 1.0e-6)
            tickEnv = 0.0;

        // VHS head-switching buzz: a narrow pulse once per field, rich in harmonics.
        const auto p = buzzPhase - 0.5;
        const auto buzz = (float) (now.buzz * 0.02 * std::exp (-p * p / (2.0 * 0.02 * 0.02)));
        buzzPhase += buzzHz / rate;
        buzzPhase -= std::floor (buzzPhase);

        // Motor rumble: noise low-passed twice, under the band.
        const auto rumbleCoeff = (float) (1.0 - std::exp (-twoPi * rumbleHz / rate));
        rumble += rumbleCoeff * (random.nextFloat() * 2.0f - 1.0f - rumble);
        rumble2 += rumbleCoeff * (rumble - rumble2);
        const auto motor = (float) (now.rumble * 0.5) * rumble2;

        // Dropouts: now and then the tape lifts off the head and the level dips for a moment.
        if (dirt > 0.0 && dropLeft == 0 && random.nextDouble() < dirt * now.dropoutsPerSecond / rate)
            dropLeft = (int) (rate * (0.005 + 0.025 * random.nextDouble()));

        const auto dropTarget = dropLeft > 0 ? 1.0 - 0.6 * dirt : 1.0;

        if (dropLeft > 0)
            --dropLeft;

        dropGain += (dropTarget - dropGain) / juce::jmax (1.0, rate * dropoutSmoothSeconds);

        if (std::abs (dropGain - 1.0) < 1.0e-5)
            dropGain = 1.0;

        const auto active = shape > 0.0 || dirt > 0.0 || dropGain < 1.0;

        for (int ch = 0; ch < numCh; ++ch)
        {
            const auto dry = data[ch][i];
            auto y = read (ch, readPos);

            if (spliceLeft > 0)
            {
                // Equal power: the two heads play different moments, so they don't add up.
                const auto t = (float) spliceLeft / (float) spliceLength;
                y = y * std::sin (juce::MathConstants<float>::halfPi * (1.0f - t))
                    + read (ch, oldPos) * std::sin (juce::MathConstants<float>::halfPi * t);
            }

            auto& lp = lowpass[(size_t) ch];

            if (active)
            {
                lp += coeff * (y - lp);
                y = lp;
                y += (std::tanh (y) - y) * saturation;

                if (crunch > 0.0f)
                {
                    const auto crunched = (std::tanh (drive * (y + bias)) - biasOffset) / drive;
                    y += (crunched - y) * crunch;
                }

                // All the noise follows how loud the sound is, so soft passages get soft
                // noise and silence gets none.
                auto& l = level[(size_t) ch];
                const auto a = std::abs (y);
                l += (a > l ? levelAttack : levelRelease) * (a - l);

                auto& h = hiss[(size_t) ch];
                h += 0.35f * (random.nextFloat() * 2.0f - 1.0f - h);

                const auto noiseIn = juce::jmin (hissCeiling, hissBelowSignal * l) * crunch * (float) now.hiss * h
                                     + (tick + buzz) * l * (float) dirt;

                // The futz chain, on the sound and the noise recorded with it.
                auto x = y + noiseIn;
                float v1, v2;

                lowCut[(size_t) ch].tick (x, lc.a1, lc.a2, lc.a3, v1, v2);
                x = x - lc.k * v1 - v2;
                highCutA[(size_t) ch].tick (x, hcA.a1, hcA.a2, hcA.a3, v1, v2);
                x = v2;
                highCutB[(size_t) ch].tick (x, hcB.a1, hcB.a2, hcB.a3, v1, v2);
                x = v2;
                bump[(size_t) ch].tick (x, bell.a1, bell.a2, bell.a3, v1, v2);
                x = x + bell.k * bellGain * v1;

                y += (x - y) * futz;

                // The rumble sits under the band, as the article's static got an LFE layer.
                y += motor * l * (float) dirt;
                y *= (float) dropGain;
            }
            else
            {
                lp = y;   // untouched, so with no dip and no dirt the tape is the input exactly
            }

            data[ch][i] = dry + (y - dry) * mix;
        }

        readPos += speed;

        if (spliceLeft > 0)
        {
            oldPos += speed;
            --spliceLeft;
        }

        phaseA += wowRate / rate;
        phaseB += flutterRate / rate;
        phaseA -= std::floor (phaseA);
        phaseB -= std::floor (phaseB);
        ++elapsed;

        if (state == State::wobbling)
        {
            wetGain = juce::jmin (1.0, wetGain + fadeStep);

            if ((double) elapsed >= length)
                state = State::ending;
        }
        else if ((wetGain -= fadeStep) <= 0.0)
        {
            wetGain = 0.0;
            state = State::idle;
        }
    }
}
