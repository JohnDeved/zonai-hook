/* The built sdk.dylib installed by a stand-in loader, its journal and marker a fake game's, asked over the socket's own
   "call" and "quests" (stdin: a line each; regression.py: quest.clear, track.py: quest.track). The game's main is placed
   so that the shipped nodes.txt's address of the select node is select_mock here. */
#include <zonai/zonai.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <dlfcn.h>
typedef int (*Request)(const char*,char*,size_t);
static Request call,journal;
static void req(const char*k,Request fn){if(!strcmp(k,"call"))call=fn;if(!strcmp(k,"quests"))journal=fn;}
static int game(void(*f)(void*),void*p){f(p);return 1;}
static void frame(void(*f)(void)){}
static void logger(const char*fmt,...){}
#include <zonai/sdk.h>
#include <stddef.h>
_Static_assert(offsetof(SDK, reserved_legacy) == 78 * sizeof(void *), "SDK v1 legacy slot moved");
_Static_assert(offsetof(SDK, map_icon_add) == 79 * sizeof(void *), "SDK v1 map slots moved");
_Static_assert(offsetof(SDK, map_icon_edge) == 87 * sizeof(void *), "SDK v1 round edge slot moved");
_Static_assert(offsetof(SDK, quest_track) == offsetof(SDK, quest_start) + sizeof(void *), "quest.track not appended");
_Static_assert(sizeof(SDK) >= offsetof(SDK, quest_track) + sizeof(void *), "quest.track past the table");
static const SDK *api;
static uint64_t record=1, root=(uintptr_t)&record;
#include <zonai/game.h>
static uint64_t actors[16], tree[8], player[8], manager[160], selected[4], other[4];
static const char player_name[64]="Player";
static uintptr_t actors_ptr=(uintptr_t)actors, actors_ref=(uintptr_t)&actors_ptr, manager_ptr=(uintptr_t)manager;
static int calls, pointer_reads, step_changed;
static const char *scenario, *marker;
static uint32_t hash_name(const char *s,int seed){assert(seed==0);return (uint32_t)api->gd_hash(s);}
static int is(const char*s){return !strcmp(scenario,s);}
static void clear_mock(void *m){
 assert(m==manager && manager[5]==(uintptr_t)selected && !strcmp(marker,"HotSpringEgg"));
 assert(++calls==1);
 if(is("ignored"))return;
 manager[5]=0;
 if(!is("delayed"))marker="none";
 if(is("progress"))step_changed=1;
 if(is("replacement")){manager[5]=(uintptr_t)other;marker="MinusYiga";}
}
/* what the game's select node does (main+0x2572458, its call main+0x1a44298): the quest's entry found by its name's
   hash and selected, its hash queued for the save; none there: nothing. It reports success either way */
enum { SELECT_NODE=0x2572458, NODE_NAME=0x20, NODE_RESTORE=0x30, NODE_STATUS=0x18 };
static void select_mock(uint8_t *node,void *arg){
 uint64_t name_at,restore_at; memcpy(&name_at,node+NODE_NAME,8); memcpy(&restore_at,node+NODE_RESTORE,8);
 const char *name=*(const char *const*)(uintptr_t)(name_at&~3ULL);
 assert(!*(const uint8_t*)(uintptr_t)restore_at && !((unsigned char*)manager)[0x484]);
 ++calls;
 const uint32_t status=0x80000000U; memcpy(node+NODE_STATUS,&status,4);
 if(is("ignored"))return;
 const int egg=!strcmp(name,"HotSpringEgg"); assert(egg || !strcmp(name,"MinusYiga"));
 uint64_t *to=egg?selected:other; to[1]=hash_name(name,0); manager[5]=(uintptr_t)to;
 if(!is("delayed"))marker=egg?"HotSpringEgg":"MinusYiga";
 if(is("progress"))step_changed=1;
 if(is("replacement")){manager[5]=(uintptr_t)selected;selected[1]=hash_name("AisyaRescue",0);marker="AisyaRescue";}
 if(is("foreign-hash"))marker="AisyaRescue";
}
static int local_read(uint64_t a,void *v,size_t n){
 if(a==(uintptr_t)&manager[5]){
   if(is("stale") && ++pointer_reads==2)manager[5]=(uintptr_t)other;
   if(is("read-error") && calls)return 0;
 }
 memcpy(v,(void*)(uintptr_t)a,n);return 1;
}
static void setup(void){
 marker=is("none")?"none":is("wrong")?"MinusYiga":"HotSpringEgg";
 actors[ACTOR_MGR_INDEX/8]=(uintptr_t)tree;
 tree[INDEX_NODE_ACTOR/8]=(uintptr_t)player;
 tree[INDEX_NODE_HASH/8]=hash_name("Player",0);
 player[ACTOR_NAME/8]=(uintptr_t)player_name;
 selected[1]=hash_name(marker,0);
 other[1]=hash_name("MinusYiga",0);
 manager[5]=is("mismatch")?(uintptr_t)other:is("none")?0:(uintptr_t)selected;
 if(is("restore")) ((unsigned char*)manager)[0x484]=1;
}
static uint64_t tracked(void*d,void*out,uint32_t hash){
 assert(hash==(uint32_t)api->gd_hash("SelectChallengeHash"));
 const char *v=marker;
 if(is("unknown"))return 0;
 *(uint32_t*)out=!strcmp(v,"none")?0:(uint32_t)api->gd_hash(v);return 1;
}
static uint64_t progress(void*d,void*out,uint32_t hash){
 if(hash==(uint32_t)api->gd_hash("Step_HotSpringEgg")){*(uint32_t*)out=(uint32_t)api->gd_hash(step_changed||is("complete")?"Complete":"FindHotSpring");return 1;}
 static const char *const others[][2]={{"Step_AisyaRescue","NotReady"},{"Step_AmberCollector","Complete"},
  {"Step_ArrowMeister_Momo","Ready"},{"Step_BallBring_MiniGame","Craft"},{"Step_AssassinGerudoBase","Enlist"}};
 for(size_t i=0;i<sizeof others/sizeof others[0];i++)
  if(hash==(uint32_t)api->gd_hash(others[i][0])){*(uint32_t*)out=(uint32_t)api->gd_hash(others[i][1]);return 1;}
 if(hash!=(uint32_t)api->gd_hash("Step_MinusYiga"))return 0;
 *(uint32_t*)out=(uint32_t)api->gd_hash(is("progress")&&step_changed?"Again":"Begin");return 1;
}
typedef struct {uint64_t text;uint32_t len,pad;int64_t attr;} Msg;
static uint64_t message(void*p,const char**file,const char**label){
 Msg*m=p;
 if(strstr(*file,"AssassinGerudoBase")&&strcmp(*label,"Name"))return 0; /* open, with a title but no objective */
 const uint16_t*text=!strcmp(*label,"Name")?(strstr(*file,"HotSpringEgg")?u"Simmerstone Springs":u"Master Kohga of the Yiga Clan"):!strcmp(*label,"Begin")?u"Ziel prüfen":u"Episode";
 m->text=(uintptr_t)text;m->len=0;while(text[m->len])++m->len;return 1;
}
static uint64_t place(const char*k){
 if(!strcmp(k,"g_actor_mgr"))return is("no-player")?0:(uintptr_t)&actors_ref;
 if(!strcmp(k,"name_hash"))return (uintptr_t)hash_name;
 if(!strcmp(k,"g_challenge_mgr"))return is("no-manager")?0:(uintptr_t)&manager_ptr;
 if(!strcmp(k,"quest_clear_selected"))return is("missing")?0:(uintptr_t)clear_mock;
 if(!strcmp(k,"g_game_data"))return (uintptr_t)&root;
 if(!strcmp(k,"game_data_uint_top"))return (uintptr_t)tracked;
 if(!strcmp(k,"game_data_enum_top"))return (uintptr_t)progress;
 if(!strcmp(k,"msg_get"))return (uintptr_t)message;
 if(!strcmp(k,"save_file_open_call"))return is("loading")?(uintptr_t)message:0;
 return 0;
}
static uint8_t *game_main(void){return (uint8_t*)((uintptr_t)select_mock-SELECT_NODE);}
static uint64_t sym(const char*k){const uint64_t at=place(k);return at?at-(uintptr_t)game_main():0;}
static void (*save_open)(ZNContext*);
static int hook(uint64_t at,void(*f)(ZNContext*)){save_open=f;return 1;}
static void emit(const char*k,const void*d,size_t n){}

static void data(const char*f,char*out,size_t n){snprintf(out,n,"./offline/%s",f);}
static int path(int r,const char*f,char*out,size_t n){data(f,out,n);return 0;}
static void *keep(const char*k,size_t n){return calloc(1,n);}
static void *fresh(const char*k,size_t n,int*t){*t=1;return keep(k,n);}
static uint64_t surface_out(void){return 0;}
static const void *use(const char*k,int v){static uint64_t (*e[256])(void);for(int i=0;i<256;i++)e[i]=surface_out;return e;}
static int provide(const char*k,int v,const void*t,size_t n){if(!strcmp(k,"sdk"))api=t;return 1;}
int main(int argc,char**argv){
 assert(argc==3);scenario=argv[2];
 ZNHost h={.size=sizeof h,.abi=ZN_ABI,.sym=sym,.read=local_read,.on_request=req,.log=logger,.on_game_thread=game,.on_frame=frame,.path=path,.data_path=data,.keep=keep,.keep_fresh=fresh,.provide=provide,.use=use,.main=game_main(),.hook=hook,.emit=emit};
 void *d=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL); if(!d){puts(dlerror());return 1;}
 assert(*(int*)dlsym(d,"zn_abi")==ZN_ABI);
 const ZNMod*(*module)(int*)=dlsym(d,"zn_module");
 int n=0; const ZNMod*m=module(&n);assert(n==1 && !strcmp(m->key,"sdk") && m->install(&h) && call && journal);
 setup();
 if(is("loading")){static char save[160]="save:/slot_00/progress.sav";ZNContext c={0};c.x[1]=(uintptr_t)save;c.x[2]=1;assert(save_open);save_open(&c);}
 static char out[65536],line[1024];
 while(fgets(line,sizeof line,stdin)){line[strcspn(line,"\n")]=0;out[0]=0;
 if(!strcmp(line,"commit")){if(calls&&is("delayed"))marker=!manager[5]?"none":manager[5]==(uintptr_t)other?"MinusYiga":"HotSpringEgg";puts("fixture commit");puts("<<<END>>>");continue;}
 (!strcmp(line,"quests")?journal:call)(line,out,sizeof out);puts(out);puts("<<<END>>>");fflush(stdout);}
 printf("dispatches=%d\n",calls);
}
