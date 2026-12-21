// Offline render harness for the exact native compositor used by Pulse.
#include "../src/widget.hpp"
#include <cstdio>
#include <wincodec.h>
#include <vector>

using namespace pulse;
// Local illustration only. Cursor motion is scripted and never controls the system
// pointer. All foreground UI, history and readings use the production renderers.
template<class Image> static bool png(const Image& r,const wchar_t* name);
struct Canvas {
    int width,height;
    std::vector<DWORD> bg,pixels;
    Canvas(int w,int h):width(w),height(h),bg(w*h),pixels(w*h) {
        uint32_t random=37;
        for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
            float u=float(x)/width,v=float(y)/height;
            auto sq=[](float f){return f*f;};
            auto spot=[&](float a,float b,float w,float h){return std::exp(-sq((u-a)/w)-sq((v-b)/h));};
            // A day-to-night wallpaper to make the transparent edges visible.
            float day=.5f-.5f*std::tanh(5.8f*(u-.48f));
            float warm=spot(.01f,.55f,.29f,.22f);
            float blue=spot(.5f,.07f,.4f,.42f);
            float band=v+.83f*u+.68f*u*u;
            auto edge=[&](float d){return std::exp(-std::abs(d)*6)*(.3f+.6f*std::tanh(d*170));};
            float light=28*edge(band-.46f)+49*edge(band-.88f)+34*edge(band-1.6f)
                        +36*edge(v-.7f-.37f*std::sin(u*4.8f));
            random=random*1664525u+1013904223u;
            float grain=(float(random>>24)/255-.5f)*2.1f;
            auto ch=[&](float c){return DWORD(std::clamp(c+grain+light,0.f,255.f));};
            bg[y*width+x]=0xff000000u|ch(21+146*day+76*warm+44*blue)<<16|
                ch(34+151*day+22*warm+45*blue-35*v*day)<<8|ch(91+146*day-24*warm+55*blue);
        }
        clear();
    }
    void clear(){pixels=bg;}
    SIZE size()const{return {width,height};}
    const DWORD* buffer()const{return pixels.data();}
    void pointer(double x,double y) {
        constexpr POINT arrow[]={{0,0},{1,26},{7,20},{12,31},{17,29},{12,18},{21,18}};
        for(int j=int(y)-6;j<int(y)+39;++j)for(int i=int(x)-6;i<int(x)+29;++i) {
            if(i<0 || j<0 || i>=width || j>=height)continue;
            double px=i-x,py=j-y,d=100;
            bool inside=false;
            for(size_t k=0;k<std::size(arrow);++k) {
                auto a=arrow[k],b=arrow[(k+1)%std::size(arrow)];
                double dx=b.x-a.x,dy=b.y-a.y,ax=px-a.x,ay=py-a.y;
                double t=std::clamp((ax*dx+ay*dy)/(dx*dx+dy*dy),0.,1.);
                d=std::min(d,std::hypot(ax-t*dx,ay-t*dy));
                if((py<a.y)!=(py<b.y) && ax<dx*ay/dy)inside=!inside;
            }
            if(inside)d=-d;
            double rim=std::clamp(2.-d,0.,1.),body=std::clamp(.5-d,0.,1.);
            double shadow=1.-.29*std::exp(-std::abs(d)*.45);
            auto& dst=pixels[j*width+i];
            auto channel=[&](int bit) {
                double base=((dst>>bit)&255)*shadow*(1-rim)+255*rim;
                return DWORD(base*(1-body)+26*body+.5);
            };
            dst=0xff000000u|channel(16)<<16|channel(8)<<8|channel(0);
        }
    }
    template<class Image> void place(const Image& r,POINT at) {
        auto sz=r.size();
        for(int y=0;y<sz.cy;++y)for(int x=0;x<sz.cx;++x) {
            if(x+at.x<0 || x+at.x>=width || y+at.y<0 || y+at.y>=height)continue;
            DWORD fg=r.buffer()[sz.cx*y+x];
            DWORD& dst=pixels[(y+at.y)*width+x+at.x];
            if(!(fg>>24))continue;
            DWORD inv=255-(fg>>24);
            auto ch=[&](int bit){return std::min<DWORD>(255,((fg>>bit)&255)+((((dst>>bit)&255)*inv+127)/255));};
            dst=0xff000000u|ch(16)<<16|ch(8)<<8|ch(0);
        }
    }
};
static int video(const std::vector<Data>& log,const wchar_t* path,int start,int seconds) {
    if(log.size()<2 || start<1 || start>=int(log.size()) || seconds<1)return 7;
    Renderer orb,card;
    if(!orb.initialize() || !card.initialize())return 8;
    constexpr int width=960,height=640,fps=48;
    constexpr float scale=1.9f;
    Canvas screen(width,height);
    constexpr POINT center{802,320};
    const SIZE size=ballSize(scale);
    const POINT at{center.x-size.cx/2,center.y-size.cy/2};
    const RECT work{0,0,width,height};
    FILE* out=_wfopen(path,L"wb");if(!out)return 9;
    Composite composite;
    Widget widget;
    View v;size_t next=0;
    v.style.theme=1;
    double begin=(log[start].at-log.front().at)*.001+.38;
    for(int i=-start*fps-48;i<seconds*fps;++i) {
        double clock=double(i)/fps,t=begin+clock;
        while(next<log.size() && (log[next].at-log.front().at)*.001<=t){
            v.accept(log[next],t+10);++next;
        }
        v.advance(t+10);
        if(i<0)continue;
        screen.clear();
        // Click the ball, expand the mini strip, then collapse and turn the wheel.
        if(i==fps)widget.change(true,true,clock);
        if(i==fps*5+24)widget.change(false,true,clock);
        v.page=i<fps*2+12?Page::Mini:Page::Main;
        v.expanded=widget.expanded;
        v.chooseMetric(clock<6.45?CpuUse:clock<7.3?RamUse:clock<8.05?GpuUse:GpuHeat,t+10);
        auto dock=beside(at,v,work,scale);
        float open=widget.slide.value(clock);
        struct Key {double time,x,y;};
        constexpr Key keys[]={{0,452,516},{.22,452,516},{.86,822,336},{1.4,822,336},
            {2.06,696,347},{2.29,696,347},{2.81,826,484},{4.65,826,484},
            {5.36,807,330},{5.63,807,330},{6.18,835,343},{8.22,835,343},{8.91,643,481}};
        double mx=keys[0].x,my=keys[0].y;
        for(size_t j=1;j<std::size(keys);++j) {
            auto a=keys[j-1],b=keys[j];
            double k=std::clamp((clock-a.time)/(b.time-a.time),0.,1.);
            k=k*k*(3-2*k);
            mx=a.x+(b.x-a.x)*k;my=a.y+(b.y-a.y)*k;
            if(clock<=b.time)break;
        }
        v.hover=View::inBall(float((mx-at.x)/scale-margin),float((my-at.y)/scale-margin))?ToggleBall:None;
        if(!v.hover && v.expanded) v.hover=v.hit(float((mx-dock.panel.x)/dock.scale-margin),
                                                float((my-dock.panel.y)/dock.scale-margin));
        bool press=(clock>=.88 && clock<1) || (clock>=2.12 && clock<2.25) || (clock>=5.39 && clock<5.5);
        v.pressed=press?v.hover:None;
        View badge=v;badge.page=Page::Ball;badge.panelOnLeft=dock.onLeft;
        if(!orb.draw(badge,scale))return 10;
        if(open>0) {
            if(!card.draw(v,dock.scale) ||
                !composite.assemble(orb,at,card,dock,open,dock.scale))return 11;
            screen.place(composite,composite.origin());
        } else screen.place(orb,at);
        screen.pointer(mx,my);
        if(fwrite(screen.buffer(),sizeof(DWORD),width*height,out)!=width*height)return 12;
    }
    fclose(out);return 0;
}
template<class Image> static bool png(const Image& r,const wchar_t* name) {
    IWICImagingFactory* f{};
    IWICStream* stream{};
    IWICBitmapEncoder* enc{};
    IWICBitmapFrameEncode* frame{};
    IWICBitmap* bitmap{};
    IPropertyBag2* props{};
    const auto size=r.size();
    auto w=size.cx,h=size.cy;
    auto fmt=GUID_WICPixelFormat32bppBGRA;
    bool ok=SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f))) &&
        SUCCEEDED(f->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(name,GENERIC_WRITE)) &&
        SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng,nullptr,&enc)) &&
        SUCCEEDED(enc->Initialize(stream,WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&frame,&props)) &&
        SUCCEEDED(frame->Initialize(props)) && SUCCEEDED(frame->SetSize(w,h)) &&
        SUCCEEDED(frame->SetPixelFormat(&fmt)) &&
        SUCCEEDED(f->CreateBitmapFromMemory(w,h,GUID_WICPixelFormat32bppPBGRA,w*4,w*h*4,
            (BYTE*)r.buffer(),&bitmap)) &&
        SUCCEEDED(frame->WriteSource(bitmap,nullptr)) && SUCCEEDED(frame->Commit()) &&
        SUCCEEDED(enc->Commit());
    release(bitmap);release(props);release(frame);release(enc);release(stream);release(f);
    return ok;
}
int wmain(int argc,wchar_t** argv) {
    if(argc<3) return 1;
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    Renderer r;
    View v{};
    if(!r.initialize())return 2;
    FILE* src=_wfopen(argv[1],L"rb");
    if(!src)return 3;
    std::vector<Data> log;
    Data d;
    while(fread(&d,sizeof d,1,src)==1)log.push_back(d);
    fclose(src);
    if(log.size()<2)return 4;
    if(argc==6 && !std::wcscmp(argv[3],L"video"))
        return video(log,argv[2],_wtoi(argv[4]),_wtoi(argv[5]));
    float scale=argc>3?float(_wtof(argv[3])):1.5f;
    if(argc>4)v.style.theme=std::clamp(_wtoi(argv[4]),0,2);
    int end=argc>5?std::clamp(_wtoi(argv[5]),1,int(log.size())):int(log.size());
    wchar_t file[512]{};
    for(int i=0;i<end;++i){
        double t=(log[i].at-log[0].at)/1000.+1;
        v.accept(log[i],t);
        for(int frame=0;frame<24;++frame)v.advance(t+frame/24.);
    }
    d=v.data;
    printf("loaded %d records. Latest CPU %.1f%% RAM %.1f%% GPU %.1f%%\n",end,d.percent[0],d.percent[1],d.percent[2]);
    for(int i=0;i<5;++i){
        v.page=Page(i);
        if(!r.draw(v,scale))return 5;
        format(file,L"%ls-%d.png",argv[2],i);
        if(!png(r,file))return 6;
    }
    for(int i=1;i<=MetricCount;++i) {
        v.style.metric=i%MetricCount;v.expanded=i==MetricCount;
        if(!r.draw(v,scale))return 7;
        format(file,L"%ls-ball-%d.png",argv[2],i);
        if(!png(r,file))return 8;
    }
    Renderer card;
    if(!card.initialize())return 9;
    Composite frame;
    for(int page=0;page<4;++page) {
        v.style.metric=CpuUse;v.expanded=true;v.panelOnLeft=true;
        v.page=Page::Ball;
        if(!r.draw(v,scale))return 10;
        v.page=Page(page);
        POINT at{3400,2000};
        auto dock=beside(at,v,{0,0,4100,4100},scale);
        if(!card.draw(v,dock.scale) || !frame.assemble(r,at,card,dock,1,dock.scale))return 11;
        format(file,L"%ls-open-%d.png",argv[2],page);
        if(!png(frame,file))return 12;
    }
    if(v.style.theme==0) {
        Canvas sheet(1536,1024);
        constexpr float zoom=1.89f;
        for(int i=0;i<2;++i) {
            v.style.theme=i;
            v.expanded=false;
            v.style.metric=CpuUse;
            int cx=407+722*i;
            for(Page page:{Page::Ball,Page::Main,Page::Mini}) {
                v.page=page;
                if(!r.draw(v,zoom))return 14;
                int cy=v.ball()?104:v.mini()?900:503;
                sheet.place(r,{cx-r.size().cx/2,cy-r.size().cy/2});
            }
        }
        format(file,L"%ls-themes.png",argv[2]);
        if(!png(sheet,file))return 17;
    }
    return 0;
}
