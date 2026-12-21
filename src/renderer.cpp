#include "renderer.hpp"
#include <cstring>

namespace pulse {
namespace {
// The tinted substrate stays legible even over a busy desktop.
constexpr Palette themes[] = {
    {0xD5E3FF,0xE0E2FA,0x14182A,0x4C536C,0x747B95,0x076FF2,0x008B70,0x505D89,0xC0C9E1,0xF9FBFF,0xCE352E},
    {0x263457,0x1A233D,0xFAFBFF,0xC6CDE2,0x9BA8C5,0x55AAFF,0x38DFBB,0xCFDDFF,0x4B5978,0x697BA1,0xFF7970}
};
constexpr const wchar_t* labels[]={L"CPU",L"内存",L"GPU"};
constexpr const wchar_t* flowNames[]={L"下载",L"上传",L"磁盘读取",L"磁盘写入"};
constexpr float left=21, right=panelWidth-left, column=98;
constexpr float meterY=85, meterRadius=35.5f;
constexpr float meterX(int i) {return panelWidth*.5f+(i-1)*column;}
float sat(float v){return std::clamp(v,0.f,1.f);}
float sq(float v) {return v*v;}
struct Rgb {
    float r,g,b;
    explicit Rgb(DWORD c):r(float(c>>16&255)),g(float(c>>8&255)),b(float(c&255)){}
    void mix(Rgb o,float k) {r+=(o.r-r)*k;g+=(o.g-g)*k;b+=(o.b-b)*k;}
    DWORD pack(float a,float dither) const {
        auto ch=[&](float v){return DWORD(std::clamp(v+dither,0.f,255.f)*a+.5f);};
        return DWORD(a*255+.5f)<<24 | ch(r)<<16 | ch(g)<<8 | ch(b);
    }
};
} // namespace

bool Renderer::initialize() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,&factory))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&fonts)))) return false;
    auto style = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND,D2D1_CAP_STYLE_ROUND,
        D2D1_CAP_STYLE_ROUND,D2D1_LINE_JOIN_ROUND);
    return SUCCEEDED(factory->CreateStrokeStyle(style,nullptr,0,&rounded));
}
void Renderer::reset() {
    for (auto& b:areaBrush) release(b);
    for (auto& b:ringBrush) release(b);
    release(base); release(paint); release(dc);
    if (memory && old) SelectObject(memory,old);
    if (dib) DeleteObject(dib);
    if (memory) DeleteDC(memory);
    memory=nullptr; old=nullptr; dib=nullptr; pixels=nullptr;
    w=h=0; scale=0; theme=-1;
}
Renderer::~Renderer() {
    reset();
    for(auto& t:texts) release(t.layout);
    for(auto& t:formats) release(t.fmt);
    release(rounded); release(fonts); release(factory);
}
void Renderer::start(float magnification) {
    dc->BeginDraw();
    // A DC target retains the previous frame. Reusing its alpha would make the
    // translucent edge converge to an opaque black outline in a few seconds.
    dc->Clear(D2D1::ColorF(0u,0.f));
    auto shift=D2D1::Matrix3x2F::Translation(margin,margin);
    auto zoom=D2D1::Matrix3x2F::Scale(magnification,magnification,{ww*.5f,hh*.5f});
    dc->SetTransform(zoom*shift);
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc->DrawBitmap(base,D2D1::RectF(-margin,-margin,w/scale-margin,h/scale-margin),
        1,magnification==1?D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR:D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}
bool Renderer::finish() {
    if (SUCCEEDED(dc->EndDraw())) return true;
    reset(); return false;
}
bool Renderer::prepare(const View& v,float sc) {
    if (base && dc && v.page==page && theme==int(v.dark()) && std::abs(scale-sc)<.0001f) return true;
    reset();
    scale=sc; page=v.page; theme=int(v.dark()); colors=themes[theme]; ww=v.width(); hh=v.height();
    auto size=measure(v,scale);
    w=size.cx; h=size.cy;
    if (w<=0 || h<=0 || w>4096 || h>4096) return false;
    memory=CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=w; bi.bmiHeader.biHeight=-h;
    bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=32;
    bi.bmiHeader.biCompression=BI_RGB;
    dib=CreateDIBSection(memory,&bi,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
    if (!dib || !memory || !pixels) return false;
    old=static_cast<HBITMAP>(SelectObject(memory,dib));
    auto pixelFormat=D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED);
    auto prop=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,pixelFormat,96*scale,96*scale);
    RECT bounds{0,0,w,h};
    if (FAILED(factory->CreateDCRenderTarget(&prop,&dc)) ||
        FAILED(dc->BindDC(memory,&bounds)) ||
        FAILED(dc->CreateSolidColorBrush(D2D1::ColorF(0u),&paint))) return false;
    dc->SetDpi(96*scale,96*scale);
    if (!background()) return false;
    auto bp=D2D1::BitmapProperties(pixelFormat,96*scale,96*scale);
    if (FAILED(dc->CreateBitmap(D2D1::SizeU(w,h),pixels,w*4,bp,&base))) return false;
    if(page==Page::Main)for (int i=0;i<FlowCount;++i) {
        float y=flowYs[i]-11;
        DWORD c = i<2?colors.accent:colors.alternate;
        areaBrush[i]=gradient({0,y},{0,y+23},c,c,v.dark()?.39f:.32f,.012f);
    }
    if(v.full() || v.ball() || v.mini())for(int i=0;i<MeterCount;++i) {
        constexpr Color tip[][3]={{0x0065FF,0x7735F3,0xFB6622},{0x2386FF,0x9357FF,0xFF8533}};
        ringBrush[i]=gradient({0,0},{1,1},meterColor(i),tip[theme][i]);
    }
    start();
    baseDetails();
    if (!finish()) return false;
    GdiFlush();
    return SUCCEEDED(base->CopyFromMemory(nullptr,pixels,w*4));
}

// The corner transitions gently from a line to the arc. Cache this surface,
// shadow and 1-pixel keyline until appearance, DPI or geometry changes.
bool Renderer::background() {
    const bool dark=ui->dark();
    const bool round=page==Page::Ball;
    const float radius=ui->cornerRadius();
    const Rgb top(colors.top),bottom(colors.bottom);
    const float flat=ww*.5f-radius;
    uint32_t hash=5477;
    for(int j=0;j<h;++j) {
        float y=(j+.5f)/scale-margin;
        float dy=std::abs(y-hh*.5f)-(hh*.5f-radius);
        float v=sat(y/hh);
        Rgb row=top;row.mix(bottom,v);
        for(int i=0;i<w;++i) {
            float x=(i+.5f)/scale-margin;
            float dx=std::abs(x-ww*.5f)-flat;
            float a=std::max(dx,0.f), b=std::max(dy,0.f);
            float sdf=std::max(dx,dy)-radius;
            if(round)sdf=std::sqrt(a*a+b*b)-radius;
            else if(a>0 && b>0) sdf=std::pow(std::pow(a,2.38f)+std::pow(b,2.38f),1.f/2.38f)-radius;
            float coverage=sat(.5f-sdf*scale);
            float shadow=(dark?.20f:.145f)*sq(sat(1.f-std::max(0.f,sdf+4.f-v*6.f)/13.f))
                       + .045f*sq(sat(1.f-std::max(0.f,sdf-1.6f*v)/5.f));
            auto& out=pixels[j*w+i];
            const Rgb shade(0x0E1639);
            if(coverage<=0){out=shade.pack(shadow,0);continue;}
            Rgb c=row;
            // Bake broad reflected colours and edge highlights once. No screen
            // capture or per-frame desktop filtering on layered windows.
            float u=sat(x/ww);
            float light=sq(sat(1.f-sq((u-.09f)/.8f)-sq(v/.82f)));
            float lower=sq(sat(1.f-sq((u-.18f)/.88f)-sq((v-.86f)/.63f)));
            float blue=sq(sat(1.f-sq((u-1.f)/.55f)-sq((v-.5f)/.72f)));
            c.mix(Rgb(dark?0x91ACF5:0xFFFFFF),light*(dark?.46f:.87f));
            c.mix(Rgb(dark?0x554E85:0xFFF3F7),lower*(dark?.32f:.85f));
            c.mix(Rgb(dark?0x415998:0xAECAFF),blue*(dark?.32f:.68f));
            float rim=sat(1.42f+sdf*std::min(scale,1.35f));
            float glow=sq(sat(1+sdf/(round?8.f:10.f)));
            float glint=sq(1-v)*(.95f-.6f*u)+sq(v)*(.16f+.53f*u);
            c.mix(Rgb(0xF9FCFF),glow*(dark?.08f:.25f)+glint*glow*(round?.37f:.20f));
            c.mix(Rgb(0xFFFFFF),rim*(dark?.14f+.61f*glint:.48f+.50f*glint));
            hash=hash*1664525u+1013904223u;
            float noise=(float(hash>>24)/255-.5f)*1.23f;
            float glass=(dark?.92f:.91f)-glow*.12f+rim*.14f;
            float alpha=coverage*glass+shadow*(1-coverage);
            c.mix(shade,1-coverage*glass/alpha);
            out=c.pack(alpha,noise);
        }
    }
    return true;
}
bool Renderer::draw(const View& v,float sc) {
    ui=&v;
    if (!prepare(v,sc)) {reset(); return false;}
    bool hoverBall=v.ball() && v.style.motion && v.hover==ToggleBall;
    start(hoverBall?(v.pressed==ToggleBall?.97f:1.04f):1.f);
    switch(v.page) {
        case Page::Ball: ball(); break;
        case Page::Main: panel(); break;
        case Page::Mini: mini(); break;
        case Page::Hardware: hardware(); break;
        case Page::Options: options(); break;
    }
    return finish();
}
bool Renderer::present(HWND hwnd,POINT position,BYTE alpha) {
    if (!memory) return false;
    POINT src{};
    SIZE wnd{w,h};
    BLENDFUNCTION blend{AC_SRC_OVER,0,alpha,AC_SRC_ALPHA};
    return UpdateLayeredWindow(hwnd,nullptr,&position,&wnd,memory,&src,0,&blend,ULW_ALPHA);
}

Renderer::Brush* Renderer::pen(Color c,float o) {
    paint->SetColor(D2D1::ColorF(c,sat(o)));
    return paint;
}
ID2D1LinearGradientBrush* Renderer::gradient(Point a,Point b,Color u,Color v,float x,float y) {
    D2D1_GRADIENT_STOP stops[]={{0,D2D1::ColorF(u,x)},{1,D2D1::ColorF(v,y)}};
    ID2D1GradientStopCollection* col{};
    ID2D1LinearGradientBrush* brush{};
    if (SUCCEEDED(dc->CreateGradientStopCollection(stops,2,&col))) {
        dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a,b),col,&brush);
        release(col);
    }
    return brush;
}
void Renderer::line(Point a,Point b,Color c,float width,float o,bool round) {
    dc->DrawLine(a,b,pen(c,o),width,round?rounded:nullptr);
}
void Renderer::path(const Point* pts,int n,Color c,float width,float opacity,bool close,bool fill) {
    ID2D1PathGeometry* geo{};
    ID2D1GeometrySink* sink{};
    if (SUCCEEDED(factory->CreatePathGeometry(&geo)) && SUCCEEDED(geo->Open(&sink))) {
        sink->BeginFigure(pts[0],fill?D2D1_FIGURE_BEGIN_FILLED:D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddLines(pts+1,n-1);
        sink->EndFigure(close?D2D1_FIGURE_END_CLOSED:D2D1_FIGURE_END_OPEN);
        if(SUCCEEDED(sink->Close())) {
            if(fill) dc->FillGeometry(geo,pen(c,opacity));
            if(width>0) dc->DrawGeometry(geo,pen(c,opacity),width,rounded);
        }
    }
    release(sink);release(geo);
}
void Renderer::disk(float x,float y,float r,Color c,float o) {
    dc->FillEllipse(D2D1::Ellipse({x,y},r,r),pen(c,o));
}
void Renderer::circle(float x,float y,float r,Color c,float weight,float o) {
    dc->DrawEllipse(D2D1::Ellipse({x,y},r,r),pen(c,o),weight);
}
void Renderer::box(float x,float y,float bw,float bh,float radius,Color c,float o,bool border) {
    auto rr=D2D1::RoundedRect({x,y,x+bw,y+bh},radius,radius);
    if (border) dc->DrawRoundedRectangle(rr,pen(c,o),.95f);
    else dc->FillRoundedRectangle(rr,pen(c,o));
}
Renderer::TextEntry& Renderer::layout(const wchar_t* s,float size,int typography) {
    ++clock;
    auto* victim=&texts[0];
    for(auto& t:texts) {
        if(t.layout && t.size==size && t.typography==typography && std::wcscmp(s,t.value)==0) {
            t.age=clock; return t;
        }
        if(!t.layout || t.age<victim->age) victim=&t;
    }
    auto& t=*victim;
    release(t.layout); t={};
    copyText(t.value,s); t.age=clock; t.size=size; t.typography=typography;
    IDWriteTextFormat* fmt=nullptr;
    for (auto& f:formats) {
        if(f.fmt && f.type==typography && f.px==size) {fmt=f.fmt; break;}
        if(f.fmt) continue;
        f.type=typography; f.px=size;
        bool cn=typography==chinese || typography==chineseStrong;
        auto weight=typography==bold?DWRITE_FONT_WEIGHT_BOLD:
            (typography==regular || typography==chinese ? DWRITE_FONT_WEIGHT_NORMAL:
             (typography==smallNumeric?DWRITE_FONT_WEIGHT_MEDIUM:DWRITE_FONT_WEIGHT_SEMI_BOLD));
        if(SUCCEEDED(fonts->CreateTextFormat(cn?L"Microsoft YaHei UI":L"Segoe UI",
                nullptr,weight,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"zh-cn",&f.fmt))) {
            fmt=f.fmt; fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
        break;
    }
    if(fmt && SUCCEEDED(fonts->CreateTextLayout(t.value,UINT32(std::wcslen(t.value)),fmt,1024,180,&t.layout))) {
        DWRITE_TEXT_METRICS m{};
        t.layout->GetMetrics(&m);
        t.width=m.widthIncludingTrailingWhitespace; t.height=m.height;
    }
    return t;
}
float Renderer::widthOf(const wchar_t* s,float size,int typography) {
    return layout(s,size,typography).width;
}
float Renderer::label(const wchar_t* s,float x,float y,float size,Color c,int type,Align align,float opacity,float maxWidth) {
    auto& t=layout(s,size,type);
    if(!t.layout) return 0;
    float width=t.width;
    if(maxWidth>0 && width>maxWidth) {
        wchar_t shortened[128]{};
        copyText(shortened,s);
        int n=int(std::wcslen(shortened));
        while(n>1) {
            shortened[--n]=0;
            shortened[n-1]=L'…';
            if(widthOf(shortened,size,type)<=maxWidth) break;
        }
        return label(shortened,x,y,size,c,type,align,opacity);
    }
    x-=align==Center ? width/2 : align==Right?width:0;
    y-=t.height*.5f;
    dc->DrawTextLayout({x,y},t.layout,pen(c,opacity),D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    return width;
}
// Monotone cubic segments don't overshoot local extrema or invent negative rates.
void Renderer::curve(int series,float x,float y,float width,float height) {
    auto& hist=ui->history;
    if(!hist.count || hist.past(0).v[series]<0)return;
    const auto c=series<2?colors.accent:colors.alternate;
    float edge=x+width,baseY=y+height;
    double ceiling=ui->chartMax[series];
    double t=ui->phase;
    double since=hist.count>1?std::min(1.6,(hist.past(0).at-hist.past(1).at)/1000.):1.;
    if(since<.1)since=1.;
    auto heightFor=[&](double v){return baseY-height*float(std::clamp(v/ceiling,0.,1.));};
    Point p[historyLength+1]{};
    int n=0;
    for(int k=1;k<hist.count && hist.past(k).v[series]>=0;++k)++n;
    // Let the visible time span grow with the first real samples. After the
    // warm-up it scrolls at a fixed 32-second scale.
    double visible=std::clamp((hist.past(0).at-hist.past(n).at)/1000.-since*(1-t),5.,double(chartSeconds));
    for(int k=n;k>0;--k) {
        double seconds=double(hist.past(0).at-hist.past(k).at)/1000.-since*(1-t);
        p[n-k]={edge-float(seconds*(width/visible)),heightFor(hist.past(k).v[series])};
    }
    float yy=heightFor(hist.past(0).v[series]);
    if(n>0)yy=p[n-1].y+(yy-p[n-1].y)*float(t*t*(3-2*t));
    p[n++]={edge,yy};
    if(n>1 && p[n-1].x-p[n-2].x<.02f) --n;
    if(n>=2) {
        float slope[historyLength+1]{};
        for(int k=1;k<n-1;++k) {
            float a=(p[k].y-p[k-1].y)/std::max(.01f,p[k].x-p[k-1].x);
            float b=(p[k+1].y-p[k].y)/std::max(.01f,p[k+1].x-p[k].x);
            if(a*b>0)slope[k]=2*a*b/(a+b);
        }
        ID2D1PathGeometry* geo{};
        ID2D1GeometrySink* sink{};
        if(SUCCEEDED(factory->CreatePathGeometry(&geo)) && SUCCEEDED(geo->Open(&sink))) {
            sink->BeginFigure(p[0],D2D1_FIGURE_BEGIN_FILLED);
            for(int k=1;k<n;++k) {
                Point a=p[k-1],b=p[k];
                float s=(b.x-a.x)/3;
                sink->AddBezier(D2D1::BezierSegment({a.x+s,a.y+s*slope[k-1]},{b.x-s,b.y-s*slope[k]},b));
            }
            sink->SetSegmentFlags(D2D1_PATH_SEGMENT_FORCE_UNSTROKED);
            sink->AddLine({p[n-1].x,baseY+.5f});
            sink->AddLine({p[0].x,baseY+.5f});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if(SUCCEEDED(sink->Close())) {
                dc->PushAxisAlignedClip({x,y-2,edge+.3f,baseY+2},D2D1_ANTIALIAS_MODE_ALIASED);
                if(areaBrush[series])dc->FillGeometry(geo,areaBrush[series]);
                dc->DrawGeometry(geo,pen(c,.98f),1.42f,rounded);
                dc->PopAxisAlignedClip();
            }
        }
        release(sink);release(geo);
    }
    if(n==1) disk(edge,yy,1.35f,c);
}

void Renderer::icon(Icon which,float x,float y,float size,Color c,float opacity) {
    float z=size/20;
    auto pt=[&](float a,float b)->Point{return {x+z*a,y+z*b};};
    auto stroke=[&](float a,float b,float u,float v,float weight=1.65f){
        line(pt(a,b),pt(u,v),c,z*weight,opacity);
    };
    auto vpath=[&](std::initializer_list<Point> a,float weight=1.65f){
        path(a.begin(),int(a.size()),c,z*weight,opacity);
    };
    switch(which) {
        case ArrowUp:case ArrowDown:{
            float k=which==ArrowUp?-1.f:1.f;
            stroke(0,-6.8f*k,0,6.6f*k,2.1f);
            vpath({pt(-5.4f,1.4f*k),pt(0,6.8f*k),pt(5.4f,1.4f*k)},2.1f);
            break;
        }
        case DiskRead:case DiskWrite:{
            float k=which==DiskRead?-1.f:1.f;
            stroke(0,-2.5f-5.3f*k,0,-2.5f+5.3f*k,1.85f);
            vpath({pt(-4,-2.5f+1.6f*k),pt(0,-2.5f+5.8f*k),pt(4,-2.5f+1.6f*k)},1.85f);
            vpath({pt(-7,3.8f),pt(-7,7.3f),pt(7,7.3f),pt(7,3.8f)},1.7f);
            break;
        }
        case NetworkIcon:
            circle(x,y,8*z,c,1.55f*z,opacity);
            dc->DrawEllipse(D2D1::Ellipse({x,y},3.6f*z,8*z),pen(c,opacity),1.45f*z);
            stroke(-7.8f,0,7.8f,0,1.45f);
            break;
        case OptionsIcon:
            for(float dx:{-6.f,0.f,6.f})disk(x+z*dx,y,1.7f*z,c,opacity);
            break;
        case ExpandIcon:
            for(float b:{-1.f,1.f})
                vpath({pt(-4.4f,b*3.1f),pt(0,b*7.2f),pt(4.4f,b*3.1f)},1.85f);
            break;
        case ArrowLeft:case ArrowRight:{
            float k=which==ArrowLeft?-1.f:1.f;
            vpath({pt(-2.5f*k,-5.6f),pt(3.1f*k,0),pt(-2.5f*k,5.6f)},2.1f);
            break;
        }
        case Minus:case Plus:
            stroke(-5.5f,0,5.5f,0,1.75f); if(which==Plus)stroke(0,-5.5f,0,5.5f,1.75f);break;
    }
}
Renderer::Color Renderer::meterColor(int i) const {
    constexpr Color start[][3]={{0x298BFF,0xAB76FF,0xFFAB41},{0x65BBFF,0xD29BFF,0xFFD379}};
    return start[theme][i];
}
void Renderer::baseDetails() {
    if(page==Page::Ball)return;
    if(page==Page::Main) {
        const Point pulse[]={{22,24},{25,24},{27,20},{30,30},{33,14},{37,24},{40,24}};
        path(pulse,int(std::size(pulse)),colors.muted,2);
        label(L"Pulse",49,22,15.4f,colors.ink,medium);
        for(int i=0;i<MeterCount;++i)
            label(labels[i],meterX(i),meterY+13,12.5f,colors.muted,i==Ram?chinese:medium,Center);
        line({left,154},{right,154},colors.ink,.75f,.14f,false);
    } else if(page==Page::Mini) {
        line({294,14},{294,58},colors.ink,.75f,.14f,false);
    } else {
        label(page==Page::Options?L"设置":L"硬件详情",panelWidth*.5f,23,15.2f,colors.ink,chineseStrong,Center);
    }
}
void Renderer::meter(int i) {
    const auto& d=ui->data;
    float x=meterX(i);
    bool ok=d.percent[i]>=0;
    progressRing(x,meterY,meterRadius,ok?sat(float(ui->level[i]*.01)):0,meterColor(i),5,i);
    int current=int(std::lround(d.percent[i])),old=ui->former[i];
    // Center the number and its smaller suffix as a unit, including 99 -> 100.
    auto reading=[&](int value,float dy,float opacity) {
        wchar_t number[16]{};
        if(value>=0)format(number,L"%d",value);else copyText(number,L"—");
        float size=value>=100?20.f:23.f;
        float len=widthOf(number,size,numeric);
        float start=x-(len+(value>=0?widthOf(L"%",13.2f,medium)+.7f:0))/2;
        label(number,start,meterY-7.5f+dy,size,colors.ink,numeric,Left,opacity);
        if(value>=0)label(L"%",start+len+.7f,meterY-4.1f+dy,13.2f,colors.ink,medium,Left,opacity);
    };
    if(ok && old>=0 && old!=current && ui->change<1.f) {
        float ease=ui->change*ui->change*(3-2*ui->change);
        float dy=current>old?-23.f:23.f;
        dc->PushAxisAlignedClip({x-29,meterY-20,x+29,meterY+4},D2D1_ANTIALIAS_MODE_ALIASED);
        reading(old,dy*ease,1-ease);
        reading(current,dy*(ease-1),ease);
        dc->PopAxisAlignedClip();
    } else reading(ok?current:-1,0,1);
    wchar_t extra[40]{};
    bool warn=false;
    if(i==Cpu) {
        if(d.cpuTemp>0){format(extra,L"%d°C",d.cpuTemp);warn=d.cpuTemp>=90;}
        else if(d.ghz>0)format(extra,L"%.2f GHz",d.ghz);
        else if(d.threads>0)format(extra,L"%d 线程",d.threads);
    } else if(i==Ram) {
        if(d.memUsed>=0)format(extra,L"%.1f GB",d.memUsed);
    } else {
        if(d.gpuTemp>0){format(extra,L"%d°C",d.gpuTemp);warn=d.gpuTemp>=85;}
        else if(d.vramUsed>=0)format(extra,L"%.1f GB",d.vramUsed);
    }
    label(extra[0]?extra:L"—",x,136,12.4f,warn?colors.alert:colors.muted,smallNumeric,Center);
}
void Renderer::throughput(int flow,float x,float y) {
    auto rate=speedText(ui->data.speed[flow]);
    label(rate.digits,x-34,y-.4f,16.9f,colors.ink,numeric,Right);
    label(rate.unit,x-28,y+.8f,12.3f,colors.muted,regular);
}
void Renderer::chart(int flow) {
    constexpr Icon icons[]={ArrowDown,ArrowUp,DiskRead,DiskWrite};
    const bool net=flow<Read;
    auto color=net?colors.accent:colors.alternate;
    float y=flowYs[flow];
    icon(icons[flow],left+7.5f,y,17.2f,color);
    auto hot=ui->hover==(net?Network:DiskInfo);
    label(flowNames[flow],left+24,y-.4f,13.2f,hot?color:colors.ink,chinese);
    if(ui->data.offline && net) {
        label(L"离线",right,y,12.7f,colors.muted,chinese,Right);
    } else {
        curve(flow,109,y-10,98,20);
        throughput(flow,right,y);
    }
}
void Renderer::panel() {
    for(int i=0;i<3;++i)meter(i);
    for(int flow=0;flow<FlowCount;++flow)chart(flow);
    for(int k=0;k<2;++k){
        Action action=k?More:Hide;
        const bool over=ui->hover==action;
        float cx=k?303.f:276.f;
        disk(cx,23,over?11.6f:11,colors.ink,ui->pressed==action?.20f:over?.14f:.08f);
        icon(k?OptionsIcon:Minus,cx,23,k?15.7f:16.5f,over?colors.ink:colors.muted);
    }
    if(ui->stale)disk(311,16,3,colors.alert);
}
void Renderer::progressRing(float x,float y,float r,float progress,Color color,float width,int meterIndex) {
    circle(x,y,r,colors.track,width,page==Page::Ball?.018f:theme?.22f:.15f);
    if(progress<=0)return;
    Brush* stroke=pen(color);
    if(meterIndex>=0 && ringBrush[meterIndex]) {
        auto brush=ringBrush[meterIndex];
        brush->SetStartPoint({x,y-r});
        brush->SetEndPoint({x+r*.62f,y+r*.48f});
        stroke=brush;
    }
    if(progress>=.997f){dc->DrawEllipse(D2D1::Ellipse({x,y},r,r),stroke,width);return;}
    ID2D1PathGeometry* geo{};
    ID2D1GeometrySink* sink{};
    if(SUCCEEDED(factory->CreatePathGeometry(&geo)) && SUCCEEDED(geo->Open(&sink))) {
        float a=progress*6.283185307f;
        Point end{x+r*std::sin(a),y-r*std::cos(a)};
        sink->BeginFigure({x,y-r},D2D1_FIGURE_BEGIN_HOLLOW);
        sink->AddArc(D2D1::ArcSegment(end,{r,r},0,D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                     progress>.5f?D2D1_ARC_SIZE_LARGE:D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if(SUCCEEDED(sink->Close()))dc->DrawGeometry(geo,stroke,width,rounded);
    }
    release(sink);release(geo);
}
void Renderer::ball() {
    constexpr float mid=ballRadius;
    const auto& d=ui->data;
    bool pressed=ui->pressed==ToggleBall,over=ui->hover==ToggleBall;
    auto accent=colors.accent;
    int m=ui->style.metric;
    float fill=ui->ring();
    wchar_t text[20]{};
    const wchar_t* unit=L"";
    constexpr const wchar_t* captions[]={L"CPU",L"内存",L"GPU",L"GPU",L"SSD",L"下载",L"上传",L"读取",L"写入"};
    auto caption=captions[m];
    bool cn=m==RamUse || m>=Download;
    bool valid=false;
    if(m<=GpuUse) {
        valid=d.percent[m]>=0;
        if(valid){
            format(text,L"%d",int(std::lround(d.percent[m])));
            unit=L"%";
        }
        accent=meterColor(m);
    } else if(m<=SsdHeat) {
        int t=m==GpuHeat?d.gpuTemp:d.ssdTemp;
        valid=t>0;
        if(valid){format(text,L"%d",t);unit=L"°";}
        accent=t>=(m==GpuHeat?85:70)?colors.alert:(ui->dark()?0xFFB046:0xE28515);
    } else {
        int flow=m-Download;
        valid=d.speed[flow]>=0;
        if(valid){
            auto speed=speedText(d.speed[flow],true);
            copyText(text,speed.digits);unit=speed.unit;
        }
        if(flow>=Read)accent=colors.alternate;
    }
    if(!valid || ui->stale){copyText(text,L"—");unit=L"";fill=0;}
    if(pressed || over)disk(mid,mid,mid-1,accent,pressed?.15f:.05f);
    progressRing(mid,mid,over && !pressed?23.4f:22.5f,fill,accent,pressed?2.6f:over?3.9f:3.3f,m<=GpuUse?m:-1);
    if(ui->expanded) {
        icon(ui->panelOnLeft?ArrowRight:ArrowLeft,mid,mid,23.f,colors.ink);
        return;
    }
    float px=std::wcslen(text)<=2?17.2f:std::wcslen(text)==3?14.8f:12.9f;
    float u=unit[0]==L'°'?16.f:10.4f;
    float tw=widthOf(text,px,numeric),uw=widthOf(unit,u,medium);
    float leftEdge=mid-(tw+uw+.55f)/2;
    float shift=2.3f*(1-ui->metricEase),alpha=.42f+.58f*ui->metricEase;
    label(text,leftEdge,23.f+shift,px,colors.ink,numeric,Left,alpha);
    if(unit[0])label(unit,leftEdge+tw+.55f,(unit[0]==L'°'?21.3f:25.5f)+shift,u,colors.ink,medium,Left,alpha);
    label(caption,mid,37.3f+shift,cn?9.5f:9.7f,colors.muted,cn?chinese:medium,Center,alpha);
}
void Renderer::mini() {
    const auto& d=ui->data;
    // Leave room for 100% in every column and a three-digit GPU temperature.
    for(int i=0;i<MeterCount;++i) {
        float x=23+i*84.f;
        wchar_t value[24]{};
        bool valid=d.percent[i]>=0;
        if(valid)format(value,L"%.0f%%",d.percent[i]);else copyText(value,L"—");
        progressRing(x,22,7.8f,valid?sat(float(ui->level[i]*.01)):0,meterColor(i),2.65f,i);
        label(labels[i],x+13,22,11.3f,colors.muted,i==Ram?chinese:medium);
        label(value,x+39,21.6f,13.2f,colors.ink,numeric);
    }
    if(d.gpuTemp>0) {
        wchar_t s[24]{};format(s,L"%d°",d.gpuTemp);
        label(s,287,22,11.7f,d.gpuTemp>=85?colors.alert:colors.muted,medium,Right);
    }
    for(int i=0;i<FlowCount;++i) {
        float x=23+i*69.f;
        auto sp=speedText(d.speed[i],true);
        if(i<Read)icon(i?ArrowUp:ArrowDown,x,50,15,colors.accent);
        else label(i==Read?L"读":L"写",x,50,11.6f,colors.alternate,chineseStrong,Center);
        float len=label(sp.digits,x+10,49.8f,13.4f,colors.ink,numeric);
        label(sp.unit,x+11.3f+len,50.4f,10.6f,colors.muted,medium);
    }
    for(int k=0;k<2;++k) {
        Action action=k?Fold:Hide;
        bool hot=ui->hover==action;
        float y=k?50.f:22.f;
        disk(miniControlX,y,hot?11.f:10.f,colors.ink,ui->pressed==action?.20f:hot?.14f:.08f);
        icon(k?ExpandIcon:Minus,miniControlX,y,k?14.5f:16.5f,hot?colors.ink:colors.muted);
    }
}

void Renderer::link(Action a,const wchar_t* name,float x,float y,bool danger) {
    auto hot=ui->hover==a;
    if(hot)box(x-27,y-14,54,28,12,colors.ink,.055f);
    label(name,x,y,13.3f,danger?colors.alert:colors.accent,chinese,Center,ui->pressed==a?.45f:1.f);
}
void Renderer::header() {
    if(ui->canBack)icon(ArrowLeft,25,23,20,colors.accent,ui->hover==ClosePage?.55f:1);
    link(Dashboard,L"完成",295,23);
}
void Renderer::segment(Action a,const wchar_t* name,float x,float y,float width,bool on) {
    bool hot=ui->hover==a;
    if(on) {
        box(x+1.4f,y+2.25f,width-2.8f,24.7f,7,0x000000,.095f);
        box(x+1.65f,y+1.7f,width-3.3f,24.4f,6.8f,colors.selection,.91f);
        box(x+1.65f,y+1.7f,width-3.3f,24.4f,6.8f,0xFFFFFF,theme?.2f:.66f,true);
    } else if(hot)box(x+1.4f,y+1.7f,width-2.8f,24.4f,7,colors.ink,.06f);
    float size=width<50?11.8f:12.3f;
    if(a==Less || a==Bigger)icon(a==Less?Minus:Plus,x+width/2,y+14,17,colors.ink);
    else label(name,x+width/2,y+13.8f,size,colors.ink,on?chineseStrong:chinese,Center,ui->pressed==a?.5f:1);
}
void Renderer::options() {
    header();
    const auto& s=ui->style;
    constexpr const wchar_t* names[]={L"外观",L"动效",L"不透明度",L"大小"};
    for(int i=0;i<4;++i){
        label(names[i],left,62.f+37*i,13.2f,colors.ink,chinese);
        box(112,48+37.f*i,201,28,8.7f,colors.control,.66f);
    }
    constexpr const wchar_t* themeText[]={L"浅色",L"深色",L"自动"};
    constexpr const wchar_t* modesText[]={L"关闭",L"节能",L"流畅"};
    for(int i=0;i<3;++i) {
        float x=112+i*67.f;
        segment(Action(ThemeBase+i),themeText[i],x,48,67,s.theme==i);
        segment(Action(MotionBase+i),modesText[i],x,85,67,s.motion==i);
    }
    wchar_t text[16]{};
    for(int i=0;i<5;++i){
        format(text,L"%d",opacityLevels[i]);
        segment(Action(OpacityBase+i),text,112+40.2f*i,122,40.2f,s.opacity==i);
    }
    format(text,L"%d%%",scales[s.scale]);
    segment(Less,L"",112,159,57,false);
    segment(ScaleValue,text,169,159,86,false);
    segment(Bigger,L"",255,159,58,false);
    auto toggle=[&](float x,float edge,const wchar_t* name,Action a,bool on){
        label(name,x,211,12.9f,colors.ink,chinese);
        box(edge-34,201,34,20,10,on?0x33C759:colors.faint,on?1.f:.46f);
        float knob=edge-(on?10.f:24.f);
        disk(knob,211.7f,8.6f,0x000000,.14f);
        disk(knob,211,8.35f,0xFFFFFF,ui->pressed==a?.75f:1.f);
    };
    toggle(left,145,L"始终置顶",Pin,s.pinned);
    toggle(180,right,L"鼠标穿透",PassClicks,s.passthrough);
    line({left,234},{right,234},colors.ink,.75f,.15f);
    link(ShowHardware,L"详情",45,257);link(Fold,ui->compactMode?L"标准":L"迷你",125,257);
    link(Hide,L"隐藏",205,257);link(CloseApp,L"退出",285,257,true);
}
void Renderer::hardware() {
    header();
    const auto& d=ui->data;
    wchar_t buf[160]{},v[52]{},g[40]{};
    auto row=[&](float y,const wchar_t* name,const wchar_t* model,const wchar_t* info) {
        label(name,left,y+1,13.3f,colors.ink,medium);
        float size=12.4f;
        while(size>10.5f && widthOf(model,size,medium)>239.f)size-=.45f;
        label(model[0]?model:L"—",71,y+1,size,colors.ink,medium,Left,1,240);
        label(info,71,y+20,11.8f,colors.muted,chinese,Left,1,240);
        line({left,y+33.7f},{right,y+33.7f},colors.ink,.73f,.12f);
    };
    if(d.ghz>=0)format(g,L"%.2f GHz",d.ghz);else copyText(g,L"—");
    if(d.cpuTemp>0)format(v,L"最高 %d°C",d.cpuTemp);else copyText(v,L"核心温度不可用");
    format(buf,L"%d 线程   ·   %ls   ·   %ls",d.threads,g,v);
    row(54,L"CPU",d.cpu,buf);
    if(d.memTotal>0)format(buf,L"%.1f GB   /   %.1f GB",d.memUsed,d.memTotal);else copyText(buf,L"—");
    if(d.memUsed>=0)format(g,L"可用 %.1f GB",d.memTotal-d.memUsed);else copyText(g,L"暂不可用");
    row(100,L"内存",buf,g);
    if(d.vramUsed>=0 && d.vramTotal>0)format(v,L"显存 %.1f / %.1f GB",d.vramUsed,d.vramTotal);
    else if(d.vramUsed>=0)format(v,L"显存 %.1f GB",d.vramUsed);else copyText(v,L"显存不可用");
    if(d.gpuTemp>0)format(g,L"%d°C",d.gpuTemp);else copyText(g,L"温度不可用");
    format(buf,L"%ls   ·   %ls",v,g);
    row(146,L"GPU",d.gpu,buf);
    int start=ui->drivePage*2;
    if(start>=d.driveCount)start=0;
    label(L"SSD",left,196,13.3f,colors.ink,medium);
    if(!d.driveCount)label(L"未检测到可读取的 NVMe 设备",71,196,12,colors.muted,chinese);
    if(d.driveCount>2)label(L"切换",left,218,10.9f,colors.accent,chinese);
    for(int k=start;k<std::min(start+2,d.driveCount);++k) {
        auto& drive=d.drives[k]; float y=196.f+(k-start)*21;
        format(buf,L"%d  %ls",drive.index,drive.name);
        label(buf,71,y,11.4f,colors.ink,regular,Left,1,199);
        if(drive.temp>0)format(v,L"%d°C",drive.temp);else copyText(v,L"—");
        label(v,right,y,12.5f,drive.temp>=70?colors.alert:colors.muted,medium,Right);
    }
    line({left,233},{right,233},colors.ink,.75f,.15f);
    label(L"网卡",left,255,13.2f,colors.ink,chinese);
    label(d.network[0]?d.network:L"—",291,255,12.7f,ui->hover==Network?colors.accent:colors.muted,chinese,Right,1,207);
    icon(ArrowRight,305,255,14,colors.faint);
}
} // namespace pulse
