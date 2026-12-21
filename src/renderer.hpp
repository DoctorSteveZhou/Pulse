#pragma once
#include "view.hpp"
#include <d2d1.h>
#include <dwrite.h>
namespace pulse {
struct Palette {
    DWORD top,bottom,ink,muted,faint,accent,alternate,track,control,selection,alert;
};
class Renderer {
    using Point = D2D1_POINT_2F;
    using Rect = D2D1_RECT_F;
    using Color = DWORD;
    using Brush = ID2D1Brush;
    ID2D1Factory* factory{};
    IDWriteFactory* fonts{};
    ID2D1DCRenderTarget* dc{};
    ID2D1SolidColorBrush* paint{};
    ID2D1StrokeStyle* rounded{};
    ID2D1Bitmap* base{};
    ID2D1LinearGradientBrush* areaBrush[4]{};
    ID2D1LinearGradientBrush* ringBrush[MeterCount]{};
    struct TextEntry {
        IDWriteTextLayout* layout{};
        float width=0, height=0, size=0;
        int typography=0;
        unsigned age=0;
        wchar_t value[128]{};
    };
    struct FontEntry {
        IDWriteTextFormat* fmt{};
        int type=0;
        float px=0;
    };
    FontEntry formats[64]{};
    TextEntry texts[96]{};
    unsigned clock=0;
    HDC memory{};
    HBITMAP dib{}, old{};
    DWORD* pixels{};
    int w=0,h=0;
    float scale=0, ww=0,hh=0;
    int theme=-1;
    Page page=Page::Main;
    Palette colors{};
    const View* ui{};
    static constexpr int regular=0, medium=1, bold=2, numeric=3, smallNumeric=4, chinese=5, chineseStrong=6;
    enum Align { Left, Center, Right };
    enum Icon { ArrowUp, ArrowDown, DiskRead, DiskWrite, NetworkIcon, ExpandIcon,
        OptionsIcon, ArrowLeft, ArrowRight, Minus, Plus };
    void reset();
    bool prepare(const View&,float sc);
    bool background();
    void baseDetails();
    void start(float magnification=1);
    bool finish();
    Brush* pen(Color c,float alpha=1);
    ID2D1LinearGradientBrush* gradient(Point a,Point b,Color c1,Color c2,float o1=1,float o2=1);
    void line(Point a,Point b,Color c,float width=1,float opacity=1,bool round=true);
    void path(const Point* pts,int n,Color c,float width,float opacity=1,bool close=false,bool fill=false);
    void disk(float x,float y,float r,Color c,float opacity=1);
    void circle(float x,float y,float r,Color c,float weight,float opacity=1);
    void box(float x,float y,float w,float h,float radius,Color c,float opacity=1,bool border=false);
    void icon(Icon which,float x,float y,float size,Color c,float opacity=1);
    TextEntry& layout(const wchar_t* s,float size,int typography);
    float widthOf(const wchar_t* s,float size,int typography);
    float label(const wchar_t* s,float x,float y,float size,Color c,int typography=medium,Align align=Left,float opacity=1,float maxWidth=0);
    void meter(int i);
    Color meterColor(int i) const;
    void chart(int group);
    void curve(int series,float x,float y,float width,float height);
    void throughput(int flow,float x,float y);
    void header();
    void panel();
    void ball();
    void progressRing(float x,float y,float r,float progress,Color color,float width,int meterIndex=-1);
    void mini();
    void hardware();
    void options();
    void segment(Action a,const wchar_t* name,float x,float y,float w,bool on);
    void link(Action a,const wchar_t* name,float x,float y,bool danger=false);
public:
    Renderer()=default;
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    ~Renderer();
    bool initialize();
    void discardSurface(){reset();}
    bool draw(const View&,float sc);
    bool present(HWND hwnd,POINT destination,BYTE alpha=255);
    const DWORD* buffer() const {return pixels;}
    SIZE size() const {return {w,h};}
    static SIZE measure(const View& v,float s) {
        return {LONG(std::lround((v.width()+margin*2)*s)),LONG(std::lround((v.height()+margin*2)*s))};
    }
};
} // namespace pulse
