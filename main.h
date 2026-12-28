constexpr UINT CALLBACK_TRAY=WM_APP+10;
bool dragging=false;
POINT grab{};
ULONGLONG nextRead=0;
HWND candidate{};
bool docked=false;
HWINEVENTHOOK movingHook{};
HWND hooked{};
bool moveQueued=false;
void CALLBACK moved(HWINEVENTHOOK,DWORD,HWND h,LONG object,LONG child,DWORD,DWORD){
    if(h==host && object==OBJID_WINDOW && !child && !moveQueued && !editing && !inMenu){
        moveQueued=true;
        SetTimer(win,3,17,nullptr);
    }
}
void follow(HWND h){
    if(hooked==h)return;
    if(movingHook){UnhookWinEvent(movingHook);movingHook=nullptr;}
    hooked=h;
    if(h){
        DWORD pid=0;GetWindowThreadProcessId(h,&pid);
        if(pid)movingHook=SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE,
            nullptr,moved,pid,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    }
}
bool login(){
    wchar_t path[4096]{};DWORD cb=sizeof(path);
    return RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        L"CodexPulse",RRF_RT_REG_SZ,nullptr,path,&cb)==ERROR_SUCCESS;
}
void loginToggle(){
    HKEY k{};
    if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,KEY_SET_VALUE,&k)==ERROR_SUCCESS){
        if(login()) RegDeleteValueW(k,L"CodexPulse");
        else {
            auto cmd=L"\""+exe+L"\"";
            RegSetValueExW(k,L"CodexPulse",0,REG_SZ,(BYTE*)cmd.c_str(),DWORD((cmd.size()+1)*sizeof(wchar_t)));
        }
        RegCloseKey(k);
    }
}
void addIcon(){
    tray.hWnd=win;tray.uID=1;tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
    tray.uCallbackMessage=CALLBACK_TRAY;
    tray.hIcon=(HICON)LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED);
    wcscpy_s(tray.szTip,L"Codex Pulse");
    Shell_NotifyIconW(NIM_ADD,&tray);
}
void tip(const Values& v){
    const auto& m=logTail.data;
    auto t=label(v)+L"\n"+(m.active?L"本轮":L"最近一轮")+L" · "+to_wstring(m.turn)+L" tok · "+fixed1(m.elapsed/1000.)+L" s";
    if(t!=tray.szTip){
        wcsncpy_s(tray.szTip,t.c_str(),_TRUNCATE);tray.uFlags=NIF_TIP;
        Shell_NotifyIconW(NIM_MODIFY,&tray);
    }
}
void setEdit(bool enable,bool cancel=false){
    if(enable==editing)return;
    if(enable){
        if(!host || !IsWindowVisible(win) || width(box)<=0)return;
        RECT r{};GetWindowRect(host,&r);int dpi=int(GetDpiForWindow(host)); if(!dpi)return;
        wasManual=manual;wasX=xDip;wasY=yDip;
        manual=true;xDip=MulDiv(box.left-r.left,96,dpi);yDip=MulDiv(box.top-r.top,96,dpi);
    }else{
        if(cancel){manual=wasManual;xDip=wasX;yDip=wasY;}
        else {saveInt(L"X",xDip);saveInt(L"Y",yDip);saveInt(L"Manual",1);}
        if(dragging)ReleaseCapture();
        dragging=false;
    }
    editing=enable;
    auto style=GetWindowLongPtrW(win,GWL_EXSTYLE);
    SetWindowLongPtrW(win,GWL_EXSTYLE,enable?style&~(WS_EX_TRANSPARENT|WS_EX_NOACTIVATE):style|WS_EX_NOACTIVATE);
    if(enable){ShowWindow(win,SW_SHOWNOACTIVATE);SetForegroundWindow(win);SetFocus(win);}
    else if(GetForegroundWindow()==win&&host)SetForegroundWindow(host);
    primarySurface.key.clear();
}
void setTracking(HWND h){
    if(requested.exchange(h)!=h) SetEvent(wake);
}
struct Extra { Surface surface;Session chat;Tail tail; };
std::vector<Extra> extra;
#include "popover.h"
void trim(size_t keep){
    while(extra.size()>keep){
        if(extra.back().surface.view)DestroyWindow(extra.back().surface.view);
        extra.pop_back();
    }
}
void draw(Surface& s,const Dock& d,const Values& v,bool move,bool force){
    RECT r{},frame{};
    if(!d.valid||!s.view||!GetWindowRect(d.host,&r)||IsIconic(d.host)||!IsWindowVisible(d.host)){
        if(s.view)ShowWindow(s.view,SW_HIDE);
        return;
    }
    if(FAILED(DwmGetWindowAttribute(d.host,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame))))frame=r;
    UINT dpi=GetDpiForWindow(d.host);if(!dpi)dpi=96;
    auto px=[&](int a){return MulDiv(a,dpi,96);};
    int dx=r.left-d.window.left,dy=r.top-d.window.top;
    bool aligned=!move&&d.valid;
    int limit=aligned?d.ref.left-d.left-px(15):width(frame)-px(10);
    int cardRoom=std::min(width(frame),width(d.card))-px(8);
    s.parent=d.host;auto text=keyOf(v);
    if(s.budget!=limit||s.dpi!=dpi||s.text!=text||force||(!move&&s.outside&&s.last.pixels>cardRoom)){
        s.last=layout(v,dpi,limit);
        s.outside=!move&&(!aligned||!s.last.pixels);
        if(s.outside)s.last=layout(v,dpi,cardRoom);
        s.budget=limit;s.text=text;
    }
    auto& l=s.last;
    if(!l.pixels||width(frame)<l.pixels||height(frame)<l.h){ShowWindow(s.view,SW_HIDE);return;}
    int x=d.ref.left+dx-px(10)-l.pixels,y=(d.row.top+d.row.bottom-l.h)/2+dy+px(1);
    if(aligned&&!s.outside)x=d.left+dx+(d.ref.left-d.left-l.pixels)/2;
    if(s.outside){x=d.card.left+dx+(width(d.card)-l.pixels)/2;y=d.card.top+dy-l.h-px(3);}
    if(move){x=r.left+px(xDip);y=r.top+px(yDip);}
    x=std::clamp<int>(x,frame.left,frame.right-l.pixels);
    y=std::clamp<int>(y,frame.top,frame.bottom-l.h);
    showLine(s,d.host,l,v,x,y,dpi);
}
void tick(bool force=false){
    if(inMenu||dragging)return;
    auto now=GetTickCount64();
    HWND fg=GetAncestor(GetForegroundWindow(),GA_ROOT);
    if(editing && !IsWindow(host))setEdit(false,true);
    if(!editing && (fg!=candidate||now>=nextHost|| (host&&(!IsWindowVisible(host)||IsIconic(host))))){
        candidate=fg;
        auto prior=host;
        host=codex(fg)?fg:codex(host)?host:anyHost();
        if(prior!=host)force=true;
        nextHost=now+1500;
    }
    bool visible=host&&!hideBar&&IsWindowVisible(host)&&!IsIconic(host);
    follow(visible?host:nullptr);setTracking(visible?host:nullptr);
    std::vector<Binding> panes;
    if(visible){std::lock_guard<std::mutex> guard(dockLock);panes=measured;}
    if(panes.empty()){
        if(editing)setEdit(false,true);
        if(IsWindowVisible(win))ShowWindow(win,SW_HIDE);
        box={};docked=false;
        RemovePropW(win,L"MeterBound");RemovePropW(win,L"MeterPaneCount");
        trim(0);card.close();
        if(pinned.empty()&&!session.id.empty()){
            use({});if(!benchmark)tip(numbers(logTail.data));
        }
        return;
    }
    if(force||now>=nextTheme){isDark=theme?theme==2:autoDark();nextTheme=now+15000;}
    bool refresh=force||now>=nextRead;
    bool active=false;
    trim(panes.size()-1);
    for(size_t i=0;i<panes.size();i++){
        auto& binding=panes[i];auto& d=binding.dock;
        if(i>=1&&extra.size()<i){
            extra.emplace_back();
            extra.back().surface.view=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
                L"CodexPulse.Pane",L"Codex Pulse Pane",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        }
        auto& s=i?extra[i-1].surface:primarySurface;
        auto& chat=i?extra[i-1].chat:session;
        auto& tail=i?extra[i-1].tail:logTail;
        bool changed=false;
        if(i||pinned.empty()){
            changed=chat.id!=binding.chat.id||chat.path!=binding.chat.path;
            if(changed)tail={};
            chat=std::move(binding.chat);
        }
        if((changed||refresh)&&!chat.path.empty())tail.update(chat.path);
        active|=tail.data.active;
        auto values=numbers(tail.data,chat.total);
        if(!i&&!benchmark&&(refresh||changed))tip(values);
        draw(s,d,values,i==0&&manual,force);
        if(!i){
            box=s.bounds;lastDpi=s.dpi;docked=d.valid&&!s.outside&&!manual;
            SetPropW(win,L"MeterBound",HANDLE(UINT_PTR(!session.id.empty())));
            SetPropW(win,L"MeterPaneCount",HANDLE(UINT_PTR(panes.size())));
        }
    }
    card.watch();
    if(refresh)nextRead=now+(active?450:1200);
}

void menu(){
    if(inMenu)return;
    card.close();inMenu=true;
    auto root=CreatePopupMenu(),tasks=CreatePopupMenu(),themes=CreatePopupMenu(),detail=CreatePopupMenu();
    auto add=[](HMENU h,UINT_PTR id,const wstring& s,bool mark=false){
        AppendMenuW(h,MF_STRING|(mark?MF_CHECKED:0),id,s.c_str());
    };
    auto disabled=[](HMENU h,const wstring& s){AppendMenuW(h,MF_STRING|MF_GRAYED,0,s.c_str());};
    auto sub=[](HMENU h,HMENU child,const wchar_t* name){AppendMenuW(h,MF_POPUP,UINT_PTR(child),name);};
    auto sep=[](HMENU h){AppendMenuW(h,MF_SEPARATOR,0,nullptr);};
    auto& m=logTail.data;
    auto list=recent();
    add(tasks,50,L"自动跟随各对话",pinned.empty());sep(tasks);
    for(size_t i=0;i<list.size();++i){
        auto title=list[i].title;
        if(title.empty())title=list[i].id.substr(0,10);
        for(auto& ch:title){if(ch==L'&')ch=L'＆';if(ch<32)ch=L' ';}
        add(tasks,100+i,title,session.id==list[i].id);
    }
    disabled(root,label(numbers(m,session.total)));
    sep(root);
    disabled(detail,m.active?L"本轮正在进行":L"最近一轮");
    disabled(detail,L"输出    "+to_wstring(m.turn)+L" tok");
    disabled(detail,L"生成    "+fixed1(m.elapsed/1000.)+L" s"+(m.estimate?L"（估算）":L""));
    if(m.first)disabled(detail,L"首个 token    "+fixed1(m.first/1000.)+L" s");
    sep(detail);disabled(detail,L"会话累计");
    disabled(detail,L"输入    "+to_wstring(m.in));disabled(detail,L"输出    "+to_wstring(m.out));
    disabled(detail,L"缓存命中    "+to_wstring(m.cached));
    sub(root,detail,L"用量详情");sub(root,tasks,L"选择会话");
    add(root,9,L"锁定主栏会话",!pinned.empty());
    sep(root);
    for(int i=0;i<3;i++)add(themes,20+i,i==0?L"自动":i==1?L"浅色主题":L"深色主题",theme==i);
    sub(root,themes,L"主题");
    auto modes=CreatePopupMenu();
    add(modes,31,L"综合  ·  速度、总量、上下文、缓存",layoutMode==0);
    add(modes,32,L"AGY 紧凑  ·  速度、上下文、缓存",layoutMode==1);
    add(modes,33,L"AGY 详细  ·  速度、首字、上下文、输出",layoutMode==2);
    sep(modes);add(modes,34,L"常驻栏使用本步缓存命中率",stepCache);
    sub(root,modes,L"状态栏内容");
    add(root,35,L"打开会话面板");
    add(root,3,L"自动停靠输入框",!manual);
    add(root,4,editing?L"保存位置":L"调整位置\tCtrl+Alt+Shift+P");
    add(root,5,hideBar?L"恢复显示":L"暂时隐藏");
    sep(root);add(root,6,L"开机自动启动",login());add(root,7,L"退出");
    POINT pt{};GetCursorPos(&pt);SetForegroundWindow(win);
    auto cmd=TrackPopupMenu(root,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,pt.x,pt.y,0,win,nullptr);
    DestroyMenu(root);PostMessageW(win,WM_NULL,0,0);
    inMenu=false;
    if(cmd==7){DestroyWindow(win);return;}
    if(cmd>=31&&cmd<=33){layoutMode=cmd-31;saveInt(L"Layout",layoutMode);}
    if(cmd==34){stepCache=!stepCache;saveInt(L"StepCache",stepCache);}
    if(cmd==35)card.start(win,true);
    if(cmd==6)loginToggle();
    if(cmd==5){if(editing)setEdit(false,true);hideBar=!hideBar;}
    if(cmd==3){if(editing)setEdit(false,true);manual=false;hideBar=false;saveInt(L"Manual",0);}
    if(cmd==4){if(!host)host=anyHost();hideBar=false;setEdit(!editing);}
    if(cmd==9)pinned=pinned.empty()?session.id:L"";
    if(cmd==50)pinned.clear();
    if(cmd>=100 && unsigned(cmd-100)<list.size()){use(list[cmd-100]);pinned=session.id;}
    if(cmd>=20&&cmd<23){theme=cmd-20;saveInt(L"Theme",theme);}
    tick(true);
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==taskBarMsg&&taskBarMsg){addIcon();return 0;}
    switch(msg){
    case WM_TIMER:
        if(w==2){DestroyWindow(h);return 0;}
        if(w==3){KillTimer(h,3);moveQueued=false;}
        tick();return 0;
    case CALLBACK_TRAY:
        if(l==WM_RBUTTONUP||l==WM_LBUTTONUP)menu();
        return 0;
    case WM_HOTKEY:
        if(!host)host=anyHost();
        if(host){hideBar=false;setEdit(!editing);tick(true);}return 0;
    case WM_KEYDOWN:
        if(editing&&(w==VK_ESCAPE||w==VK_RETURN)){setEdit(false,w==VK_ESCAPE);tick(true);}return 0;
    case WM_LBUTTONDOWN:
        if(editing){dragging=true;GetCursorPos(&grab);grab.x-=box.left;grab.y-=box.top;SetCapture(h);}return 0;
    case WM_MOUSEMOVE:
        if(!editing)watchPill(h,msg);
        if(dragging){
            POINT p{};GetCursorPos(&p);RECT r{};GetWindowRect(host,&r);
            box.left=p.x-grab.x;box.top=p.y-grab.y;
            int dpi=GetDpiForWindow(host);if(!dpi)dpi=96;
            xDip=MulDiv(box.left-r.left,96,dpi);yDip=MulDiv(box.top-r.top,96,dpi);
            SetWindowPos(h,nullptr,box.left,box.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        }return 0;
    case WM_LBUTTONUP:case WM_CAPTURECHANGED:
        if(msg==WM_LBUTTONUP&&!editing)watchPill(h,msg);
        if(dragging){dragging=false;if(GetCapture()==h)ReleaseCapture();}return 0;
    case WM_MOUSEACTIVATE:return editing?MA_ACTIVATE:MA_NOACTIVATE;
    case WM_MOUSEHOVER:watchPill(h,msg);return 0;
    case WM_RBUTTONUP:if(!editing)menu();return 0;
    case WM_NCHITTEST:return HTCLIENT;
    case WM_DESTROY:
        card.close();
        follow(nullptr);running=false;SetEvent(wake);Shell_NotifyIconW(NIM_DELETE,&tray);UnregisterHotKey(h,1);
        PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
int run(HINSTANCE instance,LPWSTR args){
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\CodexPulse.Native");
    if(!mutex||GetLastError()==ERROR_ALREADY_EXISTS){if(mutex)CloseHandle(mutex);return 0;}
    auto dir=env(L"LOCALAPPDATA")+L"\\CodexPulse";CreateDirectoryW(dir.c_str(),nullptr);
    ini=dir+L"\\native.ini";theme=setting(L"Theme");manual=setting(L"Manual")!=0;xDip=setting(L"X");yDip=setting(L"Y");
    WNDCLASSW cls{};cls.lpfnWndProc=proc;cls.lpszClassName=L"CodexPulse.Native";cls.hInstance=instance;
    cls.hCursor=LoadCursorW(nullptr,IDC_HAND);
    RegisterClassW(&cls);
    win=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        cls.lpszClassName,L"Codex Pulse",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);
    if(!win)return 2;
    primarySurface.view=win;
    cls.lpszClassName=L"CodexPulse.Pane";cls.lpfnWndProc=childProc;RegisterClassW(&cls);
    cls.lpszClassName=L"CodexPulse.Details";cls.lpfnWndProc=panelProc;RegisterClassW(&cls);
    card.view=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        cls.lpszClassName,L"Codex Pulse Details",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);
    if(!card.view)return 3;
    layoutMode=std::clamp(setting(L"Layout"),0,2);stepCache=setting(L"StepCache")!=0;
    taskBarMsg=RegisterWindowMessageW(L"TaskbarCreated");
    wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);std::thread locator(tracker);
    benchmark=!wcscmp(args,L"--measure"); if(benchmark) SetTimer(win,2,38000,nullptr); else { addIcon();RegisterHotKey(win,1,MOD_CONTROL|MOD_SHIFT|MOD_ALT|MOD_NOREPEAT,'P'); }
    SetTimer(win,1,300,nullptr);
    if(!wcsncmp(args,L"--duration ",11))SetTimer(win,2,1000*std::clamp(_wtoi(args+11),1,86400),nullptr);
    tick(true);
    MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    if(benchmark){ std::ofstream o(L"bin\\measured.txt"); o<<"docked="<<docked<<" width="<<width(box)<<" height="<<height(box)<<" dpi="<<lastDpi<<" total="<<logTail.data.total()<<" speed="<<logTail.data.speed; }
    running=false;SetEvent(wake);locator.join();CloseHandle(wake);CloseHandle(mutex);return 0;
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    home=env(L"CODEX_HOME");if(home.empty())home=env(L"USERPROFILE")+L"\\.codex";
    wchar_t name[32768]{};GetModuleFileNameW(nullptr,name,32768);exe=name;
    ULONG_PTR token{};GdiplusStartupInput startup;if(GdiplusStartup(&token,&startup,nullptr)!=Ok)return 2;
    int rc=!wcscmp(args,L"--test")?test():!wcscmp(args,L"--probe")?diagnostic():run(instance,args);
    GdiplusShutdown(token);return rc;
}



