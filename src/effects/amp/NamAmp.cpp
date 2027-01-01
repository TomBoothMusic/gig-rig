#include <sstream>
#include <array>
#include <cstring>
#include "NamAmp.h"
#include "QuickTanh.h"
#include "../ir/IrTools.h"

#include "NAM/dsp.h"
#include "NAM/get_dsp.h"

#include <cmath>
#include <complex>
#include <cstdio>
#include <algorithm>
#include <vector>
#include <filesystem>
#include <fstream>

namespace gigrig::fx
{

namespace
{
    std::mutex folderLock;
    std::string folder, defaultModel, cabFolder;

    // The model's curve. The NAM library works tanh out with the C library, one number at a time, and that was about
    // two thirds of the amp's work; QuickTanh.h is the same curve, as exact, four at a time. The library keeps one
    // list of the curves its models use, read when a model is loaded: ours is put in that list under the same name.
    struct QuickCurve final : nam::activations::Activation
    {
        void apply (float* data, long size) override   { quicktanh::many (data, size); }

        static void use (bool quick)
        {
            static const Ptr ours = std::make_shared<QuickCurve>();
            static const Ptr theirs = get_activation (std::string ("Tanh"));
            _activations["Tanh"] = quick ? ours : theirs;
        }
    };

    std::mutex curveLock;           // one model is read at a time, with the curve it was asked for
    bool quickCurve = true;

    constexpr int maxInner = 128;    // most samples the model is given at once (a piece is up to 128: NamAmp::pieceSize)

    // A line of Cabs.txt or Amp tones.txt ("<capture name> = ..."): is it this capture's, and what follows its '='? The name
    // is matched whole, whatever its capitals, so a capture with '=' in its own name still finds its line; a UTF-8 byte order
    // mark in front of the file's first line (a Windows editor's) is passed over; '#' starts a note.
    std::string trimmed (const std::string& t)
    {
        const auto a = t.find_first_not_of (" \t\r\n"), b = t.find_last_not_of (" \t\r\n");
        return a == std::string::npos ? std::string() : t.substr (a, b - a + 1);
    }

    std::string lowered (std::string t)
    {
        for (auto& c : t) c = (char) std::tolower ((unsigned char) c);
        return t;
    }

    std::string withoutMark (const std::string& line)
    {
        return line.rfind ("\xEF\xBB\xBF", 0) == 0 ? line.substr (3) : line;
    }

    bool lineFor (const std::string& rawLine, const std::string& name, std::string* after = nullptr)
    {
        const auto line = trimmed (withoutMark (rawLine));
        const auto want = lowered (trimmed (name));
        if (line.empty() || line[0] == '#' || want.empty() || line.size() <= want.size() || lowered (line.substr (0, want.size())) != want)
            return false;
        const auto eq = line.find_first_not_of (" \t", want.size());
        if (eq == std::string::npos || line[eq] != '=')
            return false;
        if (after != nullptr)
            *after = line.substr (eq + 1);
        return true;
    }
}

struct NamAmp::Model
{
    std::unique_ptr<nam::DSP> dsp;
    std::string name;
    double trainedRate = 48000.0;
    float silence = 0.0f;           // what the model puts out for silence: taken off, so silence stays silent

    // Its cab (Cabs.txt), played at the model's own rate. Empty taps = none: the model as before, sample for sample.
    std::vector<float> cab;         // the points, at trainedRate, the level already in them
    std::vector<float> cabHistory;  // the model's last outputs, written twice so a read never wraps
    int cabAt = 0;
    std::string cabName;
    // Its own trims from the same line (1 = none; no line or a line of 0 dB = the model as before, sample for sample).
    float inputTrim = 1.0f, levelTrim = 1.0f, inputDb = 0.0f, levelDb = 0.0f;
    bool trimmed = false;
    std::vector<float> scratch;     // the input times inputTrim
    float tone[NamAmp::toneBands][2] {};    // the tone knobs' filters' memory (each model its own, so a fade across never mixes them)
    float head[NamAmp::headBands][2] {};    // the bass head's tone controls' memory, the same way
};

void NamAmp::setModelFolder (const std::string& f)       { std::lock_guard<std::mutex> l (folderLock); folder = f; }
std::string NamAmp::modelFolder()                        { std::lock_guard<std::mutex> l (folderLock); return folder; }
void NamAmp::setQuickCurve (bool quick)                  { std::lock_guard<std::mutex> l (curveLock); quickCurve = quick; }
void NamAmp::setDefaultModel (const std::string& m)      { std::lock_guard<std::mutex> l (folderLock); defaultModel = m; }
void NamAmp::setCabFolder (const std::string& f)         { std::lock_guard<std::mutex> l (folderLock); cabFolder = f; }

//==============================================================================
NamAmp::CabLine NamAmp::cabFor (const std::string& modelFolderPath, const std::string& modelName)
{
    // Cabs.txt: one line per model, "<model name> = <response file> | <level dB>"; the level may be left off (0 dB),
    // '#' starts a note. A name is matched whatever its capitals; the last line for a model wins.
    CabLine found;
    std::ifstream in (std::filesystem::path (modelFolderPath) / "Cabs.txt");
    const auto trim = [] (std::string t) { return trimmed (t); };
    const auto lower = [] (std::string t) { return lowered (t); };
    std::string line, values;

    while (std::getline (in, line))
    {
        if (! lineFor (line, modelName, &values))
            continue;

        // The fields after '=': the cab file, then the level, then the input, split by '|'.
        std::vector<std::string> fields;
        for (auto rest = values;;)
        {
            const auto bar = rest.find ('|');
            fields.push_back (trim (rest.substr (0, bar)));
            if (bar == std::string::npos) break;
            rest = rest.substr (bar + 1);
        }

        const auto decibels = [&] (size_t i)
        {
            if (i >= fields.size()) return 0.0f;
            auto t = fields[i];
            if (t.size() >= 2 && lower (t.substr (t.size() - 2)) == "db")
                t = trim (t.substr (0, t.size() - 2));
            float v = 0.0f;
            try { v = std::stof (t); } catch (...) { v = 0.0f; }
            return std::isfinite (v) ? std::clamp (v, -48.0f, 24.0f) : 0.0f;
        };

        CabLine c;
        c.found = true;
        c.file = fields[0];
        if (lower (c.file) == "none")
            c.file.clear();
        c.levelDb = decibels (1);
        c.inputDb = decibels (2);
        found = c;
    }

    return found;
}

bool NamAmp::loadCab (Model& m, const std::string& modelFolderPath, std::string& note)
{
    namespace fs = std::filesystem;
    const auto line = cabFor (modelFolderPath, m.name);

    if (! line.found)
        return true;

    m.inputTrim = std::pow (10.0f, line.inputDb / 20.0f);
    m.levelTrim = std::pow (10.0f, line.levelDb / 20.0f);
    m.inputDb = line.inputDb;
    m.levelDb = line.levelDb;
    m.trimmed = line.inputDb != 0.0f || line.levelDb != 0.0f;
    m.scratch.assign ((size_t) maxInner, 0.0f);

    if (line.file.empty())
        return true;

    fs::path path (line.file);
    std::error_code ec;

    if (! path.is_absolute())
    {
        std::string other;
        {
            std::lock_guard<std::mutex> l (folderLock);
            other = cabFolder;
        }

        const auto withWav = [] (fs::path p) { if (p.extension() != ".wav" && p.extension() != ".WAV") p += ".wav"; return p; };
        path = withWav (fs::path (modelFolderPath) / line.file);
        if (! fs::exists (path, ec) && ! other.empty())
            path = withWav (fs::path (other) / line.file);
    }

    ir::Wav wav;
    std::string why;

    if (! fs::exists (path, ec) || ! ir::readWav (path.string(), wav, why) || wav.channels.empty() || wav.channels[0].empty())
    {
        note = "can't use its cab \"" + line.file + "\"" + (why.empty() ? std::string() : ": " + why);
        return false;
    }

    auto& first = wav.channels[0];
    const auto useful = (size_t) ((double) (maxCabTaps + 64) * wav.rate / m.trainedRate) + 64;
    const bool cut = first.size() > useful;
    if (cut) first.resize (useful);

    auto taps = ir::resampleResponse (first, wav.rate, m.trainedRate);
    const auto fileTaps = taps.size();
    if (taps.size() > (size_t) maxCabTaps)
        taps.resize ((size_t) maxCabTaps);

    if (cut || fileTaps > (size_t) maxCabTaps)
    {
        const size_t tail = taps.size() / 8;     // cut short: eased to nothing, so the cut is not heard
        for (size_t i = 0; i < tail; ++i)
            taps[taps.size() - 1 - i] *= (float) i / (float) tail;
    }

    for (auto& v : taps)
    {
        if (! std::isfinite (v))
        {
            note = "its cab \"" + line.file + "\" holds broken numbers";
            return false;
        }
        v *= m.levelTrim;           // with a cab, the level is in its points
    }

    while (taps.size() > 1 && std::abs (taps.back()) < 1.0e-7f)     // trailing silence costs time for nothing
        taps.pop_back();

    // Padded with silence to a whole number of eights, for the sum in runModel.
    m.cab.assign (taps.size() + (size_t) ((8 - taps.size() % 8) % 8), 0.0f);
    std::copy (taps.begin(), taps.end(), m.cab.begin());
    m.cabHistory.assign (m.cab.size() * 2, 0.0f);
    m.cabAt = 0;
    m.cabName = path.stem().string();
    m.levelTrim = 1.0f;
    return true;
}

NamAmp::NamAmp()
{
    pInput  = addParam ("input",  "Input",  "dB", -24.0f, 24.0f, 0.0f);
    pOutput = addParam ("output", "Output", "dB", -24.0f, 12.0f, 0.0f);
    // The tone knobs (30 Dec 2026, Tom: "kind of like adjusting the EQ on a real amp"): 0 to 10, 5 = the capture as it is.
    // They belong to the capture, not the song (Tom: "saved per capture"): kept in "Amp tones.txt" beside the models, never in a
    // preset or song (ParamInfo::kept), and set from that file whenever a capture is loaded.
    auto tone = [this] (const char* id, const char* label)
    {
        ParamInfo p;
        p.id = id; p.label = label; p.min = 0.0f; p.max = 10.0f; p.def = 5.0f; p.kept = true;
        return addParam (std::move (p));
    };
    pBass     = tone ("bass",     "Bass");
    pMiddle   = tone ("middle",   "Middle");
    pTreble   = tone ("treble",   "Treble");
    pPresence = tone ("presence", "Presence");

    // The amp's own Vibrato (30 Dec 2026; AmpVibrato.h): the panel's words and ranges. The switch is the amp's footswitch.
    // After every older setting; saved with presets and songs. Off (how it starts, and how every older file reads) is the
    // amp as before, sample for sample.
    pVibrato   = addToggle ("vibrato", "Vibrato", false);
    pSpeed     = addParam ("speed",     "Speed",     "", 1.0f, 10.0f, 5.0f);
    pIntensity = addParam ("intensity", "Intensity", "", 1.0f, 10.0f, 5.0f);
    for (int i = 0; i <= vibratoPoints; ++i)
    {
        const double knob = 1.0 + 9.0 * (double) i / (double) vibratoPoints;
        vibratoHz[(size_t) i]   = (float) ampvibrato::hertzAt (knob);
        vibratoGrid[(size_t) i] = (float) ampvibrato::gridSwingAt (knob);
    }

    // The amp's own Reverb (30 Dec 2026; AmpReverb.h): the panel's word and range. After every older setting; saved with
    // presets and songs. At 1 (how it starts, and how every older file reads) it is the amp as before, sample for sample.
    pReverb = addParam ("reverb", "Reverb", "", 1.0f, 10.0f, 1.0f);

    // The bass head's own tone controls (1 Jan 2027; the header says what each does). Kept per capture like the tone knobs.
    auto kept = [this] (ParamInfo p) { p.kept = true; return addParam (std::move (p)); };
    pHBass   = tone ("hbass",   "Bass");
    pHMid    = tone ("hmid",    "Midrange");
    pHTreble = tone ("htreble", "Treble");
    {
        ParamInfo p;
        p.id = "hfreq"; p.label = "Frequency"; p.kind = ParamInfo::Kind::choice; p.min = 0.0f; p.max = 4.0f; p.def = 2.0f;
        p.choices = { "220 Hz", "450 Hz", "800 Hz", "1.6 kHz", "3 kHz" }; p.smoothingMs = 0.0f;
        pHFreq = kept (std::move (p));
    }
    for (auto* which : { &pUltraHi, &pUltraLo })
    {
        ParamInfo p;
        p.id = which == &pUltraHi ? "ultrahi" : "ultralo"; p.label = which == &pUltraHi ? "Ultra Hi" : "Ultra Lo";
        p.kind = ParamInfo::Kind::toggle; p.min = 0.0f; p.max = 1.0f; p.def = 0.0f; p.smoothingMs = 0.0f;
        *which = kept (std::move (p));
    }
    const int order[toneFigures] { pBass, pMiddle, pTreble, pPresence, pHBass, pHMid, pHTreble, pHFreq, pUltraHi, pUltraLo };
    std::copy (order, order + toneFigures, toneIndex);

    std::string def;
    {
        std::lock_guard<std::mutex> l (folderLock);
        def = defaultModel;
    }

    if (! def.empty())
        setText ("model", def);
}

NamAmp::~NamAmp()
{
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
    delete fadingOut;
}

//==============================================================================
std::unique_ptr<NamAmp::Model> NamAmp::load (const std::string& nameOrPath, std::string& error) const
{
    namespace fs = std::filesystem;
    fs::path path (nameOrPath);

    if (! path.is_absolute())
    {
        path = fs::path (modelFolder()) / nameOrPath;
        if (path.extension() != ".nam")
            path += ".nam";
    }

    try
    {
        if (! fs::exists (path))
        {
            error = "can't find the model \"" + nameOrPath + "\"";
            return nullptr;
        }

        auto m = std::make_unique<Model>();

        {
            std::lock_guard<std::mutex> l (curveLock);
            QuickCurve::use (quickCurve);
            m->dsp = nam::get_dsp (path);
        }

        if (m->dsp == nullptr)
        {
            error = "can't read the model \"" + nameOrPath + "\"";
            return nullptr;
        }

        if (m->dsp->NumInputChannels() != 1 || m->dsp->NumOutputChannels() != 1)
        {
            error = "the model \"" + nameOrPath + "\" is not one channel in and one out";
            return nullptr;
        }

        m->name = path.stem().string();
        m->trainedRate = m->dsp->GetExpectedSampleRate() > 0.0 ? m->dsp->GetExpectedSampleRate() : 48000.0;
        m->dsp->Reset (m->trainedRate, maxInner);     // Reset settles the model too (prewarm)

        // Let it settle on silence, and remember what it puts out then.
        std::vector<float> zeros (maxInner, 0.0f), out (maxInner, 0.0f);
        float* zp[1] = { zeros.data() };
        float* op[1] = { out.data() };
        for (int i = 0; i < 8192; i += maxInner)
            m->dsp->process (zp, op, maxInner);
        m->silence = out[maxInner - 1];

        std::string cabNote;
        if (! loadCab (*m, path.parent_path().string(), cabNote))
            m->cabName = "(" + cabNote + ")";      // the model plays without a cab, and the status says why
        return m;
    }
    catch (const std::exception& e)
    {
        error = "can't load the model \"" + nameOrPath + "\": " + e.what();
        return nullptr;
    }
}

void NamAmp::setText (const std::string& key, const std::string& value)
{
    if (key != "model")
        return;

    takeOutTheBin();
    std::string error;
    auto m = value.empty() ? nullptr : load (value, error);
    modelName = value;

    if (m == nullptr)
    {
        loadStatus = value.empty() ? "no model chosen" : error;
        return;
    }

    toneModel = m->name;
    const auto t = toneLineFor (folderOf (value), m->name);
    for (int i = 0; i < toneFigures; ++i)
        setParam (toneIndex[i], t[(size_t) i]);

    loadStatus = "playing " + m->name + " (trained at " + std::to_string ((int) (m->trainedRate / 1000.0 + 0.5)) + " kHz)";
    if (! m->cab.empty())
        loadStatus += " with its cab " + m->cabName;
    if (m->trimmed)
    {
        char t[96];
        std::snprintf (t, sizeof t, " (its own input %+.1f dB, level %+.1f dB)", m->inputDb, m->levelDb);
        loadStatus += t;
    }
    else if (! m->cabName.empty())
        loadStatus += ", " + m->cabName.substr (1, m->cabName.size() - 2) + ", so no cab";
    delete pending.exchange (m.release());
}

std::string NamAmp::folderOf (const std::string& value)
{
    // The folder the capture was read from: a full path's own folder, else the models folder.
    const std::filesystem::path given (value);
    return given.has_parent_path() ? given.parent_path().string() : modelFolder();
}

NamAmp::ToneLine NamAmp::toneLineFor (const std::string& folderPath, const std::string& model)
{
    // "Amp tones.txt": one line per capture, "<capture name> = <bass> <middle> <treble> <presence>" (0 to 10; 5 = the capture
    // as it is), and since 1 Jan 2027 perhaps the bass head's six after them. No line, or a line that can't be read, is flat;
    // a line of four has the bass head's six flat. The file and its layout are on Tom's disk: never rename, only add.
    auto t = flatTones();
    std::ifstream in (std::filesystem::path (folderPath) / toneFileName);
    std::string line, values;
    while (std::getline (in, line))
    {
        if (! lineFor (line, model, &values))
            continue;
        std::istringstream v (values);
        ToneLine got = flatTones();
        int n = 0;
        while (n < toneFigures && v >> got[(size_t) n]) ++n;
        if (n < 4)
            continue;
        t = flatTones();
        for (int i = 0; i < n; ++i)
        {
            const float hi = i == 7 ? 4.0f : i >= 8 ? 1.0f : 10.0f;
            float g = std::isfinite (got[(size_t) i]) ? std::clamp (got[(size_t) i], 0.0f, hi) : t[(size_t) i];
            if (i >= 7) g = std::round (g);                  // a switch's place, or a button in or out
            t[(size_t) i] = g;
        }
    }
    return t;
}

std::array<float, 4> NamAmp::tonesFor (const std::string& folderPath, const std::string& model)
{
    const auto t = toneLineFor (folderPath, model);
    return { t[0], t[1], t[2], t[3] };
}

bool NamAmp::keepTones (const std::string& folderPath, const std::string& model, const std::array<float, 4>& t)
{
    auto line = toneLineFor (folderPath, model);
    std::copy (t.begin(), t.end(), line.begin());
    return keepToneLine (folderPath, model, line);
}

bool NamAmp::keepToneLine (const std::string& folderPath, const std::string& model, const ToneLine& t)
{
    // Rewrites the capture's own line (or adds one) and keeps every other line as it was, through a new file put in place.
    // A file that is there but can't be read is never written: that would lose every other capture's line.
    const auto file = std::filesystem::path (folderPath) / toneFileName;
    std::vector<std::string> lines;
    {
        std::error_code e;
        const bool there = std::filesystem::exists (file, e);
        std::ifstream in (file, std::ios::binary);
        if (e || (there && ! in.is_open()))
            return false;
        std::string line;
        while (std::getline (in, line))
            lines.push_back (line);
        if (in.bad())
            return false;
    }
    // The bass head's six are written only once one is away from flat, so every other capture's line stays as it was.
    const auto flat = flatTones();
    const bool head = ! std::equal (t.begin() + 4, t.end(), flat.begin() + 4);
    char mine[256];
    if (head)
        std::snprintf (mine, sizeof mine, " = %.2f %.2f %.2f %.2f %.2f %.2f %.2f %d %d %d", t[0], t[1], t[2], t[3], t[4], t[5], t[6],
                       (int) t[7], (int) t[8], (int) t[9]);
    else
        std::snprintf (mine, sizeof mine, " = %.2f %.2f %.2f %.2f", t[0], t[1], t[2], t[3]);
    bool placed = false;
    for (auto& l : lines)
        if (lineFor (l, model))
        {
            // Its line keeps its byte order mark (first line) and its Windows line end, if it had them.
            const bool mark = l.rfind ("\xEF\xBB\xBF", 0) == 0, windows = ! l.empty() && l.back() == '\r';
            l = (mark ? std::string ("\xEF\xBB\xBF") : std::string()) + trimmed (model) + mine + (windows ? "\r" : "");
            placed = true;
        }
    if (lines.empty())
        lines.push_back ("# Each amp capture's own tone knobs (Bass Middle Treble Presence, 0 to 10, 5 = the capture as it is; then, on a bass head, "
                         "its Bass Midrange Treble, Frequency 0 to 4 and Ultra Hi and Ultra Lo 0 or 1). The rig writes this file.");
    if (! placed)
        lines.push_back (trimmed (model) + mine);

    const auto temp = file.string() + ".new";
    {
        std::ofstream out (temp, std::ios::trunc | std::ios::binary);
        for (const auto& l : lines)
            out << l << "\n";
        if (! out.good())
            return false;
    }
    std::error_code e;
    std::filesystem::rename (temp, file, e);
    return ! e;
}

void NamAmp::keepSetting (int index)
{
    const auto at = std::find (toneIndex, toneIndex + toneFigures, index);
    if (at == toneIndex + toneFigures || toneModel.empty())
        return;
    // Only the knob that moved: the others are read from the file afresh, because another amp playing the same capture
    // may have moved them since this one loaded it.
    const auto folder = folderOf (modelName);
    auto t = toneLineFor (folder, toneModel);
    t[(size_t) (at - toneIndex)] = getParam (index);
    keepToneLine (folder, toneModel, t);
}

std::string NamAmp::getText (const std::string& key) const     { return key == "model" ? modelName : std::string(); }
std::string NamAmp::status() const                             { return loadStatus; }

void NamAmp::takeOutTheBin()
{
    delete retired.exchange (nullptr);
}

//==============================================================================
void NamAmp::onPrepare (double rate, int /*maxBlock*/)
{
    toneRate = 0.0;     // the tone filters are worked out afresh at the new rate
    factor = rate >= 88000.0 ? 2 : 1;
    const auto c = HalfBand::design (0.04);
    down.setCoefs (c);
    up.setCoefs (c);

    inner.assign (maxInner, 0.0f);
    innerOut.assign (maxInner, 0.0f);
    oldOut.assign (maxInner, 0.0f);
    here.assign ((size_t) (2 * maxInner + 4), 0.0f);
    dcBlock.highPass (rate, 5.0);
    vibratoEvery = std::max (8, (int) std::lround (rate / 3000.0));     // the lamp and cell worked 3000 times a second
    reverb.prepare (rate);
    fadeLength = std::max (1, (int) (0.02 * rate));
    restAfter = std::max (1, (int) (restAfterSeconds * rate / factor));

    // Audio is stopped while preparing: take any model waiting, and settle the one in use.
    if (auto* p = pending.exchange (nullptr))
        current.reset (p);

    // The delay of the trip down and back up, measured with a click through a straight wire.
    auto saved = std::move (current);
    onReset();
    std::vector<float> y (64, 0.0f);
    y[0] = 1.0f;
    for (int i = 0; i < 64; i += chunk)
    {
        float* c1[1] { y.data() + i };
        processChunk (c1, 1, chunk);
    }
    int peakAt = 0;
    for (int i = 1; i < 64; ++i)
        if (std::abs (y[(size_t) i]) > std::abs (y[(size_t) peakAt]))
            peakAt = i;
    latency = peakAt;
    current = std::move (saved);
    onReset();
}

void NamAmp::onReset() noexcept
{
    if (current != nullptr) { std::memset (current->tone, 0, sizeof (current->tone)); std::memset (current->head, 0, sizeof (current->head)); }
    down.clear();
    up.clear();
    carry = 0.0f;
    haveCarry = false;
    lastInGain = lastOutGain = -1.0f;
    dcBlock.clear();
    vibrato.rest();
    vibratoAsleep = true;
    vibratoSleptSeconds = 1.0e6;
    vibratoUntil = 0;
    vibratoLevel = vibratoAim = 1.0f;
    vibratoInc = 0.0f;
    restartTail();
    modelAsleep.store (false, std::memory_order_relaxed);
    quietFor = 0;
    std::fill (here.begin(), here.end(), 0.0f);
    hereCount = factor == 2 ? 1 : 0;    // one sample of slack, so an odd-sized chunk always has one to give
}

namespace
{
    // One filter of the tone knobs, in the cookbook's way (direct form, a0 = 1): b0 b1 b2 a1 a2.
    void shelfOrPeak (float* c, int kind, double hz, double q, double db, double rate)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2.0 * 3.14159265358979323846 * hz / rate;
        const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        double b0, b1, b2, a0, a1, a2;
        if (kind == 0)          // a peak
        {
            b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A; a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
        }
        else
        {
            const double s = kind == 1 ? -1.0 : 1.0, ra = 2.0 * std::sqrt (A) * alpha;      // 1 = low shelf, 2 = high shelf
            b0 = A * ((A + 1) + s * (A - 1) * cw + ra); b1 = -2 * s * A * ((A - 1) + s * (A + 1) * cw); b2 = A * ((A + 1) + s * (A - 1) * cw - ra);
            a0 = (A + 1) - s * (A - 1) * cw + ra;       a1 = 2 * s * ((A - 1) - s * (A + 1) * cw);       a2 = (A + 1) - s * (A - 1) * cw - ra;
        }
        c[0] = (float) (b0 / a0); c[1] = (float) (b1 / a0); c[2] = (float) (b2 / a0); c[3] = (float) (a1 / a0); c[4] = (float) (a2 / a0);
    }

    // A filter that changes nothing, to the last bit (y = x; its memory stays at nought).
    void straight (float* c)    { c[0] = 1.0f; c[1] = c[2] = c[3] = c[4] = 0.0f; }

    // How loud filters in a row make a tone of hz, in dB.
    double gainDb (const float (*c)[5], int count, double hz, double rate)
    {
        const std::complex<double> z1 = std::polar (1.0, -2.0 * 3.14159265358979323846 * hz / rate), z2 = z1 * z1;
        std::complex<double> h = 1.0;
        for (int k = 0; k < count; ++k)
            h *= ((double) c[k][0] + (double) c[k][1] * z1 + (double) c[k][2] * z2) / (1.0 + (double) c[k][3] * z1 + (double) c[k][4] * z2);
        return 20.0 * std::log10 (std::max (std::abs (h), 1.0e-12));
    }

    // A shelf whose lift or cut at atHz (inside the shelf, not at its corner) is exactly db, with others in front of it:
    // the manual names a control's figure at one frequency, and a shelf's own figure is its far end. A few rounds of
    // scaling its gain is enough (a shelf's dB are nearly in step with the gain it is asked for).
    void shelfFitted (float (*c)[5], int which, int kind, double cornerHz, double atHz, double db, double rate)
    {
        if (db == 0.0) { straight (c[which]); return; }
        double ask = db;
        for (int round = 0; round < 6; ++round)
        {
            shelfOrPeak (c[which], kind, cornerHz, 0.7, ask, rate);
            const double got = gainDb (c, which + 1, atHz, rate);
            if (std::abs (got - db) < 0.005 || std::abs (got) < 1.0e-6)
                break;
            ask *= db / got;
        }
    }

    // A bell of exactly db at its centre, or a straight filter at 0 dB (so a knob at 5 is not a filter that rounds).
    void bell (float* c, double hz, double q, double db, double rate)
    {
        if (db == 0.0) straight (c);
        else           shelfOrPeak (c, 0, hz, q, db, rate);
    }
}

void NamAmp::updateHead (double r) noexcept
{
    // The bass head's tone controls, as its manual gives them (the header). The knobs are straight in dB each side of 5.
    const float hb = value (pHBass), hm = value (pHMid), ht = value (pHTreble);
    const int hf = std::clamp ((int) std::lround (value (pHFreq)), 0, 4);
    const bool uh = value (pUltraHi) >= 0.5f, ul = value (pUltraLo) >= 0.5f;
    const float k[6] { hb, hm, ht, (float) hf, uh ? 1.0f : 0.0f, ul ? 1.0f : 0.0f };
    const bool flat = hb == 5.0f && hm == 5.0f && ht == 5.0f && ! uh && ! ul;
    bool same = toneRate == r;
    for (int i = 0; i < 6; ++i) same = same && k[i] == headKnob[i];
    if (same && (headOn || flat))
        return;
    for (int i = 0; i < 6; ++i) headKnob[i] = k[i];

    if (flat)
    {
        // Every knob at 5, both buttons out: the capture as it is, sample for sample. No filter runs.
        headOn = false;
        if (current != nullptr)  std::memset (current->head, 0, sizeof (current->head));
        if (fadingOut != nullptr) std::memset (fadingOut->head, 0, sizeof (fadingOut->head));
        return;
    }

    bell (headCoef[0], 40.0, 0.7, (hb - 5.0f) * 2.4, r);                                         // Bass: 12 dB either way at 40 Hz
    bell (headCoef[1], headMidHz[hf], 0.8, hm < 5.0f ? (hm - 5.0f) * 4.0 : (hm - 5.0f) * 2.0, r);  // Midrange: 20 down, 10 up
    straight (headCoef[2]);
    shelfFitted (headCoef, 2, 2, 2500.0, 4000.0, ht < 5.0f ? (ht - 5.0f) * 4.0 : (ht - 5.0f) * 3.0, r);   // Treble: 20 down, 15 up at 4 kHz
    straight (headCoef[3]);
    if (uh) shelfFitted (headCoef, 3, 2, 5000.0, 8000.0, 9.0, r);                                // Ultra Hi: 9 dB up at 8 kHz
    // Ultra Lo: 10 dB down at 500 Hz, and 2 dB up at 40 Hz with the dip's own skirt counted.
    straight (headCoef[4]);
    straight (headCoef[5]);
    if (ul)
    {
        bell (headCoef[4], 500.0, 0.7, -10.0, r);
        const double skirt = gainDb (&headCoef[4], 1, 40.0, r);       // what the dip takes at 40 Hz
        double ask = 2.0 - skirt;
        for (int round = 0; round < 6; ++round)
        {
            shelfOrPeak (headCoef[5], 1, 80.0, 0.7, ask, r);
            const double got = gainDb (&headCoef[4], 2, 40.0, r);
            if (std::abs (got - 2.0) < 0.005) break;
            ask += 2.0 - got;
        }
    }
    headOn = true;
}

void NamAmp::updateTone() noexcept
{
    const double r = sampleRate() / (double) factor;
    updateGuitarTone();
    updateHead (r);
    toneRate = r;
}

void NamAmp::updateGuitarTone() noexcept
{
    const float k[toneBands] = { value (pBass), value (pMiddle), value (pTreble), value (pPresence) };
    bool same = toneRate == sampleRate() / (double) factor, flat = true;
    for (int b = 0; b < toneBands; ++b)
    {
        same = same && k[b] == toneKnob[b];
        flat = flat && k[b] == 5.0f;
    }
    if (same)
        return;

    // All four at 5 is the capture as it is, sample for sample: no filter runs, and their memory starts clean next time.
    if (flat)
    {
        toneOn = false;
        for (int b = 0; b < toneBands; ++b) toneKnob[b] = k[b];
        if (current != nullptr)  std::memset (current->tone, 0, sizeof (current->tone));
        if (fadingOut != nullptr) std::memset (fadingOut->tone, 0, sizeof (fadingOut->tone));
        return;
    }

    const double r = sampleRate() / (double) factor;
    shelfOrPeak (toneCoef[0], 1, 110.0,  0.7, (k[0] - 5.0f) * 2.4, r);      // Bass: +-12 dB, a shelf under 110 Hz
    shelfOrPeak (toneCoef[1], 0, 650.0,  0.8, (k[1] - 5.0f) * 2.0, r);      // Middle: +-10 dB round 650 Hz
    shelfOrPeak (toneCoef[2], 2, 2600.0, 0.7, (k[2] - 5.0f) * 2.4, r);      // Treble: +-12 dB, a shelf over 2.6 kHz
    shelfOrPeak (toneCoef[3], 2, 5000.0, 0.7, (k[3] - 5.0f) * 1.6, r);      // Presence: +-8 dB, a shelf over 5 kHz
    for (int b = 0; b < toneBands; ++b) toneKnob[b] = k[b];
    toneOn = true;
}

void NamAmp::runModel (Model& m, const float* in, float* out, int n) noexcept
{
    float* inputs[1]  = { const_cast<float*> (in) };   // one channel in and out
    float* outputs[1] = { out };

    if (m.trimmed)
    {
        for (int i = 0; i < n; ++i)
            m.scratch[(size_t) i] = in[i] * m.inputTrim;
        inputs[0] = m.scratch.data();
    }

    m.dsp->process (inputs, outputs, n);
    for (int i = 0; i < n; ++i)
        out[i] -= m.silence;

    if (m.trimmed && m.levelTrim != 1.0f)
        for (int i = 0; i < n; ++i)
            out[i] *= m.levelTrim;

    // The tone knobs, between the amp and its cab (after the whole capture when its cab is built in).
    if (toneOn)
        for (int i = 0; i < n; ++i)
        {
            float v = out[i];
            for (int k = 0; k < toneBands; ++k)
            {
                const auto& c = toneCoef[k];
                auto& z = m.tone[k];
                const float y = c[0] * v + z[0];
                z[0] = c[1] * v - c[3] * y + z[1];
                z[1] = c[2] * v - c[4] * y;
                v = y;
            }
            out[i] = v;
        }

    // The bass head's tone controls, after those (only while one is away from flat).
    if (headOn)
        for (int i = 0; i < n; ++i)
        {
            float v = out[i];
            for (int k = 0; k < headBands; ++k)
            {
                const auto& c = headCoef[k];
                auto& z = m.head[k];
                const float y = c[0] * v + z[0];
                z[0] = c[1] * v - c[3] * y + z[1];
                z[1] = c[2] * v - c[4] * y;
                v = y;
            }
            out[i] = v;
        }

    if (m.cab.empty())
        return;

    // The cab: every output is the model's last outputs, each times one point of the cab, added up.
    const int count = (int) m.cab.size();
    const float* h = m.cab.data();

    for (int i = 0; i < n; ++i)
    {
        m.cabAt = m.cabAt == 0 ? count - 1 : m.cabAt - 1;
        m.cabHistory[(size_t) m.cabAt] = out[i];
        m.cabHistory[(size_t) (m.cabAt + count)] = out[i];
        const float* p = m.cabHistory.data() + m.cabAt;
        float acc[8] {};                // eight running totals at once, which the compiler turns into wide (SIMD) maths
        for (int k = 0; k < count; k += 8)
            for (int j = 0; j < 8; ++j)
                acc[j] += h[k + j] * p[k + j];
        out[i] = ((acc[0] + acc[1]) + (acc[2] + acc[3])) + ((acc[4] + acc[5]) + (acc[6] + acc[7]));
    }
}

void NamAmp::restartTail() noexcept
{
    if (! reverbAsleep)
        reverb.clear();
    reverbAsleep = true;
}

void NamAmp::runReverb (float* x, int n) noexcept
{
    // The amp's Reverb, after the whole capture and before the Vibrato (AmpReverb.h says why there). At 1 the pot's wiper
    // is at ground: once its glide has run down the springs are left alone and not one sample is touched.
    const float knob = value (pReverb);
    if (reverbAsleep)
    {
        if (knob <= 1.0f)
            return;
        reverbAsleep = false;       // the springs were cleared when it went to sleep
    }

    reverb.run (x, n, knob);

    if (knob <= 1.0f && reverb.silent())
        restartTail();
}

void NamAmp::runVibrato (float* x, int n) noexcept
{
    // The amp's Vibrato, after the whole capture (AmpVibrato.h says why there). Off and the cell dark again, it is asleep:
    // no sample is touched, which is the amp of every build before.
    const bool on = value (pVibrato) >= 0.5f;

    if (vibratoAsleep)
    {
        if (! on)
        {
            vibratoSleptSeconds += (double) n / sampleRate();
            return;
        }

        // Switched on: the driver's cathode capacitor has been emptying through its resistor all the while.
        vibrato.cathodeVolts *= std::exp (-std::min (vibratoSleptSeconds, 100.0) / (ampvibrato::cathodeOhms * ampvibrato::cathodeFarads));
        vibrato.turn = 0.5;
        vibratoAsleep = false;
        vibratoUntil = 0;
        vibratoLevel = vibratoAim = 1.0f;
        vibratoInc = 0.0f;
    }

    const float place = std::clamp ((value (pSpeed) - 1.0f) / 9.0f, 0.0f, 1.0f) * (float) vibratoPoints;
    const int at = std::min ((int) place, vibratoPoints - 1);
    const float part = place - (float) at;
    const double hz   = vibratoHz[(size_t) at]   + part * (vibratoHz[(size_t) at + 1]   - vibratoHz[(size_t) at]);
    const double grid = vibratoGrid[(size_t) at] + part * (vibratoGrid[(size_t) at + 1] - vibratoGrid[(size_t) at]);
    const double knob = value (pIntensity), seconds = (double) vibratoEvery / sampleRate();

    for (int i = 0; i < n; ++i)
    {
        if (vibratoUntil <= 0)
        {
            vibratoUntil = vibratoEvery;
            vibratoLevel = vibratoAim;      // exactly where the last glide was going, so rounding never gathers
            vibrato.step (seconds, on, hz, grid);
            vibratoAim = (float) vibrato.level (knob);
            vibratoInc = (vibratoAim - vibratoLevel) / (float) vibratoEvery;
        }

        --vibratoUntil;
        x[i] *= (vibratoLevel += vibratoInc);
    }

    if (! on && vibrato.dark() && vibratoAim == 1.0f && vibratoInc == 0.0f)
    {
        vibratoAsleep = true;
        vibratoSleptSeconds = 0.0;
        vibratoLevel = 1.0f;
    }
}

void NamAmp::processChunk (float* const* ch, int numCh, int n) noexcept
{
    if (n <= 0)
        return;

    // A new model from the message thread: fade across to it.
    if (fadingOut == nullptr)
    {
        if (auto* p = pending.exchange (nullptr))
        {
            if (current != nullptr)
            {
                fadingOut = current.release();
                fadeLeft = fadeLength;
            }
            current.reset (p);
        }
    }

    float* x = ch[0];

    // Only silence in? (Read before the chunk is worked on.) The model may rest only with the Reverb up, one model
    // in hand and nothing of another fading.
    bool silentIn = mayRest && current != nullptr && fadingOut == nullptr && pending.load (std::memory_order_relaxed) == nullptr
                    && value (pReverb) > 1.0f;
    for (int i = 0; i < n && silentIn; ++i)
        silentIn = x[i] == 0.0f;

    // The model is given a whole block in one piece (10 Dec 2026: eight short pieces cost more than one long
    // one), so Input and Output glide across the piece instead of stepping at its start.
    const float inGain = dbToGain (value (pInput));
    const float outGain = dbToGain (value (pOutput));
    if (lastInGain < 0.0f)  { lastInGain = inGain; lastOutGain = outGain; }
    const float inStep = (inGain - lastInGain) / (float) n, outStep = (outGain - lastOutGain) / (float) n;
    float inNow = lastInGain, outNow = lastOutGain;
    lastInGain = inGain;
    lastOutGain = outGain;

    // Down to the model's rate (with no model yet, it is a straight wire with the same delay).
    int m = 0;

    if (factor == 2)
    {
        // Pairs in, one out. A sample left without its pair waits for the next chunk.
        for (int i = 0; i < n; ++i)
        {
            const float s = x[i] * (inNow += inStep);
            if (! haveCarry) { carry = s; haveCarry = true; }
            else             { inner[(size_t) m++] = (float) down.down (carry, s); haveCarry = false; }
        }
    }
    else
    {
        for (int i = 0; i < n; ++i)
            inner[(size_t) m++] = x[i] * (inNow += inStep);
    }

    updateTone();

    // The model (and the old one too, while fading across). At rest (the header says when) it is not worked on.
    if (! silentIn)
    {
        quietFor = 0;
        modelAsleep.store (false, std::memory_order_relaxed);
    }

    if (modelAsleep.load (std::memory_order_relaxed))
        std::fill (innerOut.begin(), innerOut.begin() + m, 0.0f);
    else if (current != nullptr)
    {
        runModel (*current, inner.data(), innerOut.data(), m);
        if (silentIn)
        {
            bool quiet = true;
            for (int i = 0; i < m && quiet; ++i)
                quiet = std::abs (innerOut[(size_t) i]) < restBelow;
            quietFor = quiet ? quietFor + m : 0;
            if (quietFor >= restAfter)
                modelAsleep.store (true, std::memory_order_relaxed);
        }
    }
    else
        std::copy (inner.begin(), inner.begin() + m, innerOut.begin());

    // The old model runs only while it can still be heard. Once the fade is over it may have to wait here for the
    // message thread to empty the bin (two changes of model close together: found 17 Dec 2026, the old one then ran
    // unheard beside the new one, doubling the amp's work, until the next change of model, which could be all night).
    const bool fadingAcross = fadingOut != nullptr && fadeLeft > 0;
    twoRunning.store (fadingAcross, std::memory_order_relaxed);

    if (fadingAcross)
    {
        runModel (*fadingOut, inner.data(), oldOut.data(), m);
        const int step = factor;

        for (int i = 0; i < m; ++i)
        {
            const float t = (float) std::max (0, fadeLeft) / (float) fadeLength;   // 1 -> 0
            innerOut[(size_t) i] = innerOut[(size_t) i] * (1.0f - t) + oldOut[(size_t) i] * t;
            fadeLeft -= step;
        }
    }

    if (fadingOut != nullptr)
    {
        if (fadeLeft <= 0 && retired.load() == nullptr)
        {
            retired.store (fadingOut);
            fadingOut = nullptr;
        }
    }

    // Back up to the app's rate.
    if (factor == 2)
    {
        for (int i = 0; i < m; ++i)
        {
            double a, b;
            up.up (innerOut[(size_t) i], a, b);
            here[(size_t) hereCount++] = (float) a;
            here[(size_t) hereCount++] = (float) b;
        }

        const int give = std::min (n, hereCount);
        std::copy (here.begin(), here.begin() + give, x);
        std::fill (x + give, x + n, 0.0f);
        std::copy (here.begin() + give, here.begin() + hereCount, here.begin());
        hereCount -= give;
    }
    else
    {
        std::copy (innerOut.begin(), innerOut.begin() + m, x);
    }

    for (int i = 0; i < n; ++i)
        x[i] = dcBlock.run (x[i], 0) * (outNow += outStep);

    runReverb (x, n);
    runVibrato (x, n);

    for (int c = 1; c < numCh; ++c)
        std::copy (x, x + n, ch[c]);
}

} // namespace gigrig::fx
