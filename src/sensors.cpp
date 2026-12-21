#include <winsock2.h>
#include <ws2tcpip.h>
#include "sensors.hpp"
#include <iphlpapi.h>
#include <netioapi.h>
#include <ntddndis.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <process.h>
#include <winioctl.h>
#include <cstddef>
#include <cstring>

namespace pulse {
namespace {
static_assert(sizeof(void*) == 8, "Pulse targets 64-bit Windows");

int coreTemperature() {
    // Core Temp's published, read-only shared data. Never keep the mapping alive.
    HANDLE file = OpenFileMappingW(FILE_MAP_READ, FALSE, L"CoreTempMappingObjectEx");
    if (!file) file = OpenFileMappingW(FILE_MAP_READ, FALSE, L"CoreTempMappingObject");
    if (!file) return -1;
    auto p = static_cast<const CoreTempShared*>(MapViewOfFile(file, FILE_MAP_READ,0,0,sizeof(CoreTempShared)));
    int temp = -1;
    if (p) {
        CoreTempShared d{};
        std::memcpy(&d,p,sizeof d);
        temp = hottestCore(d);
        UnmapViewOfFile(p);
    }
    CloseHandle(file);
    return temp;
}

struct Nvml {
    HMODULE lib{};
    void* gpu{};
    bool initialized = false;
    struct Load { unsigned gpu, memory; };
    struct Memory { uint64_t total, free, used; };
    int (*shutdown)(){};
    int (*util)(void*,Load*){};
    int (*heat)(void*,unsigned,unsigned*){};
    int (*mem)(void*,Memory*){};
    int (*name)(void*,char*,unsigned){};
    template<class Func> void link(Func& ptr, const char* sym) {
        auto p = GetProcAddress(lib,sym);
        std::memcpy(&ptr,&p,sizeof ptr);
    }
    void open() {
        // Only the installed graphics driver's library, never a DLL in the working directory.
        lib = LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib) return;
        int (*init)() = nullptr;
        int (*device)(unsigned,void**) = nullptr;
        link(init,"nvmlInit_v2");
        link(shutdown,"nvmlShutdown");
        link(device,"nvmlDeviceGetHandleByIndex_v2");
        link(util,"nvmlDeviceGetUtilizationRates");
        link(heat,"nvmlDeviceGetTemperature");
        link(mem,"nvmlDeviceGetMemoryInfo");
        link(name,"nvmlDeviceGetName");
        if (!init || !shutdown || !device || !util || init()!=0) return;
        initialized = true;
        if (device(0,&gpu) != 0) gpu = nullptr;
    }
    ~Nvml() {
        if (initialized) shutdown();
        if (lib) FreeLibrary(lib);
    }
    bool sample(Data& d) {
        if (!gpu) return false;
        Load u{};
        Memory m{};
        unsigned t = 0;
        if (!util(gpu,&u) && u.gpu <= 100) d.percent[Gpu] = u.gpu;
        if (heat && !heat(gpu,0,&t) && t>0 && t<=130) d.gpuTemp = int(t);
        if (mem && !mem(gpu,&m) && m.total && m.used<=m.total) {
            d.vramUsed = m.used/GiB;
            d.vramTotal = m.total/GiB;
        }
        if (d.percent[Gpu] < 0 && d.gpuTemp < 0) return false;
        if (!d.gpu[0] && name) {
            char label[128]{};
            if (name(gpu,label,sizeof(label)-1)==0)
                MultiByteToWideChar(CP_UTF8,0,label,-1,d.gpu,int(std::size(d.gpu)));
        }
        d.nvml = true;
        return true;
    }
};

// WDDM fallback for non-NVIDIA hardware. Equivalent fixed ABI prefixes from
// d3dkmthk.h, which MinGW does not ship. Query only; no vendor driver installed.
struct Wddm {
    struct Open { HDC dc; UINT adapter; LUID luid; UINT source; };
    struct Query { UINT adapter, kind; void* data; UINT size; };
    struct Perf {
        UINT physical;
        uint64_t memClock, maxClock, maxOC, memBW, pcieBW;
        ULONG fan, power, deciDegrees;
        BYTE state;
    };
    static_assert(sizeof(Perf) == 64 && offsetof(Perf,deciDegrees)==56);
    using OpenFn = LONG (WINAPI*)(Open*);
    using QueryFn = LONG (WINAPI*)(Query*);
    using CloseFn = LONG (WINAPI*)(UINT*);
    OpenFn openFn{};
    QueryFn queryFn{};
    CloseFn closeFn{};
    UINT adapter{};
    wchar_t luidText[48]{};
    PDH_HCOUNTER engines{}, memory{};
    BYTE* buffer{};
    DWORD capacity{};
    void start(PDH_HQUERY query, Data& d) {
        HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
        auto proc = [&](auto& fn, const char* sym) {
            auto p = GetProcAddress(gdi,sym);
            std::memcpy(&fn,&p,sizeof(fn));
        };
        proc(openFn,"D3DKMTOpenAdapterFromHdc");
        proc(queryFn,"D3DKMTQueryAdapterInfo");
        proc(closeFn,"D3DKMTCloseAdapter");
        DISPLAY_DEVICEW dd{};
        dd.cb = sizeof(dd);
        for (DWORD i=0; EnumDisplayDevicesW(nullptr,i,&dd,0); ++i) {
            if (!(dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)) continue;
            copyText(d.gpu, dd.DeviceString);
            if (openFn && queryFn && closeFn) {
                Open op{};
                op.dc = CreateDCW(L"DISPLAY",dd.DeviceName,nullptr,nullptr);
                if (op.dc && openFn(&op) >= 0) {
                    adapter = op.adapter;
                    format(luidText,L"luid_0x%08x_0x%08x_",unsigned(op.luid.HighPart),unsigned(op.luid.LowPart));
                }
                if (op.dc) DeleteDC(op.dc);
            }
            break;
        }
        if (query) {
            PdhAddEnglishCounterW(query,L"\\GPU Engine(*)\\Utilization Percentage",0,&engines);
            PdhAddEnglishCounterW(query,L"\\GPU Adapter Memory(*)\\Dedicated Usage",0,&memory);
        }
    }
    ~Wddm() {
        if (adapter) closeFn(&adapter);
        if (buffer) HeapFree(GetProcessHeap(),0,buffer);
    }
    double fromArray(PDH_HCOUNTER counter, bool engine) {
        if (!counter) return -1;
        DWORD bytes = capacity, count = 0;
        constexpr DWORD flags = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;
        auto array = [&] { return reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer); };
        auto status = PdhGetFormattedCounterArrayW(counter,flags,&bytes,&count,array());
        if (DWORD(status)==PDH_MORE_DATA && bytes < 16*1024*1024) {
            if (buffer) HeapFree(GetProcessHeap(),0,buffer);
            capacity = bytes + 8192;
            buffer = static_cast<BYTE*>(HeapAlloc(GetProcessHeap(),0,capacity));
            if (!buffer) { capacity=0; return -1; }
            bytes = capacity;
            status = PdhGetFormattedCounterArrayW(counter,flags,&bytes,&count,array());
        }
        if (status!=ERROR_SUCCESS) return -1;
        double sums[128]{}, result = -1;
        for (DWORD i=0;i<count;++i) {
            const auto& item = array()[i];
            if (item.FmtValue.CStatus>1 || !item.szName) continue;
            const wchar_t* tag = std::wcsstr(item.szName,L"luid_");
            if (luidText[0] && (!tag || _wcsnicmp(tag,luidText,std::wcslen(luidText))!=0)) continue;
            double v = item.FmtValue.doubleValue;
            if (engine) {
                auto id = std::wcsstr(item.szName,L"_eng_");
                if (!id) continue;
                unsigned idx = wcstoul(id+5,nullptr,10);
                if (idx>=std::size(sums)) continue;
                sums[idx] += v;
                result = std::max(result,sums[idx]);
            } else result = std::max(result,v);
        }
        return result;
    }
    void sample(Data& d) {
        if (adapter) {
            Perf p{};
            Query q{adapter,62,&p,sizeof p}; // KMTQAITYPE_ADAPTERPERFDATA
            if (queryFn(&q)>=0 && p.deciDegrees && p.deciDegrees<=1300)
                d.gpuTemp = int((p.deciDegrees+5)/10);
            uint64_t sizes[3]{};
            Query info{adapter,3,sizes,sizeof sizes}; // KMTQAITYPE_GETSEGMENTSIZE
            if (queryFn(&info)>=0 && sizes[0]) d.vramTotal = sizes[0]/GiB;
        }
        d.percent[Gpu] = std::min(100.,fromArray(engines,true));
        double v = fromArray(memory,false);
        if (v>=0) d.vramUsed = v/GiB;
    }
};

struct Network {
    struct Base { uint64_t id, rx, tx; };
    Base prev[nicLimit]{};
    int prevCount = 0;
    double then = 0;
    void sample(Data& d, uint64_t selected) {
        d.chosenNic = selected;
        d.nicCount = 0;
        d.offline = false;
        d.network[0] = 0;
        d.speed[Down] = d.speed[Up] = -1;
        MIB_IF_TABLE2* table = nullptr;
        if (GetIfTable2(&table)!=NO_ERROR) { prevCount=0; return; }
        Base now[nicLimit]{};
        double t = monotime(), dt = t-then;
        then = t;
        bool physical = false;
        for (ULONG i=0; i<table->NumEntries && d.nicCount<nicLimit; ++i) {
            auto& r = table->Table[i];
            if (r.OperStatus!=IfOperStatusUp || r.Type==IF_TYPE_SOFTWARE_LOOPBACK ||
                r.Type==IF_TYPE_TUNNEL || r.InterfaceAndOperStatusFlags.FilterInterface) continue;
            auto& n = d.nics[d.nicCount];
            n.id = r.InterfaceLuid.Value;
            n.physical = r.InterfaceAndOperStatusFlags.HardwareInterface;
            physical |= n.physical;
            copyText(n.name,r.Alias);
            now[d.nicCount++] = {n.id,r.InOctets,r.OutOctets};
        }
        FreeMibTable(table);
        NET_IFINDEX route = 0;
        if (!physical && !selected) GetBestInterface(htonl(0x08080808u),&route); // local route lookup only
        int active = 0, valid = 0;
        double download = 0, upload = 0;
        for (int i=0; i<d.nicCount; ++i) {
            auto& n = d.nics[i];
            if (selected) { if (n.id!=selected) continue; }
            else if (physical) { if (!n.physical) continue; }
            else if (route) {
                NET_LUID luid{}; luid.Value = n.id;
                NET_IFINDEX ix = 0;
                if (ConvertInterfaceLuidToIndex(&luid,&ix) || ix!=route) continue;
            }
            if (!active++) copyText(d.network,n.name);
            for (int k=0;k<prevCount;++k) if (prev[k].id==n.id) {
                double r = rate(now[i].rx,prev[k].rx,dt);
                double s = rate(now[i].tx,prev[k].tx,dt);
                if (r>=0 && s>=0) { ++valid; download+=r; upload+=s; }
                break;
            }
        }
        if (active>1) format(d.network,physical?L"%d 张物理网卡":L"%d 个活动接口",active);
        if (!active) {
            d.offline = true;
            copyText(d.network,selected ? L"所选网卡离线" : L"未连接");
        }
        if (valid || !active) { d.speed[Down]=download; d.speed[Up]=upload; }
        std::copy_n(now,d.nicCount,prev);
        prevCount = d.nicCount;
    }
};

// Temperature reads are deliberately slow and restricted to NVMe devices.
void storage(Data& d, bool discover) {
    if (discover) {
        d.driveCount = 0;
        for (int i=0; i<32 && d.driveCount<diskLimit; ++i) {
            wchar_t device[40]{}, dest[512]{};
            format(device,L"PhysicalDrive%d",i);
            if (!QueryDosDeviceW(device,dest,DWORD(std::size(dest)))) continue;
            wchar_t path[64]{};
            format(path,L"\\\\.\\%ls",device);
            HANDLE h = CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            STORAGE_PROPERTY_QUERY q{};
            q.PropertyId = StorageDeviceProperty;
            alignas(8) BYTE b[2048]{};
            DWORD bytes = 0;
            auto info = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(b);
            BOOL ok = DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof q,b,sizeof b,&bytes,nullptr);
            CloseHandle(h);
            if (!ok || bytes<sizeof(*info) || info->BusType!=BusTypeNvme) continue;
            auto& s = d.drives[d.driveCount++];
            s = {};
            s.index = i;
            auto off = info->ProductIdOffset;
            if (off && off<bytes && off<sizeof(b)) {
                b[sizeof(b)-1]=0;
                MultiByteToWideChar(CP_ACP,0,reinterpret_cast<char*>(b+off),-1,s.name,int(std::size(s.name)));
            }
            if (!s.name[0]) format(s.name,L"NVMe %d",i);
        }
    }
    d.ssdTemp = -1;
    for (int k=0;k<d.driveCount;++k) {
        auto& s = d.drives[k];
        s.temp = -1;
        wchar_t path[64]{};
        format(path,L"\\\\.\\PhysicalDrive%d",s.index);
        HANDLE h = CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
        if (h==INVALID_HANDLE_VALUE) continue;
        STORAGE_PROPERTY_QUERY q{};
        q.PropertyId = StorageDeviceTemperatureProperty;
        alignas(8) BYTE b[1024]{};
        DWORD bytes = 0;
        BOOL ok = DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof q,b,sizeof b,&bytes,nullptr);
        CloseHandle(h);
        auto desc = reinterpret_cast<STORAGE_TEMPERATURE_DATA_DESCRIPTOR*>(b);
        if (ok && bytes>=sizeof(*desc) && desc->InfoCount>0) {
            int t = desc->TemperatureInfo[0].Temperature;
            if (t>0 && t<=125) { s.temp = t; d.ssdTemp = std::max(d.ssdTemp,t); }
        }
    }
}

struct Collector {
    PDH_HQUERY query{};
    PDH_HCOUNTER utility{},performance{},reads{},writes{};
    DWORD baseMHz = 0;
    int missingGpu = 0;
    bool triedVendor = false;
    uint64_t prevIdle = 0, prevTotal = 0, nextDisk = 0, nextScan = 0;
    Nvml nv;
    Wddm win;
    Network net;
    Data d;
    Collector() {
        SYSTEM_INFO info{};
        GetNativeSystemInfo(&info);
        d.threads = int(info.dwNumberOfProcessors);
        const wchar_t* reg = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
        DWORD bytes = sizeof d.cpu;
        RegGetValueW(HKEY_LOCAL_MACHINE,reg,L"ProcessorNameString",RRF_RT_REG_SZ,nullptr,d.cpu,&bytes);
        bytes = sizeof baseMHz;
        RegGetValueW(HKEY_LOCAL_MACHINE,reg,L"~MHz",RRF_RT_REG_DWORD,nullptr,&baseMHz,&bytes);
        if (!PdhOpenQueryW(nullptr,0,&query)) {
            PdhAddEnglishCounterW(query,L"\\Processor Information(_Total)\\% Processor Utility",0,&utility);
            PdhAddEnglishCounterW(query,L"\\Processor Information(_Total)\\% Processor Performance",0,&performance);
            PdhAddEnglishCounterW(query,L"\\PhysicalDisk(_Total)\\Disk Read Bytes/sec",0,&reads);
            PdhAddEnglishCounterW(query,L"\\PhysicalDisk(_Total)\\Disk Write Bytes/sec",0,&writes);
        }
        win.start(query,d);
    }
    ~Collector() { if (query) PdhCloseQuery(query); }
    static double value(PDH_HCOUNTER ctr) {
        PDH_FMT_COUNTERVALUE v{};
        if (!ctr || PdhGetFormattedCounterValue(ctr,PDH_FMT_DOUBLE|PDH_FMT_NOCAP100,nullptr,&v) ||
            v.CStatus>1 || !std::isfinite(v.doubleValue) || v.doubleValue<0) return -1;
        return v.doubleValue;
    }
    void measure(uint64_t nic, bool reset) {
        uint64_t tick = GetTickCount64();
        if (reset) { net.prevCount=0; prevTotal=0; }
        bool collected = query && PdhCollectQueryData(query)==ERROR_SUCCESS && !reset;
        d.percent[Cpu] = collected ? value(utility) : -1;
        d.cpuUtility = d.percent[Cpu]>=0;
        FILETIME idle{},kernel{},user{};
        if (GetSystemTimes(&idle,&kernel,&user)) {
            auto as64=[](FILETIME v){return (uint64_t(v.dwHighDateTime)<<32) | v.dwLowDateTime;};
            uint64_t total = as64(kernel)+as64(user), free = as64(idle);
            if (!d.cpuUtility && prevTotal && total>prevTotal && free>=prevIdle)
                d.percent[Cpu] = std::max(0.,100. - 100.*(free-prevIdle)/(total-prevTotal));
            prevIdle = free; prevTotal = total;
        }
        d.percent[Cpu] = std::min(d.percent[Cpu],100.);
        double p = collected ? value(performance) : -1;
        d.ghz = p>0 && baseMHz ? p*baseMHz/100000. : -1;
        d.speed[Read] = collected ? value(reads) : -1;
        d.speed[Write] = collected ? value(writes) : -1;
        MEMORYSTATUSEX ram{};
        ram.dwLength=sizeof ram;
        if (GlobalMemoryStatusEx(&ram) && ram.ullTotalPhys) {
            d.memTotal = ram.ullTotalPhys/GiB;
            d.memUsed = (ram.ullTotalPhys - ram.ullAvailPhys)/GiB;
            d.percent[Ram] = 100*d.memUsed/d.memTotal;
        } else d.percent[Ram] = d.memUsed = d.memTotal = -1;
        net.sample(d,nic);
        d.cpuTemp = coreTemperature();
        d.gpuTemp = -1;
        d.percent[Gpu] = d.vramUsed = d.vramTotal = -1;
        if (!d.nvml || !nv.sample(d)) {
            d.nvml = false;
            win.sample(d);
            if (d.gpuTemp < 0 || d.percent[Gpu] < 0) ++missingGpu; else missingGpu=0;
            if (!triedVendor && missingGpu>=3 && std::wcsstr(d.gpu,L"NVIDIA")) {
                triedVendor=true;
                nv.open();
                Data fallback = d;
                fallback.gpu[0] = 0;
                fallback.gpuTemp = -1;
                fallback.percent[Gpu] = fallback.vramTotal = fallback.vramUsed = -1;
                if (nv.sample(fallback) && fallback.percent[Gpu]>=0 &&
                    (fallback.gpuTemp>=0 || d.gpuTemp<0)) d = fallback;
            }
        }
        if (tick>=nextDisk || reset) {
            storage(d,tick>=nextScan || reset);
            nextDisk=tick+15000;
            if (tick>=nextScan || reset) nextScan=tick+180000;
        }
        d.at = GetTickCount64();
    }
};
} // namespace

unsigned __stdcall Sampler::entry(void* ctx) {
    static_cast<Sampler*>(ctx)->loop();
    return 0;
}
void Sampler::loop() {
    Collector c;
    HANDLE signals[] = {stopEvent,wake};
    bool first = true;
    for (;;) {
        AcquireSRWLockShared(&lock);
        bool sleep = paused;
        uint64_t id = selected;
        ReleaseSRWLockShared(&lock);
        DWORD timeout = INFINITE;
        if (!sleep) {
            uint64_t before = GetTickCount64();
            c.measure(id,first);
            AcquireSRWLockExclusive(&lock);
            latest = c.d;
            ReleaseSRWLockExclusive(&lock);
            if(target)PostMessageW(target,changed,0,0);
            auto elapsed = GetTickCount64()-before;
            timeout = DWORD(std::max<long long>(160,(first?360:sampleMs)-static_cast<long long>(elapsed)));
            first = false;
        } else first = true;
        DWORD r = WaitForMultipleObjects(2,signals,FALSE,timeout);
        if (r==WAIT_OBJECT_0 || r==WAIT_FAILED) return;
    }
}
bool Sampler::start(HWND hwnd) {
    target = hwnd;
    stopEvent = CreateEventW(nullptr,TRUE,FALSE,nullptr);
    wake = CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if (wake && stopEvent) handle = reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,entry,this,0,nullptr));
    return handle!=nullptr;
}
void Sampler::setMode(bool asleep, uint64_t nic) {
    AcquireSRWLockExclusive(&lock);
    bool change = paused!=asleep || selected!=nic;
    paused=asleep; selected=nic;
    ReleaseSRWLockExclusive(&lock);
    if (change && wake) SetEvent(wake);
}
Data Sampler::read() {
    AcquireSRWLockShared(&lock);
    Data d = latest;
    ReleaseSRWLockShared(&lock);
    return d;
}
void Sampler::stop() {
    if (handle) {
        SetEvent(stopEvent);
        WaitForSingleObject(handle,INFINITE);
        CloseHandle(handle);
        handle=nullptr;
    }
    if (wake) CloseHandle(wake);
    if (stopEvent) CloseHandle(stopEvent);
    wake=stopEvent=nullptr;
}
} // namespace pulse
