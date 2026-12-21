#pragma once
#include "renderer.hpp"
#include <cstring>

namespace pulse {
// The stored location is always the top left of the ball surface, including its
// transparent shadow. Opening the panel must never move that reference point.
inline SIZE ballSize(float scale) {
    auto size=LONG(std::lround((ballDiameter+2*margin)*scale));
    return {size,size};
}
inline POINT constrain(POINT p,SIZE size,RECT work,LONG inset=0) {
    auto axis=[&](LONG z,LONG a,LONG b,LONG extent){
        return std::clamp(z,a-inset,std::max(a-inset,b-extent+inset));
    };
    return {axis(p.x,work.left,work.right,size.cx),axis(p.y,work.top,work.bottom,size.cy)};
}
inline POINT snapBall(POINT p,SIZE size,RECT work,float sc,bool snap) {
    LONG inset=LONG(std::lround((margin-4.f)*sc)),band=snap?LONG(std::lround(10*sc)):0;
    auto q=constrain(p,size,work,inset);
    if(q.x<=work.left-inset+band) q.x=work.left-inset;
    if(q.x>=work.right-size.cx+inset-band) q.x=work.right-size.cx+inset;
    if(q.y<=work.top-inset+band) q.y=work.top-inset;
    if(q.y>=work.bottom-size.cy+inset-band) q.y=work.bottom-size.cy+inset;
    return q;
}
struct Dock {
    POINT panel{};
    bool onLeft=false;
    float scale=1;
    POINT origin(POINT orb) const {
        return {std::min(orb.x,panel.x-(onLeft?LONG(std::ceil(scale)):0)),std::min(orb.y,panel.y)};
    }
    POINT animated(float amount,float sc) const {
        // Slight overshoot on the way out, with the ball fixed in place.
        float offset=(1-amount)*(9.f-17.f*amount);
        return {panel.x+LONG(std::lround((onLeft?1:-1)*sc*offset)),panel.y};
    }
};
inline Dock beside(POINT orb,const View& v,RECT work,float sc,int prefer=0) {
    SIZE size=ballSize(sc);
    LONG cx=orb.x+size.cx/2,cy=orb.y+size.cy/2;
    LONG roomL=cx-work.left, roomR=work.right-cx;
    // Keep the ball stationary. A small or portrait monitor may need a narrower
    // card when the ball is near the middle. Shrink only the card, if necessary.
    float need=(ballRadius+9+v.width()+4)*sc+1;
    bool left=(roomL>=roomR);
    if(prefer<0 && roomL>=need)left=true;
    if(prefer>0 && roomR>=need)left=false;
    float available=(left?roomL:roomR)-(ballRadius+9)*sc-1;
    float cardScale=std::min(sc,std::max(.125f,available/(v.width()+4)));
    SIZE card=Renderer::measure(v,cardScale);
    LONG gap=LONG(std::lround((ballRadius+9)*sc-margin*cardScale));
    POINT p{left?cx-gap-card.cx:cx+gap,cy-card.cy/2};
    return {constrain(p,card,work,LONG(std::lround((margin-4)*cardScale))),left,cardScale};
}
inline float fittedScale(const View& v,RECT work,UINT dpi) {
    // At very high DPI, leave enough room for both the card and the fixed ball.
    float maxWidth=std::max(v.width(),panelWidth)+ballDiameter+9.f+2*margin;
    float fit=std::min((work.right-work.left)/maxWidth,(work.bottom-work.top)/(panelHeight+2*margin));
    return std::max(.25f,std::min(dpi/96.f*v.zoom(),fit));
}
struct Slide {
    float start=0,goal=0;
    double begin=0;
    static constexpr double duration=.175;
    float value(double now) const {
        if(start==goal)return goal;
        float t=std::clamp(float((now-begin)/duration),0.f,1.f);
        if(t>=1.f)return goal;
        float ease=1-(1-t)*(1-t)*(1-t);
        return start+(goal-start)*ease;
    }
    void set(bool expanded,bool animate,double now) {
        float next=expanded?1.f:0.f;
        start=animate?value(now):next;
        goal=next; begin=now;
    }
    bool running(double now) const {return start!=goal && now-begin<duration;}
};
struct Widget {
    // Hidden and collapsed have different power behavior. Collapse keeps sampling.
    bool hidden=false;
    bool expanded=false;
    Slide slide;
    void change(bool open,bool animate,double now) {
        expanded=open && !hidden;
        slide.set(expanded,animate && !hidden,now);
    }
    void show(bool on,double now) {
        hidden=!on;
        change(false,false,now);
    }
};

// One layered window, even while open. Transparent space around the two visual
// surfaces does not receive clicks. The larger surface only exists while needed.
class Composite {
    HDC memory{};
    HBITMAP image{},old{};
    DWORD* bits{};
    SIZE size_{};
    POINT origin_{};
    void layer(const Renderer& source,POINT at,BYTE alpha) {
        SIZE s=source.size();
        for(int y=0;y<s.cy;++y) {
            const DWORD* src=source.buffer()+y*s.cx;
            DWORD* dst=bits+(y+at.y-origin_.y)*size_.cx+at.x-origin_.x;
            if(alpha==255) {
                std::memcpy(dst,src,s.cx*sizeof(DWORD));
            } else {
                for(int x=0;x<s.cx;++x) {
                    DWORD p=src[x];
                    DWORD a=(((p>>8)&0xff00ffu)*alpha+0x800080u)&0xff00ff00u;
                    DWORD b=(((p&0xff00ffu)*alpha+0x800080u)>>8)&0xff00ffu;
                    dst[x]=a|b;
                }
            }
        }
    }
    void overlay(const Renderer& source,POINT at) {
        SIZE s=source.size();
        for(int y=0;y<s.cy;++y) {
            const DWORD* src=source.buffer()+y*s.cx;
            DWORD* dst=bits+(y+at.y-origin_.y)*size_.cx+at.x-origin_.x;
            for(int x=0;x<s.cx;++x) {
                DWORD p=src[x],bg=dst[x],op=p>>24;
                if(!op)continue;
                if(op==255 || !bg){dst[x]=p;continue;}
                auto channel=[&](int shift)->DWORD{
                    DWORD fade=(((bg>>shift)&255)*(255-op)+127)/255;
                    return std::min(255ul,((p>>shift)&255)+fade);
                };
                dst[x]=channel(0)|(channel(8)<<8)|(channel(16)<<16)|(channel(24)<<24);
            }
        }
    }
    bool allocate(SIZE s) {
        if(bits && size_.cx==s.cx && size_.cy==s.cy)return true;
        reset();
        if(s.cx<=0 || s.cy<=0 || s.cx>8192 || s.cy>8192)return false;
        memory=CreateCompatibleDC(nullptr);
        if(!memory)return false;
        BITMAPINFO b{};b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        b.bmiHeader.biWidth=s.cx;b.bmiHeader.biHeight=-s.cy;
        b.bmiHeader.biPlanes=1;b.bmiHeader.biBitCount=32;
        image=CreateDIBSection(memory,&b,DIB_RGB_COLORS,reinterpret_cast<void**>(&bits),nullptr,0);
        if(!memory || !image || !bits){reset();return false;}
        old=static_cast<HBITMAP>(SelectObject(memory,image));
        size_=s;
        return true;
    }
public:
    Composite()=default;
    Composite(const Composite&)=delete;
    Composite& operator=(const Composite&)=delete;
    ~Composite(){reset();}
    void reset() {
        if(memory && old)SelectObject(memory,old);
        if(image)DeleteObject(image);
        if(memory)DeleteDC(memory);
        memory=nullptr;old=image=nullptr;bits=nullptr;size_={};
    }
    bool assemble(const Renderer& orb,POINT at,const Renderer& card,Dock dock,float open,float sc) {
        SIZE a=orb.size(),b=card.size();
        // Allocate for the entire travel, so animation never reallocates the DIB.
        POINT label=dock.panel;
        // The easing curve peaks just under one logical pixel past rest.
        LONG extra=LONG(std::ceil(sc));
        origin_=dock.origin(at);
        SIZE bounds{std::max(at.x+a.cx,label.x+b.cx+(dock.onLeft?0:extra))-origin_.x,
                    std::max(at.y+a.cy,label.y+b.cy)-origin_.y};
        if(!allocate(bounds))return false;
        std::memset(bits,0,size_t(bounds.cx)*bounds.cy*4);
        auto p=dock.animated(open,sc);
        p=constrain(p,b,{origin_.x,origin_.y,origin_.x+bounds.cx,origin_.y+bounds.cy});
        if(open>0)layer(card,p,BYTE(std::lround(std::clamp(open,0.f,1.f)*255)));
        overlay(orb,at);
        return true;
    }
    bool present(HWND hwnd,BYTE alpha) {
        POINT src{};BLENDFUNCTION blend{AC_SRC_OVER,0,alpha,AC_SRC_ALPHA};
        return UpdateLayeredWindow(hwnd,nullptr,&origin_,&size_,memory,&src,0,&blend,ULW_ALPHA);
    }
    POINT origin() const {return origin_;}
    const DWORD* buffer()const{return bits;}
    SIZE size()const{return size_;}
};
} // namespace pulse
