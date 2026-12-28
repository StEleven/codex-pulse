#pragma once
// Read-only, short lived SQLite handles. Never choose a conversation by activity.
struct LocalDb {
    sqlite3* db{};
    explicit LocalDb(const wchar_t* file){
        auto path=utf8(home+file);
        if(sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READONLY|SQLITE_OPEN_NOMUTEX,nullptr)!=SQLITE_OK){
            if(db)sqlite3_close(db);
            db=nullptr;
        }
    }
    LocalDb(const LocalDb&)=delete;
    ~LocalDb(){if(db)sqlite3_close(db);}
};
wstring routeId(){
    LocalDb settings(L"\\.codex-global-state.sqlite");
    sqlite3_stmt* st=nullptr;wstring id;
    if(settings.db&&sqlite3_prepare_v2(settings.db,
        "SELECT value FROM settings WHERE key='desktop-last-route-v1' AND scope LIKE 'electron-owner-atoms:%' LIMIT 2",
        -1,&st,nullptr)==SQLITE_OK&&sqlite3_step(st)==SQLITE_ROW){
        auto p=(const char*)sqlite3_column_text(st,0);
        if(p){
            auto route=logdata::get(p,"route");
            if(route.starts_with("/local/")&&route.size()>=43)id.assign(route.begin()+7,route.begin()+43);
        }
        if(sqlite3_step(st)!=SQLITE_DONE)id.clear();
    }
    sqlite3_finalize(st);return id;
}
Session lookup(sqlite3* db,const wstring& value,bool byId,const wstring& route={}){
    Session result{};
    if(!db||value.empty())return result;
    sqlite3_stmt* st=nullptr;
    const char* sql=byId?
        "SELECT id,rollout_path,tokens_used FROM threads WHERE id=?1":
        "SELECT id,rollout_path,tokens_used FROM threads WHERE name=?1 OR ((name IS NULL OR name='') AND title=?1) "
        "ORDER BY id=?2 DESC LIMIT 2";
    if(sqlite3_prepare_v2(db,sql,-1,&st,nullptr)==SQLITE_OK){
        sqlite3_bind_text16(st,1,value.c_str(),-1,SQLITE_STATIC);
        if(!byId)sqlite3_bind_text16(st,2,route.c_str(),-1,SQLITE_STATIC);
        if(sqlite3_step(st)==SQLITE_ROW){
            auto col=[&](int i)->wstring {auto p=(const wchar_t*)sqlite3_column_text16(st,i);return p?p:L"";};
            result={col(0),L"",col(1),sqlite3_column_int64(st,2)};
            if(result.id!=route&&sqlite3_step(st)!=SQLITE_DONE)result={};
        }
    }
    sqlite3_finalize(st);
    return result;
}
struct Binding { Dock dock;Session chat; };
std::vector<Binding> matchPanes(std::vector<Dock> panes,sqlite3* db,const wstring& route){
    std::vector<Binding> result;
    for(auto& d:panes){
        Session s{};
        if(!d.document.empty())s=lookup(db,d.document,false,route);
        if(s.id.empty())for(auto& name:d.names){
            s=lookup(db,name,false,route);
            if(!s.id.empty())break;
        }
        if(s.id.empty()&&!route.empty()&&d.document.empty()&&d.names.empty())
            s=lookup(db,route,true);
        d.names.clear();d.document.clear();
        result.push_back({std::move(d),std::move(s)});
    }
    return result;
}
std::vector<Binding> identify(std::vector<Dock> panes,bool onlyHost){
    if(panes.empty())return {};
    const auto route=onlyHost&&panes.size()==1?routeId():L"";
    LocalDb state(L"\\state_5.sqlite");
    return matchPanes(std::move(panes),state.db,route);
}
std::mutex dockLock;
std::vector<Binding> measured;
std::atomic<HWND> requested{};
std::atomic_bool running=true;
HANDLE wake;
std::vector<HWND> visibleHosts(HWND primary){
    std::vector<HWND> result;
    if(codex(primary))result.push_back(primary);
    EnumWindows([](HWND h,LPARAM p)->BOOL{
        auto& v=*reinterpret_cast<std::vector<HWND>*>(p);
        if((v.empty()||v.front()!=h)&&codex(h))v.push_back(h);
        return TRUE;
    },LPARAM(&result));
    return result;
}
void tracker(){
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    {
        Locator loc;
        ULONGLONG next=0;
        HWND prior{};
        while(running){
            auto h=requested.load();
            if(h&&h==prior&&GetTickCount64()<next&&!loc.changed()){
                WaitForSingleObject(wake,600);continue;
            }
            prior=h;loc.watch.clear();
            std::vector<Binding> found;
            if(h){
                auto hosts=visibleHosts(h);
                for(auto w:hosts){
                    auto v=identify(loc.scan(w),hosts.size()==1);
                    for(auto& item:v)found.push_back(std::move(item));
                }
            }
            next=GetTickCount64()+(found.empty()||found.front().chat.id.empty()?1300:6000);
            { std::lock_guard<std::mutex> guard(dockLock);measured.swap(found); }
            WaitForSingleObject(wake,h?600:INFINITE);
        }
    }
    CoUninitialize();
}
