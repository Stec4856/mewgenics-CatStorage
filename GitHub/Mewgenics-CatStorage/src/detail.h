/*
 * detail.h — 原生猫详情面板（CatStatsDrawer）当前详情猫的只读解析（纯 C，zig cc 可编译）
 *
 * 用法：在 CatStorage.c 中 #include "session.h" 之前包含本文件。
 *   依赖宿主已定义的符号：readable()、rd()/rdu()/rdb()、is_type()、
 *   scene_components()/CompList、HC_ID、HC_EXISTS。
 *
 * 提供：
 *   static int64_t detail_cat(uintptr_t scene);
 *     返回原生详情面板当前展示猫的 sql 编号；面板未打开、不存在、
 *     或无法唯一确认时返回 0。绝不猜测。
 *
 * 证据（本地 roomcatlist_source/src/native_actions.cpp:120-133 与
 *       game_reader.cpp 的快照构建逻辑，纯只读核对）：
 *
 *   1. native_actions.cpp `OpenNativeCat`：原生打开猫详情后校验
 *        Ptr(cat_drawer + 0x78) == component        —— cat_drawer(CatStatsDrawer)+0x78
 *                                                     就是"当前详情猫"的 HouseCat 组件指针
 *        Ptr(drawer_ui + 0x58) == Ptr(cat_drawer + 0x38)  —— HouseDrawerUI+0x58 为当前活动
 *                                                     面板指针；cat_drawer+0x38 是详情
 *                                                     面板自身对象；两者相等才说明详情
 *                                                     面板确实处于打开状态
 *      `MarkNativeCat` 刷新前也做了完全相同的双重校验。
 *   2. game_reader.cpp:376-381：cat_drawer/drawer_ui 必须满足
 *      Pointer(component + 0x20) == scene（组件归属当前场景），
 *      类型经 RTTI 严格匹配 ".?AVCatStatsDrawer@glaiel@@" / ".?AVHouseDrawerUI@glaiel@@"。
 *   3. 静态反汇编自校验（本机正式版 Build 25143593，SHA256 4127CD6A…EB77EA）：
 *      House::update = exe+0x1E5110、HouseCat vtable RTTI 链路与 CatStorage.c 既有
 *      常量一致，确认同一构建。CatStatsDrawer 构造函数（exe+0x1ACE50）确实把
 *      +0x78/0x88/0x98/0xA8 清零——它们是一组并列指针字段，+0x78 是详情主体猫，
 *      其余候选（0x88/0x98/0xA8 等）为族谱亲属等缓存，因此必须读 +0x78，
 *      不能凭"哪只猫在场景里"猜。
 *
 * 校验链（任一环不满足即返回 0，绝不误选）：
 *   a. 场景内唯一 CatStatsDrawer、唯一 HouseDrawerUI，均 +0x20 归属本场景；
 *   b. 面板打开：rd(drawer_ui+0x58) != 0 且 == rd(cat_drawer+0x38)；
 *   c. cat = rd(cat_drawer+0x78) 非空，是同一场景内的 HouseCat 组件
 *      （+0x20 归属场景、RTTI 匹配、exists 标志有效、sql 编号为正）。
 *
 * 未验证点（诚实声明）：以上偏移语义来自 roomcatlist 源码的同型校验，未经本机实机
 *   对照测试；该源码面向同一构建（director 0x13DAC30 等常量一致）。家族树展开时
 *   面板缓存的其他猫指针不影响本判断，因为只读 +0x78。
 *
 * 本模块只读内存，不写游戏、不碰存档、不做注入。
 */
#ifndef CRYO_DETAIL_H
#define CRYO_DETAIL_H

/* 在场景中定位某一类型的组件（RTTI 严格校验且 +0x20 归属该场景）。
 * 恰好一个实例时返回其地址；没有或多个实例返回 0（不可确认）。 */
static uintptr_t detail_find_component(uintptr_t scene, const char *type){
    CompList cl;
    if(!scene_components(scene,&cl))return 0;
    uintptr_t found=0;
    for(uint32_t i=0;i<cl.size;i++){
        uintptr_t comp=((uintptr_t*)cl.data)[i];
        if(!comp)continue;
        if(rd(comp+0x20)!=scene)continue;
        if(!is_type(comp,type))continue;
        if(found)return 0;
        found=comp;
    }
    return found;
}

/* 当前详情猫编号；面板未打开或无法唯一确认返回 0。 */
static int drawer_busy;
static int64_t detail_cat(uintptr_t scene){
    drawer_busy=1;
    static uintptr_t last_scene,cat_drawer,drawer_ui;
    static ULONGLONG retry;
    if(last_scene!=scene){last_scene=scene;cat_drawer=drawer_ui=0;retry=0;}
    if(!cat_drawer||!drawer_ui){
        ULONGLONG now=GetTickCount64();if(now<retry)return 0;
        retry=now+500;
        cat_drawer=detail_find_component(scene,".?AVCatStatsDrawer@glaiel@@");
        drawer_ui=detail_find_component(scene,".?AVHouseDrawerUI@glaiel@@");
        if(!cat_drawer||!drawer_ui)return 0;
    }
    if(rd(cat_drawer+0x20)!=scene||rd(drawer_ui+0x20)!=scene||!is_type(cat_drawer,".?AVCatStatsDrawer@glaiel@@")||!is_type(drawer_ui,".?AVHouseDrawerUI@glaiel@@")){
        cat_drawer=drawer_ui=0;return 0;
    }
    if(!readable(cat_drawer,0x80)||!readable(drawer_ui,0x60))return 0;
    /* 详情面板必须处于打开状态：HouseDrawerUI 的活动面板正是该 draw 面板对象 */
    uintptr_t open=rd(drawer_ui+0x58);
    drawer_busy=open!=0;
    if(!open||open!=rd(cat_drawer+0x38))return 0;
    uintptr_t cat=rd(cat_drawer+0x78);
    if(!cat||rd(cat+0x20)!=scene)return 0;
    if(!is_type(cat,".?AVHouseCat@glaiel@@"))return 0;
    if(!rdb(cat+HC_EXISTS))return 0;
    int64_t id=(int64_t)rdu(cat+HC_ID);
    return id>0?id:0;
}

#endif /* CRYO_DETAIL_H */
