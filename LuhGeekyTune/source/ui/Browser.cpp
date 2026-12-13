#include "Editor.h"
namespace yt::ui {
void Editor::setOverlay(Overlay o){
    overlay=o;hover=-1;hint.clear();hits.clear();
    search.setVisible(overlay==Browser);
    input.setVisible(overlay==Naming);
    if(overlay==Naming && isShowing())input.grabKeyboardFocus();
    repaint();
}
void Editor::filterSounds(){
    String q=search.getText().trim();
    if(q.isEmpty()){showCategory(cat);return;}
    offset=0;choices.clear();hits.clear();hover=-1;
    auto normal=[](String t){return t.toLowerCase().replaceCharacter(0xeb,'e').replaceCharacter(0xef,'i').replaceCharacter(0xf6,'o').replaceCharacter(0xfc,'u');};
    q=normal(q);
    for(int i=0;i<proc.getNumPrograms();++i){
        auto& item=bank()[i];
        if(normal(item.name+" "+item.category).contains(q))choices.push_back(i);
    }
    for(int i=0;i<int(proc.users.size());++i)if(normal(proc.users[i].getFileNameWithoutExtension()).contains(q))choices.push_back(-i-1);
    repaint();
}
void Editor::showCategory(int category){
    search.setText("",false); hits.clear();hover=-1;
    cat=jlimit(0,categories.size()-1,category);choices.clear();offset=0;
    if(cat==categories.size()-1){
        selectedUser=-1;
        for(size_t i=0;i<proc.users.size();++i){
            choices.push_back(int(i));
            if(proc.users[i].getFileNameWithoutExtension()==proc.userName())selectedUser=int(i);
        }
    }else for(int i=0;i<proc.getNumPrograms();i++)if(bank()[i].category==categories[cat])choices.push_back(i);
    repaint();
}
void Editor::showBank(){
    proc.rescan();setOverlay(Browser);
    showCategory(proc.userName().isNotEmpty()?categories.size()-1:categories.indexOf(bank()[proc.getCurrentProgram()].category));
    auto selected=cat==categories.size()-1?selectedUser:proc.getCurrentProgram();
    for(int i=0;i<(int)choices.size();i++)if(choices[i]==selected)offset=(i/20)*20;
}
void Editor::browser(Graphics& g){
    card(g,{70,44,940,637});
    text(g,"Preset browser",{98,63,248,41},26,frost,1);
    text(g,String(proc.getNumPrograms())+" FACTORY PRESETS",{100,103,250,22},12,soft,4);
    button(g,{707,73,133,36},id::keep,"Keep scale",p[id::keep]!=0);
    button(g,{850,73,72,36},Save,"Save");
    button(g,{932,73,55,36},Close,"X",false,"Close preset browser");
    line(g,99,140,984,140,rim);
    bool searching=search.getText().trim().isNotEmpty();
    bool user=!searching && cat==categories.size()-1;
    for(int i=0;i<categories.size();++i){
        R r(93,155.f+48*i,218,44);
        hot(r,Category+i);
        bool on=!searching&&i==cat;
        if(on||heat[Category+i]>.01f)fill(g,r,on?tint:rim.withAlpha(.5f*heat[Category+i]));
        if(on)fill(g,{r.getX(),r.getY()+8,3,28},mint,1.5f);
        int count=i==categories.size()-1?int(proc.users.size()):int(std::count_if(bank().begin(),bank().end(),[&](auto& item){return item.category==categories[i];}));
        text(g,categories[i],r.reduced(14,0).withTrimmedRight(27),17,on?frost:soft,1);
        right(g,String(count),r.reduced(12,0),14,on?mint:soft,2);
    }
    line(g,328,155,328,651,rim);
    for(int i=offset;i<int(choices.size())&&i<offset+20;++i){
        int k=choices[i],j=i-offset;
        R r(348.f+(j/10)*323,159.f+(j%10)*43,313,39);
        bool personal=user||k<0;
        if(k<0)k=-k-1;
        bool selected=personal?k==selectedUser:k==proc.getCurrentProgram()&&proc.userName().isEmpty();
        float t=heat[Entry+j];
        String title=personal?proc.users[k].getFileNameWithoutExtension():bank()[k].name;
        String hintText=personal?title:bank()[k].description;
        hot(r,Entry+j,hintText);
        fill(g,r,(selected?tint:Colour(0xff202439)).interpolatedWith(Colour(0xff424766),t*.8f));
        if(selected)outline(g,r,mint.withAlpha(.62f));
        mid(g,String(i+1).paddedLeft('0',2),r.withWidth(41),14,selected?mint:soft,2);
        text(g,title,r.withTrimmedLeft(43).withTrimmedRight(13),15.8f,frost,1);
    }
    if(choices.empty())mid(g,searching?"No matching sounds":"Save a preset to find it here.",{347,289,625,62},18,soft);
    if(user&&selectedUser>=0)button(g,{98,608,203,36},Remove,"Delete selected");
    else if(!user&&!searching)text(g,"FACTORY   /   READ ONLY",{103,607,208,37},12,soft,4);
    int pages=std::max(1,(int(choices.size())+19)/20);
    String detail=(hover>=Entry&&hint.isNotEmpty())?hint:(searching?String("Matches"):categories[cat])+"   /   "+String(choices.size())+" presets";
    text(g,detail,{349,602,469,47},14.5f,soft);
    if(pages>1){
        button(g,{829,607,41,35},Back,"<");
        mid(g,String(offset/20+1)+" / "+String(pages),{873,607,64,35},14.5f,frost,2);
        button(g,{941,607,41,35},Forward,">");
    }
}
void Editor::modal(Graphics& g){
    card(g,{319,254,442,216});
    text(g,overlay==Naming?"Save preset":"Delete preset?",{350,273,370,43},23,frost,1);
    if(overlay==Delete)text(g,"Move "+proc.users[selectedUser].getFileNameWithoutExtension()+" to the "+trashName()+"?",{350,319,379,54},16,soft);
    button(g,{502,400,104,39},Cancel,"Cancel");
    button(g,{617,400,113,39},overlay==Naming?Accept:Confirm,overlay==Naming?"Save":"Delete",true);
}
}

