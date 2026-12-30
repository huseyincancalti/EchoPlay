#include "SoundLevels.h"

#include <algorithm>
#include <atomic>
#include <iterator>

namespace {

std::atomic<float> gains[SoundLevels::Most];
std::atomic<bool> boosted = true;

constexpr float Mark = 1e-5f; // far below any sound, so it never decides how much is boosted

// ladspa.h 1.1
struct Hint
{
    int kind;
    float lower, upper;
};
struct Descriptor
{
    unsigned long id;
    const char *label;
    int properties;
    const char *name, *maker, *copyright;
    unsigned long portCount;
    const int *ports;
    const char *const *portNames;
    const Hint *hints;
    void *data;
    void *(*instantiate)(const Descriptor *, unsigned long rate);
    void (*connectPort)(void *, unsigned long port, float *);
    void (*activate)(void *);
    void (*run)(void *, unsigned long samples);
    void (*runAdding)(void *, unsigned long);
    void (*setRunAddingGain)(void *, float);
    void (*deactivate)(void *);
    void (*cleanup)(void *);
};

struct Filter
{
    float *ports[6] = {};
    float ramp = 480; // samples in 10 ms
    float now = -1, to = -1, step = 0;

    // Towards wanted, over 10 ms. The first sound it hears, after a jump too, has it at once: no fading in.
    void aim(float wanted)
    {
        if (now < 0) now = to = wanted;
        if (wanted == to) return;
        to = wanted;
        step = (wanted - now) / ramp;
    }
    float next()
    {
        if (now != to) {
            now += step;
            if ((step >= 0) == (now >= to)) now = to;
        }
        return now;
    }
};

void *make(const Descriptor *, unsigned long rate)
{
    auto *filter = new Filter;
    filter->ramp = std::max(1.0f, rate / 100.0f);
    return filter;
}
void connectPort(void *filter, unsigned long port, float *data)
{
    if (port < 6) static_cast<Filter *>(filter)->ports[port] = data;
}
void drop(void *filter) { delete static_cast<Filter *>(filter); }

void runLevel(void *handle, unsigned long samples)
{
    auto &f = *static_cast<Filter *>(handle);
    const float *in = f.ports[0];
    float *out = f.ports[1];
    if (!in || !out || !f.ports[2]) return;
    f.aim(float(SoundLevels::get(int(*f.ports[2] + 0.5f))));
    for (unsigned long i = 0; i < samples; ++i) out[i] = in[i] * f.next();
}

void runListen(void *handle, unsigned long samples)
{
    auto &p = static_cast<Filter *>(handle)->ports;
    if (!std::all_of(p, p + 6, [](float *port) { return port; })) return;
    std::copy_n(p[0], samples, p[2]);
    std::copy_n(p[1], samples, p[3]);
    std::fill_n(p[4], samples, Mark);
    std::fill_n(p[5], samples, Mark);
}

void runLift(void *handle, unsigned long samples)
{
    auto &f = *static_cast<Filter *>(handle);
    auto &p = f.ports;
    if (!std::all_of(p, p + 6, [](float *port) { return port; })) return;
    f.aim(boosted.load(std::memory_order_relaxed) ? 1 : 0);
    for (unsigned long i = 0; i < samples; ++i) {
        const float part = f.next(), by = (p[2][i] + (p[3][i] - p[2][i]) * part) / Mark;
        p[4][i] = p[0][i] * by;
        p[5][i] = p[1][i] * by;
    }
}

constexpr int In = 1 | 8, Out = 2 | 8, Control = 1 | 4;
constexpr int LevelPorts[] = {In, Out, Control}, ListenPorts[] = {In, In, Out, Out, Out, Out}, LiftPorts[] = {In, In, In, In, Out, Out};
constexpr const char *LevelNames[] = {"In", "Out", "Track"}, *ListenNames[] = {"Left in", "Right in", "Left out", "Right out", "Mark", "Boosted mark"},
                     *LiftNames[] = {"Left in", "Right in", "Mark", "Boosted mark", "Left out", "Right out"};
constexpr Hint Hints[6] = {};

// 0x4550-0x4553 are tools/voice's; of no registry.
constexpr Descriptor describe(unsigned long id, const char *label, const char *name, unsigned long portCount, const int *ports,
                            const char *const *names, void (*run)(void *, unsigned long))
{
    return {id, label, 0, name, "EchoPlay", "MIT", portCount, ports, names, Hints, nullptr, make, connectPort, nullptr, run, nullptr, nullptr, nullptr, drop};
}
constexpr Descriptor Filters[] = {
    describe(0x4554, "level", "EchoPlay level", 3, LevelPorts, LevelNames, runLevel),
    describe(0x4555, "listen", "EchoPlay listen", 6, ListenPorts, ListenNames, runListen),
    describe(0x4556, "lift", "EchoPlay lift", 6, LiftPorts, LiftNames, runLift),
};

} // namespace

#ifdef Q_OS_WIN
extern "C" __declspec(dllexport) const void *ladspa_descriptor(unsigned long index)
{
    return index < std::size(Filters) ? &Filters[index] : nullptr;
}
#endif

void SoundLevels::set(int id, double gain)
{
    if (id >= 0 && id < Most) gains[id].store(float(gain), std::memory_order_relaxed);
}

double SoundLevels::get(int id) { return id >= 0 && id < Most ? gains[id].load(std::memory_order_relaxed) : 1.0; }

void SoundLevels::setBoosted(bool on) { boosted = on; }
