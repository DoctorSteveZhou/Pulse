#include "window.hpp"
#include <shellscalingapi.h>
#include <wtsapi32.h>

namespace pulse {
namespace {
#ifdef PULSE_UI_TEST
constexpr bool testing=true;
#else
constexpr bool testing=false;
#endif
#ifdef PULSE_QA
constexpr auto windowClass=L"Pulse.Widget.Development.7D32D883";
constexpr auto lockName=L"Local\\Pulse.Development.85C9B72D";
constexpr auto caption=L"Pulse Preview";
#else
constexpr auto windowClass=L"Pulse.Widget.7D32D883";
constexpr auto lockName=L"Local\\Pulse.Widget.85C9B72D";
constexpr auto caption=L"Pulse · 硬件悬浮球";
#endif
constexpr GUID displayState{0x6fe69556,0x704a,0x47a0,{0x8f,0x24,0xc2,0x8d,0x93,0x6f,0xda,0x47}};
POINT mouse() { POINT p{}; GetCursorPos(&p); return p; }
RECT work(HMONITOR monitor) {
    MONITORINFO mi{};
    mi.cbSize=sizeof(mi);
    if(GetMonitorInfoW(monitor,&mi))return mi.rcWork;
    RECT r{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&r,0);
    return r;
}
bool darkDesktop() {
    DWORD light=1,bytes=sizeof light;
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&bytes);
    return light==0;
}
UINT getDpi(HMONITOR m) {
    UINT x=96,y=96;
    GetDpiForMonitor(m,MDT_EFFECTIVE_DPI,&x,&y);
    return x;
}
void add(HMENU menu,Action action,const wchar_t* title,bool state=false,bool enabled=true) {
    AppendMenuW(menu,MF_STRING|(state?MF_CHECKED:0)|(enabled?0:MF_GRAYED),UINT_PTR(action),title);
}
void sep(HMENU m){AppendMenuW(m,MF_SEPARATOR,0,nullptr);}
} // namespace

int Window::run(HINSTANCE app) {
    HANDLE unique=CreateMutexW(nullptr,FALSE,lockName);
    if(unique && GetLastError()==ERROR_ALREADY_EXISTS) {
        for(int i=0;i<20;++i) {
            HWND other=FindWindowW(windowClass,nullptr);
            if(other) {PostMessageW(other,showMessage,0,0);break;}
            Sleep(45);
        }
        CloseHandle(unique);
        return 0;
    }
    bool ready=init(app);
    if(ready) {
        MSG m{};
        while(GetMessageW(&m,nullptr,0,0)>0) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    } else {
        MessageBoxW(nullptr,L"无法启动悬浮窗。请确认系统支持 Direct2D 和桌面合成。",caption,MB_OK|MB_ICONERROR);
        if(hwnd && IsWindow(hwnd))DestroyWindow(hwnd);
    }
    teardown();
    if(unique)CloseHandle(unique);
    return ready?0:1;
}
bool Window::init(HINSTANCE app) {
    instance=app;
    v.systemDark=darkDesktop();
    BOOL animationEnabled=TRUE;
    if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animationEnabled,0) && !animationEnabled)
        v.style.motion=0;
    prefs.load(v);
    mini=v.mini();
    v.compactMode=mini;
    if(!orb.initialize() || !draw.initialize())return false;
    WNDCLASSEXW wc{};
    wc.cbSize=sizeof wc;
    wc.style=CS_DBLCLKS;
    wc.lpfnWndProc=handler;
    wc.hInstance=app;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=icon=static_cast<HICON>(LoadImageW(app,MAKEINTRESOURCEW(101),IMAGE_ICON,48,48,0));
    int dim=GetSystemMetrics(SM_CXSMICON);
    wc.hIconSm=smallIcon=static_cast<HICON>(LoadImageW(app,MAKEINTRESOURCEW(101),IMAGE_ICON,dim,dim,0));
    wc.lpszClassName=windowClass;
    if(!RegisterClassExW(&wc))return false;
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    arrange(true);
    #ifdef PULSE_QA
    constexpr DWORD taskStyle=WS_EX_APPWINDOW;
    #else
    constexpr DWORD taskStyle=WS_EX_TOOLWINDOW;
    #endif
    DWORD extended=WS_EX_LAYERED | taskStyle | (v.style.pinned?WS_EX_TOPMOST:0);
    hwnd=CreateWindowExW(extended,windowClass,caption,WS_POPUP,pos.x,pos.y,outer.cx,outer.cy,
                        nullptr,nullptr,app,this);
    if(!hwnd)return false;
    displayListener=RegisterPowerSettingNotification(hwnd,&displayState,DEVICE_NOTIFY_WINDOW_HANDLE);
    WTSRegisterSessionNotification(hwnd,NOTIFY_FOR_THIS_SESSION);
    addTray();
    if(!sensors.start(hwnd))return false;
    initialized=true;
    v.advance(monotime());
    View initial=v;initial.page=Page::Ball;
    if(!orb.draw(initial,scale) || !orb.present(hwnd,pos,v.alpha()))return false;
    shown=true;
    if(!testing){ShowWindow(hwnd,SW_SHOWNOACTIVATE);setLayer();}
    if(prefs.oldLayout)saveLater();
    updateTimer();
    return true;
}
void Window::teardown() {
    sensors.stop();
    if(instance)UnregisterClassW(windowClass,instance);
    if(smallIcon)DestroyIcon(smallIcon);
    if(icon)DestroyIcon(icon);
}
void Window::saveLater() {
    dirty=true;
    SetTimer(hwnd,storeTimer,480,nullptr);
}
void Window::save() {
    KillTimer(hwnd,storeTimer);
    if(dirty) prefs.save(v,pos,mini);
    dirty=false;
}
void Window::addTray() {
    if(testing){hasTray=true;return;}
    tray={}; tray.cbSize=sizeof(tray);
    tray.hWnd=hwnd;tray.uID=1;tray.uCallbackMessage=trayMessage;
    tray.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE|NIF_SHOWTIP;
    tray.hIcon=smallIcon?smallIcon:icon;
    copyText(tray.szTip,L"Pulse · 硬件悬浮球\n单击显示或隐藏，右键打开菜单");
    hasTray=Shell_NotifyIconW(NIM_ADD,&tray);
    if(hasTray) {
        tray.uVersion=NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION,&tray);
        KillTimer(hwnd,restoreTray);
        trayText();
    } else SetTimer(hwnd,restoreTray,6000,nullptr);
}
void Window::trayText() {
    if(testing || !hasTray)return;
    copyText(tray.szTip,v.style.passthrough?L"Pulse · 鼠标穿透中\n单击恢复操作":
        (widget.hidden?L"Pulse · 已暂停\n单击显示悬浮球":L"Pulse · 硬件悬浮球\n单击隐藏，右键打开菜单"));
    tray.uFlags=NIF_TIP|NIF_SHOWTIP;
    Shell_NotifyIconW(NIM_MODIFY,&tray);
}
void Window::pass(bool enable) {
    if(enable && !hasTray) {addTray(); if(!hasTray)return;}
    auto ex=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd,GWL_EXSTYLE,enable?(ex|WS_EX_TRANSPARENT):(ex&~LONG_PTR(WS_EX_TRANSPARENT)));
    v.style.passthrough=enable;
    if(enable && widget.expanded)switchPage(primary());
    trayText(); leave(); render();
}
void Window::hide(bool on) {
    if(on && !hasTray) {addTray();if(!hasTray)return;}
    KillTimer(hwnd,delayedClick);
    widget.show(!on,monotime());
    v.page=primary();
    v.pressed=v.hover=None;
    v.expanded=false;
    if(on) {
        ShowWindow(hwnd,SW_HIDE);
        composed.reset(); draw.discardSurface();
        save();
    } else {
        arrange();render();
        if(!testing){ShowWindow(hwnd,SW_SHOWNOACTIVATE);setLayer();}
    }
    awake();trayText();
}
void Window::resume() {
    if(v.style.passthrough)pass(false);
    if(widget.hidden)hide(false);
    else {arrange();setLayer();render();}
    if(!v.style.pinned)SetWindowPos(hwnd,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
}
void Window::awake() {
    if(!initialized)return;
    sensors.setMode(asleep(),nic);
    if(asleep())KillTimer(hwnd,staleData);
    else SetTimer(hwnd,staleData,4100,nullptr);
    updateTimer();
    if(!asleep())render();
}
void Window::updateTimer() {
    int ms=0;
    if(!asleep() && v.style.motion>0) {
        double now=monotime();
        if(widget.slide.running(now))ms=v.style.motion==2?15:35;
        else if(widget.expanded && v.moving())ms=1000/(v.mini()?std::min(12,modes[v.style.motion]):modes[v.style.motion]);
        else if(!widget.expanded && v.ballAnimating(now))ms=1000/modes[v.style.motion];
    }
    if(ms==interval)return;
    if(interval)KillTimer(hwnd,animation);
    interval=ms;
    if(ms && !SetTimer(hwnd,animation,ms,nullptr))interval=0;
}
void Window::expand(bool open,bool animate) {
    KillTimer(hwnd,delayedClick);
    if(open && widget.hidden)resume();
    if(open && !widget.expanded)v.page=primary();
    widget.change(open,animate && v.style.motion && shown,monotime());
    v.expanded=widget.expanded;
    v.hover=v.pressed=None;
    if(open)arrange();
    render();updateTimer();
}
void Window::switchPage(Page p) {
    KillTimer(hwnd,delayedClick);
    if(!widget.expanded)expand(true);
    if(p==v.page){render();return;}
    from=v.page;
    v.page=p;
    v.canBack=p==Page::Hardware && from==Page::Options;
    v.pressed=v.hover=None;
    v.drivePage=0;
    if(!testing)SetCursor(LoadCursorW(nullptr,IDC_ARROW));
    arrange();updateTimer();render();
}
void Window::selectMetric(int index) {
    v.chooseMetric(index,monotime());
    saveLater();render();
}
void Window::setLayer() {
    SetWindowPos(hwnd,v.style.pinned?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
                 SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE);
}
void Window::render() {
    if(!shown || asleep() || inLayout || inPresent)return;
    inPresent=true;
    double now=monotime();
    v.advance(now);
    float open=widget.slide.value(now);
    bool showingPanel=open>.001f || widget.expanded;
    if(!showingPanel) {
        composed.reset();
        if(draw.size().cx)draw.discardSurface();
        v.page=primary();
    }
    View badge=v;
    badge.page=Page::Ball;
    badge.panelOnLeft=dock.onLeft;
    bool ok=orb.draw(badge,scale);
    if(ok && showingPanel) {
        panelPos=dock.animated(open,dock.scale);
        ok=draw.draw(v,dock.scale) && composed.assemble(orb,pos,draw,dock,open,dock.scale)
           && composed.present(hwnd,v.alpha());
    } else if(ok)ok=orb.present(hwnd,pos,v.alpha());
    inPresent=false;
    if(!ok) {
        if(++badDraws>=3) PostMessageW(hwnd,WM_CLOSE,0,0);
    } else badDraws=0;
    updateTimer();
}
void Window::arrange(bool initial,bool rehome,UINT dpi) {
    if(inLayout)return;
    inLayout=true;
    if(initial && prefs.placed)pos=prefs.position;
    bool home=rehome || (initial && !prefs.placed);
    POINT center={pos.x+outer.cx/2,pos.y+outer.cy/2};
    HMONITOR mon=MonitorFromPoint(home?POINT{0,0}:center,MONITOR_DEFAULTTONEAREST);
    RECT r=work(mon);
    UINT resolution=dpi?dpi:getDpi(mon);
    scale=fittedScale(v,r,resolution);
    SIZE next=ballSize(scale);
    if(home) {
        pos={r.right-next.cx-pixels(2),r.top+pixels(32)};
    } else if(initial && prefs.placed && prefs.oldLayout) {
        // Keep a centred 1.0 card centred. Preserve the edge for docked cards.
        // Use the original 1.0 card footprint for migration, independent of
        // the size of the new gauges and two-row mini strip.
        SIZE previous{LONG(std::lround(((v.mini()?304.f:330.f)+2*margin)*scale)),
                      LONG(std::lround(((v.mini()?72.f:284.f)+2*margin)*scale))};
        auto migrate=[&](LONG z,LONG a,LONG b,LONG extent,LONG ball) {
            if(z-a<=pixels(24))return z;
            if(b-z-extent<=pixels(24))return z+extent-ball;
            return z+(extent-ball)/2;
        };
        pos={migrate(pos.x,r.left,r.right,previous.cx,next.cx),
             migrate(pos.y,r.top,r.bottom,previous.cy,next.cy)};
    } else if(!initial) {
        pos={center.x-next.cx/2,center.y-next.cy/2};
    }
    outer=next;
    pos=snapBall(pos,outer,r,scale,false);
    int prefer=widget.expanded && composed.buffer()?(dock.onLeft?-1:1):0;
    dock=beside(pos,v,r,scale,prefer);
    panelPos=dock.panel;
    inLayout=false;
}
void Window::zoom(int index) {
    v.style.scale=std::clamp(index,0,int(std::size(scales)-1));
    arrange();render();saveLater();
}
void Window::snap(bool active) {
    POINT center={pos.x+outer.cx/2,pos.y+outer.cy/2};
    RECT r=work(MonitorFromPoint(center,MONITOR_DEFAULTTONEAREST));
    pos=snapBall(pos,outer,r,scale,active);
}
void Window::move(POINT p) {
    POINT last=pos;
    pos={startPos.x+p.x-dragFrom.x,startPos.y+p.y-dragFrom.y};
    POINT origin=pos;
    if(widget.expanded) {
        // Move both surfaces as one. Choose a new side/DPI only on release,
        // so crossing the screen centre cannot flip the card under the pointer.
        dock.panel.x+=pos.x-last.x;dock.panel.y+=pos.y-last.y;
        panelPos.x+=pos.x-last.x;panelPos.y+=pos.y-last.y;
        origin=dock.origin(pos);
    }
    SetWindowPos(hwnd,nullptr,origin.x,origin.y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
}

HMENU Window::networkMenu() {
    HMENU m=CreatePopupMenu();
    add(m,NicBase,L"自动选择（优先物理网卡）",nic==0);
    if(v.data.nicCount>0)sep(m);
    for(int i=0;i<v.data.nicCount;++i) {
        auto& n=v.data.nics[i];
        wchar_t title[128]{},safe[116]{};
        int j=0;
        for(auto c:n.name) {
            if(!c)break;
            if(c==L'&')safe[j++]=c;
            safe[j++]=c;
        }
        format(title,n.physical?L"%ls   ·   物理":L"%ls",safe);
        add(m,Action(NicBase+1+i),title,n.id==nic);
    }
    return m;
}
void Window::popup(POINT p,bool networkOnly) {
    if(menuOpen)return;
    KillTimer(hwnd,delayedClick);
    auto& s=v.style;
    uint64_t ids[nicLimit+1]{};
    for(int i=0;i<v.data.nicCount;++i)ids[i+1]=v.data.nics[i].id;
    HMENU menu=networkOnly?networkMenu():CreatePopupMenu();
    if(!menu)return;
    if(!networkOnly) {
        add(menu,ToggleBall,widget.expanded?L"收起面板":L"展开面板");
        add(menu,Hide,widget.hidden?L"显示悬浮球":L"隐藏到托盘");
        HMENU metrics=CreatePopupMenu();
        for(int i=0;i<MetricCount;++i) {
            if(i==3 || i==5)sep(metrics);
            add(metrics,Action(MetricBase+i),metricNames[i],s.metric==i);
        }
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(metrics),L"球面读数\t滚轮");
        add(menu,Fold,mini?L"展开为标准面板":L"展开为迷你条");
        add(menu,AutoFold,L"点击外部自动收起",s.autoFold);
        add(menu,ShowHardware,L"硬件详情");
        add(menu,ShowOptions,L"外观与控制");
        sep(menu);
        add(menu,Pin,L"始终置顶",s.pinned);
        add(menu,PassClicks,L"鼠标穿透（单击托盘图标恢复）",s.passthrough);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(networkMenu()),L"网卡");
        HMENU sizes=CreatePopupMenu();
        for(size_t i=0;i<std::size(scales);++i) {
            wchar_t name[24]{};
            format(name,L"%d%%",scales[i]);
            add(sizes,Action(ZoomBase+i),name,s.scale==int(i));
        }
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(sizes),L"窗口大小\tCtrl + 滚轮");
        sep(menu);
        add(menu,BackToNormal,L"恢复默认布局");
        add(menu,CloseApp,L"退出 Pulse");
    }
    menuOpen=true;
    SetForegroundWindow(hwnd);
    UINT selected=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,p.x,p.y,0,hwnd,nullptr);
    PostMessageW(hwnd,WM_NULL,0,0);
    DestroyMenu(menu);
    menuOpen=false;
    if(selected>=NicBase && selected<=NicBase+nicLimit) {
        nic=ids[selected-NicBase];
        sensors.setMode(asleep(),nic);
    } else if(selected)invoke(Action(selected));
}
void Window::invoke(Action a) {
    KillTimer(hwnd,delayedClick);
    auto& s=v.style;
    if(a>=MetricBase && a<MetricBase+int(MetricCount)){selectMetric(a-MetricBase);return;}
    if(a>=ThemeBase && a<ThemeBase+3)s.theme=a-ThemeBase;
    else if(a>=MotionBase && a<MotionBase+3) {
        s.motion=a-MotionBase;
        if(!s.motion)widget.change(widget.expanded,false,monotime());
        updateTimer();
    }
    else if(a>=OpacityBase && a<OpacityBase+int(std::size(opacityLevels)))s.opacity=a-OpacityBase;
    else if(a>=ZoomBase && a<ZoomBase+int(std::size(scales))) {zoom(a-ZoomBase);return;}
    else switch(a) {
        case ToggleBall:
            if(widget.hidden || s.passthrough)resume();
            expand(!widget.expanded);return;
        case AutoFold:s.autoFold=!s.autoFold;break;
        case Pin: s.pinned=!s.pinned;setLayer();break;
        case Fold:
            if(widget.hidden || s.passthrough)resume();
            mini=!mini;v.compactMode=mini;switchPage(primary());break;
        case Dashboard:switchPage(primary());return;
        case More:case ShowOptions:case ShowHardware:case DiskInfo:
            if(widget.hidden || s.passthrough)resume();
            switchPage(a==ShowHardware || a==DiskInfo ? Page::Hardware:Page::Options);return;
        case ClosePage:
            if(v.page==Page::Hardware && from==Page::Options)switchPage(Page::Options);
            else switchPage(primary());
            return;
        case CloseApp: PostMessageW(hwnd,WM_CLOSE,0,0);return;
        case Hide:
            if(s.passthrough)pass(false);
            hide(!widget.hidden);return;
        case PassClicks:
            if(widget.hidden)resume();
            pass(!s.passthrough);return;
        case Network: popup(mouse(),true);return;
        case NextDrive:
            if(++v.drivePage*2>=v.data.driveCount)v.drivePage=0;
            render();return;
        case Less:zoom(s.scale-1);return;
        case Bigger:zoom(s.scale+1);return;
        case ScaleValue:zoom(2);return;
        case BackToNormal:
            if(widget.hidden || s.passthrough)resume();
            mini=false;v.compactMode=false;nic=0;s={};v.page=Page::Main;v.hover=v.pressed=None;
            widget.change(false,false,monotime());v.expanded=false;
            arrange(false,true);
            setLayer();awake();break;
        default:return;
    }
    saveLater();render();
}
bool Window::onBall(POINT p) const {
    return View::inBall((p.x-pos.x)/scale-margin,(p.y-pos.y)/scale-margin);
}
bool Window::over(POINT p) const {
    if(onBall(p))return true;
    if(!widget.expanded)return false;
    float x=(p.x-panelPos.x)/dock.scale-margin,y=(p.y-panelPos.y)/dock.scale-margin;
    float r=v.cornerRadius();
    float dx=std::max(0.f,std::abs(x-v.width()/2)-v.width()/2+r);
    float dy=std::max(0.f,std::abs(y-v.height()/2)-v.height()/2+r);
    return std::pow(dx/r,2.38f)+std::pow(dy/r,2.38f)<=1.f;
}
Action Window::hit(POINT p) const {
    if(onBall(p))return ToggleBall;
    if(!widget.expanded || !over(p))return None;
    return v.hit((p.x-panelPos.x)/dock.scale-margin,(p.y-panelPos.y)/dock.scale-margin);
}
void Window::hover(POINT p) {
    if(down) {
        if(!drag && (std::abs(p.x-dragFrom.x)>GetSystemMetrics(SM_CXDRAG) ||
            std::abs(p.y-dragFrom.y)>GetSystemMetrics(SM_CYDRAG))) {
            drag=true;
            if(v.pressed==ToggleBall || !widget.expanded)expand(false,false);
            v.hover=v.pressed=None;
            KillTimer(hwnd,delayedClick);
            if(!testing)SetCursor(LoadCursorW(nullptr,IDC_SIZEALL));
            render();
        }
        if(drag){move(p);return;}
    }
    Action a=hit(p);
    if(a!=v.hover) {v.hover=a;render();}
    if(!testing)SetCursor(LoadCursorW(nullptr,a!=None?IDC_HAND:IDC_ARROW));
    if(!testing && !tracking) {
        TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,hwnd,0};
        tracking=TrackMouseEvent(&t);
    }
}
void Window::leave() {
    tracking=false;
    if(v.hover!=None){v.hover=None;render();}
}
void Window::mouseDown(bool twice,POINT p) {
    KillTimer(hwnd,delayedClick);
    Action a=hit(p);
    if(twice && widget.expanded && (v.full() || v.mini()) && (a==ShowHardware || a==DiskInfo || a==None)) {
        invoke(Fold);return;
    }
    if(twice && a!=Bigger && a!=Less && a!=ToggleBall)return;
    startPos=pos; dragFrom=p;
    if(!testing)SetCapture(hwnd);
    down=true;drag=false;v.pressed=a;
    if(a!=None)render();
}
void Window::mouseUp(POINT p) {
    if(!down)return;
    Action prev=v.pressed;
    bool moved=drag;
    down=drag=false;
    v.pressed=None;
    if(!testing)ReleaseCapture();
    if(moved) {
        snap(true);arrange();saveLater();
        render();
    } else if(prev!=None && prev==hit(p)) {
        if((prev==ShowHardware || prev==DiskInfo) && v.full()) {
            SetTimer(hwnd,delayedClick,GetDoubleClickTime(),nullptr);
            render();
        } else invoke(prev);
    } else render();
    if(!asleep() && !v.style.passthrough && over(p))hover(p);
}

LRESULT CALLBACK Window::handler(HWND win,UINT msg,WPARAM wp,LPARAM lp) {
    auto* self=reinterpret_cast<Window*>(GetWindowLongPtrW(win,GWLP_USERDATA));
    if(msg==WM_NCCREATE) {
        self=static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->hwnd=win;
        SetWindowLongPtrW(win,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
    }
    return self?self->receive(msg,wp,lp):DefWindowProcW(win,msg,wp,lp);
}
LRESULT Window::receive(UINT msg,WPARAM wp,LPARAM lp) {
    if(taskbarCreated && msg==taskbarCreated) {addTray();return 0;}
    auto point=[&](){
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd,&p);
        return p;
    };
    switch(msg) {
        case WM_NCHITTEST:
            if(!initialized)return HTCLIENT;
            return !v.style.passthrough && over({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})?HTCLIENT:HTTRANSPARENT;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:ValidateRect(hwnd,nullptr);return 0;
        case WM_MOUSEMOVE:hover(point());return 0;
        case WM_MOUSELEAVE:leave();return 0;
        case WM_LBUTTONDOWN:mouseDown(false,point());return 0;
        case WM_LBUTTONDBLCLK:mouseDown(true,point());return 0;
        case WM_LBUTTONUP:mouseUp(point());return 0;
        case WM_MBUTTONUP:if(!down && !widget.hidden)invoke(Hide);return 0;
        case WM_ACTIVATE:
            if(LOWORD(wp)==WA_INACTIVE && widget.expanded && !menuOpen && !down)
                PostMessageW(hwnd,dismissMessage,0,0);
            break;
        case dismissMessage:
            if(widget.expanded && !down && !menuOpen && v.style.autoFold && !v.style.passthrough
               && GetForegroundWindow()!=hwnd)expand(false);
            return 0;
        case WM_CAPTURECHANGED:
            if(down) {
                if(drag){snap(false);arrange();saveLater();}
                down=drag=false;v.pressed=None;render();
            }
            return 0;
        case WM_MOUSEWHEEL:{
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if(!over(p))return 0;
            wheelDelta+=GET_WHEEL_DELTA_WPARAM(wp);
            int steps=wheelDelta/WHEEL_DELTA;
            wheelDelta%=WHEEL_DELTA;
            if(steps && GET_KEYSTATE_WPARAM(wp)&MK_CONTROL)zoom(v.style.scale+steps);
            else if(steps && onBall(p) && !widget.expanded)selectMetric(v.style.metric-steps);
            return 0;
        }
        case WM_CONTEXTMENU:
            if(!down)popup(lp==-1?mouse():POINT{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
            return 0;
        case WM_KEYDOWN:
            if(wp==VK_ESCAPE) {
                if(!widget.expanded)invoke(Hide);
                else if(v.full() || v.mini())expand(false);
                else invoke(ClosePage);
            }
            else if(wp==VK_RETURN || wp==VK_SPACE)invoke(ToggleBall);
            else if(wp=='M')invoke(Fold);
            else if(wp=='I')invoke(ShowHardware);
            else if(wp=='P')invoke(Pin);
            else if(wp=='O')invoke(ShowOptions);
            else if(wp==VK_ADD || wp==VK_OEM_PLUS)invoke(Bigger);
            else if(wp==VK_SUBTRACT || wp==VK_OEM_MINUS)invoke(Less);
            return 0;
        case WM_TIMER:
            if(wp==animation)render();
            else if(wp==staleData){KillTimer(hwnd,staleData);if(!asleep())render();}
            else if(wp==delayedClick){KillTimer(hwnd,wp); if(widget.expanded && v.full() && !widget.hidden)invoke(ShowHardware);}
            else if(wp==storeTimer)save();
            else if(wp==restoreTray)addTray();
            return 0;
        case Sampler::changed:
            if(!asleep()) {
                double now=monotime();
                if(!widget.expanded && now-v.lastTime>.1)v.lastTime=now-.012;
                v.accept(sensors.read(),now);
                SetTimer(hwnd,staleData,4100,nullptr);
                if(!interval || !widget.expanded || !v.moving())render();
            }
            return 0;
        case showMessage:resume();return 0;
        case trayMessage:
            if(LOWORD(lp)==NIN_SELECT || LOWORD(lp)==NIN_KEYSELECT) {
                if(widget.hidden || v.style.passthrough)resume();else hide(true);
            } else if(LOWORD(lp)==WM_CONTEXTMENU)
                popup({GET_X_LPARAM(wp),GET_Y_LPARAM(wp)});
            return 0;
        case WM_DPICHANGED:
            if(shown && !inLayout && !inPresent && !drag) {
                arrange(false,false,LOWORD(wp));render();
            }
            return 0;
        case WM_DISPLAYCHANGE:case WM_SETTINGCHANGE:
            v.systemDark=darkDesktop();
            if(shown && !drag && !inLayout){arrange();render();}
            break;
        case WM_WTSSESSION_CHANGE:
            if(wp==WTS_SESSION_LOCK || wp==WTS_SESSION_UNLOCK) {
                locked=wp==WTS_SESSION_LOCK;
                awake();
            }
            return 0;
        case WM_POWERBROADCAST:
            if(wp==PBT_POWERSETTINGCHANGE && lp) {
                auto p=reinterpret_cast<const POWERBROADCAST_SETTING*>(lp);
                if(IsEqualGUID(p->PowerSetting,displayState) && p->DataLength>=1) {
                    screenOff=!p->Data[0]; awake();
                }
            } else if(wp==PBT_APMSUSPEND || wp==PBT_APMRESUMEAUTOMATIC || wp==PBT_APMRESUMESUSPEND) {
                screenOff=wp==PBT_APMSUSPEND;awake();
            }
            return TRUE;
        case WM_QUERYENDSESSION:save();return TRUE;
        case WM_CLOSE:DestroyWindow(hwnd);return 0;
        case WM_DESTROY:
            shown=initialized=false;
            save();
            if(!testing && hasTray)Shell_NotifyIconW(NIM_DELETE,&tray);
            if(displayListener)UnregisterPowerSettingNotification(displayListener);
            WTSUnRegisterSessionNotification(hwnd);
            PostQuitMessage(0);return 0;
        default:break;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
// Optional build/health check. Run the exact sampler and the same drawing path
// without opening a desktop window, registering a tray icon, or writing settings.
int check() {
    Renderer renderer,card;
    Composite combined;
    View v;
    Sampler sensors;
    if(!renderer.initialize() || !card.initialize())return 2;
    if(!sensors.start(nullptr)) {sensors.stop();return 3;}
    int result=0;
    const double begin=monotime();
    double next=begin;
    v.page=Page::Ball;
    for(int frame=0;frame<24*14;++frame) {
        double now=monotime();
        v.accept(sensors.read(),now);
        v.advance(now);
        if(!renderer.draw(v,1.5f)){result=4;break;}
        next+=1./24;
        double wait=next-monotime();
        if(wait>0)Sleep(DWORD(std::ceil(wait*1000)));
        else if(wait<-.1)next=monotime();
    }
    if(!result && (v.history.count<2 || v.data.memTotal<=0 || v.data.percent[Cpu]<0)) result=5;
    if(!result)for(int mode=0;mode<8;++mode) {
        v.style.theme=mode/4;
        v.expanded=true;
        View panel=v;panel.page=Page(mode%4);
        POINT at{1080,330};
        Dock dock=beside(at,panel,{0,0,1280,720},1.5f);
        if(!renderer.draw(v,1.5f) || !card.draw(panel,dock.scale) ||
            !combined.assemble(renderer,at,card,dock,1.f,dock.scale)){result=6;break;}
    }
    sensors.stop();
    return result;
}
} // namespace pulse

#ifndef PULSE_UI_TEST
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_USER_DIRS);
    HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int status;
    {
        pulse::Window app;
        status=args && !std::wcscmp(args,L"--check") ? pulse::check() : app.run(instance);
    }
    if(SUCCEEDED(hr))CoUninitialize();
    return status;
}
#endif
