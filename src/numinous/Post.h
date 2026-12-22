// Numinous960 - true stereo convolution reverb
// Copyright (C) 2026 chmaha, GPL-3.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <vector>

namespace numinous
{
enum FiltType { kFiltHighpass, kFiltLowpass, kFiltPeak, kFiltLowShelf, kFiltHighShelf };

void rbjDesign (int type, double f, double q, double db, double fs, double c[5]);
void matchedDesign (int type, double f, double q, double db, double fs, double c[5]);
double analogPower (int type, double f, double q, double db, double hz);
double filterPower (const double c[5], double hz, double fs);

struct EqStage
{
    void design (int type, double f, double q, double db, double fs);
    std::array<double, 5> designed {};
    double from[5] = { 1, 0, 0, 0, 0 }, to[5] = { 1, 0, 0, 0, 0 }, cur[5] = { 1, 0, 0, 0, 0 };
    double z[2][4] = {};
    double mix = 0;
    int count = 0;
    bool live = false;
    void reset();
    void process (double& l, double& r, int type, double f, double q, double db, bool on, double fs, double rampCoef);
};

double mixDry (double m);
double mixWet (double m);

struct PostSettings
{
    double vlfDb = 0;
    bool vlfOn = false;
    double vlfTime = 3;
    double predelayMs = 0;
    bool eqOn = false;
    std::array<bool, 5> stageOn {};
    std::array<int, 5> stageType { kFiltHighpass, kFiltLowShelf, kFiltPeak, kFiltHighShelf, kFiltLowpass };
    std::array<double, 5> stageHz { 20, 200, 1000, 4000, 20000 };
    std::array<double, 5> stageQ { 0.7071067811865476, 0.7071067811865476, 1, 0.7071067811865476, 0.7071067811865476 };
    std::array<double, 5> stageDb {};
};

class Post
{
public:
    static constexpr int kBlock = 32;
    static constexpr double kMaxPredelayMs = 2000.0;

    void prepare (double sampleRate, int variant = 0);
    void reset (const PostSettings& s);
    void process (float* wetL, float* wetR, const float* sendL, const float* sendR, int n,
                  const PostSettings& s, const float* vlfDuck = nullptr);

    float takeVlfPeak() { const float p = (float) pkVlf; pkVlf = 0; return p; }

private:
    void updateBlock (const PostSettings& s, bool snap);

    double fs = 48000;
    double vlfTime = 3;
    double alpha = 0, preAlpha = 0, gainAlpha = 0, eqRamp = 0;
    std::vector<double> preL, preR;
    int prePos = 0;
    double preDelay = 0;
    double vlfLen[4] = {}, vlfG[4] = {};
    std::vector<double> vlfBuf[4];
    int vlfPos[4] = {};
    double vlfIn[2][4] = {}, vlfOut[2][4] = {}, vlfLp[5] = {};
    double vlfGain = 0, vlfTarget = 0;
    EqStage eq[5];
    double eqMasterMix = 0;
    double pkVlf = 0;
    double vlfShare[2][2][4] = {};
};
}
