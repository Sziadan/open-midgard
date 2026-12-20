// Build two eight-pose ACT actions with a distinct marker on every frame.
g_resMgr.RegisterType("spr","data\\sprite\\",new CSprRes());
g_resMgr.RegisterType("act","data\\sprite\\",new CActRes());
const auto put16=[](std::vector<u8>& b,u16 v){b.push_back(static_cast<u8>(v));b.push_back(static_cast<u8>(v>>8));};
const auto put32=[](std::vector<u8>& b,u32 v){for(int i=0;i<4;++i)b.push_back(static_cast<u8>(v>>(8*i)));};
const auto write=[&](const std::filesystem::path& path,const std::vector<u8>& bytes){
    std::ofstream f(path,std::ios::binary);f.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    Require(f.good(),"synthetic pet taming resource write failed");
};
// Full white panel plus a six-pixel RGB mark exercise list0, clip
// placement, palette transparency and non-bit0 flip flags.
std::vector<u8> spr{'S','P',1,2};put16(spr,2);put16(spr,0);
put16(spr,196);put16(spr,256);put16(spr,196*256);spr.insert(spr.end(),196*256,1);
put16(spr,6);put16(spr,4);std::vector<u8> mark;
for(int y=0;y<4;++y)for(int x=0;x<6;++x){
    const u8 index=(y==3 && x==2)?0:static_cast<u8>(2+x/2);mark.push_back(index);if(!index)mark.push_back(1);
}
put16(spr,static_cast<u16>(mark.size()));spr.insert(spr.end(),mark.begin(),mark.end());
std::array<u8,1024> palette{};palette[4]=palette[5]=palette[6]=255;
palette[8]=255;palette[13]=255;palette[18]=255;
spr.insert(spr.end(),palette.begin(),palette.end());
write(assets/"data"/"sprite"/"SlotMachine.spr",spr);
// ACT205 has two 16-byte range rectangles per motion, then clips,
// event and attachment fields; action1 is required after selection.
std::vector<u8> act{'A','C',5,2,2,0};act.resize(16,0);
const auto clip=[&](int x,int y,int index,int flags,int type,int width,int height,u32 zoom){
    put32(act,static_cast<u32>(x));put32(act,static_cast<u32>(y));put32(act,index);put32(act,flags);
    act.insert(act.end(),{0,0,0,0});put32(act,zoom);put32(act,zoom);
    put32(act,123);put32(act,type);put32(act,width);put32(act,height);
};
for(int action=0;action<2;++action){put32(act,8);
    for(int frame=0;frame<8;++frame){
        act.resize(act.size()+32,0);put32(act,2);
        // Loader converts ACT centers to top-lefts using declared
        // sizes/zoom; source owner then draws actual SPR dimensions.
        clip(0,0,0,0,0,196,256,0x3f800000);
        clip((frame+2)*2,2,1,action?2:0,1,6,4,0x40000000);
        put32(act,0xffffffff);put32(act,0);
    }
}
put32(act,0);put32(act,0x40800000);put32(act,0x40800000);
write(assets/"data"/"sprite"/"SlotMachine.act",act);
auto* sourceAct=g_resMgr.GetAs<CActRes>("SlotMachine.act");
auto* sourceSpr=g_resMgr.GetAs<CSprRes>("SlotMachine.spr");
Require(sourceAct && sourceAct->GetMotionCount(0)==8 && sourceAct->GetMotionCount(1)==8
    && sourceSpr && sourceSpr->GetSprite(0,1),"synthetic taming ACT/SPR did not load through production resource loaders");
Require(sourceAct->GetMotion(0,0)->sprClips.size()==2
    && sourceAct->GetMotion(0,0)->sprClips[0].x==-98 && sourceAct->GetMotion(0,0)->sprClips[0].y==-128
    && sourceAct->GetMotion(0,0)->sprClips[1].x==-1 && sourceAct->GetMotion(0,0)->sprClips[1].y==-1,
    "ACT center-to-top-left source fixture oracle differs");
