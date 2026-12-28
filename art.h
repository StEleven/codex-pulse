#pragma once
// Native port of Antigravity Codex Theme 1.6.6, telemetry-renderer.mjs and
// 30-telemetry.css. MIT, Copyright (c) 2026 Antigravity Codex Theme Contributors.
using logdata::Usage;
using logdata::nowMs;
constexpr int panelW=362,panelH=510,pad=12;
int layoutMode=0;
bool stepCache=false;
wstring pct(I n,I d){return d?to_wstring(std::llround(n*100./d))+L"%":L"--";}
wstring shortN(I n){return n?compact(n):L"0";}
wstring full(I n){
    auto s=to_wstring(n);
    for(int i=int(s.size())-3;i>0;i-=3)s.insert(i,L",");
    return s;
}
wstring seconds(I ms){return ms>0?fixed1(ms/1000.)+L"s":L"--";}
wstring clockLabel(I sec){
    if(!sec)return L"--";
    ULARGE_INTEGER tt{};tt.QuadPart=(sec+11644473600LL)*10000000;
    FILETIME ft{tt.LowPart,tt.HighPart},local{};SYSTEMTIME st{};
    if(!FileTimeToLocalFileTime(&ft,&local)||!FileTimeToSystemTime(&local,&st))return L"--";
    wchar_t buf[32];swprintf_s(buf,L"%02d/%02d %02d:%02d",st.wMonth,st.wDay,st.wHour,st.wMinute);
    return buf;
}
struct Values {
    wstring tps,total,cache,ctx=L"--",ttft=L"--",out=L"--",ctxSize=L"--";int state=0,level=0;
};
Values numbers(const Meter&m,I fallback=0){
    Values v{L"--",compact(m.total()?m.total():fallback),stepCache?pct(m.step.hit,m.step.input):pct(m.cached,m.in)};
    if(m.speed>0)v.tps=wstring(m.held?L"~":m.estimate?L"≈":L"")+to_wstring(std::max(1LL,std::llround(m.speed)));
    v.state=m.state(nowMs());v.ttft=seconds(m.first);v.out=compact(m.turn);
    if(m.compacted)v.ctx=L"reset";
    else if(m.context()&&m.limit){
        v.ctx=pct(m.context(),m.limit);
        v.ctxSize=compact(m.context())+L"/"+compact(m.limit);
        v.level=m.context()*100>=m.limit*90?2:m.context()*100>=m.limit*75?1:0;
    }
    return v;
}
wstring label(const Values&v){return v.tps+L" tok/s   ·   "+v.total+L" tok   ·   Ctx "+v.ctx+L"   ·   Cache "+v.cache;}
wstring keyOf(const Values&v){
    return label(v)+v.ttft+v.out+v.ctxSize+to_wstring(v.state)+to_wstring(v.level)+to_wstring(layoutMode);
}
Color rgb(int hex,int a=255){return Color(BYTE(a),BYTE(hex>>16),BYTE(hex>>8),BYTE(hex));}
struct Canvas{
    Graphics& g;bool dark;
    int bg,base,ink,sub,muted,edge,blue,indigo,green,mist,track,pale;
    Canvas(Graphics& ctx,bool d):g(ctx),dark(d){
        bg=d?0x232323:0xffffff;base=d?0x2e2e2f:0xf6f7f9;ink=d?0xf5f5f5:0x0d0f12;
        sub=d?0xc9cbd2:0x4b5563;muted=d?0xa3a8b4:0x707a89;edge=d?0x404043:0xe6e8ed;
        blue=d?0x6da6ff:0x2b7fff;green=d?0x34d399:0x059669;indigo=d?0xa29bff:0x6366f1;
        mist=d?0x667085:0xcbd5e1;track=d?0x434345:0xeceef1;pale=d?0x293c59:0xeaf2ff;
        g.SetSmoothingMode(SmoothingModeAntiAlias);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    }
    int stateColor(int state)const{return state==3?0xe34f58:state==2?0xf59e0b:state==1?blue:green;}
    void box(float x,float y,float w,float h,float radius,int c,int a=255){
        if(w<=0||h<=0)return;
        SolidBrush b(rgb(c,a));float D=std::min({w,h,2*radius});
        if(D<0.5f){g.FillRectangle(&b,x,y,w,h);return;}
        GraphicsPath p;p.AddArc(x,y,D,D,180,90);p.AddArc(x+w-D,y,D,D,270,90);
        p.AddArc(x+w-D,y+h-D,D,D,0,90);p.AddArc(x,y+h-D,D,D,90,90);p.CloseFigure();g.FillPath(&b,&p);
    }
    void dot(float x,float y,float r,int c,int a=255){SolidBrush b(rgb(c,a));g.FillEllipse(&b,x-r,y-r,2*r,2*r);}
    void status(float x,float y,int kind){
        int c=stateColor(kind);dot(x,y,kind==1?5.6f:4.7f,c,43);dot(x,y,2.9f,c);
    }
    void line(float x,float y,float xx,float yy,int c,float w=1){
        Pen pen(rgb(c),w);pen.SetStartCap(LineCapRound);pen.SetEndCap(LineCapRound);g.DrawLine(&pen,x,y,xx,yy);
    }
    void text(float x,float y,float w,const wstring&s,int c,float size=11,bool bold=false,int align=0,bool ui=false){
        if(s.empty()||w<=0)return;
        Font f(ui?L"Segoe UI":L"Microsoft YaHei UI",size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
        StringFormat fmt(StringFormat::GenericTypographic());
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        fmt.SetAlignment(StringAlignment(align));fmt.SetLineAlignment(StringAlignmentCenter);
        SolidBrush b(rgb(c));g.DrawString(s.c_str(),-1,&f,RectF(x,y-14.f,w,28.f),&fmt,&b);
    }
    void bar(float x,float y,float w,I a,I b,I total,int ca,int cb,float h=6){
        box(x,y,w,h,h/2,track);
        if(total<=0)return;
        float filled=w*std::min(1.f,float(a+b)/float(total));
        float part=filled*float(a)/float(std::max(1LL,a+b));
        if(a&&b&&filled>10)part=std::clamp(part,3.f,filled-3);
        box(x,y,part-(b&&part>2?0.7f:0.f),h,3,ca);
        box(x+part,y,filled-part,h,3,cb);
    }
};
// Match the Windows composer at 13 logical pixels. Measure complete proportional
// runs only on layout changes, using the same shaping and DPI as the painter.
struct Line {
    wstring s; int pixels=0,h=0;float scale=1;int level=0,status=0,warning=0;
    float size=13;
    struct Run {wstring text;float x;bool accent;};
    std::vector<Run> runs;
};
inline void barFormat(StringFormat& fmt){
    fmt.SetFormatFlags(StringFormatFlagsNoWrap|StringFormatFlagsNoClip|StringFormatFlagsMeasureTrailingSpaces);
    fmt.SetLineAlignment(StringAlignmentCenter);
}
Line layout(const Values&v,UINT dpi,int available){
    float z=dpi/96.f;
    wstring speed=v.tps+L" tok/s",ctx=L"Ctx "+v.ctx,cache=L"Cache "+v.cache;
    const wstring sep=L"  ·  ";
    wstring fullLine=speed+sep+L"TTFT "+v.ttft+sep+L"Ctx "+v.ctxSize+L" ("+v.ctx+L")"+sep+L"Out "+v.out;
    wstring compactLine=speed+sep+ctx+sep+cache;
    wstring plain=speed+sep+v.total+L" tok"+sep+ctx+sep+cache;
    wstring choices[]={layoutMode==2?fullLine:layoutMode==1?compactLine:plain,
        layoutMode==0?speed+L" · "+v.total+L" · "+ctx+L" · "+v.cache:compactLine,
        v.tps+L"/s · "+v.total+L" · "+v.cache};
    Bitmap bm(1,1,PixelFormat32bppPARGB);Graphics g(&bm);g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    StringFormat fmt(StringFormat::GenericTypographic());barFormat(fmt);
    for(int i=0;i<3;i++){
        Line l;l.s=choices[i];l.scale=z;l.level=i;l.status=v.state;l.warning=v.level;l.h=int(std::ceil(22*z));
        l.size=i==2?12.f:13.f;
        Font face(L"Segoe UI",l.size*z,FontStyleRegular,UnitPixel);
        float x=21*z;
        auto append=[&](const wstring& text,bool accent){
            if(text.empty())return;
            RectF r;
            g.MeasureString(text.c_str(),-1,&face,PointF(0,0),&fmt,&r);
            l.runs.push_back({text,x/z,accent});x+=r.Width;
        };
        size_t pos=l.s.find(L"Ctx ");
        if(pos!=wstring::npos){
            size_t stop=l.s.find(L" · ",pos);if(stop==wstring::npos)stop=l.s.size();
            append(l.s.substr(0,pos),false);append(l.s.substr(pos,stop-pos),true);append(l.s.substr(stop),false);
        }else append(l.s,false);
        l.pixels=int(std::ceil(x+8*z));
        if(l.pixels<=available)return l;
    }
    return {};
}
void paint(Graphics& g,const Line& l,bool dark,bool edit,bool hover=false){
    auto saved=g.Save();g.ScaleTransform(l.scale,l.scale);Canvas c(g,dark);
    float w=l.pixels/l.scale;
    c.box(0,0,w,22,11,edit?c.pale:c.base,edit||hover?252:4);
    c.status(10,11,l.status);
    int ink=hover||edit?c.ink:(dark?0xe5e7eb:0x1b1f23);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    Font face(L"Segoe UI",l.size,FontStyleRegular,UnitPixel);
    StringFormat fmt(StringFormat::GenericTypographic());barFormat(fmt);
    for(const auto& run:l.runs){
        int color=ink;
        if(l.warning&&run.accent)color=l.warning==2?(dark?0xf87171:0xdc2626):(dark?0xfbbf24:0xb45309);
        SolidBrush brush(rgb(color));
        g.DrawString(run.text.c_str(),-1,&face,RectF(run.x,-.55f,w-run.x,22),&fmt,&brush);
    }
    g.Restore(saved);
}

struct Panel : Canvas{
    const Meter& m;
    Values v;
    I now;
    int tab,offset,selected=-1;bool speeds=false,wallSpeed=false;
    Panel(Graphics& gg,bool d,const Meter& data,int page,int scroll,I time):Canvas(gg,d),m(data),v(numbers(data)),now(time),tab(page),offset(scroll){}
    void legend(float x,float y,int color,const wstring& s,float w){dot(x+3,y,2.7f,color);text(x+11,y,w-11,s,sub,10.4f);}
    void row(float y,const wstring& title,const wstring& meta,I n,I k,I total,int ca,int cb,const wstring& a,const wstring& b){
        text(17,y,150,title,ink,11.6f,true);text(161,y,183,meta,sub,11,false,2);
        bar(17,y+12,328,n,k,total,ca,cb);
        legend(17,y+31,ca,a,155);legend(181,y+31,cb,b,165);
    }
    void tile(float x,const wstring& name,const wstring& value,const wstring& note,int color){
        box(x,46,105,72,10,base);text(x+9,60,91,name,sub,10.5f);
        text(x+9,82,93,value,color,value.size()>8?14.f:17.5f,true);text(x+9,105,93,note,muted,10);
    }
    void overview(){
        auto& u=m.step;auto& t=m.round;
        int ctx=v.level==2?0xe34f58:v.level==1?0xd97706:blue;
        I dur=m.duration();
        auto speedText=wallSpeed?(dur&&m.turn?fixed1(m.turn*1000./dur):L"--"):v.tps;
        tile(16,wallSpeed?L"端到端均速  ›":L"本轮生成速度  ›",speedText+(speedText==L"--"?wstring():L" t/s"),wallSpeed?L"含工具等待":L"首字 "+v.ttft,ink);
        tile(128.5f,L"上下文窗口",m.compacted?L"已压缩":v.ctx,m.limit?L"上限 "+compact(m.limit):L"等待上限",ctx);
        tile(241,L"累计缓存命中",pct(m.cached,m.in),L"本步 "+pct(u.hit,u.input),green);
        row(140,L"当前上下文",m.context()&&m.limit?shortN(m.context())+L" / "+compact(m.limit)+L"  ·  余 "+shortN(std::max(0LL,m.limit-m.context())):L"等待新用量",
            m.compacted?0:u.input-u.hit+u.output,m.compacted?0:u.hit,m.limit,ctx,dark?0x4679bc:0x93c5fd,
            L"新增及输出 "+shortN(u.input-u.hit+u.output),L"缓存 "+shortN(u.hit));
        row(200,L"本步输出",m.steps?L"第 "+to_wstring(m.steps)+L" 步   ·   "+full(u.output)+L" tok":L"等待本轮首步",
            m.steps?u.think:0,m.steps?u.output-u.think:0,m.steps?u.output:0,indigo,blue,
            L"思考 "+(m.steps?full(u.think):L"--"),L"正文 / 工具 "+(m.steps?full(u.output-u.think):L"--"));
        row(260,L"本轮合计",to_wstring(m.steps)+L" 步  ·  "+seconds(m.duration())+L"  ·  "+shortN(t.output)+L" tok",
            t.think,t.output-t.think,t.output,indigo,blue,L"思考 "+shortN(t.think),L"正文 / 工具 "+shortN(t.output-t.think));
        line(17,314,345,314,edge);
        text(17,333,190,L"当前会话累计",ink,12.5f,true);
        text(165,333,180,full(m.total())+L" tok",ink,12,true,2);
        row(359,L"累计输入量",shortN(m.in)+L"  ·  命中率 "+pct(m.cached,m.in),
            m.in-m.cached,m.cached,m.in,mist,green,L"新增 "+shortN(m.in-m.cached),L"缓存读取 "+shortN(m.cached));
        row(418,L"累计输出量",full(m.out)+L" tok",m.thinking,m.out-m.thinking,m.out,indigo,blue,
            L"思考 "+shortN(m.thinking),L"正文 / 工具 "+shortN(m.out-m.thinking));
    }
    void stepsPage(){
        text(17,63,180,L"本轮调用明细",ink,14,true);
        text(168,63,177,L"共 "+to_wstring(m.steps)+L" 步  ·  最新在上",muted,11,false,2);
        auto& t=m.round;
        int chosen=int(m.recent.size())-1-offset-selected;
        if(selected>=0&&chosen>=0){
            auto& u=m.recent[chosen];
            auto rate=u.ms?L"≈"+to_wstring(std::llround(1000.*u.output/u.ms))+L" tok/s":L"--";
            row(94,L"第 "+to_wstring(m.steps-offset-selected)+L" 步  ·  "+rate,L"生成 "+seconds(u.ms)+L"   ·   "+full(u.output)+L" tok",
                u.think,u.output-u.think,u.output,indigo,blue,L"思考 "+full(u.think),L"正文 / 工具 "+full(u.output-u.think));
        }else row(94,L"本轮输入量",full(t.input)+L" tok",t.input-t.hit,t.hit,t.input,mist,green,
            L"新增 "+shortN(t.input-t.hit),L"缓存 "+shortN(t.hit));
        box(15,143,332,29,7,base);
        auto table=[&](float y,wstring a,wstring b,wstring c,wstring d,wstring e,bool hdr){
            int col=hdr?sub:ink;
            text(22,y,35,a,col,11,hdr);text(54,y,63,b,col,11,hdr,2);text(120,y,67,c,hdr?sub:green,11,hdr,2);
            text(193,y,66,d,col,11,hdr,2);text(263,y,73,e,col,11,hdr,2);
        };
        table(157,L"步骤",L"输入",L"命中",L"思考",L"输出",true);
        int count=int(m.recent.size());
        for(int j=0;j<8&&offset+j<count;j++){
            auto& u=m.recent[count-offset-j-1];float y=189.f+30*j;
            if(j==selected)box(15,y-14,332,28,6,pale);
            table(y,to_wstring(m.steps-offset-j),shortN(u.input),pct(u.hit,u.input),shortN(u.think),shortN(u.output),false);
            if(j<7)line(20,y+15,341,y+15,edge,.65f);
        }
        if(!count)text(20,252,322,L"等待本轮第一次用量记录",muted,12,false,1);
        text(16,444,174,selected>=0?L"再次点击该行返回本轮统计":L"点击任一步查看用时和速度",muted,10.3f);
        if(count>8){
            text(186,444,78,L"‹  较新",offset?blue:muted,11,true,1);
            text(267,444,78,L"更早  ›",offset+8<count?blue:muted,11,true,1);
        }
    }
    void quota(float y,const logdata::Quota& q){
        bool expired=q.reset&&q.reset<=now/1000;
        auto left=std::clamp(100LL-std::llround(q.used),0LL,100LL);
        wstring name=q.minutes==10080?L"每周额度":q.minutes==300?L"5 小时额度":to_wstring(q.minutes)+L" 分钟额度";
        text(17,y,137,name,ink,11.5f,true);text(149,y,195,expired?L"等待更新":L"剩余 "+to_wstring(left)+L"%",expired?muted:green,12,true,2);
        bar(17,y+12,328,expired?0:left,0,100,left<=15?0xe59128:green,mist);
        text(17,y+31,328,L"重置时间  "+clockLabel(q.reset),muted,10.7f);
    }
    void trends(){
        text(17,62,160,speeds?L"本会话速度趋势":L"本会话输出趋势",ink,13,true);
        box(239,49,106,26,8,pale);
        text(239,62,106,speeds?L"查看输出量  ›":L"查看生成速度  ›",blue,11,true,1);
        auto h=m.history;if(m.steps)h.push_back({m.round,m.steps,m.duration(),m.speed});
        int n=std::min(20,int(h.size()));I peak=0;
        if(speeds)for(auto& entry:h){entry.usage.output=std::llround(entry.tps);entry.usage.think=0;}
        for(int i=int(h.size())-n;i<int(h.size());i++){auto a=h[i].usage.output;peak=std::max(a,peak);}

        box(16,81,330,122,11,base);
        if(!n)text(26,140,310,L"暂无已记录的调用",muted,11,false,1);
        else{
            for(int j=0;j<3;j++)line(30,104.f+31*j,331,104.f+31*j,edge,.85f);
            float slot=303.f/std::max(8,n);
            for(int j=0;j<n;j++){
                auto& u=h[h.size()-n+j].usage;
                float x=31+slot*j,heightPx=std::max(2.f,70.f*float(u.output)/float(std::max(1LL,peak)));
                float w=std::min(21.f,slot*.67f);
                box(x,172-heightPx,w,heightPx,3,blue);
                float th=heightPx*float(u.think)/float(std::max(1LL,u.output));
                if(th>1)box(x,172-th,w,th,2,indigo);
            }
            if(speeds)legend(31,188,blue,L"本轮平均速度",146);
            else {legend(31,188,indigo,L"思考",61);legend(97,188,blue,L"正文 / 工具",103);}
            text(194,188,138,L"峰值 "+compact(peak)+(speeds?L" t/s":L" tok"),muted,10.5f,false,2);
        }
        text(17,225,328,(m.truncated?L"已读取片段  ·  ":L"会话  ·  ")+to_wstring(m.turns)+L" 轮提问   /   "+to_wstring(m.calls)+L" 次调用   ·   图示近 "+to_wstring(n)+L" 轮",sub,11);
        line(17,246,345,246,edge);
        text(17,267,145,L"账户额度快照",ink,13,true);
        text(164,267,181,m.quotaAt?clockLabel(m.quotaAt/1000):L"",muted,10.8f,false,2);
        if(m.primary.used>=0)quota(300,m.primary);
        else text(17,323,328,L"当前日志未提供额度记录",muted,11);
        if(m.secondary.used>=0)quota(365,m.secondary);
        text(17,445,328,L"来自本对话最近一次上报，重置后等待新记录",muted,10.6f);
    }
    void render(bool locked){
        for(int i=11;i>0;i--)box(-float(i),2.f-i,panelW+2.f*i,panelH+2.f*i,15.f+i,0x0f172a,3);
        box(-.75f,-.75f,panelW+1.5f,panelH+1.5f,15,edge);box(0,0,panelW,panelH,14,bg);
        int state=m.state(now);
        status(21,23,state);text(33,23,132,state==1?L"本轮最新调用":state==2?L"等待新记录":state==3?L"异常或已中止":m.in?L"最近一次调用":L"等待用量",ink,12.2f,true);
        text(152,23,159,m.model,muted,10.6f,false,2,true);
        if(locked){line(333,19,341,27,sub,1.5f);line(333,27,341,19,sub,1.5f);}
        else{dot(338,23,3,muted);line(338,23,338,29,muted,1.4f);}
        if(tab==1)stepsPage();else if(tab==2)trends();else overview();
        drawTabs();
    }
    void drawTabs(){
        line(16,467,346,467,edge);
        // Keep the outlines fixed across selections. Grid-fitting separate text
        // runs at fractional DPI can shift individual glyphs by a device pixel.
        const wchar_t* labels[]={L"会话概览",L"本轮明细",L"趋势与额度"};
        FontFamily family(L"Microsoft YaHei UI");
        for(int i=0;i<3;i++){
            const bool active=tab==i;
            const float x=16.f+111*i,cy=475.f+27.f/2;
            if(active)box(x,475,106,27,8,pale);
            GraphicsPath glyphs;
            RectF inkBounds;
            if(glyphs.AddString(labels[i],-1,&family,FontStyleRegular,12.f,PointF(0,0),
                                StringFormat::GenericTypographic())!=Ok||
               glyphs.GetBounds(&inkBounds)!=Ok||inkBounds.Width<=0){
                text(x,cy,106,labels[i],active?blue:sub,12.f,false,1);
                continue;
            }
            Matrix shift;
            shift.Translate(x+53-inkBounds.X-inkBounds.Width/2,cy-inkBounds.Y-inkBounds.Height/2);
            glyphs.Transform(&shift);
            SolidBrush fill(rgb(active?blue:sub));
            g.FillPath(&fill,&glyphs);
            if(active){
                Pen emphasis(rgb(blue),.28f);emphasis.SetLineJoin(LineJoinRound);
                g.DrawPath(&emphasis,&glyphs);
            }
        }
    }
};


