// Real, invisible layered HWND. Messages below go only to this test window.
// No desktop mouse or key injection, system tray icon, or user preferences.
#if !defined(PULSE_UI_TEST) || !defined(PULSE_QA)
#error Window tests require the isolated QA build
#endif
#include "../src/main.cpp"
#include <cstdio>

namespace pulse {
int exerciseWindow(HINSTANCE module) {
    Window w;
    int passed=0,failed=0;
    #define EXPECT(c) do { if(c) ++passed; else { ++failed; std::printf("FAIL line %d: %s\n",__LINE__,#c); } } while(0)
    if(!w.init(module)) {
        if(w.hwnd && IsWindow(w.hwnd))DestroyWindow(w.hwnd);
        w.teardown();std::puts("Unable to initialize the native window.");return 1;
    }
    const HWND h=w.hwnd;
    auto pump=[&](unsigned ms) {
        auto until=GetTickCount64()+ms;
        for(;;) {
            MSG m{};
            while(PeekMessageW(&m,h,0,0,PM_REMOVE))DispatchMessageW(&m);
            auto now=GetTickCount64();if(now>=until)break;
            MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(until-now),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }
    };
    auto center=[&](){return POINT{w.pos.x+w.outer.cx/2,w.pos.y+w.outer.cy/2};};
    auto panel=[&](float x,float y) {
        return POINT{w.panelPos.x+LONG(std::lround((x+margin)*w.dock.scale)),
                     w.panelPos.y+LONG(std::lround((y+margin)*w.dock.scale))};
    };
    auto client=[&](POINT p){ScreenToClient(h,&p);return MAKELPARAM(p.x,p.y);};
    auto hit=[&](POINT p) {return SendMessageW(h,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));};
    auto click=[&](POINT p,bool twice=false) {
        SendMessageW(h,twice?WM_LBUTTONDBLCLK:WM_LBUTTONDOWN,MK_LBUTTON,client(p));
        SendMessageW(h,WM_LBUTTONUP,0,client(p));
    };
    auto wheel=[&](int delta,int modifier=0) {
        auto p=center();
        SendMessageW(h,WM_MOUSEWHEEL,MAKEWPARAM(modifier,delta),MAKELPARAM(p.x,p.y));
    };
    auto tray=[&](UINT code=NIN_SELECT){SendMessageW(h,Window::trayMessage,0,MAKELPARAM(code,1));};
    auto key=[&](UINT code){SendMessageW(h,WM_KEYDOWN,code,0);};
    auto same=[](POINT a,POINT b){return a.x==b.x && a.y==b.y;};
    auto collapsed=[&]() {
        RECT r{};GetWindowRect(h,&r);
        return !w.widget.expanded && !w.widget.hidden && !w.composed.buffer() &&
               !w.draw.buffer() && r.left==w.pos.x && r.top==w.pos.y &&
               r.right-r.left==w.outer.cx && r.bottom-r.top==w.outer.cy;
    };
    EXPECT(!IsWindowVisible(h) && !w.prefs.file[0] && w.hasTray && w.shown);
    EXPECT(collapsed());
    EXPECT(hit(center())==HTCLIENT && hit(w.pos)==HTTRANSPARENT);
    EXPECT(w.hit(center())==ToggleBall && w.hit(w.pos)==None);
    for(int i=0;i<70 && (w.v.history.count<2 || w.v.data.percent[Cpu]<0);++i)pump(50);
    EXPECT(w.v.history.count>=2 && w.v.data.memTotal>0 && w.v.data.percent[Cpu]>=0);
    w.invoke(MotionBase);
    EXPECT(!w.interval);
    POINT kept=w.pos;
    click(center());
    EXPECT(w.widget.expanded && w.v.expanded && w.v.full() && w.composed.buffer());
    EXPECT(same(kept,w.pos) && w.hit(center())==ToggleBall);
    EXPECT(hit(panel(150,90))==HTCLIENT && hit(panel(0,0))==HTTRANSPARENT);
    EXPECT(w.hit(panel(303,24))==More && w.hit(panel(276,24))==Hide);
    EXPECT(w.hit(panel(30,50))==ShowHardware && w.hit(panel(65,176))==Network);
    EXPECT(w.hit(panel(67,85))==ShowHardware && w.hit(panel(263,136))==ShowHardware);
    EXPECT(w.hit(panel(46,209))==Network && w.hit(panel(46,242))==DiskInfo);
    click(center(),true);
    EXPECT(collapsed() && same(kept,w.pos));
    wheel(-60);EXPECT(w.v.style.metric==CpuUse);
    wheel(-60);EXPECT(w.v.style.metric==RamUse);
    for(int i=2;i<=MetricCount;++i){wheel(-120);EXPECT(w.v.style.metric==i%MetricCount);}
    wheel(120);EXPECT(w.v.style.metric==DiskOut);
    w.invoke(MetricBase);EXPECT(w.v.style.metric==CpuUse);
    int zoom=w.v.style.scale;POINT oldCenter=center();wheel(120,MK_CONTROL);
    EXPECT(w.v.style.scale==zoom+1 && same(oldCenter,center()));
    wheel(-120,MK_CONTROL);
    EXPECT(w.v.style.scale==zoom && same(oldCenter,center()) && collapsed());
    // Primary, options, details, mini strip, and both visible minimize buttons.
    click(center());click(panel(303,24));
    EXPECT(w.widget.expanded && w.v.page==Page::Options);
    click(panel(211,62));EXPECT(w.v.style.theme==1);
    click(panel(45,257));EXPECT(w.v.page==Page::Hardware && w.v.canBack);
    click(panel(25,23));EXPECT(w.v.page==Page::Options);
    click(panel(295,23));EXPECT(w.v.full());
    click(panel(276,24));EXPECT(w.asleep() && w.widget.hidden && !w.interval && !w.composed.buffer());
    tray();EXPECT(collapsed());
    key('M');EXPECT(w.v.mini() && w.widget.expanded && w.mini);
    EXPECT(w.hit(panel(311,22))==Hide && w.hit(panel(311,50))==Fold);
    click(panel(311,22));EXPECT(w.widget.hidden && w.mini);
    SendMessageW(h,Window::showMessage,0,0);
    EXPECT(collapsed() && w.mini);
    click(center());EXPECT(w.v.mini() && w.widget.expanded);
    click(panel(311,50));EXPECT(w.v.full() && !w.mini);
    key(VK_ESCAPE);EXPECT(collapsed());
    SendMessageW(h,WM_MBUTTONUP,0,client(center()));
    EXPECT(w.widget.hidden && w.asleep() && !w.interval);
    tray(NIN_KEYSELECT);EXPECT(collapsed());
    tray();EXPECT(w.widget.hidden);
    tray();EXPECT(collapsed());
    // The global mouse is never captured. Mimic a drag through client messages.
    POINT dragStart=center(),dest={dragStart.x-w.pixels(120),dragStart.y+w.pixels(85)};
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,client(dragStart));
    SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,client(dest));
    EXPECT(w.drag && !w.widget.expanded && same(center(),dest));
    SendMessageW(h,WM_LBUTTONUP,0,client(dest));
    EXPECT(!w.drag && !w.down && collapsed() && same(center(),dest));
    click(center());
    POINT anchor=panel(180,160),other={anchor.x-w.pixels(145),anchor.y+w.pixels(66)};
    bool initialSide=w.dock.onLeft;
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,client(anchor));
    SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,client(other));
    EXPECT(w.drag && w.widget.expanded && w.dock.onLeft==initialSide && same(panel(180,160),other));
    SendMessageW(h,WM_LBUTTONUP,0,client(other));
    EXPECT(!w.down && w.widget.expanded && w.v.full());
    auto ball=center();POINT farther={ball.x-40,ball.y+30};
    SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,client(ball));
    SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,client(farther));
    EXPECT(w.drag && !w.widget.expanded);
    SendMessageW(h,WM_CAPTURECHANGED,0,0);
    EXPECT(!w.down && !w.drag && collapsed());
    // Exercise both the deferred loss of activation and opt-out.
    click(center());SendMessageW(h,WM_ACTIVATE,WA_INACTIVE,0);pump(1);EXPECT(collapsed());
    click(center());w.invoke(AutoFold);
    SendMessageW(h,WM_ACTIVATE,WA_INACTIVE,0);pump(1);EXPECT(w.widget.expanded);
    w.invoke(AutoFold);
    w.menuOpen=true;SendMessageW(h,WM_ACTIVATE,WA_INACTIVE,0);pump(1);w.menuOpen=false;
    EXPECT(w.widget.expanded);
    w.invoke(PassClicks);
    EXPECT(w.v.style.passthrough && hit(center())==HTTRANSPARENT && (GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_TRANSPARENT));
    tray();EXPECT(!w.v.style.passthrough && hit(center())==HTCLIENT && !w.widget.hidden);
    key(VK_ESCAPE);EXPECT(collapsed());
    key(VK_ESCAPE);EXPECT(w.widget.hidden);
    w.invoke(ShowOptions);EXPECT(!w.widget.hidden && w.widget.expanded && w.v.page==Page::Options);
    key(VK_ESCAPE);EXPECT(w.v.full());key(VK_RETURN);EXPECT(collapsed());
    // Motion can reverse and be interrupted, including while hidden or locked.
    w.invoke(Action(MotionBase+2));
    click(center());pump(42);click(center(),true);pump(21);click(center());pump(240);
    EXPECT(w.widget.expanded && w.widget.slide.value(monotime())==1 && w.interval>0);
    click(center());pump(235);
    EXPECT(collapsed() && w.widget.slide.value(monotime())==0);
    key(VK_SPACE);w.invoke(Hide);
    EXPECT(w.asleep() && !w.interval && !w.draw.buffer() && !w.composed.buffer());
    pump(180);auto paused=w.sensors.read().at;pump(1150);
    EXPECT(w.sensors.read().at==paused && !w.interval);
    tray();pump(510);
    EXPECT(collapsed() && w.sensors.read().at>paused);
    SendMessageW(h,WM_WTSSESSION_CHANGE,WTS_SESSION_LOCK,0);
    EXPECT(w.asleep() && !w.interval);
    SendMessageW(h,WM_WTSSESSION_CHANGE,WTS_SESSION_UNLOCK,0);
    EXPECT(!w.asleep());
    w.invoke(MotionBase);
    auto before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    for(int i=0;i<20;++i){click(center());click(center());}
    auto after=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    EXPECT(after<=before+2 && !w.badDraws && collapsed() && !w.interval);
    EXPECT(!IsWindowVisible(h) && !w.prefs.file[0]);
    std::printf("Layered HWND: %.2fx, %ld px ball, GDI after 20 open/close cycles %lu -> %lu\n",
                w.scale,LONG(std::lround(ballDiameter*w.scale)),before,after);
    SendMessageW(h,WM_CLOSE,0,0);w.teardown();
    EXPECT(!IsWindow(h) && !w.initialized);
    std::printf("Pulse native window: %d checks, %d failures\n",passed+failed,failed);
    return failed?1:0;
}
} // namespace pulse
int main() {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int result=pulse::exerciseWindow(GetModuleHandleW(nullptr));
    CoUninitialize();return result;
}
