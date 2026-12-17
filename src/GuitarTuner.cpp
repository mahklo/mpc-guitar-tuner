// Guitar Tuner - an MPC insert effect by Kham Ornta
//
// Audio passes through unchanged (or muted with the Mute switch). The input is
// analysed with the YIN pitch detector and the result is published as three
// read-only parameters, so it shows wherever a host shows parameter values:
//   Note  "E2"        Tune  "-7 flat" / "in tune" / "+12 sharp"      Freq  "82.4Hz"
// The MPC has no plugin window, so the display is the parameter text itself.

#include "mpc_plugin.h"

#include <cmath>
#include <cstdio>

namespace {

enum ParamIndex { kRef = 0, kNote, kCents, kFreq, kMute, kNumParams };

constexpr int kDecim     = 2;       // analyse at fs/2: 4x cheaper, plenty for guitar
constexpr int kHistory   = 2048;    // decimated samples kept (power of two)
constexpr int kWindow    = 1024;    // YIN integration window
constexpr int kMaxTau    = 400;     // 22050 / 400 = ~55 Hz lowest pitch
constexpr int kHop       = 1024;    // run detection every kHop input frames (~23 ms)
constexpr int kHoldHops  = 12;      // keep last reading this long after the signal drops
constexpr int kUiEvery   = 4;       // at most one display refresh per this many hops
constexpr float kGate    = 0.004f;  // ~ -48 dBFS RMS
constexpr float kThresh  = 0.12f;   // YIN threshold

const char* kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

mpc::Param readOnly(mpc::Param p) { p.automatable = false; return p; }

} // namespace

class GuitarTuner : public mpc::Plugin
{
public:
    GuitarTuner() : mpc::Plugin(makeInfo())
    {
        // Parameter 0 is nudged by the MPC on every load, so it is the harmless A4 reference.
        addParam(mpc::floatParam("a4",    "A4 Ref", 430.0f, 450.0f, 440.0f, "Hz", 1));
        addParam(readOnly(mpc::intParam  ("note",  "Note",   0, 127, 0, "")));
        addParam(readOnly(mpc::floatParam("cents", "Tune",  -50.0f, 50.0f, 0.0f, "ct", 0)));
        addParam(readOnly(mpc::floatParam("freq",  "Freq",   0.0f, 1200.0f, 0.0f, "Hz", 1)));
        addParam(mpc::boolParam("mute", "Mute", false));
        addProgram("Standard", { 440.0f, 0.0f, 0.0f, 0.0f, 0.0f });
    }

    void prepare(double sampleRate, int) override { sampleRate_ = (float)sampleRate; reset(); }

    void reset() override
    {
        for (float& v : hist_) v = 0.0f;
        writePos_ = 0; phase_ = 0; acc_ = 0.0f; hopCount_ = 0;
        active_ = false; holdLeft_ = 0; sinceUi_ = kUiEvery; lastShown_ = -1000;
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char buf[32];
        const int note = getInt(kNote);
        if (index == kNote)
        {
            if (note <= 0) { out = "--"; return true; }
            std::snprintf(buf, sizeof buf, "%s%d", kNames[note % 12], note / 12 - 1);
        }
        else if (index == kCents)
        {
            if (note <= 0) { out = "--"; return true; }
            const int c = (int)std::lround(plain);
            if (c > -3 && c < 3) std::snprintf(buf, sizeof buf, "in tune");
            else std::snprintf(buf, sizeof buf, "%+d %s", c, c < 0 ? "flat" : "sharp");
        }
        else if (index == kFreq)
        {
            if (note <= 0) { out = "--"; return true; }
            std::snprintf(buf, sizeof buf, "%.1fHz", plain);
        }
        else return false;
        out = buf;
        return true;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n  = ctx.numFrames;
        const int nc = ctx.numOutputs < 2 ? ctx.numOutputs : 2;
        const bool mute = getBool(kMute);

        for (int i = 0; i < n; ++i)
        {
            float mono = 0.0f; int cnt = 0;
            for (int c = 0; c < nc; ++c)
                if (ctx.inputs && c < ctx.numInputs && ctx.inputs[c]) { mono += ctx.inputs[c][i]; ++cnt; }
            if (cnt) mono /= (float)cnt;

            // Decimate by averaging (a crude low-pass), then store.
            acc_ += mono;
            if (++phase_ == kDecim)
            {
                hist_[writePos_ & (kHistory - 1)] = acc_ / (float)kDecim;
                ++writePos_; phase_ = 0; acc_ = 0.0f;
            }

            for (int c = 0; c < nc; ++c)
            {
                const float in = (ctx.inputs && c < ctx.numInputs && ctx.inputs[c]) ? ctx.inputs[c][i] : 0.0f;
                ctx.outputs[c][i] = mute ? 0.0f : in;
            }

            if (++hopCount_ >= kHop) { hopCount_ = 0; analyse(); }
        }
    }

private:
    // YIN (de Cheveigne & Kawahara 2002) on the last kWindow + kMaxTau decimated samples.
    void analyse()
    {
        constexpr int need = kWindow + kMaxTau;
        for (int i = 0; i < need; ++i)
            win_[i] = hist_[(writePos_ - (unsigned)need + (unsigned)i) & (kHistory - 1)];

        float e = 0.0f;
        for (int i = 0; i < kWindow; ++i) e += win_[i] * win_[i];
        const float rms = std::sqrt(e / (float)kWindow);

        float freq = 0.0f, conf = 0.0f;
        if (rms > kGate) freq = yin(conf);

        if (freq > 0.0f && conf > 0.85f)
        {
            const float midi = 69.0f + 12.0f * std::log2(freq / get(kRef));
            if (!active_ || std::fabs(midi - smoothed_) > 0.7f) smoothed_ = midi;
            else smoothed_ += 0.35f * (midi - smoothed_);
            freq_ = freq; active_ = true; holdLeft_ = kHoldHops;
        }
        else if (holdLeft_ > 0) --holdLeft_;
        else active_ = false;

        int note = 0; float cents = 0.0f, f = 0.0f;
        if (active_)
        {
            note  = mpc::clamp((int)std::lround(smoothed_), 1, 127);
            cents = mpc::clamp((smoothed_ - (float)note) * 100.0f, -50.0f, 50.0f);
            f     = freq_;
        }
        set(kNote, (float)note); set(kCents, cents); set(kFreq, f);

        // Ask the host to re-read the text, but only when the display would change, and not too often.
        const int shown = active_ ? note * 1000 + (int)std::lround(cents) : -1;
        if (++sinceUi_ >= kUiEvery && shown != lastShown_)
        {
            lastShown_ = shown; sinceUi_ = 0;
            requestDisplayUpdate();
        }
    }

    float yin(float& confidence)
    {
        const float sr = sampleRate_ / (float)kDecim;
        const int tauMax = kMaxTau - 1;
        const int tauMin = (int)(sr / 1000.0f);
        d_[0] = 1.0f;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            float s = 0.0f;
            for (int i = 0; i < kWindow; ++i) { const float df = win_[i] - win_[i + tau]; s += df * df; }
            d_[tau] = s;
        }
        float run = 0.0f;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            run += d_[tau];
            d_[tau] = run > 0.0f ? d_[tau] * (float)tau / run : 1.0f;
        }
        int best = -1;
        for (int tau = tauMin < 2 ? 2 : tauMin; tau < tauMax; ++tau)
            if (d_[tau] < kThresh)
            {
                while (tau + 1 < tauMax && d_[tau + 1] < d_[tau]) ++tau;
                best = tau; break;
            }
        if (best < 0) { confidence = 0.0f; return 0.0f; }

        float t = (float)best;
        if (best > 1 && best < tauMax)
        {
            const float a = d_[best - 1], b = d_[best], c = d_[best + 1];
            const float den = a - 2.0f * b + c;
            if (std::fabs(den) > 1e-9f) t += 0.5f * (a - c) / den;
        }
        confidence = 1.0f - d_[best];
        return sr / t;
    }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Guitar Tuner";
        info.vendor       = "Kham Ornta";                                 // = plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC(kUid[0], kUid[1], kUid[2], kUid[3]);
        info.version      = 1000;
        info.isInstrument = false;
        info.numInputs    = 2;
        info.numOutputs   = 2;
        info.tailSamples  = 1;
        return info;
    }
    static constexpr char kUid[5] = "GtTn";

    float    sampleRate_ = 44100.0f;
    float    hist_[kHistory] = {};
    float    win_[kWindow + kMaxTau] = {};
    float    d_[kMaxTau] = {};
    unsigned writePos_ = 0;
    int      phase_ = 0, hopCount_ = 0, holdLeft_ = 0, sinceUi_ = 0, lastShown_ = -1000;
    float    acc_ = 0.0f, smoothed_ = 0.0f, freq_ = 0.0f;
    bool     active_ = false;
};

MPC_PLUGIN_ENTRY(GuitarTuner)
