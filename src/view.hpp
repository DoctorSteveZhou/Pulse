#pragma once
#include "platform.hpp"

namespace pulse {
constexpr float panelWidth=330, panelHeight=306, detailHeight=284, miniWidth=330, miniHeight=72;
constexpr float flowYs[]={176,209,242,275};
constexpr float miniControlX=miniWidth-19;
constexpr float margin=15, ballDiameter=56, ballRadius=ballDiameter/2;
constexpr int scales[] = {75,85,100,115,130,150};
constexpr int opacityLevels[] = {60,75,85,95,100};
constexpr int modes[] = {0,10,24};
enum class Page { Main, Mini, Hardware, Options, Ball };
enum BallMetric { CpuUse, RamUse, GpuUse, GpuHeat, SsdHeat, Download, Upload, DiskIn, DiskOut, MetricCount };
constexpr const wchar_t* metricNames[] = {L"CPU 占用",L"内存占用",L"GPU 占用",L"显卡温度",L"SSD 最高温度",L"下载速度",L"上传速度",L"磁盘读取",L"磁盘写入"};
enum Action {
    None, Pin, Fold, More, ClosePage, ShowHardware, ShowOptions, CloseApp, Hide,
    PassClicks, Network, Less, Bigger, ScaleValue, NextDrive, BackToNormal, Dashboard, DiskInfo,
    ToggleBall, AutoFold, MetricBase=20, ThemeBase=30, MotionBase=40, OpacityBase=50, ZoomBase=60, NicBase=100
};
struct Style {
    int theme=0, scale=2, opacity=4, motion=2;
    bool pinned=true;
    bool passthrough=false;
    int metric=CpuUse;
    bool autoFold=true;
};
struct View {
    Data data;
    History history;
    Page page=Page::Main;
    Style style;
    Action hover=None, pressed=None;
    int drivePage=0;
    double level[3]{}, chartMax[FlowCount]{1024,1024,1024,1024};
    double phase=0, time=0, lastTime=0;
    double arrived=0;
    bool stale=false, systemDark=false, canBack=false, compactMode=false;
    bool expanded=false, panelOnLeft=true;
    int former[MeterCount]{-1,-1,-1};
    float change=1;
    double metricSince=-1;
    float previousRing=0,metricEase=1;
    bool dark() const {return style.theme==1 || (style.theme==2 && systemDark);}

    bool mini() const {return page==Page::Mini;}
    bool ball() const {return page==Page::Ball;}
    bool full() const {return page==Page::Main;}
    bool moving() const {return style.motion>0 && (full() || mini() || ball());}
    float width() const {return ball()?ballDiameter:mini()?miniWidth:panelWidth;}
    float height() const {return ball()?ballDiameter:mini()?miniHeight:full()?panelHeight:detailHeight;}
    float cornerRadius() const {return ball()?ballRadius:mini()?30.f:32.f;}
    float zoom() const {return scales[style.scale]*.01f;}
    BYTE alpha() const {return BYTE((opacityLevels[style.opacity]*255+50)/100);}
    float ring() const {
        int m=style.metric;
        auto unit=[](double n){return float(std::clamp(n,0.,1.));};
        float target=0;
        if(stale)return 0;
        if(m<=GpuUse) {
            if(data.percent[m]<0)return 0;
            target=unit(level[m]*.01);
        } else if(m<=SsdHeat) {
            int t=m==GpuHeat?data.gpuTemp:data.ssdTemp;
            if(t<=0)return 0;
            target=unit(t*.01);
        } else {
            int flow=m-Download;
            if(data.speed[flow]<0)return 0;
            target=unit(data.speed[flow]/chartMax[flow]);
            if(style.motion && history.count>1 && history.past(1).v[flow]>=0) {
                float prev=unit(history.past(1).v[flow]/chartMax[flow]);
                target=prev+(target-prev)*unit(phase*2.8);
            }
        }
        return previousRing+(target-previousRing)*metricEase;
    }
    void chooseMetric(int index,double now) {
        int next=(index%MetricCount+MetricCount)%MetricCount;
        if(next==style.metric)return;
        previousRing=ring();
        metricSince=now;
        metricEase=style.motion?0.f:1.f;
        style.metric=next;
    }
    // Let the idle ball sleep between samples. A static temperature or settled
    // ring needs no animation timer.
    bool ballAnimating(double now) const {
        if(!style.motion || stale)return false;
        if(metricEase<1)return true;
        int m=style.metric;
        if(m<=GpuUse)return data.percent[m]>=0 && now-arrived<.65 && std::abs(data.percent[m]-level[m])>.14;
        if(m<=SsdHeat)return false;
        int f=m-Download;
        return now-arrived<.38 && data.speed[f]>=0 && history.count>1 &&
               history.past(1).v[f]>=0 && history.past(1).v[f]!=data.speed[f];
    }
    void accept(const Data& next,double now) {
        if (!next.at || (data.at && next.at<=data.at)) return;
        bool gap=data.at && next.at-data.at > 3*sampleMs;
        if (gap) {
            history = {};
            std::fill_n(chartMax,FlowCount,1024.);
        }
        if(data.chosenNic!=next.chosenNic)chartMax[Down]=chartMax[Up]=1024;
        for(int i=0;i<MeterCount;++i)
            former[i]=gap?-1:int(std::lround(data.percent[i]));
        data=next;
        history.push(data);
        arrived=now;
    }
    void advance(double now) {
        double dt = lastTime>0 ? std::clamp(now-lastTime,0.,.25) : 1./24;
        time=lastTime=now;
        float remaining=style.motion?std::clamp(1.f-float((now-metricSince)/.16),0.f,1.f):0.f;
        metricEase=1.f-remaining*remaining*remaining;
        double elapsed = std::max(0.,now-arrived);
        stale = data.at && elapsed>4;
        change=full() && style.motion==2?float(std::min(1.,elapsed/.185)):1.f;
        phase = moving()? std::clamp(elapsed/(sampleMs*.001),0.,1.) : 1;
        for (int i=0;i<MeterCount;++i) {
            double target = std::max(0.,data.percent[i]);
            level[i] += (target-level[i])*(moving()?1.-std::exp(-dt*7.8):1.);
        }
        for (int k=0;k<FlowCount;++k) {
            double target = std::max(1024.,history.peak(k)*1.11);
            if (!moving() || target>chartMax[k]) chartMax[k]=target;
            else chartMax[k]+=(target-chartMax[k])*(1.-std::exp(-dt*1.8));
        }
    }
    Action hit(float x,float y) const;
    static bool inBall(float x,float y) {
        float dx=x-ballRadius, dy=y-ballRadius;
        return dx*dx+dy*dy<=ballRadius*ballRadius;
    }
};

inline bool inside(float x,float y,float left,float top,float width,float height) {
    return x>=left && x<left+width && y>=top && y<top+height;
}
inline Action View::hit(float x,float y) const {
    if (ball()) return inBall(x,y)?ToggleBall:None;
    if (mini()) {
        if (inside(x,y,miniControlX-15,2,30,34)) return Hide;
        if (inside(x,y,miniControlX-15,36,30,34)) return Fold;
        return None;
    }
    if (full()) {
        if (inside(x,y,289,6,36,36)) return More;
        if (inside(x,y,262,6,27,36)) return Hide;
        if (inside(x,y,11,43,308,109)) return ShowHardware;
        if (inside(x,y,11,flowYs[Down]-16,88,66)) return Network;
        if (inside(x,y,11,flowYs[Read]-16,88,66)) return DiskInfo;
    } else {
        if (canBack && inside(x,y,5,4,48,38)) return ClosePage;
        if (inside(x,y,265,4,60,38)) return Dashboard;
        if (page==Page::Hardware) {
            if (inside(x,y,10,240,310,38)) return Network;
            if (data.driveCount>2 && inside(x,y,10,179,308,61)) return NextDrive;
        } else {
            for (int i=0;i<3;++i) {
                if (inside(x,y,112+67*i,48,67,28)) return Action(ThemeBase+i);
                if (inside(x,y,112+67*i,85,67,28)) return Action(MotionBase+i);
            }
            for(int i=0;i<5;++i)
                if (inside(x,y,112+40*i,122,40,28)) return Action(OpacityBase+i);
            if (inside(x,y,112,159,57,28)) return Less;
            if (inside(x,y,169,159,86,28)) return ScaleValue;
            if (inside(x,y,255,159,58,28)) return Bigger;
            if (inside(x,y,14,192,142,38)) return Pin;
            if (inside(x,y,168,192,148,38)) return PassClicks;
            if (inside(x,y,11,238,78,40)) return ShowHardware;
            if (inside(x,y,90,238,76,40)) return Fold;
            if (inside(x,y,167,238,78,40)) return Hide;
            if (inside(x,y,246,238,73,40)) return CloseApp;
        }
    }
    return None;
}
} // namespace pulse
