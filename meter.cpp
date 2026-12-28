#include <windows.h>
#include <appmodel.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <winsqlite/winsqlite3.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
#include <thread>
#include <mutex>
#include <utility>
#include <fstream>
#include "metrics.h"
#include "dock.h"
using namespace Gdiplus;
using std::wstring;
using std::to_wstring;
using logdata::Meter;
using logdata::Tail;
using logdata::I;
wstring home,ini,exe;
HWND win{},host{};
UINT taskBarMsg;
NOTIFYICONDATAW tray{sizeof(tray)};
Tail logTail;
struct Session {wstring id,title,path; I total{};};
Session session;
wstring pinned;
bool benchmark=false,hideBar=false,editing=false,manual=false,inMenu=false;
int xDip=0,yDip=0,theme=0,wasX=0,wasY=0;
bool wasManual=false;
ULONGLONG nextTheme=0,nextHost=0;
RECT box{};
bool isDark=false;

UINT lastDpi=0;
std::string utf8(const wstring& s) {
    int n=WideCharToMultiByte(CP_UTF8,0,s.c_str(),-1,nullptr,0,nullptr,nullptr);
    std::string v(n,'\0');WideCharToMultiByte(CP_UTF8,0,s.c_str(),-1,v.data(),n,nullptr,nullptr);
    return v;
}
wstring env(const wchar_t *key){wchar_t b[32768]{}; DWORD n=GetEnvironmentVariableW(key,b,32768);return n && n<32768?b:L"";}
std::vector<Session> recent(){
    std::vector<Session> result;
    sqlite3 *db=nullptr;
    auto file=utf8(home+L"\\state_5.sqlite");
    if(sqlite3_open_v2(file.c_str(),&db,SQLITE_OPEN_READONLY|SQLITE_OPEN_NOMUTEX,nullptr)==SQLITE_OK){
        sqlite3_stmt *st=nullptr;
        std::string q="SELECT id,";
        q+="substr(coalesce(nullif(name,''),title),1,32)";
        q+=",rollout_path,tokens_used FROM threads WHERE archived=0 AND originator IN ('Codex Desktop','codex_work_desktop') "
           "AND (agent_role IS NULL OR agent_role='') AND (thread_source IS NULL OR thread_source IN ('','user')) "
           "AND source='vscode' ORDER BY recency_at_ms DESC LIMIT 8";
        if(sqlite3_prepare_v2(db,q.c_str(),-1,&st,nullptr)==SQLITE_OK){
            auto col=[&](int i)->wstring {auto p=(const wchar_t*)sqlite3_column_text16(st,i);return p?p:L"";};
            while(sqlite3_step(st)==SQLITE_ROW)result.push_back({col(0),col(1),col(2),sqlite3_column_int64(st,3)});
        }
        sqlite3_finalize(st);
    }
    if(db)sqlite3_close(db);
    return result;
}
void use(Session s) {
    if(s.id!=session.id)logTail={};
    session=std::move(s);
}
#include "bindings.h"
wstring fixed1(double n) {wchar_t b[64];swprintf_s(b,L"%.1f",n);return b;}
wstring compact(I x){
    if(x>=1000000000) return fixed1(x/1e9)+L"B";
    if(x>=1000000) return fixed1(x/1e6)+L"M";
    if(x>=1000) return fixed1(x/1e3)+L"K";
    return x>0?to_wstring(x):L"--";
}
#include "art.h"
struct Surface {
    HWND view{},parent{};RECT bounds{};wstring key;UINT dpi{};
    int budget=-1;wstring text;Line last;bool outside=false;
};
Surface primarySurface;
bool beside(HWND view,HWND parent){
    for(auto w=GetWindow(parent,GW_HWNDPREV);w;w=GetWindow(w,GW_HWNDPREV)){
        if(w==view)return true;
        DWORD pid=0;GetWindowThreadProcessId(w,&pid);
        if(pid!=GetCurrentProcessId()&&IsWindowVisible(w))break;
    }
    return false;
}
void showLine(Surface& surface,HWND parent,const Line& l,const Values& v,int x,int y,UINT dpi){
    auto view=surface.view;
    POINT cursor{};GetCursorPos(&cursor);bool hot=IsWindowVisible(view)&&PtInRect(&surface.bounds,cursor)&&WindowFromPoint(cursor)==view;
    auto& lastKey=surface.key;
    auto& bounds=surface.bounds;
    bool edit=editing&&view==win;
    wstring key=keyOf(v)+(hot?L"H":L"")+to_wstring(l.level)+(edit?L"E":L"")+(surface.outside?L"B":L"")+(isDark?L"D":L"L");
    if(lastKey!=key||surface.dpi!=dpi){
        BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=l.pixels;
        bi.bmiHeader.biHeight=-l.h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
        HDC mem=CreateCompatibleDC(nullptr);void* bits=nullptr;
        auto dib=CreateDIBSection(mem,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!dib){DeleteDC(mem);return;}
        auto old=SelectObject(mem,dib);
        {
            Bitmap buffer(l.pixels,l.h,l.pixels*4,PixelFormat32bppPARGB,(BYTE*)bits);
            Graphics g(&buffer);g.Clear(surface.outside?(isDark?Color(245,32,34,37):Color(245,250,250,250)):Color(0,0,0,0));paint(g,l,isDark,edit,hot);
        }
        POINT target{x,y},src{};SIZE size{l.pixels,l.h}; BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        if(UpdateLayeredWindow(view,nullptr,&target,&size,mem,&src,0,&blend,ULW_ALPHA)){
            lastKey=key;surface.dpi=dpi;
        }
        SelectObject(mem,old);DeleteObject(dib);DeleteDC(mem);
    }
    if(!benchmark && (!IsWindowVisible(view)||bounds.left!=x||bounds.top!=y||width(bounds)!=l.pixels||!beside(view,parent))){
        HWND after=GetWindow(parent,GW_HWNDPREV);
        if(after==view)after=GetWindow(view,GW_HWNDPREV);
        if(!after||(GetWindowLongPtrW(after,GWL_EXSTYLE)&WS_EX_TOPMOST))after=HWND_TOP;
        SetWindowPos(view,after,x,y,l.pixels,l.h,SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER);
    }
    bounds={x,y,x+l.pixels,y+l.h};
}
void saveInt(const wchar_t *key,int v){WritePrivateProfileStringW(L"Meter",key,to_wstring(v).c_str(),ini.c_str());}
int setting(const wchar_t *key){return (int)GetPrivateProfileIntW(L"Meter",key,0,ini.c_str());}
bool autoDark(){
    DWORD light=1,bytes=sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&bytes);
    std::ifstream input((home+L"\\config.toml").c_str());std::string s;
    while(std::getline(input,s)){
        auto first=s.find_first_not_of(" \t");
        if(first==s.npos||s.compare(first,15,"appearanceTheme")!=0) continue;
        if(s.find("dark")!=s.npos)return true;
        if(s.find("light")!=s.npos)return false;
    }
    return !light;
}
int checks=0,failed=0;
void check(bool ok){++checks;if(!ok)++failed;}
void checkDismissal();
int test(){
    std::ofstream o("bin/test.txt");
    Tail a,b;
    check(a.update(L"fixtures\\fixture-modern.jsonl"));
    check(a.data.total()==221700);check(a.data.turn==300);check(a.data.elapsed==3000);
    check(a.data.speed==100);check(a.data.cached==204000);check(numbers(a.data).cache==L"93%");
    auto bytes=a.offset;check(a.update(a.path));check(a.offset==bytes&&a.data.total()==221700);
    check(b.update(L"fixtures\\fixture-legacy.jsonl"));check(b.data.total()==5699084);
    check(numbers(b.data).cache==L"98%");check(numbers(b.data).tps==L"--");
    Meter m;m.interval(100,400);m.interval(200,600);m.interval(550,700);m.interval(30,90);
    check(m.elapsed==660);m.interval(90,100);check(m.elapsed==670);
    Tail t;
    t.feed(R"({"type":"event_msg","timestamp":"2026-12-28T00:00:00.000Z","payload":{"type":"task_started"}})" "\n");
    check(t.data.active);
    t.feed(R"({"type":"response_item","timestamp":"2026-12-28T00:00:01.000Z","payload":{"type":"custom_tool_call"}})" "\n");
    t.feed(R"({"type":"response_item","timestamp":"2026-12-28T00:00:12.000Z","payload":{"type":"custom_tool_call_output"}})" "\n");
    t.feed(R"({"type":"response_item","timestamp":"2026-12-28T00:00:13.000Z","payload":{"type":"function_call"}})" "\n");
    check(t.data.estimate && t.data.elapsed==2000);
    std::string line=R"({"type":"token_usage_record","payload":{"thread_token_usage":{"input_tokens":100,"output_tokens":200},"usage":{"output_tokens":200}}})" "\n";
    for(char c:line)t.feed({&c,1});
    check(t.data.speed==100); t.feed(line);check(t.data.turn==200);
    check(t.data.total()==300);
    t.feed(R"({"type":"event_msg","payload":{"type":"task_complete"}})" "\n");check(!t.data.active);
    t.feed(R"({"type":"event_msg","payload":{"type":"task_started"}})" "\n");check(t.data.speed==0);
    check(logdata::get(R"({"data":"\"type\":\"bbb\"","type":"aa"})","type")=="aa");
    Tail longTurn;
    const wchar_t *temp=L"bin\\long-turn.tmp";
    {
        std::ofstream out(temp,std::ios::binary);
        out<<R"({"type":"event_msg","payload":{"type":"task_started"}})"<<"\n";
        std::string padding(8192,'x');
        for(int k=0;k<650;k++)out<<"{\"type\":\"padding\",\"data\":\""<<padding<<"\"}\n";
        out<<R"({"type":"event_msg","payload":{"type":"item_completed","item":{"type":"AgentMessage"},"started_at_ms":2000,"completed_at_ms":4000}})"<<"\n"<<line;
    }
    check(longTurn.update(temp));check(longTurn.data.speed==100);
    { std::ofstream out(temp,std::ios::binary|std::ios::app);out<<R"({"type":"event_msg","payload":{"type":"task_complete"}})"; }
    check(longTurn.update(temp)&&longTurn.data.active);
    { std::ofstream out(temp,std::ios::binary|std::ios::app);out<<'\n'; }
    check(longTurn.update(temp)&&!longTurn.data.active);
    DeleteFileW(temp);
    CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    for(UINT dpi:{96,120,144,192})for(int room:{1200,185,145,80}){
        auto l=layout({L"≈113",L"7.7M",L"97%"},dpi,room);
        check(l.pixels<=room);
        if(room==1200)check(l.pixels>0 && l.level==0);
        if(room==80)check(l.pixels==0);
        if(room==1200)for(int c=0;c<2;c++){
            auto sample=layout({L"--",L"33.1M",L"99%",L"56%",L"--",L"--",L"--",1},dpi,room);
            Bitmap surface(sample.pixels,sample.h,PixelFormat32bppPARGB);
            {Graphics g(&surface);g.Clear(c?Color(31,32,36):Color(248,249,250));paint(g,sample,c!=0,false);}
            auto file=wstring(L"bin\\")+(c?L"Dark":L"Light")+to_wstring(dpi)+L".png";
            check(surface.Save(file.c_str(),&png)==Ok);
        }
    }
    std::vector<Dock> two(2);
    for(auto& pane:two)pane.window={0,0,1400,900};
    two[0].card={300,700,800,800};two[1].card={850,700,1320,800};
    assignHeaders(two,{{{12,30,225,78},L"sidebar"},{{295,30,460,76},L"A"},{{850,32,1330,78},L"B"}});
    check(two[0].names==std::vector<wstring>{L"A"});check(two[1].names==std::vector<wstring>{L"B"});
    sqlite3 *db=nullptr;
    check(sqlite3_open_v2(":memory:",&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr)==SQLITE_OK);
    check(sqlite3_exec(db,"CREATE TABLE threads(id,name,title,rollout_path,tokens_used);"
        "INSERT INTO threads VALUES ('one','A','','a',1),('two','B','','b',2),('other','dup','','c',3),('four','dup','','d',4);",
        nullptr,nullptr,nullptr)==SQLITE_OK);
    check(lookup(db,two[0].names[0],false,L"two").id==L"one");
    check(lookup(db,two[1].names[0],false,L"one").total==2);
    check(lookup(db,L"dup",false).id.empty());check(lookup(db,L"dup",false,L"four").id==L"four");
    check(lookup(db,L"missing",false,L"one").id.empty());
    check(lookup(db,L"one",true).total==1);
    check(sqlite3_exec(db,"UPDATE threads SET rollout_path=CASE WHEN name='A' THEN 'fixtures/fixture-modern.jsonl' "
        "ELSE 'fixtures/fixture-legacy.jsonl' END",nullptr,nullptr,nullptr)==SQLITE_OK);
    auto pair=matchPanes(two,db,L"");Tail left,right;
    check(pair.size()==2&&left.update(pair[0].chat.path)&&right.update(pair[1].chat.path));
    check(left.data.total()==221700&&right.data.total()==5699084);
    check(numbers(left.data).cache==L"93%"&&numbers(right.data).cache==L"98%");
    std::swap(two[0].names,two[1].names);
    pair=matchPanes(two,db,L"");
    check(left.update(pair[0].chat.path)&&right.update(pair[1].chat.path));
    check(left.data.total()==5699084&&right.data.total()==221700);
    two[0].names.clear();pair=matchPanes(two,db,L"");
    check(pair[0].chat.id.empty()&&pair[1].chat.id==L"one");
    sqlite3_close(db);

    check(layout({L"≈123",L"12.5M",L"98%"},144,90).pixels==0);
    check(layout({L"≈123",L"12.5M",L"98%"},144,390).pixels>0);
        check(a.data.steps==1&&a.data.calls==2&&a.data.turns==2&&a.data.history.size()==1);
    check(a.data.recent.size()==1&&a.data.recent.front().output==300);
    check(a.data.round.output==300&&a.data.step.input==120000);
    check(a.data.round.output==a.data.turn);
    Meter q;
    q.observe(R"({"type":"event_msg","payload":{"type":"task_started","model_context_window":200000}})");
    q.observe(R"({"type":"token_usage_record","payload":{"usage":{"input_tokens":100,"output_tokens":33,"cached_input_tokens":30,"reasoning_output_tokens":20},"thread_token_usage":{"input_tokens":300,"output_tokens":53,"cached_input_tokens":120,"reasoning_output_tokens":25}}})");
    q.observe(R"({"type":"event_msg","payload":{"type":"token_count","rate_limits":{"limit_id":"codex","primary":{"used_percent":22.5,"window_minutes":300,"resets_at":2000000000},"secondary":{"used_percent":0,"window_minutes":10080}}}})");
    check(q.limit==200000&&q.context()==133&&q.round.think==20&&q.thinking==25);
    check(q.primary.used==22.5&&q.secondary.used==0&&q.primary.minutes==300);
    check(q.cached==120&&q.calls==1&&q.step.hit==30);
    q.observe(R"({"type":"compacted","payload":{}})");check(q.context()==0&&q.compacted);
    q.observe(R"({"type":"event_msg","payload":{"type":"turn_aborted"}})");check(q.state(0)==3);
    q.observe(R"({"type":"event_msg","payload":{"type":"task_started"}})");check(q.active&&q.steps==0&&q.history.size()==1);
    q.lastSeen=1;check(q.state(50000)==2);
    Meter demo;
    demo.step={105410,97340,1432,412,14200};demo.in=4895630;demo.cached=4612450;demo.out=102495;demo.thinking=38638;
    demo.limit=258400;demo.speed=106.7;demo.model=L"gpt-6.3-astra";demo.turns=16;demo.calls=138;
    demo.primary={32,300,1798461749};demo.secondary={24,10080,1799030394};demo.quotaAt=1798449200000LL;
    demo.first=1870;demo.wall=92600;demo.active=false;
    for(int j=0;j<11;j++){Usage u{90320+1270*j,83123+1330*j,234+j*73,106+19*j,1700};
        if(j==10)u=demo.step;demo.recent.push_back(u);demo.round.add(u);demo.steps++;}
    demo.turn=demo.round.output;
    for(int j=1;j<16;j++){auto u=demo.round;u.output=(2357*j)%8300+2211;u.think=u.output*(j%5+2)/10;demo.history.push_back({u,j,52000,83});}
    for(int c=0;c<2;c++)for(int tab=0;tab<3;tab++){
        Bitmap surface((panelW+2*pad)*2,(panelH+2*pad+34)*2,PixelFormat32bppPARGB);
        { Graphics g(&surface);g.Clear(rgb(c?0x181818:0xf0f1f4));g.ScaleTransform(2,2);
          auto state=g.Save();g.TranslateTransform(float(pad),float(pad));Panel(g,c!=0,demo,tab,0,1798449200000LL).render(true);g.Restore(state);
          auto l=layout(numbers(demo),96,panelW);
          g.TranslateTransform(float(panelW+2*pad-l.pixels)/2,panelH+2*pad+2.f);
          paint(g,l,c!=0,false,true);
        }
        auto path=wstring(L"bin\\Pulse")+(c?L"Dark":L"Light")+to_wstring(tab)+L".png";
        check(surface.Save(path.c_str(),&png)==Ok);
    }

    for(int mode=0;mode<3;mode++){
        layoutMode=mode;
        auto wide=layout(numbers(demo),144,1100);
        check(wide.level==0&&wide.pixels>200&&wide.s.find(L"Ctx")!=wstring::npos);
    }
    layoutMode=0;
    check(numbers(demo).cache==L"94%");stepCache=true;check(numbers(demo).cache==L"92%");stepCache=false;
    check(q.state(100)==1);
    for(int dpi:{96,120,144,192}){
        auto tiny=layout(numbers(demo),dpi,MulDiv(165,dpi,96));
        check(tiny.pixels>0&&tiny.level==2);
    }
    for(int j=0;j<200;j++){
        auto str=std::string(R"({"type":"token_usage_record","payload":{"usage":{"input_tokens":100,"output_tokens":2},"thread_token_usage":{"input_tokens":)")+std::to_string(1000+j*100)+R"(,"output_tokens":100}}})";
        q.observe(str);
    }
    check(q.recent.size()==128&&q.steps==200&&q.round.output==400);
    for(int dpi:{96,120,144,192}){
        auto normal=layout({L"≈118",L"33.1M",L"99%",L"56%"},dpi,MulDiv(380,dpi,96));
        check(normal.size==13.f&&normal.level==0&&normal.pixels>0&&normal.runs.size()==3);
        auto narrow=layout({L"111",L"11.1M",L"99%",L"56%"},dpi,1200);
        auto wide=layout({L"888",L"88.8M",L"99%",L"56%"},dpi,1200);
        check(narrow.pixels<=wide.pixels);
        check(layout({L"113",L"7.7M",L"97%",L"56%"},dpi,1200).pixels<normal.pixels);
    }
    // Dot has a single horizontal input row. Its microphone/send actions
    // cannot qualify, even with a matching document title or an old local route.
    RECT input{122,80,1050,125},mic{1060,91,1079,116},send{1102,82,1144,124};
    check(!modelSelector(input,mic,send,UIA_ButtonControlTypeId,144));
    check(!modelSelector(input,mic,{1084,82,1210,124},UIA_ButtonControlTypeId,144));
    check(!modelSelector(input,{1060,155,1079,180},{1084,146,1126,188},UIA_ButtonControlTypeId,144));
    check(!modelSelector(input,{1060,155,1079,180},{1084,146,1260,188},UIA_ImageControlTypeId,144));
    check(modelSelector({730,1379,1798,1439},{1476,1460,1501,1484},{1506,1451,1696,1493},UIA_ButtonControlTypeId,144));
    check(modelSelector({70,610,640,655},{400,670,416,686},{420,664,550,692},UIA_ButtonControlTypeId,96));
    checkDismissal();
    // Exercise all three selections at the four common Windows scaling factors.
    for(int dpi:{96,120,144,192}){
        const float scale=dpi/96.f;
        int w=MulDiv(panelW,dpi,96),h=MulDiv(44,dpi,96);
        for(int selection=0;selection<3;selection++){
            Bitmap strip(w,h,PixelFormat32bppPARGB);
            {Graphics g(&strip);g.Clear(rgb(0xffffff));g.ScaleTransform(scale,scale);
             g.TranslateTransform(0,-466);Panel(g,false,demo,selection,0,0).drawTabs();}
            for(int i=0;i<3;i++){
                int first=h,last=-1;
                for(int x=MulDiv(16+111*i,dpi,96);x<MulDiv(122+111*i,dpi,96);x++)
                    for(int y=MulDiv(8,dpi,96);y<MulDiv(37,dpi,96);y++){
                        Color pixel;strip.GetPixel(x,y,&pixel);
                        if(pixel.GetR()<192){first=std::min(first,y);last=std::max(last,y);}
                    }
                check(first<last&&std::abs((first+last+1)/2.f-22.5f*scale)<=1.0f);
            }
            if(dpi==144&&selection==0)strip.Save(L"bin\\Tabs144.png",&png);
        }
    }
    o<<checks<<" checks, "<<failed<<" failed\n";
    return failed?1:0;
}
int diagnostic(){
    auto h=anyHost();
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    {
        Locator loc;
        auto hosts=visibleHosts(h);
        std::ofstream f(L"bin\\probe.txt");
        auto overlay=FindWindowW(L"CodexPulse.Native",nullptr);RECT bounds{};GetWindowRect(overlay,&bounds);
        f<<"hosts="<<hosts.size()<<" foreground="<<(GetForegroundWindow()==h)<<" visible="<<IsWindowVisible(overlay)
         <<" above="<<beside(overlay,h)<<" bound="<<UINT_PTR(GetPropW(overlay,L"MeterBound"))
         <<" windows="<<UINT_PTR(GetPropW(overlay,L"MeterPaneCount"))
         <<" rect="<<bounds.left<<","<<bounds.top<<" "<<width(bounds)<<"x"<<height(bounds)<<"\n";
        for(auto w:hosts){
            auto panes=identify(loc.scan(w),hosts.size()==1);
            f<<"panes="<<panes.size()<<"\n";
            for(auto& item:panes){
                auto& d=item.dock;auto& s=item.chat;
                Tail t;if(!s.path.empty())t.update(s.path);
                auto&m=t.data;
                f<<"toolbar="<<d.valid<<" ref="<<d.ref.left<<","<<d.ref.top<<" left="<<d.left
                <<" matched="<<!s.id.empty()<<" currentThread="<<(!s.id.empty()&&s.id==env(L"CODEX_THREAD_ID"))
                <<" step="<<(m.step.sum()>0)<<" window="<<(m.limit>0)<<" history="<<!m.history.empty()<<" quota="<<(m.primary.used>=0)<<" route="<<(!s.id.empty()&&s.id==routeId())<<" metrics="<<(m.total()>0&&m.in>0&&m.speed>0)<<"\n";
            }
        }
    }
    CoUninitialize();return 0;
}

#include "main.h"

void checkDismissal(){
    Flyout f;
    f.view=reinterpret_cast<HWND>(UINT_PTR(1));
    f.source=reinterpret_cast<HWND>(UINT_PTR(2));
    auto outsideWindow=reinterpret_cast<HWND>(UINT_PTR(3));
    f.bounds={-700,100,-121,901};f.scale=1.5f;
    check(!f.outside(f.source,{-390,905}));
    check(!f.outside(f.view,{-410,850}));
    check(f.outside(outsideWindow,{-710,800}));
    check(f.outside(outsideWindow,{-410,850}));
    check(f.outside(f.view,{-699,150}));
    check(f.outside(nullptr,{1,2}));
    check(Flyout::isPress(RI_MOUSE_LEFT_BUTTON_DOWN));
    check(Flyout::isPress(RI_MOUSE_RIGHT_BUTTON_DOWN));
    check(Flyout::isPress(RI_MOUSE_MIDDLE_BUTTON_DOWN));
    check(!Flyout::isPress(RI_MOUSE_LEFT_BUTTON_UP|RI_MOUSE_WHEEL));
    check(!Flyout::isPress(0));
    // Exercise real window dismissal without moving the pointer or sending clicks to other apps.
    Flyout temp;
    temp.view=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,
        -30000,-30000,10,10,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(temp.view!=nullptr);
    if(temp.view){
        temp.source=temp.view;temp.fixed=true;
        ShowWindow(temp.view,SW_SHOWNOACTIVATE);temp.listen(true);
        check(temp.listening&&IsWindowVisible(temp.view));
        temp.pressed({0,0});
        check(!temp.source&&!temp.fixed&&!temp.listening&&!IsWindowVisible(temp.view));
        DestroyWindow(temp.view);
    }
}

