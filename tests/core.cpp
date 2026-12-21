#include "../src/window.hpp"
#include <cstdio>
#include <vector>
#include <limits>
#include <cstddef>

using namespace pulse;
static int checks=0, failures=0;
#define CHECK(b) do{ ++checks; if(!(b)){std::printf("FAIL line %d: %s\n",__LINE__,#b); ++failures;} }while(0)

static bool eq(const wchar_t* a,const wchar_t* b){return std::wcscmp(a,b)==0;}
static void rates() {
    CHECK(rate(5120,1024,2)==2048);
    CHECK(rate(120,250,.5)<0);
    CHECK(rate(1024,0,60)<0);
    CHECK(rate(100,10,0)<0);
    CHECK(rate(0,0,1)==0);
    CHECK(eq(speedText(-1).digits,L"—"));
    CHECK(eq(speedText(0).unit,L"B/s"));
    CHECK(eq(speedText(0).digits,L"0"));
    CHECK(eq(speedText(INFINITY).digits,L"—"));
    CHECK(eq(speedText(NAN).digits,L"—"));
    CHECK(eq(speedText(1023).unit,L"B/s"));
    CHECK(eq(speedText(1024).unit,L"KB/s"));
    CHECK(eq(speedText(1536).digits,L"1.50"));
    CHECK(eq(speedText(1024*1024-0.1).unit,L"MB/s"));
    CHECK(eq(speedText(2.5*GiB,true).unit,L"G"));
    CHECK(eq(speedText(2.5*GiB,true).digits,L"2.5"));
    CHECK(eq(speedText(840*1024).digits,L"840"));
    CHECK(eq(speedText(1024*GiB).unit,L"TB/s"));
    CHECK(eq(speedText(23.5*1024).digits,L"23.5"));
}
static void temperatures() {
    static_assert(offsetof(CoreTempShared,temp)==1544);
    static_assert(offsetof(CoreTempShared,fahrenheit)==2684);
    CoreTempShared d{};
    CHECK(hottestCore(d)==-1);
    d.cores=4;d.sockets=1;
    d.temp[0]=27;d.temp[1]=65;d.temp[2]=48;d.temp[3]=NAN;
    CHECK(hottestCore(d)==65);
    d.temp[3]=198;CHECK(hottestCore(d)==65);
    d.cores=1;d.temp[0]=113;d.fahrenheit=1;
    CHECK(hottestCore(d)==45);
    d.distance=1;d.temp[0]=63;d.tjMax[0]=100;
    CHECK(hottestCore(d)==65);
    d.fahrenheit=0;d.sockets=2;d.temp[0]=20;d.temp[1]=12;d.tjMax[1]=98;
    CHECK(hottestCore(d)==86);
    d.sockets=120;d.cores=20;
    CHECK(hottestCore(d)<0);
    d.sockets=1;d.cores=1;d.tjMax[0]=999;
    CHECK(hottestCore(d)<0);
}
static void history() {
    History h;Data d;
    d.at=1000;d.speed[Read]=8500;d.speed[Write]=30;
    d.speed[Down]=100;d.speed[Up]=375000;h.push(d);
    CHECK(h.count==1 && h.peak(Read)==8500 && h.peak(Write)==30);
    CHECK(h.peak(Down)==100 && h.peak(Up)==375000);
    d.at+=1000;d.chosenNic=4;d.speed[Up]=3;h.push(d);
    CHECK(h.past(1).v[Down]<0 && h.past(1).v[Read]==8500);
    CHECK(h.peak(Up)==3);
    for(int i=1;i<=200;++i) {
        d.at+=1000;d.speed[Read]=i;h.push(d);
    }
    CHECK(h.count==historyLength && h.past(0).v[Read]==200);
    CHECK(h.past(historyLength-1).v[Read]==201-historyLength);
    CHECK(h.peak(Read)==200);
    d.at+=45000;h.push(d);
    CHECK(h.count==1);
    View v; d.percent[Ram]=83;v.accept(d,0);v.advance(.1);
    CHECK(v.level[Ram]>0 && v.level[Ram]<83);
    v.accept(d,.2);
    CHECK(v.history.count==1);
    v.style.motion=0;v.advance(.4);
    CHECK(v.level[Ram]==83 && v.phase==1 && !v.stale);
    v.advance(4.5);CHECK(v.stale);
    d.at+=5000;v.accept(d,5);v.advance(5.1);
    CHECK(!v.stale && v.history.count==1);
}
static void controls() {
    View v;
    CHECK(v.hit(302,24)==More && v.hit(65,49)==ShowHardware && v.hit(276,23)==Hide);
    CHECK(v.hit(22,176)==Network && v.hit(30,275)==DiskInfo);
    CHECK(v.hit(155,205)==None && v.hit(67,136)==ShowHardware);
    CHECK(v.hit(60,209)==Network && v.hit(60,242)==DiskInfo);
    CHECK(v.hit(70,23)==None && v.hit(23,154)==None);
    CHECK(v.alpha()==255 && v.zoom()==1);
    v.page=Page::Mini;
    CHECK(v.hit(311,50)==Fold && v.hit(40,25)==None && v.hit(311,22)==Hide);
    v.page=Page::Ball;
    CHECK(v.hit(28,28)==ToggleBall && v.hit(0,0)==None);
    CHECK(v.hit(0,28)==ToggleBall && v.hit(-.1f,28)==None);
    CHECK(v.hit(56,28)==ToggleBall && v.hit(55,55)==None);
    CHECK(v.width()==56 && v.height()==56 && v.moving());
    v.page=Page::Hardware;
    CHECK(v.hit(286,22)==Dashboard && v.hit(102,253)==Network && v.hit(22,197)==None);
    v.data.driveCount=3;v.canBack=true;
    CHECK(v.hit(35,210)==NextDrive && v.hit(17,21)==ClosePage);
    v.page=Page::Options;
    for(int i=0;i<3;++i) {
        CHECK(v.hit(145+67.f*i,60)==ThemeBase+i);
        CHECK(v.hit(145+67.f*i,101)==MotionBase+i);
    }
    for(int i=0;i<5;++i)CHECK(v.hit(132+40.2f*i,137)==OpacityBase+i);
    CHECK(v.hit(141,173)==Less && v.hit(213,173)==ScaleValue && v.hit(280,173)==Bigger);
    CHECK(v.hit(126,211)==Pin && v.hit(300,211)==PassClicks);
    CHECK(v.hit(45,257)==ShowHardware && v.hit(125,257)==Fold);
    CHECK(v.hit(205,257)==Hide && v.hit(285,257)==CloseApp);
    v.style.theme=2;CHECK(!v.dark());v.systemDark=true;CHECK(v.dark());
    v.style.theme=0;CHECK(!v.dark());v.style.theme=1;CHECK(v.dark());
}
static void preferences() {
    Settings s;
    wchar_t build[MAX_PATH]{};
    DWORD n=GetFullPathNameW(L"build",MAX_PATH,build,nullptr);
    CHECK(n>0 && n<MAX_PATH-20);
    if(!n || n>=MAX_PATH-20)return;
    if(!GetTempFileNameW(build,L"pqa",0,s.file)) {CHECK(false);return;}
    View original;
    original.style={1,4,0,1,false,true};
    original.style.metric=DiskOut;
    original.style.autoFold=false;
    s.save(original,{-1610,50},true);
    Settings dest;
    copyText(dest.file,s.file);
    View r;
    dest.restore(r);
    CHECK(r.style.scale==4 && r.style.theme==1 && r.style.opacity==0 && r.style.motion==1);
    CHECK(!r.style.pinned && !r.style.passthrough);
    CHECK(!dest.oldLayout && r.style.metric==DiskOut && !r.style.autoFold);
    CHECK(r.mini() && dest.position.x==-1610 && dest.position.y==50);
    WritePrivateProfileStringW(L"Pulse",L"Theme",L"4000",s.file);
    WritePrivateProfileStringW(L"Pulse",L"Scale",L"-99",s.file);
    View bad;
    WritePrivateProfileStringW(L"Pulse",L"BallMetric",L"200",s.file);
    dest.restore(bad);
    CHECK(bad.style.scale==2 && bad.style.theme==0 && bad.style.metric==CpuUse);
    WritePrivateProfileStringW(L"Pulse",L"BallLayout",nullptr,s.file);
    WritePrivateProfileStringW(L"Pulse",L"BallMetric",nullptr,s.file);
    WritePrivateProfileStringW(L"Pulse",L"AutoFold",nullptr,s.file);
    View migrated;
    dest.restore(migrated);
    CHECK(dest.oldLayout && dest.placed && migrated.style.autoFold && migrated.style.metric==CpuUse);
    CHECK(migrated.mini() && dest.position.x==-1610 && dest.position.y==50);
    CHECK(DeleteFileW(s.file));
}
static uint64_t checksum(const Renderer& r) {
    auto sz=r.size();uint64_t v=0;
    for(int j=0;j<sz.cx*sz.cy;j+=3)v=v*1000003u+r.buffer()[j];
    return v;
}
static void render() {
    DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    {
        Renderer r;
        if(!r.initialize()){CHECK(false);return;}
        View v;v.advance(1);
        CHECK(r.draw(v,1.5f));
        CHECK(r.buffer()[0]==0);
        auto empty=checksum(r);
        auto shadowIndex=(r.size().cy/2)*r.size().cx+int((margin-3)*1.5f);
        auto alpha=r.buffer()[shadowIndex]>>24;
        CHECK(alpha>0 && alpha<70);
        for(int i=0;i<144;++i)CHECK(r.draw(v,1.5f));
        CHECK((r.buffer()[shadowIndex]>>24)==alpha);
        CHECK(empty==checksum(r));
        Data d;
        d.memTotal=128;d.memUsed=127.9;d.gpuTemp=102;d.cpuTemp=95;
        d.driveCount=diskLimit;d.ghz=5.1;d.threads=16;
        copyText(d.cpu,L"Extremely long example CPU name for text measurement and graceful clipping in hardware details");
        copyText(d.gpu,L"Example display adapter");
        copyText(d.network,L"有线以太网连接");
        for(int i=0;i<60;++i) {
            d.at+=1000;
            d.percent[Cpu]=i%2?100:4;
            d.percent[Ram]=99.6;d.percent[Gpu]=0;
            d.speed[Down]=i%2?1023:512;d.speed[Up]=4*GiB;
            d.speed[Read]=i*60;d.speed[Write]=0;
            v.accept(d,2+i);v.advance(2+i+.1);
        }
        CHECK(r.draw(v,1.5f));auto one=checksum(r);CHECK(one!=empty);
        v.advance(61.5);CHECK(r.draw(v,1.5f));CHECK(one!=checksum(r));
        for(auto scale:{.75f,1.f,1.25f,1.5f,2.f,2.25f,3.f}) {
            for(int theme=0;theme<3;++theme) for(int page=0;page<5;++page) {
                v.page=Page(page);v.style.theme=theme;v.systemDark=true;v.advance(62);
                CHECK(r.draw(v,scale));
                SIZE dims=r.size(),want=Renderer::measure(v,scale);
                CHECK(dims.cx==want.cx && dims.cy==want.cy);
                auto centerAlpha=r.buffer()[dims.cx*(dims.cy/2)+dims.cx/2]>>24;
                CHECK(centerAlpha>=220);
                auto glass=r.buffer()[int((margin+v.height()/2)*scale)*dims.cx+int((margin+10)*scale)]>>24;
                if(!v.ball())CHECK(glass>=210 && glass<250);
                CHECK((r.buffer()[dims.cx-1]>>24)<10);
            }
        }
        // Each live rate must be visible in its own second-row mini column.
        v.page=Page::Mini;
        for(int theme=0;theme<2;++theme) {
            v.style.theme=theme;
            for(int i=0;i<FlowCount;++i) {
                v.data.speed[i]=1023;
                CHECK(r.draw(v,1));
                auto n=r.size().cx;
                std::vector<DWORD> before(r.buffer(),r.buffer()+n*r.size().cy);
                v.data.speed[i]=4.2*GiB;
                CHECK(r.draw(v,1));
                int changes=0,unexpected=0;
                for(int y=0;y<r.size().cy;++y)for(int x=0;x<n;++x) {
                    if(before[y*n+x]==r.buffer()[y*n+x])continue;
                    ++changes;
                    if(!inside(x-margin,y-margin,30+69*i,38,53,24))++unexpected;
                }
                CHECK(changes>20 && unexpected==0);
            }
        }
        d={};d.at=100000;d.offline=true;v.accept(d,98);
        v.page=Page::Main;v.advance(98);
        CHECK(r.draw(v,1.5f));
    }
    DWORD after=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    std::printf("GDI objects before and after the renderer: %lu / %lu\n",before,after);
    CHECK(after<=before+4);
}
static void positioning() {
    // Include a portrait screen, very high scaling, left/above-primary layouts,
    // and both small and large panels. Ignore transparent padding at work edges.
    constexpr RECT workAreas[]={{0,0,3840,2090},{-1080,-340,0,1500},
        {0,0,800,540},{-2080,-1360,-800,-600},{40,0,520,960}};
    for(auto bounds:workAreas) for(UINT dpi:{96u,144u,192u,288u}) for(int zoom:{0,2,5}) {
        View v;v.style.scale=zoom;
        const float sc=fittedScale(v,bounds,dpi);
        const SIZE size=ballSize(sc);
        LONG centerX=(bounds.left+bounds.right-size.cx)/2;
        LONG centerY=(bounds.top+bounds.bottom-size.cy)/2;
        bool fits=true, separate=true,correctSide=true;
        for(LONG x:{bounds.left-500,centerX-30,centerX,centerX+30,bounds.right+500})
        for(LONG y:{bounds.top-540,centerY,bounds.bottom+450})
        for(Page page:{Page::Main,Page::Mini,Page::Options}) {
            v.page=page;
            auto at=snapBall({x,y},size,bounds,sc,true);
            auto dock=beside(at,v,bounds,sc);
            auto panel=Renderer::measure(v,dock.scale);
            float m=margin*dock.scale;
            fits &= dock.panel.x+m>=bounds.left && dock.panel.x+panel.cx-m<=bounds.right &&
                    dock.panel.y+m>=bounds.top && dock.panel.y+panel.cy-m<=bounds.bottom &&
                    at.x+margin*sc>=bounds.left && at.x+size.cx-margin*sc<=bounds.right &&
                    at.y+margin*sc>=bounds.top && at.y+size.cy-margin*sc<=bounds.bottom;
            float gap=dock.onLeft ? at.x+margin*sc-(dock.panel.x+panel.cx-m):
                    dock.panel.x+m-(at.x+size.cx-margin*sc);
            separate &= gap>0 && gap>=9*sc-2 && dock.scale<=sc;
            if(x<bounds.left)correctSide &= !dock.onLeft;
            if(x>bounds.right)correctSide &= dock.onLeft;
        }
        CHECK(fits);CHECK(separate);CHECK(correctSide);
    }
    View v;RECT work{0,0,1920,1080};
    CHECK(beside({850,500},v,work,1,-1).onLeft);
    CHECK(!beside({1050,500},v,work,1,1).onLeft);
    CHECK(!beside({0,500},v,work,1,-1).onLeft);
    auto snap=snapBall({-6,476},ballSize(1),work,1,true);
    CHECK(snap.x==-11 && snap.y==476);
    CHECK(snapBall({-6,476},ballSize(1),work,1,false).x==-6);
}
static void widgetLife() {
    View v;Data sample;sample.at=1000;
    sample.percent[Cpu]=25;sample.percent[Ram]=83;sample.gpuTemp=46;sample.ssdTemp=102;
    sample.speed[Down]=512;
    v.style.motion=0;v.accept(sample,2);v.advance(2);
    CHECK(v.ring()==.25f && !v.ballAnimating(2));
    v.style.motion=2;v.chooseMetric(RamUse,2);
    CHECK(v.ring()==.25f && v.ballAnimating(2));
    v.advance(2.04);CHECK(v.ring()>.25f && v.ring()<.83f);
    float partial=v.ring();v.chooseMetric(GpuHeat,2.04);
    CHECK(std::abs(v.ring()-partial)<.001f);
    v.advance(2.22);CHECK(std::abs(v.ring()-.46f)<.001f && !v.ballAnimating(2.22));
    v.style.motion=0;v.chooseMetric(SsdHeat,2.3);CHECK(v.ring()==1);
    v.chooseMetric(Download,2.32);CHECK(v.ring()==.5f);
    v.chooseMetric(-1,2.33);CHECK(v.style.metric==DiskOut && v.ring()==0);
    v.chooseMetric(MetricCount,2.34);CHECK(v.style.metric==CpuUse);
    v.advance(6.5);CHECK(v.stale && v.ring()==0 && !v.ballAnimating(6.5));
    Widget w;
    CHECK(!w.hidden && !w.expanded && !w.slide.running(0) && w.slide.value(0)==0);
    w.change(true,true,1);
    CHECK(w.expanded && w.slide.running(1.05) && w.slide.value(1)==0);
    auto mid=w.slide.value(1.07);
    CHECK(mid>0 && mid<1 && w.slide.value(1.2)==1 && !w.slide.running(1.2));
    w.change(false,true,1.07);
    CHECK(!w.expanded && mid==w.slide.value(1.07) && w.slide.value(1.08)<mid);
    mid=w.slide.value(1.08);
    w.change(true,true,1.08);
    CHECK(w.expanded && w.slide.value(1.08)==mid && w.slide.value(1.3)==1);
    w.show(false,1.4);
    CHECK(w.hidden && !w.expanded && !w.slide.running(1.4) && w.slide.value(1.4)==0);
    w.change(true,true,1.45);
    CHECK(w.hidden && !w.expanded && w.slide.value(1.5)==0);
    w.show(true,1.55);
    CHECK(!w.hidden && !w.expanded);
    w.change(true,false,1.6);
    CHECK(w.expanded && w.slide.value(1.6)==1 && !w.slide.running(1.6));
}
static void composite() {
    Renderer orb,card;
    if(!orb.initialize() || !card.initialize()){CHECK(false);return;}
    View v;
    v.style.motion=0;
    Data d;
    d.at=1000;d.gpuTemp=85;d.ssdTemp=47;
    d.percent[Cpu]=100;d.percent[Ram]=83;d.percent[Gpu]=5;
    d.speed[Down]=0;d.speed[Up]=1023;d.speed[Read]=10.9*GiB;d.speed[Write]=430*1024;
    v.accept(d,1);v.advance(1.5);
    CHECK(card.draw(v,1));
    v.page=Page::Ball;
    uint64_t sums[MetricCount]{};
    for(int k=0;k<MetricCount;++k) {
        v.style.metric=k;
        CHECK(orb.draw(v,1));
        sums[k]=checksum(orb);
        bool unique=true;
        for(int p=0;p<k;++p)unique&=sums[k]!=sums[p];
        CHECK(unique);
        CHECK(orb.buffer()[0]==0 && orb.size().cx==86 && orb.size().cy==86);
        CHECK((orb.buffer()[43*86+43]>>24)>=220);
    }
    v.style.metric=CpuUse;v.style.motion=2;v.hover=ToggleBall;
    CHECK(orb.draw(v,1) && checksum(orb)!=sums[0]);
    v.hover=None;
    CHECK(orb.draw(v,1) && checksum(orb)==sums[0]);
    v.style.motion=0;v.stale=true;
    CHECK(orb.draw(v,1) && checksum(orb)!=sums[0]);
    v.expanded=true;v.stale=false;
    CHECK(orb.draw(v,1));auto left=checksum(orb);
    v.panelOnLeft=false;
    CHECK(orb.draw(v,1) && checksum(orb)!=left);
    v.page=Page::Main;
    Composite frame;
    for(LONG x:{-310L,370L}) {
        POINT at{x,144};
        Dock dock=beside(at,v,{-320,0,490,540},1);
        const DWORD* address=nullptr;
        for(float amount:{0.f,.1f,.5f,.75f,.9f,1.f}) {
            CHECK(frame.assemble(orb,at,card,dock,amount,1));
            auto pixel=[&](POINT corner,int dx,int dy) {
                return frame.buffer()[(corner.y+dy-frame.origin().y)*frame.size().cx+
                                      corner.x+dx-frame.origin().x];
            };
            if(!address)address=frame.buffer();
            CHECK(address==frame.buffer());
            CHECK(pixel(at,43,43)==orb.buffer()[43*86+43]);
            DWORD source=card.buffer()[181*card.size().cx+100];
            DWORD result=pixel(dock.animated(amount,1),100,181);
            for(int bit:{0,8,16,24})
                CHECK(std::abs(int((result>>bit)&255)-int(std::lround(((source>>bit)&255)*amount)))<=1);
            CHECK(pixel(frame.origin(),0,0)==0);
        }
    }
    frame.reset();
    CHECK(!frame.buffer() && !frame.size().cx && !frame.size().cy);
}
int main() {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    rates();temperatures();history();controls();preferences();positioning();widgetLife();render();composite();
    CoUninitialize();
    std::printf("Pulse: %d checks, %d failures\n",checks,failures);
    return failures?1:0;
}
