#include "../cpp/config.hpp"
#include "../cpp/api.hpp"
#include <cassert>
#include <iostream>

int main() {
    Settings cfg;
    cfg.base=L"http://127.0.0.1:18080/v1";
    Control ctl;
    auto models=api::models(cfg,ctl);
    if (models.kind!=Kind::Models) {
        std::cerr<<"models: "<<U8(models.message)<<"\n";
        auto result=api::request(cfg,L"/models","",ctl);
        std::cerr<<result.status<<" "<<result.body.size()<<" "<<U8(result.error)<<"\n";
        return 1;
    }
    assert(models.models.size()==16);
    for (int mode=Fresh;mode<=Pyramid;++mode) {
        cfg.mode=(Mode)mode;
        bool cut=false;
        cfg.copies=64;
        cfg.prompt=L"测试🟠";
        ChatLog h;
        if (mode!=Fresh && mode!=Stuff) h={{true,"a"},{false,"abc"}};
        auto msgs=compose(cfg,h,"🟠🟠",2,42,cut);
        assert(estimate(msgs)<=42 && msgs.front().user && msgs.back().user);
        assert((mode!=Stuff && mode!=Pyramid) || cut);
        for (auto& m:msgs) assert(U8(ToW(m.text))==m.text);
    }

    cfg.mode=Echo;
    cfg.interval=0;
    cfg.rounds=1;
    cfg.output=500;
    cfg.budget=100;
    int calls=0;
    vector<Update> events;
    auto emit=[&](Update e){events.push_back(e);};
    auto transient=[&](Settings&, const ChatLog& chat, int cap, Control&) {
        assert(cap+estimate(chat)==100);
        ++calls;
        if (calls==1) return Reply{"",0,0,429,L"429"};
        return Reply{"ok",2,5,200,L""};
    };
    runSession(cfg,ctl,transient,emit);
    assert(calls==2 && events.size()==3 && events[0].kind==Kind::Retry);
    assert(events[1].sample.n==1 && events[1].sample.total==7);
    events.clear();
    auto fatal=[](Settings&,const ChatLog&,int,Control&){return Reply{"",0,0,401,L"401"};};
    runSession(cfg,ctl,fatal,emit);
    assert(events.size()==1 && events.front().kind==Kind::Error);
    cfg.budget=16;
    runSession(cfg,ctl,transient,emit);
    assert(calls==2 && events.back().kind==Kind::End);

    Form form;
    form.field[Budget]=L"12.3";
    try { form.read(); assert(false); } catch (const wstring&) {}
    form.field[Key]=L"dummy";
    form.setBase(L"https://example.org/v1/");
    assert(form.field[Key].empty() && form.field[Base]==L"https://example.org/v1");
    std::cout<<"engine tests passed\n";
}
