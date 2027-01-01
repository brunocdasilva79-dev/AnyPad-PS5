/* SPDX-License-Identifier: GPL-3.0-or-later
 * O registro inteiro pela página, em pedaços: o de agora e o da vez anterior, que é o que conta por
 * que o console reiniciou. Até a 3.2.4 a página só recebia os últimos 6 KB do de agora.
 */
#include "bench.h"

enum { PIECE=32768, BIG=100003 };
static char got[PIECE*2], kind[80];
static long got_size;
static int got_status, answers, allocated;
static void keep_answer(void *client,int status,const char *type,const char *data,long len)
{
    (void)client;
    ++answers;
    CHK(len>=0 && len<=PIECE);
    memcpy(got,data,(size_t)len);
    got[got_size=len]=0;
    got_status=status;
    snprintf(kind,sizeof kind,"%s",type);
}
static void *counted_alloc(size_t n) { void *p=malloc(n); CHK(p); memset(p,0x55,n); ++allocated; return p; }
static void counted_free(void *p) { allocated-=!!p; free(p); }
static void *no_memory(size_t n) { (void)n; return NULL; }

static void ask(const char *method,const char *url)
{
    char frame[512]={0}, *top=frame+sizeof frame;
    CHK(strlen(url)<0x188);
    strcpy(top-0x1d0,url);
    strcpy(top-0x48,method);
    got_size=-1; got_status=0;
    int before=answers;
    FN(VA_ap_route,void(*)(void *,int,const char *,const char *,long,char *))
      (NULL,404,"application/json; charset=utf-8","{\"error\":\"not found\"}",21,top);
    CHK(answers==before+1 && allocated==0);
}
static void piece(int which,long from)
{
    char url[80];
    snprintf(url,sizeof url,"/api/registro/%d/%ld",which,from);
    ask("GET",url);
}
static void write_file(const char *path,const char *data,size_t n)
{
    FILE *f=my_fopen(path,"wb");
    CHK(f && fwrite(data,1,n,f)==n && !fclose(f));
}

int main(int argc,char **argv)
{
    if (argc<2) return 2;
    mount_elf(1,argv[1]);
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_WRITE)==0);
    jump(0x10120,(void *)keep_answer);
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_EXEC)==0);
    *(void **)(BASE+0x2bc48)=(void *)counted_alloc;
    *(void **)(BASE+0x2bbd0)=(void *)counted_free;
    static char now[BIG], before[PIECE*2];
    for (int i=0; i<BIG; ++i) now[i]=(char)(i*7+i/251);              /* todo byte possível, zero e acentos também */
    for (int i=0; i<PIECE*2; ++i) before[i]=(char)('a'+i%23);
    write_file("/data/anypad/anypad.log",now,BIG);

    /* na primeira vez não existe registro anterior: vazio, e não um erro */
    piece(1,0);
    CHK(got_status==200 && got_size==0);
    write_file("/data/anypad/anypad.log.1",before,PIECE*2);

    /* pedaço por pedaço, sem perder nem repetir. O último é menor */
    long at=0;
    int pieces=0;
    for (;; ++pieces) {
        piece(0,at);
        CHK(got_status==200 && !strcmp(kind,"text/plain; charset=utf-8"));
        CHK(at+got_size<=BIG && !memcmp(got,now+at,(size_t)got_size));
        at+=got_size;
        if (got_size<PIECE) break;
    }
    CHK(at==BIG && pieces==3);
    /* tamanho redondo: depois do último inteiro vem um vazio */
    piece(1,0); CHK(got_size==PIECE && !memcmp(got,before,PIECE));
    piece(1,PIECE); CHK(got_size==PIECE && !memcmp(got,before+PIECE,PIECE));
    piece(1,PIECE*2); CHK(got_status==200 && got_size==0);
    piece(0,BIG-1); CHK(got_size==1 && got[0]==now[BIG-1]);
    piece(0,BIG+500000); CHK(got_status==200 && got_size==0);
    piece(0,2147483647); CHK(got_status==200 && got_size==0);

    /* o registro cresceu entre um pedaço e outro */
    FILE *f=my_fopen("/data/anypad/anypad.log","ab");
    CHK(f && fwrite("mais",1,4,f)==4 && !fclose(f));
    piece(0,BIG); CHK(got_size==4 && !memcmp(got,"mais",4));

    /* pedidos errados: nenhum outro arquivo sai por aqui */
    static const char *const bad[]={"/api/registro/","/api/registro/0","/api/registro/0/","/api/registro/2/0",
        "/api/registro/0/-1","/api/registro/0/1x","/api/registro/0/2147483648","/api/registro/0/99999999999",
        "/api/registro/00/1","/api/registro/../0","/api/registro/0/0/","/api/registro/0/ 1","/api/registro/1/0?x"};
    for (unsigned i=0; i<sizeof bad/sizeof *bad; ++i) {
        ask("GET",bad[i]);
        CHK(got_status==200 && !strcmp(got,"{\"ok\":0,\"error\":\"request\"}"));
    }
    ask("POST","/api/registro/0/0");
    CHK(got_status==404);
    ask("GET","/api/registros/0/0");
    CHK(got_status==404);

    /* sem memória: um erro dito, e nada mais */
    *(void **)(BASE+0x2bc48)=(void *)no_memory;
    piece(0,0);
    CHK(!strcmp(got,"{\"ok\":0,\"error\":\"memory\"}"));
    unmount_elf();
    printf("OK %lu verificações do registro inteiro pela página\n",verify_count);
    return 0;
}
