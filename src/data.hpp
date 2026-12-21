#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <cstdint>
#include <iterator>

namespace pulse {
constexpr double GiB = 1024.0 * 1024 * 1024;
constexpr int diskLimit = 8;
constexpr int nicLimit = 24;
constexpr int sampleMs = 1000;
constexpr int chartSeconds = 32;
constexpr int historyLength = chartSeconds + 4;
enum Flow : int { Down, Up, Read, Write, FlowCount };
enum Meter : int { Cpu, Ram, Gpu, MeterCount };

struct Drive {
    int index = -1;
    int temp = -1;
    wchar_t name[56]{};
};
struct Nic {
    uint64_t id = 0;
    bool physical = false;
    wchar_t name[56]{};
};
struct Data {
    double percent[MeterCount]{-1,-1,-1};
    double speed[FlowCount]{-1,-1,-1,-1}; // bytes per second
    double ghz = -1, memUsed = -1, memTotal = -1, vramUsed = -1, vramTotal = -1;
    int cpuTemp = -1, gpuTemp = -1, ssdTemp = -1;
    int threads = 0, driveCount = 0, nicCount = 0;
    bool nvml = false, cpuUtility = false, offline = false;
    uint64_t chosenNic = 0;
    uint64_t at = 0;
    wchar_t cpu[96]{}, gpu[128]{}, network[96]{};
    Drive drives[diskLimit]{};
    Nic nics[nicLimit]{};
};

// One entry per acquisition, never pad the chart with invented traffic.
struct History {
    struct Entry { double v[FlowCount]{}; uint64_t at = 0; };
    Entry items[historyLength]{};
    int count = 0;
    int head = 0;
    uint64_t source = 0;
    const Entry& past(int n) const { return items[(head - n + historyLength) % historyLength]; }
    void push(const Data& d) {
        if (count && (d.at <= past(0).at || d.at - past(0).at > 3*sampleMs)) count = 0;
        if (source != d.chosenNic) {
            for (auto& e : items) e.v[Down] = e.v[Up] = -1;
            source = d.chosenNic;
        }
        head = (head+1) % historyLength;
        items[head].at = d.at;
        std::copy_n(d.speed, FlowCount, items[head].v);
        count = std::min(historyLength, count+1);
    }
    double peak(int flow) const {
        double v = 0;
        for (int n=0; n<count && past(0).at-past(n).at <= chartSeconds*1000; ++n)
            v = std::max(v, past(n).v[flow]);
        return v;
    }
};

inline double rate(uint64_t now, uint64_t prev, double seconds) {
    if (now < prev || seconds < 0.10 || seconds > 3.5) return -1;
    return double(now - prev) / seconds;
}

struct Speed {
    wchar_t digits[16]{};
    const wchar_t* unit = L"";
};
// Binary file-transfer units. Keep up to three significant digits in a stable column.
inline Speed speedText(double bytes, bool compact = false) {
    Speed out;
    if (!std::isfinite(bytes) || bytes < 0) {
        std::wcscpy(out.digits,L"—");
        return out;
    }
    static const wchar_t* const names[] = {L"B/s", L"KB/s", L"MB/s", L"GB/s", L"TB/s"};
    static const wchar_t* const shortNames[] = {L"B", L"K", L"M", L"G", L"T"};
    int u = 0;
    while (bytes >= 1023.5 && u < 4) { bytes /= 1024; ++u; }
    out.unit = compact ? shortNames[u] : names[u];
    int precision = !u || bytes >= 99.95 ? 0 : (bytes >= 9.995 || compact ? 1 : 2);
    std::swprintf(out.digits, std::size(out.digits), L"%.*f", precision, bytes);
    return out;
}

struct CoreTempShared {
    uint32_t load[256], tjMax[128], cores, sockets;
    float temp[256], vid, cpuMHz, fsb, multiplier;
    char name[100];
    unsigned char fahrenheit, distance;
};
inline int hottestCore(const CoreTempShared& d) {
    if (!d.cores || !d.sockets || d.sockets > 128 || d.cores > 256/d.sockets ||
        d.fahrenheit > 1 || d.distance > 1) return -1;
    double high = -1;
    for (unsigned i=0; i<d.cores*d.sockets; ++i) {
        double t = d.temp[i];
        if (!std::isfinite(t)) continue;
        if (d.fahrenheit) t = (t - (d.distance ? 0 : 32)) * 5.0 / 9.0;
        if (d.distance) {
            unsigned tj = d.tjMax[i / d.cores];
            if (tj < 40 || tj > 150) continue;
            t = tj - t;
        }
        if (t > 0 && t <= 130) high = std::max(high,t);
    }
    return int(std::lround(high));
}
} // namespace pulse
