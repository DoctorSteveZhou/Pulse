// Test-only, explicitly invoked recorder. The shipped app has no recording code.
#include "../src/sensors.hpp"
#include <cstdio>
using namespace pulse;
int main(int argc,char** argv) {
    if(argc!=3)return 1;
    FILE* out=fopen(argv[1],"wb");
    if(!out)return 2;
    int count=std::clamp(atoi(argv[2]),2,180);
    Sampler s;
    if(!s.start(nullptr))return 3;
    uint64_t prev=0;
    for(int tries=0; tries<12000 && count>0; ++tries){
        Sleep(25);
        auto d=s.read();
        if(!d.at || d.at==prev)continue;
        prev=d.at;
        // Don't keep interface names or IDs in the local test capture.
        d.nicCount=0;
        for(auto& n:d.nics)n={};
        for(auto& ch:d.network)ch=0;
        copyText(d.network,L"自动选择");
        if(fwrite(&d,sizeof d,1,out)!=1)return 4;
        fflush(out);--count;
    }
    s.stop();
    fclose(out);
    return count?5:0;
}
