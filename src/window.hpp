#pragma once
#include "widget.hpp"
#include "sensors.hpp"
#include <shellapi.h>
#include <shlobj.h>

namespace pulse {
struct Settings {
    wchar_t file[MAX_PATH]{};
    bool placed=false, oldLayout=false;
    POINT position{};
    void load(View& v) {
        #ifdef PULSE_QA
        return;
        #endif
        wchar_t folder[MAX_PATH]{};
        if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,folder)))return;
        if(std::wcslen(folder)>MAX_PATH-42)return;
        format(file,L"%ls\\PulseWidget\\settings.ini",folder);
        restore(v);
    }
    void restore(View& v) {
        if(GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES)return;
        auto get=[&](const wchar_t* key,int def,int low,int high) {
            int value=int(GetPrivateProfileIntW(L"Pulse",key,def,file));
            return value>=low && value<=high?value:def;
        };
        auto& s=v.style;
        s.scale=get(L"Scale",s.scale,0,int(std::size(scales)-1));
        s.theme=get(L"Theme",s.theme,0,2);
        s.motion=get(L"Motion",s.motion,0,2);
        s.opacity=get(L"Opacity",s.opacity,0,int(std::size(opacityLevels)-1));
        s.pinned=get(L"Pinned",s.pinned,0,1)!=0;
        s.metric=get(L"BallMetric",CpuUse,0,MetricCount-1);
        s.autoFold=get(L"AutoFold",1,0,1)!=0;
        oldLayout=get(L"BallLayout",0,0,1)==0;
        if(get(L"Mini",0,0,1))v.page=Page::Mini;
        int x=get(L"X",INT_MIN,-500000,500000), y=get(L"Y",INT_MIN,-500000,500000);
        if(x!=INT_MIN && y!=INT_MIN){position={x,y};placed=true;}
    }
    void save(const View& v,POINT p,bool mini) {
        if(!file[0])return;
        wchar_t folder[MAX_PATH]{};
        copyText(folder,file);
        auto slash=std::wcsrchr(folder,L'\\');
        if(!slash)return;
        *slash=0;
        if(!CreateDirectoryW(folder,nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)return;
        wchar_t text[512]{};
        const auto& s=v.style;
        // One preference block. No hardware identifiers or history.
        format(text,L"Scale=%d|Theme=%d|Motion=%d|Opacity=%d|Pinned=%d|Mini=%d|BallLayout=1|BallMetric=%d|AutoFold=%d|X=%ld|Y=%ld|",
            s.scale,s.theme,s.motion,s.opacity,int(s.pinned),int(mini),s.metric,int(s.autoFold),p.x,p.y);
        for(auto& c:text)if(c==L'|')c=0;
        WritePrivateProfileSectionW(L"Pulse",text,file);
    }
};
class Window {
    static constexpr UINT trayMessage=WM_APP+10,showMessage=WM_APP+11,dismissMessage=WM_APP+12;
    static constexpr UINT_PTR animation=1,delayedClick=2,storeTimer=3,restoreTray=4,staleData=5;
    HWND hwnd{};
    HINSTANCE instance{};
    HICON icon{},smallIcon{};
    HPOWERNOTIFY displayListener{};
    UINT taskbarCreated{};
    Settings prefs;
    Renderer draw,orb;
    Composite composed;
    Dock dock;
    Widget widget;
    View v;
    Sampler sensors;
    POINT pos{},startPos{},dragFrom{};
    POINT panelPos{};
    SIZE outer{};
    uint64_t nic=0;
    float scale=1;
    bool screenOff=false,locked=false,down=false,drag=false,tracking=false,inPresent=false;
    bool dirty=false,mini=false,shown=false,menuOpen=false,inLayout=false,hasTray=false,initialized=false;
    int badDraws=0;
    int interval=0,wheelDelta=0;
    NOTIFYICONDATAW tray{};
    Page from=Page::Main;
    bool asleep() const { return widget.hidden||screenOff||locked; }
    Page primary() const {return mini?Page::Mini:Page::Main;}
    static LRESULT CALLBACK handler(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp);
    LRESULT receive(UINT msg,WPARAM wp,LPARAM lp);
    bool init(HINSTANCE);
    void teardown();
    void saveLater();
    void save();
    void addTray();
    void trayText();
    void pass(bool enable);
    void hide(bool on);
    void resume();
    void updateTimer();
    void awake();
    void switchPage(Page p);
    void expand(bool open,bool animate=true);
    void selectMetric(int index);
    bool onBall(POINT p) const;
    void setLayer();
    void render();
    void arrange(bool initial=false,bool rehome=false,UINT dpi=0);
    void zoom(int index);
    void snap(bool active);
    void move(POINT p);
    void invoke(Action a);
    void popup(POINT point,bool networkOnly=false);
    HMENU networkMenu();
    void hover(POINT p);
    void leave();
    void mouseDown(bool twice,POINT point);
    void mouseUp(POINT point);
    Action hit(POINT p) const;
    bool over(POINT p) const;
    int pixels(float dip) const {return int(std::lround(dip*scale));}
public:
    #ifdef PULSE_UI_TEST
    friend int exerciseWindow(HINSTANCE);
    #endif
    int run(HINSTANCE);
};
} // namespace pulse
