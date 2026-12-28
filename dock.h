#pragma once
// UI Automation runs on an MTA thread. Match each visible composer to headers in its own column.
using Microsoft::WRL::ComPtr;
using Element=ComPtr<IUIAutomationElement>;
struct Dock { HWND host{}; RECT window{},ref{},row{},card{}; std::vector<std::wstring> names; std::wstring document; LONG left=0; bool valid=false; };
inline int width(const RECT &r){return r.right-r.left;}
inline int height(const RECT &r){return r.bottom-r.top;}
inline bool rect(IUIAutomationElement *e,RECT &r){
    return e && SUCCEEDED(e->get_CurrentBoundingRectangle(&r)) && width(r)>0 && height(r)>0;
}
inline bool codex(HWND h){
    if(!h || !IsWindowVisible(h)||IsIconic(h)) return false;
    DWORD cloaked=0;
    if(SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)return false;
    wchar_t cls[128]={};GetClassNameW(h,cls,128);
    if(wcscmp(cls,L"Chrome_WidgetWin_1"))return false;
    DWORD pid;GetWindowThreadProcessId(h,&pid);
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!p)return false;
    wchar_t file[1024]{},package[256]{};DWORD size=1024; UINT n=256;
    bool ok=QueryFullProcessImageNameW(p,0,file,&size)!=0;
    auto name=wcsrchr(file,L'\\');
    ok=ok && name && (!_wcsicmp(name,L"\\ChatGPT.exe")||!_wcsicmp(name,L"\\Codex.exe"));
    if(ok){
        if(GetPackageFamilyName(p,&n,package)==ERROR_SUCCESS) ok=!_wcsnicmp(package,L"OpenAI.Codex_",13);
        else ok=wcsstr(file,L"\\WindowsApps\\OpenAI.Codex_")!=nullptr;
        ok=ok&&!wcsstr(file,L"\\resources\\");
    }
    CloseHandle(p); return ok;
}
inline HWND anyHost(){
    HWND h=nullptr;
    EnumWindows([](HWND w,LPARAM param)->BOOL{
        if(!codex(w))return TRUE;
        *reinterpret_cast<HWND*>(param)=w;return FALSE;
    },LPARAM(&h)); return h;
}
struct Heading { RECT area;std::wstring text; };
inline void assignHeaders(std::vector<Dock>& panes,const std::vector<Heading>& headers){
    for(size_t i=0;i<panes.size();i++){
        auto& d=panes[i];
        int start=i?(panes[i-1].card.right+d.card.left)/2:d.window.left;
        int end=i+1<panes.size()?(d.card.right+panes[i+1].card.left)/2:d.window.right;
        for(auto& b:headers){
            if(b.area.left<start||b.area.left>=end||b.area.bottom>d.card.top||
                b.area.right<d.card.left||b.area.left>d.card.right)continue;
            d.names.push_back(b.text);
        }
    }
}
// Dot shares both the app process and the ProseMirror editor. Only the Codex
// composer has a separate model selector next to its context indicator below the edit area.
inline bool modelSelector(const RECT& editor,const RECT& icon,const RECT& control,int type,int dpi){
    const auto px=[dpi](int logical){return MulDiv(logical,dpi,96);};
    LONG y=(icon.top+icon.bottom)/2;
    return type==UIA_ButtonControlTypeId && y>=editor.bottom &&
        control.top<y && control.bottom>y && control.left>=icon.right &&
        control.left-icon.right<=px(30) && width(control)>=px(40) &&
        width(control)>height(control) && height(control)<=px(58);
}
struct Locator {
    ComPtr<IUIAutomation> ui;
    ComPtr<IUIAutomationTreeWalker> walker;
    struct Watch { Element e; RECT box; std::wstring title; };
    std::vector<Watch> watch;
    bool changed(){
        for(auto& item:watch){
            RECT b{};
            if(!rect(item.e.Get(),b)||!EqualRect(&b,&item.box))return true;
            if(!item.title.empty()){
                BSTR name{};item.e->get_CurrentName(&name);
                bool same=name&&item.title==name;SysFreeString(name);if(!same)return true;
            }
        }
        return false;
    }
    Locator(){
        if(SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&ui))))
            ui->get_ControlViewWalker(&walker);
    }
    Dock locate(HWND h,Element editor){
        Dock d{}; d.host=h;
        if(!walker||!h||!GetWindowRect(h,&d.window))return d;
        RECT er{};
        if(!rect(editor.Get(),er))return d;
        d.card=er;

        int dpi=GetDpiForWindow(h);if(!dpi)dpi=96;
        Element group=editor;
        for(int level=0;level<5 && group; ++level){
            Element parent;walker->GetParentElement(group.Get(),&parent);group=parent;
            RECT area{};
            if(!group)break;
            if(!rect(group.Get(),area)) continue;
            if(height(area)>height(er)+420)break;
            struct Child{ Element e;RECT r;int type; };
            std::vector<Child> controls; Element node;
            walker->GetFirstChildElement(group.Get(),&node);
            int best=-1;
            for(int n=0;node&&n<64;n++){
                RECT r{}; CONTROLTYPEID type{};
                if(rect(node.Get(),r)&&SUCCEEDED(node->get_CurrentControlType(&type))){
                    if(type==UIA_ImageControlTypeId && width(r)<80 && height(r)<80 &&
                       r.top>=er.top && r.left>area.left+width(area)/3 && r.top>=area.bottom-120)
                        best=(int)controls.size();
                    controls.push_back({node,r,type});
                }
                Element next;walker->GetNextSiblingElement(node.Get(),&next);node=next;
            }
            if(best<0)continue;
            const auto& icon=controls[best];
            d.ref=icon.r; d.left=area.left; Element model;
            const LONG y=(d.ref.top+d.ref.bottom)/2;
            for(auto& c:controls) {
                if(c.r.top>=y||c.r.bottom<=y||height(c.r)>105)continue;
                if(c.r.right<=d.ref.left)d.left=std::max(d.left,c.r.right);
                if(modelSelector(er,d.ref,c.r,c.type,dpi)){d.row=c.r;model=c.e;}
            }
            if(!model)continue;
            watch.push_back({model,d.row,{}});
            watch.push_back({icon.e,icon.r,{}});d.valid=true;d.card=area;return d;
        }
        return d;
    }
    std::vector<Dock> scan(HWND h){
        std::vector<Dock> out;
        if(!ui||!walker)return out;
        Element root;ui->ElementFromHandle(h,&root); if(!root)return out;
        ComPtr<IUIAutomationCondition> edit,button,doc,pair,cond;
        auto byType=[&](LONG t,ComPtr<IUIAutomationCondition>& c){
            VARIANT v{};v.vt=VT_I4;v.lVal=t;
            return SUCCEEDED(ui->CreatePropertyCondition(UIA_ControlTypePropertyId,v,&c));};
        if(!byType(UIA_EditControlTypeId,edit)||!byType(UIA_ButtonControlTypeId,button)||
           !byType(UIA_DocumentControlTypeId,doc)||
           FAILED(ui->CreateOrCondition(edit.Get(),button.Get(),&pair))||
           FAILED(ui->CreateOrCondition(pair.Get(),doc.Get(),&cond)))return out;
        ComPtr<IUIAutomationCacheRequest> cache;ui->CreateCacheRequest(&cache);if(!cache)return out;
        for(auto p:{UIA_BoundingRectanglePropertyId,UIA_ClassNamePropertyId,UIA_ControlTypePropertyId})
            cache->AddProperty(p);
        ComPtr<IUIAutomationElementArray> all;
        root->FindAllBuildCache(TreeScope_Descendants,cond.Get(),cache.Get(),&all);if(!all)return out;
        int len=0;all->get_Length(&len);
        RECT frame{};GetWindowRect(h,&frame);
        int dpi=GetDpiForWindow(h);
        std::vector<Heading> headers;
        std::wstring document;
        for(int i=0;i<len;i++){
            Element e;all->GetElement(i,&e);if(!e)continue;
            RECT b{},in{};e->get_CachedBoundingRectangle(&b);
            if(!IntersectRect(&in,&frame,&b)||width(in)<20)continue;
            int t{};e->get_CachedControlType(&t);
            if(t==UIA_EditControlTypeId){
                BSTR cl{};e->get_CachedClassName(&cl);
                bool match=cl&&(!wcscmp(cl,L"ProseMirror")||!wcsncmp(cl,L"ProseMirror ",12));
                SysFreeString(cl);
                if(!match||width(in)<100)continue;
                auto d=locate(h,e);
                // Reject non-Codex panes before assigning headers or consulting last-route.
                if(d.valid){out.push_back(d);watch.push_back({e,b,{}});}
            }else if(t==UIA_DocumentControlTypeId || (t==UIA_ButtonControlTypeId &&
                       b.top-frame.top<MulDiv(145,dpi,96)&&width(b)>MulDiv(38,dpi,96))){
                BSTR name{};e->get_CurrentName(&name);
                if(name&&*name){
                    if(t==UIA_ButtonControlTypeId){
                        BSTR cl{};e->get_CachedClassName(&cl);
                        bool header=cl&&(wcsstr(cl,L"no-drag")||wcsstr(cl,L"tab-trigger"));
                        SysFreeString(cl);
                        if(header){headers.push_back({b,name});watch.push_back({e,b,name});}
                    }
                    else if(document.empty()){document=name;watch.push_back({e,b,name});}
                }
                SysFreeString(name);
            }
        }
        std::sort(out.begin(),out.end(),[](const Dock&a,const Dock&b){
            return a.card.left==b.card.left?a.card.top<b.card.top:a.card.left<b.card.left;});
        assignHeaders(out,headers);
        if(out.size()==1)out.front().document=document;
        return out;
    }
};

