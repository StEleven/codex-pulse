#pragma once
// One non-activating panel for all visible composers. Retain no conversation text.
struct Flyout{
    HWND view{},source{},parent{};
    RECT bounds{};
    bool fixed=false,speeds=false,wallSpeed=false;int selected=-1;I anchor=0;
    ULONGLONG leave=0,next=0;
    int page=0,offset=0;
    float scale=1;
    wstring chatId;
    I lastOffset=-1;
    bool themeUsed=false;
    bool listening=false;
    // While the panel is open, observe button-down notifications without
    // capturing the pointer, changing focus or suppressing normal mouse messages.
    void listen(bool enable){
        if(!enable&&view)KillTimer(view,1);
        if(enable==listening)return;
        RAWINPUTDEVICE mouse{1,2,DWORD(enable?RIDEV_INPUTSINK:RIDEV_REMOVE),enable?view:nullptr};
        if(RegisterRawInputDevices(&mouse,1,sizeof(mouse)))listening=enable;
        if(enable&&!listening)SetTimer(view,1,20,nullptr);
        if(enable&&listening)KillTimer(view,1);
    }
    bool onPanel(POINT pt) const {
        auto area=bounds;
        int inset=int(pad*scale);
        InflateRect(&area,-inset,-inset);
        return PtInRect(&area,pt)!=FALSE;
    }
    bool outside(HWND target,POINT pt)const{
        return target!=source&&(target!=view||!onPanel(pt));
    }
    void pressed(POINT pt){
        if(!source||!IsWindowVisible(view))return;
        if(outside(WindowFromPoint(pt),pt))close();
    }
    static bool isPress(USHORT flags){
        constexpr USHORT down=RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_RIGHT_BUTTON_DOWN|
            RI_MOUSE_MIDDLE_BUTTON_DOWN|RI_MOUSE_BUTTON_4_DOWN|RI_MOUSE_BUTTON_5_DOWN;
        return (flags&down)!=0;
    }
    void input(HRAWINPUT packet){
        if(!source)return;
        RAWINPUT event{};UINT size=sizeof(event);
        if(GetRawInputData(packet,RID_INPUT,&event,&size,sizeof(RAWINPUTHEADER))==UINT(-1)||
            event.header.dwType!=RIM_TYPEMOUSE)return;
        if(!isPress(event.data.mouse.usButtonFlags))return;
        DWORD at=GetMessagePos();
        pressed({GET_X_LPARAM(at),GET_Y_LPARAM(at)});
    }
    void close(){
        listen(false);
        if(view&&IsWindowVisible(view))ShowWindow(view,SW_HIDE);
        source=nullptr;fixed=false;next=leave=0;chatId.clear();offset=page=0;lastOffset=-1;selected=-1;speeds=false;wallSpeed=false;anchor=0;
    }
    void start(HWND h,bool pin){
        if(source!=h){close();source=h;}
        fixed=pin;next=0;leave=0;lastOffset=-1;
    }
    void refresh(){
        if(!source||!view)return;
        Surface* s=&primarySurface;Tail* t=&logTail;Session* chat=&session;
        if(source!=win){
            bool found=false;
            for(auto& pane:extra)if(pane.surface.view==source){
                s=&pane.surface;t=&pane.tail;chat=&pane.chat;found=true;break;
            }
            if(!found){close();return;}
        }
        if(!IsWindowVisible(source)||!s->parent||IsIconic(s->parent)||!IsWindowVisible(s->parent)||
           (!chatId.empty()&&chat->id!=chatId)||editing||hideBar){close();return;}
        chatId=chat->id;parent=s->parent;
        auto& m=t->data;
        if(offset>=int(m.recent.size()))offset=std::max(0,((int(m.recent.size())-1)/8)*8);
        if(anchor!=m.steps){selected=-1;anchor=m.steps;}
        auto stamp=GetTickCount64();
        MONITORINFO mi{sizeof(mi)};
        if(!GetMonitorInfoW(MonitorFromWindow(source,MONITOR_DEFAULTTONEAREST),&mi)){close();return;}
        auto r=mi.rcWork;
        int top=s->bounds.top,bottom=s->bounds.bottom;
        int above=top-r.top,below=r.bottom-bottom;
        scale=std::min({s->dpi/96.f,width(r)/float(panelW+2*pad),std::max(above,below)/float(panelH+2*pad)});
        if(scale<.68f)scale=std::min(.9f,height(r)/float(panelH+2*pad));
        int w=int((panelW+2*pad)*scale),h=int((panelH+2*pad)*scale);
        if(w<=0||h<=0||w>width(r)||h>height(r))return;
        int x=std::clamp<int>((s->bounds.left+s->bounds.right-w)/2,r.left,r.right-w);
        int y=std::clamp<int>(above>=below?top-h+int(5*scale):bottom-int(5*scale),r.top,r.bottom-h);
        if(lastOffset!=t->offset||themeUsed!=isDark||width(bounds)!=w||stamp>=next){
            BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=w;
            bi.bmiHeader.biHeight=-h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
            HDC dc=CreateCompatibleDC(nullptr);void* bits=nullptr;
            auto dib=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
            if(!dib){DeleteDC(dc);return;}
            auto old=SelectObject(dc,dib);
            {
                Bitmap buf(w,h,w*4,PixelFormat32bppPARGB,(BYTE*)bits);Graphics g(&buf);
                g.Clear(Color(0,0,0,0));g.ScaleTransform(scale,scale);g.TranslateTransform(float(pad),float(pad));
                Panel panel(g,isDark,m,page,offset,nowMs());panel.selected=selected;panel.speeds=speeds;panel.wallSpeed=wallSpeed;panel.render(fixed);
            }
            POINT dest{x,y},src{};SIZE sz{w,h};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            bool ok=UpdateLayeredWindow(view,nullptr,&dest,&sz,dc,&src,0,&blend,ULW_ALPHA)!=0;
            SelectObject(dc,old);DeleteObject(dib);DeleteDC(dc);
            if(!ok){close();return;}
            lastOffset=t->offset;themeUsed=isDark;next=stamp+(m.active?1000:15000);
        }
        if(!IsWindowVisible(view)||x!=bounds.left||y!=bounds.top||!beside(view,parent)){
            HWND after=GetWindow(source,GW_HWNDPREV);
            if(after==view)after=GetWindow(view,GW_HWNDPREV);
            if(!after||(GetWindowLongPtrW(after,GWL_EXSTYLE)&WS_EX_TOPMOST))after=HWND_TOP;
            SetWindowPos(view,after,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER);
        }
        bounds={x,y,x+w,y+h};
        if(IsWindowVisible(view))listen(true);
        SetPropW(view,L"PulseTab",HANDLE(UINT_PTR(page+1)));
    }
    void watch(){
        if(!source)return;
        POINT p{};GetCursorPos(&p);auto over=WindowFromPoint(p);
        if(over==source||over==view)leave=0;
        else if(!fixed){
            auto now=GetTickCount64();
            if(!leave)leave=now+260;
            if(now>=leave){close();return;}
        }
        refresh();
    }
    void click(int x,int y){
        int X=int(x/scale)-pad,Y=int(y/scale)-pad;
        if(Y<=40&&X>=315&&fixed){close();return;}
        if(Y>=467) {page=std::clamp((X-9)/111,0,2);offset=0;selected=-1;}
        else if(page==0&&X>=16&&X<=122&&Y>=45&&Y<=118)wallSpeed=!wallSpeed;
        else if(page==2&&X>=225&&Y>=43&&Y<79)speeds=!speeds;
        else if(page==1&&Y>=174&&Y<414){
            int row=(Y-174)/30;
            selected=selected==row?-1:row;
        }
        else if(page==1&&Y>=425&&Y<=460&&X>=183){
            offset=std::max(0,offset+(X<265?-8:8));selected=-1;
        }
        fixed=true;next=0;refresh();
    }
} card;
LRESULT CALLBACK panelProc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
    if(msg==WM_INPUT){
        card.input(reinterpret_cast<HRAWINPUT>(l));
        return DefWindowProcW(h,msg,w,l);
    }
    if(msg==WM_TIMER&&w==1){
        if((GetAsyncKeyState(VK_LBUTTON)|GetAsyncKeyState(VK_RBUTTON)|GetAsyncKeyState(VK_MBUTTON))&0x8000){
            POINT pos{};if(GetCursorPos(&pos))card.pressed(pos);
        }
        return 0;
    }
    if(msg==WM_NCHITTEST)return card.onPanel({GET_X_LPARAM(l),GET_Y_LPARAM(l)})?HTCLIENT:HTTRANSPARENT;
    if(msg==WM_LBUTTONUP){card.click(GET_X_LPARAM(l),GET_Y_LPARAM(l));return 0;}
    if(msg==WM_RBUTTONUP){card.close();return 0;}
    if(msg==WM_ERASEBKGND)return 1;
    return DefWindowProcW(h,msg,w,l);
}
void watchPill(HWND h,UINT msg){
    if(editing||benchmark||inMenu)return;
    if(msg==WM_MOUSEMOVE){
        if(!card.source||(!card.fixed&&card.source!=h)){
            TRACKMOUSEEVENT tr{sizeof(tr),TME_QUERY,h,0};TrackMouseEvent(&tr);
            if(tr.hwndTrack!=h||!(tr.dwFlags&TME_HOVER)){tr={sizeof(tr),TME_HOVER,h,180};TrackMouseEvent(&tr);}
        }
    }else if(msg==WM_MOUSEHOVER){
        POINT p{};GetCursorPos(&p);
        if(WindowFromPoint(p)==h&&!card.fixed){card.start(h,false);card.refresh();}
    }else if(msg==WM_LBUTTONUP){
        if(card.source==h&&card.fixed)card.close();
        else {card.start(h,true);card.refresh();}
    }
}
LRESULT CALLBACK childProc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
    if(msg==WM_MOUSEMOVE||msg==WM_MOUSEHOVER||msg==WM_LBUTTONUP){watchPill(h,msg);return 0;}
    return DefWindowProcW(h,msg,w,l);
}
