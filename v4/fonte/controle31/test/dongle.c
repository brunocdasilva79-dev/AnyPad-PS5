/* SPDX-License-Identifier: GPL-3.0-or-later
 * Receptor sem fio (dongle): começar a mandar botões, sair do USB e voltar. Nos
 * registros do console ele saiu cinco vezes em quatro minutos e voltou em 1 a
 * 3,5 s. O aparelho aqui é simulado. Não substitui o teste no console.
 */
#define SIMULATED_BUS
#include "radio.h"
#include "cabo.h"
#include <unistd.h>

enum { VID=0x6b6b, PID=0x0301, KEPT=5000 };

static void xinput(Plug *p,int i)
{
    add_interface(p,0xff,0x5d,1,2);
    PUT(&p->config,16,0x21,0x10,1,1,0x24,(uint8_t)(0x81+i),20,0,0,0,0x13,(uint8_t)(1+i),0,3,0);
    add_endpoint(p,0x81+i,32);
    add_endpoint(p,1+i,32);
}
static Plug *receiver(uint16_t pid)
{
    Plug *p=new_device(0,VID,pid);
    xinput(p,0);
    return p;
}
static int hid;                            /* receptor que se apresenta como HID comum */
static Plug *common(uint16_t pid)
{
    Bytes b={.n=sizeof common_format};
    memcpy(b.d,common_format,sizeof common_format);
    Plug *p=new_device(0,VID,pid);
    add_hid(p,&b,8);
    return p;
}
static void press(int endpoint,int cross)
{
    uint8_t d[20]={0,20,0,(uint8_t)(cross?0x10:0)};
    if (hid) device_sends(0,endpoint,cross?held:rest,7);
    else device_sends(0,endpoint,d,20);
    run(20);
}
static int pressed(int s) { return last_frame[s].buttons!=0; }
static void works(int s)
{
    press(0x81,1);
    CHK(pressed(s));
    press(0x81,0);
    CHK(!pressed(s));
}
static void gone(void)
{
    plug[0].plugged=0;
    run(5);
    CHK(!usb(0)[0]);
    plug[0]=(Plug){0};
}
static void forget(void)
{
    gone();
    run(KEPT+50);
    for (int s=0; s<PLAYERS; ++s) CHK(!SLOT[s].status);
}

/* Alguns aparelhos de terceiros só mandam botões depois de um pedido que o
 * Windows e o Linux fazem ao abrir. Quem não o conhece recusa e segue igual. */
static void asks_to_start(void)
{
    for (int sleeps=1; sleeps>=0; --sleeps) {
        Plug *p=receiver(PID);
        p->sleeps=sleeps;
        int s=attach(p);
        CHK(usb(0)[3]==USB_XINPUT && p->woken==sleeps);
        works(s);
        run(3000);
        CHK(p->woken==sleeps);
        forget();
    }
}

/* Sem resposta, o sistema segura o pedido por 5 s. O receptor que cai toda hora
 * não pode parar os outros controles de novo a cada volta. */
static void ignores_request(void)
{
    for (int i=0; i<3; ++i) {
        Plug *p=receiver(PID+3);
        p->ignores=1;
        int s=attach(p);
        CHK(p->woken==!i);
        works(s);
        forget();
    }
}

/* Caiu e voltou logo: o jogo não pode ver o controle sair. */
static void comes_back(void)
{
    static const int away[]={100,1040,1970,3540,4600};
    for (unsigned i=0; i<2*sizeof away/sizeof *away; ++i) {
        Plug *(*new)(uint16_t)=i&1 ? common : receiver;
        hid=i&1;
        int s=attach(new(PID));
        press(0x81,1);
        CHK(pressed(s));
        int handle=SLOT[s].handle, native=PROFILE[s].native;
        SLOT[s].native=1;                  /* como com um botão Home escolhido */
        gone();
        CHK(!pressed(s));                     /* nada fica apertado */
        CHK(!players() && SLOT[s].status==3);
        run(away[i/2]-5);
        CHK(SLOT[s].status==3);
        plug_in(new(PID));
        run(300);
        CHK(slot_of(0,0)==s && players()==1);
        CHK(SLOT[s].status==3 && SLOT[s].handle==handle && PROFILE[s].native==native);
        works(s);
        forget();
    }
    hid=0;
}
/* Não voltou: o controle virtual sai, e um aparelho igual começa de novo. */
static void never_back(void)
{
    int s=attach(receiver(PID));
    gone();
    run(KEPT-200);
    CHK(SLOT[s].status==3);
    run(300);
    CHK(!SLOT[s].status);
    s=attach(receiver(PID));
    works(s);
    forget();
}
/* Outro aparelho não herda o lugar, e não espera quem saiu. */
static void another_pad(void)
{
    int s=attach(receiver(PID));
    gone();
    run(300);
    int other=attach(receiver(PID+1));
    CHK(other!=s && SLOT[s].status==3 && players()==1);
    works(other);
    run(KEPT);
    CHK(!SLOT[s].status && SLOT[other].status==3);
    works(other);
    forget();
}
static void no_place_left(void)
{
    int used=0;
    for (int i=0; i<PLAYERS; ++i) {
        plug_in(receiver((uint16_t)(PID+10+i)));
        run(i?300:1600);
        int s=slot_of(0,0);
        CHK(s>=0);
        used|=1<<s;
        ready(s);
        run(3);
        gone();
    }
    CHK(used==15);
    int s=attach(receiver(PID));
    works(s);
    forget();
}
/* Dois jogadores no mesmo cabo voltam cada um para o seu lugar. */
static void two_players(void)
{
    Plug *p=new_device(0,VID,PID+2);
    xinput(p,0); xinput(p,1);
    int one=attach(p);
    press(0x82,1); run(20); press(0x82,0);
    int two=slot_of(0,1);
    CHK(two>=0 && two!=one);
    ready(two);
    press(0x82,1);
    CHK(pressed(two) && !pressed(one));
    gone();
    CHK(!pressed(two) && SLOT[one].status==3 && SLOT[two].status==3);
    run(1000);
    p=new_device(0,VID,PID+2);
    xinput(p,0); xinput(p,1);
    plug_in(p);
    run(300);
    press(0x82,1); run(20); press(0x82,0);
    CHK(slot_of(0,0)==one && slot_of(0,1)==two && players()==2);
    press(0x82,1);
    CHK(pressed(two) && !pressed(one));
    press(0x82,0);
    works(one);
    forget();
}
/* Um controle Bluetooth que ganhe essa vaga cria o dele. */
static void place_taken(void)
{
    int s=attach(receiver(PID));
    gone();
    add_bt(s,VID,PID,4,"Controle");
    CHK(players()==1 && SLOT[s].status==3);
    run(KEPT+50);
    CHK(players()==1 && SLOT[s].status==3);
    drop(s);
    memset(bt_link(s),0,0x18e8);
    CHK(!SLOT[s].status);
}
/* Ao desligar o AnyPad, tudo sai na hora. */
static void turning_off(void)
{
    int s=attach(receiver(PID));
    gone();
    CHK(SLOT[s].status==3);
    FN(0x2860ae,void(*)(void))();
    for (int i=0; i<PLAYERS; ++i) FN(0x22b8a,void(*)(int))(i);
    CHK(!SLOT[s].status);
    s=attach(receiver(PID));
    FN(0x2860ae,void(*)(void))();
    CHK(!SLOT[s].status);
    plug[0]=(Plug){0};
    run(100);
}
/* A cada controle novo, o original copiava para o registro tudo o que o sistema
 * tinha escrito, linha por linha, e parava o laço por até 0,6 s. */
static void system_lines(void)
{
    static const char text[]="[SceShellUI] uma linha qualquer\nugen1.2: <Exemplo> at usbus1 (disconnected)\n"
                             "#LOGIN MGR# outra linha\nusbd_setup_device_desc: failed\n";
    int ends[2];
    CHK(pipe(ends)==0 && write(ends[1],text,sizeof text-1)==(long)sizeof text-1);
    close(ends[1]);
    fflush(g_log);
    long from=ftell(g_log);
    int *source=(int *)(BASE+0xa07f8), before=*source, lines=*(int *)(BASE+0xa1438);
    *source=ends[0]+1;
    FN(0x3ba7,void(*)(int,int))(0,1);
    *source=before;
    close(ends[0]);
    fflush(g_log);
    CHK(*(int *)(BASE+0xa1438)==lines+4);  /* todas continuam sendo lidas */
    char got[1024]="";
    FILE *f=my_fopen("/data/anypad/anypad.log","rb");
    CHK(f && fseek(f,from,SEEK_SET)==0);
    got[fread(got,1,sizeof got-1,f)]=0;
    fclose(f);
    CHK(strstr(got,"klog: ugen1.2") && strstr(got,"klog: usbd_setup"));
    CHK(!strstr(got,"SceShellUI") && !strstr(got,"LOGIN"));
}

int main(int argc,char **argv)
{
    if (argc<2) return 2;
    static const struct { const char *name; void (*test)(void); } all[]={
        {"inicio",asks_to_start},{"mudo",ignores_request},{"volta",comes_back},{"some",never_back},{"outro",another_pad},
        {"cheio",no_place_left},{"dois",two_players},{"vaga",place_taken},{"desliga",turning_off},
        {"registro",system_lines}};
    mount_elf(1,argv[1]);
    for (unsigned i=0; i<sizeof all/sizeof *all; ++i)
        if (argc<3 || !strcmp(argv[2],all[i].name)) {
            all[i].test();
            if (argc>2) printf("OK %s\n",all[i].name);
        }
    unmount_elf();
    printf("OK %lu verificações do receptor sem fio\n",verify_count);
    return 0;
}
