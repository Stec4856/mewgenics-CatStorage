/* 25143593, slot 3, one game-thread transaction per session. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

typedef struct { uint64_t key, generation; } Member;
typedef struct {
    unsigned build, slot, day, count;
    uint64_t scene, frame;
    bool ready, outside, target_alive, archive_present, idle;
    bool verified_room; /* ordinary room membership independently verified; never pipe/held/box */
    unsigned char identity[32]; /* canonical profile + parents + skills + appearance */
    Member members[145];
    bool ownership_clear; /* false for unknown, donated, reserved or ambiguous */
    uint64_t target_key;
    unsigned char integrity[32]; /* archives, pedigree, NPC progress excluding roster */
} HouseView;
typedef struct {
    bool (*detach_keep_profile)(uint64_t);
    bool (*attach_existing_outside)(uint64_t);
    bool (*save_house)(void);
} HouseActions;
typedef enum { START, LEAVING, ABSENT, RETURNING, STABLE, SAVE_REQUESTED, REVIEW } Stage;
typedef struct {
    HouseView first;
    Stage stage;
    uint64_t frame;
    /* Same-session receipt: issued only on a verified post-detach observation. */
    uint64_t stored_frame, stored_generation;
} Trip;
static uint64_t original_generation(const Trip *t){
    if(t->first.count!=145) return 0;
    for(unsigned i=0;i<145;i++)
        if(t->first.members[i].key==2524) return t->first.members[i].generation;
    return 0;
}
static bool matches(const HouseView *v, const HouseView *first, bool present){
    if(!v || v->build!=25143593 || v->slot!=3 || v->day!=270 || !v->scene ||
       !v->ready || !v->idle || !v->target_alive || !v->archive_present ||
       v->count!=(present?145:144)) return false;
    if(present && (v->outside==v->verified_room || (first && !v->outside))) return false;
    if(!present && (v->outside || v->verified_room)) return false;
    unsigned char zero[32]={0};
    if(!v->ownership_clear || v->target_key!=2524 || !memcmp(v->identity,zero,32) ||
       !memcmp(v->integrity,zero,32)) return false;
    if(first && (memcmp(first->integrity,v->integrity,32) || first->target_key!=2524 ||
                 !first->ownership_clear || first->count!=145)) return false;
    if(first && (first->scene!=v->scene || memcmp(first->identity,v->identity,32))) return false;
    unsigned target=0;
    for(unsigned i=0;i<v->count;++i){
        Member m=v->members[i];
        if(!m.key || !m.generation) return false;
        for(unsigned j=0;j<i;++j) if(v->members[j].key==m.key) return false;
        if(m.key==2524){ ++target; continue; }
        if(first){
            unsigned j=0;
            while(j<145 && first->members[j].key!=m.key) ++j;
            if(j==145 || first->members[j].generation!=m.generation) return false;
        }
    }
    return target==(unsigned)present;
}
/* Host supplies complete, settled snapshots, not partial frame reads. No blind retries. */
static Stage advance(Trip *t,const HouseView *v,const HouseActions *a){
    if(t->stage==REVIEW || t->stage==SAVE_REQUESTED) return t->stage;
    if(!a || !a->detach_keep_profile || !a->attach_existing_outside || !a->save_house || !v)
        return t->stage=REVIEW;
    Stage old=t->stage;
    if(old!=START){
        if(v->build!=t->first.build || v->slot!=3 || v->day!=t->first.day ||
           v->scene!=t->first.scene || v->frame<t->frame) return t->stage=REVIEW;
        if(v->frame==t->frame) return old;
    }
    t->stage=REVIEW;
    if(!matches(v,old==START?NULL:&t->first,old!=LEAVING && old!=ABSENT)) return REVIEW;
    t->frame=v->frame;
    switch(old){
    case START:
        t->first=*v;
        if(a->detach_keep_profile(2524)) t->stage=LEAVING;
        break;
    case LEAVING:
        t->stored_generation=original_generation(t);
        if(!t->stored_generation || v->frame<=t->first.frame) break;
        t->stored_frame=v->frame;
        t->stage=ABSENT;
        break;
    case ABSENT:
        if(!t->stored_generation || t->stored_generation!=original_generation(t) ||
           t->stored_frame<=t->first.frame || t->stored_frame>=v->frame) break;
        /* Consume even on an uncertain failure: never retry implicitly. */
        t->stored_generation=0;
        t->stored_frame=0;
        if(a->attach_existing_outside(2524)) t->stage=RETURNING;
        break;
    case RETURNING: t->stage=STABLE; break;
    case STABLE:
        if(a->save_house()) t->stage=SAVE_REQUESTED;
        break;
    default: break;
    }
    return t->stage;
}
