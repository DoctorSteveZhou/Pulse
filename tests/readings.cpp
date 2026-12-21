#include "../src/sensors.hpp"
#include <cstdio>
#include <fcntl.h>
#include <io.h>
using namespace pulse;
int main(int argc,char** argv) {
    _setmode(_fileno(stdout),_O_U8TEXT);
    int times = argc>1 ? std::max(1,atoi(argv[1])) : 6;
    Sampler s;
    if (!s.start(nullptr)) return 2;
    uint64_t prev=0, start=GetTickCount64();
    while (times>0 && GetTickCount64()-start<300000) {
        Sleep(100);
        auto d=s.read();
        if (!d.at || d.at==prev) continue;
        if (!prev) {
            wprintf(L"CPU=%ls | GPU=%ls | NVML=%d | RAM=%.1f GB | Network=%ls\n",d.cpu,d.gpu,d.nvml,d.memTotal,d.network);
            for (int i=0;i<d.driveCount;++i) wprintf(L"NVMe %d %ls: %d C\n",d.drives[i].index,d.drives[i].name,d.drives[i].temp);
            for (int i=0;i<d.nicCount;++i) wprintf(L"%ls (physical=%d)\n",d.nics[i].name,d.nics[i].physical);
        }
        wprintf(L"%llu | CPU %5.1f%% (utility=%d) %.2f GHz %d C | RAM %5.2f GB (%5.1f%%) | GPU %4.1f%% %d C VRAM %.2f/%.2f GB | Net down/up %8.2f/%8.2f KiB/s | Disk R/W %9.2f/%9.2f KiB/s\n",
            d.at-start,d.percent[Cpu],d.cpuUtility,d.ghz,d.cpuTemp,d.memUsed,d.percent[Ram],d.percent[Gpu],d.gpuTemp,d.vramUsed,d.vramTotal,
            d.speed[Down]/1024,d.speed[Up]/1024,d.speed[Read]/1024,d.speed[Write]/1024);
        fflush(stdout);
        prev=d.at; --times;
    }
    s.stop();
    return times ? 3 : 0;
}
