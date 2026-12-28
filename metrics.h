#pragma once
// Only inspect the JSON keys used by the meter. String values are borrowed views
// over a single log line. No transcript or tool arguments are copied into history.
namespace logdata {
using V = std::string_view;
using I = long long;
inline void space(V &s) { while (!s.empty() && (unsigned char)s[0] <= 32) s.remove_prefix(1); }
inline size_t quoted(V s) {
    for (size_t i=1; i<s.size(); ++i) {
        if (s[i]=='\\') ++i;
        else if (s[i]=='"') return i+1;
    }
    return 0;
}
inline size_t endValue(V s) {
    if (s.empty()) return 0;
    if (s[0]=='"') return quoted(s);
    if (s[0]!='{' && s[0]!='[') return std::min(s.size(),s.find_first_of(",}] \t\r\n"));
    size_t depth=0;
    for(size_t i=0;i<s.size();++i) {
        char c=s[i];
        if(c=='"') {auto n=quoted(s.substr(i)); if(!n)return 0; i+=n-1;}
        else if(c=='{'||c=='[') ++depth;
        else if((c=='}'||c==']') && --depth==0) return i+1;
    }
    return 0;
}
inline V get(V s,V key) {
    space(s);
    if(s.empty()||s[0]!='{') return {};
    s.remove_prefix(1);
    for(;;) {
        space(s); if(s.empty()||s[0]!='"') return {};
        size_t n=quoted(s); if(n<2) return {};
        bool match=s.substr(1,n-2)==key;
        s.remove_prefix(n); space(s);
        if(s.empty()||s[0]!=':') return {};
        s.remove_prefix(1); space(s);
        n=endValue(s); if(!n)return {};
        if(match) return s[0]=='"'?s.substr(1,n-2):s.substr(0,n);
        s.remove_prefix(n); space(s);
        if(s.empty()||s[0]!=',') return {};
        s.remove_prefix(1);
    }
}
inline I num(V s,V key) {
    auto v=get(s,key); I x=0;
    if(!v.empty()) std::from_chars(v.data(),v.data()+v.size(),x);
    return x>0 && x<1000000000000000LL ? x:0;
}
inline I stamp(V v) {
    if(v.size()<20 || v[10]!='T' || v.back()!='Z')return 0;
    auto read=[&](int start,int count){int n=0; for(int i=0;i<count;++i) n=n*10+(v[start+i]-'0'); return WORD(n);};
    SYSTEMTIME t{read(0,4),read(5,2),0,read(8,2),read(11,2),read(14,2),read(17,2),0};
    if(v[19]=='.') for(size_t i=20,m=100;i<v.size()-1 && m;i++,m/=10)
        t.wMilliseconds+=WORD((v[i]-'0')*m);
    FILETIME f{}; if(!SystemTimeToFileTime(&t,&f))return 0;
    return ((I(f.dwHighDateTime)<<32)+f.dwLowDateTime)/10000-11644473600000LL;
}

struct Usage {
    I input{},hit{},output{},think{},ms{};
    I sum() const {return input+output;}
    void add(const Usage& u){input+=u.input;hit+=u.hit;output+=u.output;think+=u.think;ms+=u.ms;}
};
inline Usage parseUsage(V data){
    I i=num(data,"input_tokens"),o=num(data,"output_tokens");
    return {i,std::min(i,num(data,"cached_input_tokens")),o,std::min(o,num(data,"reasoning_output_tokens")),0};
}
struct Quota {
    double used=-1;I minutes=0,reset=0;
    void read(V data){
        auto val=get(data,"used_percent");double n=0;
        if(val.empty()||std::from_chars(val.data(),val.data()+val.size(),n).ec!=std::errc{}||!(n>=0&&n<=100))return;
        used=n;minutes=num(data,"window_minutes");reset=num(data,"resets_at");
    }
};
inline I nowMs(){
    FILETIME f{};GetSystemTimeAsFileTime(&f);
    return ((I(f.dwHighDateTime)<<32)+f.dwLowDateTime)/10000-11644473600000LL;
}
struct Summary {Usage usage;I steps{},wall{};double tps{};};
struct Meter {
    Usage step{},round{};
    Quota primary{},secondary{};
    I lastSeen=0,limit=0,thinking=0,steps=0,calls=0,turns=0,begin=0,wall=0,accounted=0,quotaAt=0;
    bool error=false,compacted=false,truncated=false;
    std::wstring model;
    std::vector<Usage> recent;
    std::vector<Summary> history;
    bool slow(I now)const{return active&&lastSeen>0&&now-lastSeen>45000;}
    int state(I now)const{return error?3:slow(now)?2:active?1:0;}
    I context()const{return compacted?0:step.sum();}
    I duration()const{return active&&begin?std::max(0LL,nowMs()-begin):wall;}
    void endRound(){
        if(!steps)return;
        if(history.size()>=64)history.erase(history.begin());
        history.push_back({round,steps,wall,speed});
    }
    I in=0,out=0,cached=0,base=0,response=0,boundary=0,elapsed=0,turn=0,first=0;
    bool baseline=false,active=false,known=false,estimate=false,held=false,hadUsage=false,modern=false;
    double speed=0;
    std::vector<std::pair<I,I>> times;
    I total() const {return in+out;}
    void interval(I a,I b) {
        if(a<=0||b<=a||b-a>600000)return;
        // Disjoint sorted intervals. In-order events append in constant time.
        auto it=times.end();
        while(it!=times.begin() && (it-1)->second>=a)--it;
        auto from=it;
        while(it!=times.end() && it->first<=b) {
            a=std::min(a,it->first); b=std::max(b,it->second);
            elapsed-=it->second-it->first; ++it;
        }
        auto pos=times.erase(from,it);
        times.insert(pos,{a,b}); elapsed+=b-a;
    }
    void observe(V line) {
        auto kind=get(line,"type");
        if(kind=="compacted"){compacted=true;return;}
        if(kind!="event_msg" && kind!="response_item" && kind!="token_usage_record") return;
        auto p=get(line,"payload"), ev=get(p,"type");
        I t=stamp(get(line,"timestamp"));
        if(t>0)lastSeen=t;
        if(ev=="error"||ev=="turn_aborted")error=true;
        if(ev=="token_count"){
            auto info=get(p,"info"),rates=get(p,"rate_limits");
            if(auto n=num(info,"model_context_window"))limit=n;
            if(!rates.empty()&&(get(rates,"limit_id")=="codex"||get(rates,"limit_id").empty())){
                if(!get(get(rates,"primary"),"used_percent").empty()){
                    primary={};secondary={};primary.read(get(rates,"primary"));secondary.read(get(rates,"secondary"));quotaAt=t;
                }
            }
        }
        if(kind=="response_item") {
            if(!active||!t) return;
            if(ev=="function_call"||ev=="custom_tool_call") {
                if(t>boundary&&boundary>0) { interval(boundary,t); estimate=true; }
                boundary=t;
            } else if(ev=="function_call_output"||ev=="custom_tool_call_output") boundary=t;
            return;
        }
        if(kind=="event_msg" && ev=="task_started"){
            endRound();++turns;steps=accounted=wall=0;round={};recent.clear();begin=t;error=false;
            if(auto n=num(p,"model_context_window"))limit=n;
            baseline=hadUsage;base=out; response=turn=elapsed=first=0; speed=0; boundary=t;
            active=known=true; estimate=held=false; times.clear(); return;
        }
        if(ev=="task_complete"||ev=="turn_aborted"){
            wall=num(p,"duration_ms");if(!wall&&begin&&t>begin)wall=t-begin;
            active=held=false; first=num(p,"time_to_first_token_ms"); return;
        }
        if(ev=="item_completed"){
            auto type=get(get(p,"item"),"type");
            if(type=="Reasoning"||type=="AgentMessage")
                interval(num(p,"started_at_ms"),num(p,"completed_at_ms"));
            else if(active&&speed>0) held=true;
            boundary=t; return;
        }
        bool isModern=kind=="token_usage_record";
        if(!isModern && (ev!="token_count"||modern))return;
        V usage=isModern?get(p,"thread_token_usage"):get(get(p,"info"),"total_token_usage");
        I i=num(usage,"input_tokens"),o=num(usage,"output_tokens");
        if(i+o<=0)return;
        if(isModern)modern=true;
        if(in==i&&out==o&&hadUsage)return;
        auto detail=isModern?get(p,"usage"):get(get(p,"info"),"last_token_usage");
        auto u=parseUsage(detail);
        if(u.sum()>0){
            u.ms=std::max(0LL,elapsed-accounted);accounted=elapsed;
            compacted=false;error=false;step=u;++calls;
            if(known){
                ++steps;round.add(u);
                if(recent.size()>=128)recent.erase(recent.begin());
                recent.push_back(u);
            }
        }
        thinking=std::min(o,num(usage,"reasoning_output_tokens"));
        auto modelName=get(p,"model");
        if(!modelName.empty()&&modelName.size()<40&&modelName.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_")==V::npos)
            model.assign(modelName.begin(),modelName.end());
        if(isModern)response+=u.output;
        in=i; out=o; cached=std::min(i,num(usage,"cached_input_tokens"));
        if(t>0)boundary=t;
        if(known){
            turn=isModern?response:(baseline?std::max(0LL,out-base):round.output);
            if(elapsed>0 && turn>0){
                const double s=1000.0*turn/elapsed;
                if(s<=10000){ speed=s; held=false; }
            }
        }
        hadUsage=true;
    }
};
struct Tail {
    Meter data;
    std::wstring path;
    std::string partial;
    I offset=0;
    DWORD slot=0;
    bool started=false,skip=false;
    void feed(V s) {
        while(!s.empty()){
            auto end=s.find('\n'); auto part=s.substr(0,end);
            if(!skip && partial.size()+part.size()>4*1024*1024) {skip=true; partial.clear();}
            if(end==V::npos){if(!skip)partial.append(part);return;}
            if(!skip){
                if(partial.empty()) data.observe(part);
                else {partial.append(part); data.observe(partial);}
            }
            partial.clear(); if(partial.capacity()>131072)std::string().swap(partial);
            skip=false; s.remove_prefix(end+1);
        }
    }
    // Scan backwards in small blocks to find the current turn, including the
    // previous usage sample when possible. Memory is independent of log length.
    static I tailStart(HANDLE h,I size){
        constexpr I MiB=1024*1024;
        if(size<=12*MiB)return 0;
        I end=size, floor=std::max(0LL,size-32*MiB);
        char chunk[65536];
        while(end>floor){
            LARGE_INTEGER pos{}; pos.QuadPart=std::max(floor,end-I(sizeof(chunk)));
            DWORD n=0;
            if(!SetFilePointerEx(h,pos,nullptr,FILE_BEGIN) ||
               !ReadFile(h,chunk,DWORD(end-pos.QuadPart),&n,nullptr)||!n)break;
            V block(chunk,n);
            if(block.find("\"task_started\"")!=V::npos)
                return std::min(size-12*MiB,std::max(floor,pos.QuadPart-128*1024));
            if(pos.QuadPart==floor)break;
            end=pos.QuadPart+24;
        }
        return size-12*MiB;
    }
    bool update(const std::wstring& file){
        if(path!=file){*this=Tail{}; path=file;}
        if(path.empty())return false;
        HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,
            OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE)return false;
        BY_HANDLE_FILE_INFORMATION info{};
        if(!GetFileInformationByHandle(h,&info)){ CloseHandle(h);return false;}
        const I size=(I(info.nFileSizeHigh)<<32)+info.nFileSizeLow;
        if(!started||size<offset||slot!=info.nFileIndexLow||size-offset>8*1024*1024) {
            data=Meter{};partial.clear();slot=info.nFileIndexLow;started=true;
            // Backtrack to a turn boundary if available, never scan the entire archive.
            offset=tailStart(h,size);
            skip=false;
            data.truncated=offset>0;
            if(offset){
                LARGE_INTEGER before{};before.QuadPart=offset-1;char c=0;DWORD n=0;
                if(SetFilePointerEx(h,before,nullptr,FILE_BEGIN))ReadFile(h,&c,1,&n,nullptr);
                skip=c!='\n';
            }
        }
        if(offset<size){
            LARGE_INTEGER pos{}; pos.QuadPart=offset;
            if(!SetFilePointerEx(h,pos,nullptr,FILE_BEGIN)){ CloseHandle(h);return false;}
            char buf[32768]; DWORD n=0;
            while(offset<size && ReadFile(h,buf,DWORD(std::min<I>(sizeof(buf),size-offset)),&n,nullptr)&&n){
                feed(V(buf,n));offset+=n;
            }
        }
        CloseHandle(h);return true;
    }
};
}
