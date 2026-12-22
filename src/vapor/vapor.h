#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vapor
{
constexpr int kPaths = 4;
constexpr int kPasses = 3;
constexpr int kTakes = 8;

struct Impulse
{
    int rate = 0;
    int frames = 0;
    std::array<std::vector<float>, kPaths> path;
};

struct Pair { Impulse head, tail; };

struct Band
{
    std::vector<uint32_t> grid;
    struct Path
    {
        float rate = 0, end = 0, energyDb = 0;
        std::vector<float> db, rho, cross;
    };
    std::array<Path, kPaths> path;
};

struct Echo { float time = 0, gain = 0; int damping = 0; };
struct Loop { int lag = 0; float gain = 0; };

struct Detail
{
    std::array<std::vector<Echo>, kPaths> echoes;
    std::array<std::vector<Loop>, kPaths> loops;
};

struct Part
{
    uint32_t fs = 0, frames = 0;
    std::array<uint32_t, kPaths> onset {};
    std::vector<float> rhoT, crossT;
    std::vector<Band> thirds, octaves;
    std::vector<Detail> details;
    bool bandLimited = false;
    float correctUntil = 0;
};

struct Program
{
    std::string name;
    int variant = 0;
    int smooth = 0;
    std::array<int, 2> clicks {};
    float earlyDb = 0, lateDb = 0, masterDb = 0;
    uint32_t seed = 0;
    bool split = false;
    float splitStart = 0, splitEnd = 0;
    Part head, tail;
};

using StopCheck = std::function<bool()>;
using NoiseSource = void (*) (void* context, int part, int path, int kind, double* re, double* im, int bins);

class Generator
{
public:
    bool loadFile (const void* data, size_t size);
    bool loadRaw (const void* data, size_t size);
    float setGainDb() const { return setGain; }
    int size() const { return (int) programs.size(); }
    const Program& program (int i) const { return programs[(size_t) i]; }
    int find (const std::string& name) const;
    Pair render (int index, int take, int rate, int threads = kPaths, int variant = -1, const StopCheck& stop = {}) const;

    Impulse mixed (int index, const Pair& pair) const;

    static int framesAt (const Part& part, int rate);
    static int headFrames (const Program& program, int rate);
    static int fftSize (const Part& part, int rate);
    NoiseSource noise = nullptr;
    void* noiseContext = nullptr;

private:
    std::vector<Program> programs;
    float setGain = 0;
};
}
