#pragma once
#include "app.hpp"

using namespace theme;

void App::button(Canvas& c,int id, RectF r,const wstring& title,Icon icon,bool active,ARGB fill,ARGB fg) {
    if (active) hits.push_back({id,r});
    if (!active) { fg = muted; fill = raised; }
    c.rect(r,fill,8,active && hover == id ? fg : fill == raised ? edge : 0);
    float cy = r.Y + r.Height/2;
    c.icon(icon,r.X + (title.empty() ? r.Width/2 : 20),cy,17,fg);
    if (!title.empty()) c.text(r.X+31,cy,r.Width-35,title,14,fg,true,AL_CENTER);
}

void App::header(Canvas& c) {
    c.rect({0,0,width,72},rail);
    c.line(0,72,width,72);
    c.rect({24,17,38,38},orange,11);
    c.icon(Flame,43,36,31,bg);
    c.text(73,35,166,L"Token Burner",23,ink,true,AL_LEFT,true);
    c.rect({236,25,43,22},raised,6);
    c.text(236,36,43,L"v3.0",12,label,true,AL_CENTER,true);
    float x = width-24;
    bool active = locked();
    bool stopping = active && control.stop;
    button(c,StartRun,{x-123,16,123,40},stopping ? L"停止中" : fetching ? L"取消" :
        running ? L"停止运行" : L"开始运行",active ? Stop : Play,!stopping,orange,bg);
    x -= 135;
    if (running) button(c,PauseRun,{x-94,16,94,40},control.paused ? L"继续" : L"暂停",
                        control.paused ? Play : Pause,!stopping);
    else button(c,Reset,{x-94,16,94,40},L"重置",Refresh,!fetching && (!rows.empty() || !entries.empty()));
    x -= 118;
    c.line(x,23,x,49,edge);
    c.icon(Clock,x-118,36,17,muted);
    c.text(x-104,35,94,timerText((Count)elapsed),16,label,true,AL_CENTER,true);
    wstring status = fetching ? L"获取模型中" : !running ? state : !control.paused ? L"运行中" :
                     control.busy ? L"等待暂停" : L"已暂停";
    auto tone = active ? (control.paused ? amber : green) : failed ? red : rows.empty() ? muted : green;
    c.dot(x-223,36,8,(tone&0xffffff)|0x20000000); c.dot(x-223,36,4,tone);
    c.text(x-211,36,82,status,14,tone,true);
}

void App::sidebar(Canvas& c) {
    float bottom = height-40;
    c.rect({0,73,side,bottom-73},rail);
    c.line(side,73,side,bottom);
    float left=23, w=side-46;
    float spacing=std::min(97.f,(bottom-332)/6);
    float fieldH=std::min(41.f,spacing-29);
    auto section = [&](float y,Icon icon,const wchar_t* title) {
        c.icon(icon,left+10,y,21,orange);
        c.text(left+29,y,116,title,16,ink,true);
    };
    auto field = [&](int id,float x,float y,float fw,const wchar_t* caption,const wchar_t* hint=L"") {
        c.text(x,y,fw,caption,13,label);
        RectF r{x,y+17,fw,fieldH};
        bool disabled = locked() || (id==Copies && form.mode!=Stuff && form.mode!=Pyramid);
        if (!disabled) hits.push_back({Edit+id,r});
        bool focused = id==editing || menu==Edit+id;
        c.rect(r,box,7,focused ? orange : hover==Edit+id && !disabled ? muted : edge);
        if (editing == id) return;
        wstring s = form.field[id];
        if (id == Strategy) s = wstring(modes[form.mode])+L"    /    "+names[form.mode];
        if (id == Protocol) s = wires[form.wire];
        if (id == Key && !s.empty()) s = L"••••••••••••";
        if ((id==Budget || id==Rounds || id==Context) && s==L"0") s=L"不限";
        float cy = r.Y+r.Height/2;
        bool dropdown = id==Strategy || id==Protocol;
        if (dropdown || id==Key) c.icon(id==Key?Lock:Chevron,r.GetRight()-19,cy,16,muted);
        c.text(x+11,cy,fw-(dropdown||id==Key?42:21),s.empty()?hint:s,14,
               disabled || s.empty() ? muted : ink);
    };
    section(105,Link,L"接口配置");
    float right = side-23;
    wstring provider = L"自定义";
    for (auto& p : presets) if (form.field[Base]==p.base) provider = p.name;
    if (!locked()) hits.push_back({Edit+Provider,{right-126,88,126,34}});
    c.text(right-126,105,108,provider,13,orange,true,AL_RIGHT);
    c.icon(Chevron,right-7,106,15,orange);
    float y=145;
    field(Base,left,y,w,L"API 地址",L"留空使用离线模拟"); y+=spacing;
    field(Key,left,y,w,L"API Key",L"仅在本次打开期间保留"); y+=spacing;
    field(Model,left,y,w-92,L"模型",L"输入模型名称");
    button(c,Fetch,{right-84,y+17,84,fieldH},L"获取",Refresh,!locked(),raised,label);
    y+=spacing;
    c.line(left,y+3,right,y+3);
    section(y+34,Sliders,advanced?L"高级参数":L"运行参数");
    hits.push_back({Advanced,{right-108,y+17,108,34}});
    c.text(right-108,y+34,90,advanced?L"返回基础":L"高级设置",13,hover==Advanced?orange:label,false,AL_RIGHT);
    c.icon(advanced?Prev:Next,right-7,y+34,15,label);
    y+=73;
    float half = (w-14)/2;
    if (!advanced) {
        field(Strategy,left,y,w,L"运行模式"); y+=spacing;
        field(Output,left,y,half,L"单轮输出上限");
        field(Copies,right-half,y,half,L"放大倍数"); y+=spacing;
        field(Rounds,left,y,half,L"最大轮数");
        field(Interval,right-half,y,half,L"轮间隔（秒）"); y+=spacing;
        field(Budget,left,y,half,L"Token 预算");
        field(Context,right-half,y,half,L"输入上限");
        c.text(left,y+fieldH+44,w,L"轮数、预算或输入上限填 0 表示不限",12,muted);
    } else {
        field(Protocol,left,y,w,L"请求协议"); y+=spacing;
        field(Prompt,left,y,w,L"自定义提示词",L"留空使用内置提示词"); y+=spacing;
        field(InputPrice,left,y,half,L"输入价 / 百万");
        field(OutputPrice,right-half,y,half,L"输出价 / 百万"); y+=spacing;
        field(Temperature,left,y,half,L"温度（0 – 2）");
        c.text(right-half,y+19,half,L"单价以美元计",13,muted);
        c.text(right-half,y+42,half,L"填 0 不计费",13,muted);
    }
}

void App::metrics(Canvas& c,RectF r) {
    float w=(r.Width-48)/4;
    bool priced = session.inputPrice || session.outputPrice;
    const Count total=input+output;
    struct KPI { Icon icon; ARGB tone; const wchar_t* caption; wstring value,unit; };
    KPI items[] = {
        {Layers,orange,L"累计消耗",Num(total),L"tokens"},
        {Repeat,blue,L"已完成轮次",Num(rows.size()),session.rounds ? L"/ "+Num(session.rounds) : L"轮"},
        {Gauge,green,L"平均速率",elapsed>0?Num((Count)std::round(total/elapsed)):L"0",L"tok/s"},
        {Coin,amber,L"预计花费",priced?Money(cost):L"—",priced?L"USD":L"未设置单价"}
    };
    for (int i=0;i<4;++i) {
        auto& k=items[i];
        float x = r.X+(w+16)*i;
        c.card({x,r.Y,w,r.Height});
        c.rect({x+18,r.Y+16,30,30},(k.tone&0xffffff)|0x19000000,8);
        c.icon(k.icon,x+33,r.Y+31,19,k.tone);
        c.text(x+57,r.Y+31,w-66,k.caption,14,label,true);
        float cy = r.Y+r.Height-35;
        int size = k.value.size() > 11 ? 20 : k.value.size()>8 || w<210 ? 26 : 32;
        auto unitW = (float)(k.unit.size()*8+10);
        if (!priced && i==3) unitW = 84;
        if (k.value.size()*size*.56f+unitW>w-32 && k.value.size()>=7) unitW=0;
        c.text(x+17,cy,w-32-unitW,k.value,size,i==0?orange:ink,true,AL_LEFT,true);
        if (unitW) c.text(x+w-unitW-18,cy+6,unitW,k.unit,13,muted,false,AL_RIGHT);
    }
}

void App::trend(Canvas& c,RectF r) {
    c.card(r);
    float x=r.X+21, y=r.Y+32, right=r.GetRight()-21;
    c.icon(Chart,x+10,y,21,orange);
    c.text(x+29,y,110,L"消耗趋势",16,ink,true);
    c.rect({right-124,y-16,124,32},box,8);
    for (int i=0;i<2;++i) {
        RectF btn{right-121+i*59,y-13,59,26};
        hits.push_back({i?Cumulative:PerRound,btn});
        if (i==cumulative) c.rect(btn,edge,6);
        c.text(btn.X,y,59,i?L"累计":L"每轮",13,i==cumulative?ink:muted,i==cumulative,AL_CENTER);
    }
    int count=std::min(60,(int)rows.size());
    int first=(int)rows.size()-count;
    auto value = [&](int i) { auto& s=rows[first+i]; return cumulative?s.total:s.input+s.output; };
    double peak=1;
    for (int i=0;i<count;++i) peak=std::max(peak,(double)value(i));
    const double scaleUnit = pow(10.,std::floor(log10(peak/4)));
    double top = std::ceil(peak/4/scaleUnit)*scaleUnit*4;
    if (!count) top=1000;
    float left=x+52, bottom=r.GetBottom()-42, h=bottom-r.Y-78, w=right-left-7;
    plot={left,bottom-h,w,h};
    for (int i=0;i<=4;++i) {
        float at=bottom-h*i/4;
        c.line(left,at,left+w,at,i?edge:border,1,i!=0);
        c.text(x-7,at,48,shortNumber(top*i/4),12,muted,false,AL_RIGHT,true);
    }
    vector<PointF> points;
    int div=std::max(1,(int)(w/54));
    int tick=std::max(1,(int)std::ceil((count-1.)/div));
    for (int i=0;i<count;++i) {
        float px=left+w*i/std::max(count-1,1),py=bottom-h*value(i)/top;
        points.push_back({px,py});
        if (i==count-1 || (i%tick==0 && count-1-i>=tick))
            c.text(px-34,bottom+21,68,L"#"+to_wstring(first+i+1),12,muted,false,AL_CENTER,true);
    }
    if (!count) {
        c.rect({left+w/2-125,bottom-h/2-22,250,44},panel,8);
        c.text(left,bottom-h/2,w,L"开始运行后显示消耗趋势",14,muted,false,AL_CENTER);
        return;
    }
    if (count>1) {
        // Monotone cubic tangents keep the line inside its measured local extrema.
        vector<float> slopes(count,0);
        for (int i=1;i<count-1;++i) {
            float a=points[i].Y-points[i-1].Y,b=points[i+1].Y-points[i].Y;
            if (a*b>0) slopes[i]=2*a*b/(a+b);
        }
        GraphicsPath curve;
        for (int i=1;i<count;++i) {
            auto a=points[i-1], b=points[i];
            float dx=(b.X-a.X)/3;
            curve.AddBezier(a,{a.X+dx,a.Y+slopes[i-1]/3},{b.X-dx,b.Y-slopes[i]/3},b);
        }
        LinearGradientBrush shade(PointF(left,bottom-h),PointF(left,bottom+1),Color(0x60ff7734),Color(0x03ff7734));
        auto fill=std::unique_ptr<GraphicsPath>(curve.Clone());
        fill->AddLine(points.back(),{left+w,bottom});
        fill->AddLine(left+w,bottom,left,bottom);
        fill->CloseFigure(); c.g.FillPath(&shade,fill.get());
        Pen p(Color(orange),2.7f);
        c.g.DrawPath(&p,&curve);
    }
    for (int i=0;i<count;++i) {
        auto a=points[i];
        if (i==count-1) c.dot(a.X,a.Y,10,0x32ff8149);
        if (count<26 || i==count-1) {
            c.dot(a.X,a.Y,4.6f,orange);
            c.dot(a.X,a.Y,2.4f,i==count-1?ink:panel);
        }
    }
    if (plot.Contains(mouse) && menu<0) {
        int idx=std::clamp((int)std::round((mouse.X-left)/w*(count-1)),0,count-1);
        auto p=points[idx]; auto& s=rows[first+idx];
        c.line(p.X,bottom-h,p.X,bottom,muted,1,true);
        c.dot(p.X,p.Y,5,orange); c.dot(p.X,p.Y,2,ink);
        float tx = p.X>left+w-202?p.X-190:p.X+10;
        float ty = std::clamp(p.Y-42,bottom-h,bottom-94);
        c.rect({tx,ty,180,94},0xff252933,10,edge);
        c.text(tx+11,ty+20,155,L"第 "+Num(s.n)+L" 轮",13,ink,true);
        c.text(tx+11,ty+20,155,Num(value(idx)),13,orange,true,AL_RIGHT);
        c.text(tx+11,ty+47,155,L"输入   "+Num(s.input),13,label);
        c.text(tx+11,ty+72,155,L"输出   "+Num(s.output),13,label);
    }
}

void App::composition(Canvas& c,RectF r) {
    c.card(r);
    float x=r.X+21, y=r.Y+32;
    c.icon(PieIcon,x+10,y,20,blue);
    c.text(x+29,y,162,L"用量构成",16,ink,true);
    float cx=r.X+r.Width/2, cy=r.Y+(r.Height-36)/2;
    float rad=std::min((r.Height-187)/2,r.Width*.29f);
    float ratio = input+output ? float(input)/(input+output) : 0;
    float thickness = rad*.235f;
    auto arc=[&](ARGB tone,float start,float angle) {
        Pen pen(Color(tone),thickness);
        c.g.DrawArc(&pen,cx-rad,cy-rad,rad*2,rad*2,start,angle);
    };
    arc(edge,0,360);
    if (input+output) {
        float sweep=ratio*360;
        float gap=std::min({4.f,sweep/2,(360-sweep)/2});
        if (input) arc(orange,-90+gap/2,sweep-gap);
        if (output) arc(blue,-90+sweep+gap/2,360-sweep-gap);
    }
    c.text(cx-rad,cy-10,2*rad,shortNumber(input+output),rad>64?25:20,ink,true,AL_CENTER,true);
    c.text(cx-rad,cy+15,2*rad,L"总 tokens",12,muted,false,AL_CENTER);
    for (int i=0;i<2;i++) {
        float line=r.GetBottom()-65+i*34;
        c.dot(x+5,line,4.5f,i?blue:orange);
        c.text(x+18,line,44,i?L"输出":L"输入",14,label);
        c.text(x+53,line,r.Width-170,Num(i?output:input),15,ink,true,AL_RIGHT,true);
        c.text(r.GetRight()-86,line,65,input+output?decimal((i?1-ratio:ratio)*100)+L"%":L"—",
               13,muted,false,AL_RIGHT,true);
    }
}

void App::history(Canvas& c,RectF r) {
    table=r; c.card(r);
    float x=r.X+22, right=r.GetRight()-22, y=r.Y+30;
    pageSize=std::max(1,(int)((r.Height-104)/36));
    int size=(int)(logs?entries.size():rows.size());
    int pages=std::max(1,(size+pageSize-1)/pageSize);
    page=std::clamp(page,0,pages-1);
    for (int i=0;i<2;++i) {
        float a=x+i*99;
        hits.push_back({i?Logs:Records,{a,y-22,83,45}});
        c.text(a,y,86,i?L"事件日志":L"轮次明细",15,logs==i?ink:muted,true);
        if (logs==i) c.rect({a+2,r.Y+55,59,3},orange,1.5f);
    }
    button(c,SaveCSV,{right-119,y-16,119,32},L"导出 CSV",Export,!rows.empty(),raised,label);
    button(c,Older,{right-163,y-14,28,28},L"",Next,page+1<pages);
    button(c,Newer,{right-272,y-14,28,28},L"",Prev,page>0);
    c.text(right-244,y,81,to_wstring(page+1)+L" / "+to_wstring(pages),13,label,false,AL_CENTER,true);
    c.rect({r.X+1,r.Y+58,r.Width-2,36},rail);
    const wchar_t* headings[] = {L"轮次",L"输入",L"输出",L"本轮用量",L"累计用量",L"用时",L"状态"};
    float pos[] = {0,.112f,.244f,.371f,.54f,.716f,.855f,1};
    float span=right-x;
    if (logs) {
        c.text(x,r.Y+76,140,L"时间",13,muted);
        c.text(x+140,r.Y+76,300,L"事件",13,muted);
    } else for (int j=0;j<7;++j) c.text(x+span*pos[j],r.Y+76,span*(pos[j+1]-pos[j]),headings[j],13,muted);
    if (size==0) {
        c.text(r.X,r.Y+94+(r.Height-94)/2,r.Width,logs?L"暂无事件":L"等待第一轮完成",14,muted,false,AL_CENTER);
        return;
    }
    float rowH=(r.Height-102)/pageSize;
    for (int i=0;i<pageSize;++i) {
        int idx=size-1-page*pageSize-i;
        if (idx<0) break;
        float cy=r.Y+94+(i+.5f)*rowH;
        if (i) c.line(x,cy-rowH/2,right,cy-rowH/2);
        if (logs) {
            auto& l=entries[idx];
            c.text(x,cy,140,l.stamp,14,muted,false,AL_LEFT,true);
            c.text(x+140,cy,span-140,l.message,14,l.color);
        } else {
            auto& s=rows[idx];
            wstring values[]={L"#"+Num(s.n),Num(s.input),Num(s.output),Num(s.input+s.output),Num(s.total),
                              decimal(s.seconds,2)+L" s"};
            for (int j=0;j<6;++j)
                c.text(x+span*pos[j],cy,span*(pos[j+1]-pos[j])-6,values[j],values[j].size()>12?12:15,
                       j==3?ink:j?label:muted,j==3,AL_LEFT,true);
            float a=x+span*pos[6];
            ARGB color=s.clipped||s.estimated?amber:green;
            c.icon(Check,a+8,cy,16,color);
            c.text(a+21,cy,span*(1-pos[6])-21,s.clipped?L"已裁剪":s.estimated?L"估算":L"已完成",13,color);
        }
    }
}

void App::footer(Canvas& c) {
    float y=height-20;
    c.rect({0,height-40,width,40},rail); c.line(0,height-40,width,height-40);
    bool offline=form.field[Base].empty();
    c.dot(28,y,4,offline?blue:green);
    c.text(39,y,side-48,(offline?L"离线模拟    /    ":L"在线接口    /    ")+form.field[Model],13,label);
    c.text(side+21,y,280,running?(control.busy?L"正在处理 1 个请求":control.paused?L"已暂停":L"等待下一轮"):
           fetching?L"正在获取模型":L"串行运行    ·    无在途请求",13,muted);
    Count budget=session.budget;
    if (!running && rows.empty()) {
        try { budget=(Count)form.number(Budget,L"",0,1e13); } catch (...) { budget=0; }
    }
    double frac = budget ? double(input+output)/budget : 0;
    c.text(width-636,y,362,L"预算  "+Num(input+output)+L"  /  "+(budget?Num(budget):L"不限"),13,label,false,AL_RIGHT);
    c.rect({width-257,y-3,155,6},edge,3);
    if (frac>0) c.rect({width-257,y-3,155.f*(float)std::min(frac,1.),6},frac>=1?red:orange,3);
    c.text(width-101,y,80,budget?decimal(frac*100)+L"%":L"—",13,label,true,AL_RIGHT,true);
}

void App::overlay(Canvas& c) {
    if (menu>=0) {
        int visible=std::min(7,(int)choices.size());
        int h=visible*38+12;
        float x=23, y=anchor.GetBottom()+5, w=menu==Fetch?435:side-46;
        if (y+h>height-15) y=anchor.Y-h-5;
        c.rect({x-5,y-1,w+10,(float)h+9},0x55000000,13);
        c.rect({x,y,w,(float)h},0xff20242c,10,edge);
        for (int i=0;i<visible;++i) {
            int idx=i+scroll;
            RectF item{x+6,y+6+i*38,w-12,37};
            hits.push_back({Item+idx,item});
            if (selected==idx || hover==Item+idx) c.rect(item,edge,6);
            c.text(x+13,item.Y+18,w-44,choices[idx],14,selected==idx?orange:ink);
            if (selected==idx) c.icon(Check,x+w-23,item.Y+18,16,orange);
        }
        if ((int)choices.size()>visible)
            c.rect({x+w-5,y+7+float(scroll*(h-14))/choices.size(),3,float(visible*(h-14))/choices.size()},muted,1.5f);
    } else if (now()<until) {
        float w=std::min(710.f,width-side-80),x=(width+side-w)/2;
        c.rect({x,height-101,w,44},0xff252a33,10,edge);
        c.text(x+12,height-79,w-24,notice,14,noticeColor,true,AL_CENTER);
    }
}

void App::paint(Graphics& graphics) {
    Canvas c(graphics);
    graphics.Clear(Color(bg));
    graphics.ScaleTransform(scale,scale);
    hits.clear();
    if (running) elapsed=now()-start;
    if (!running && rows.empty()) {
        try { session=form.read(); session.key.clear(); } catch (...) {}
    }
    header(c); sidebar(c);
    float left=side+22, w=width-left-22, kpi=height<860?101:114;
    float chartH=std::clamp((height-204)*.487f,288.f,470.f);
    float ring=std::clamp(w*.295f,263.f,389.f);
    metrics(c,{left,94,w,kpi});
    float y=94+kpi+18;
    trend(c,{left,y,w-ring-18,chartH});
    composition(c,{width-22-ring,y,ring,chartH});
    y+=chartH+18;
    history(c,{left,y,w,height-60-y});
    footer(c); overlay(c);
}


