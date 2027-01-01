/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "check.h"

static Config c;
static Buttons b;
static RawKeys r;
static Mapped out;
static Pad pad;
static long t;

static void reset(void)
{
    defaults(&c);
    b=(Buttons){0};r=(RawKeys){0};
    pad=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
    t=13000000;
}

static uint32_t frame(uint32_t mask,long delta_ms)
{
    t+=1000*delta_ms;
    pad.buttons=mask;
    buttons_map(&b,&c,&pad,&r,t,&out);
    return out.pad.buttons;
}

static void validation(void)
{
    reset();
    CHECK(config_valid(&c));
    c.home=4; CHECK(!config_valid(&c));
    c.home=HOME_ONE; CHECK(!config_valid(&c));
    c.count=1; CHECK(config_valid(&c));
    c.keys[0]=49; CHECK(!config_valid(&c));
    c.keys[0]=48; CHECK(config_valid(&c));
    c.count=2; CHECK(!config_valid(&c));
    c.home=HOME_CHORD; CHECK(config_valid(&c));
    c.keys[1]=48; CHECK(!config_valid(&c));
    c.count=5; CHECK(!config_valid(&c));
    c.home=HOME_ORDER; CHECK(config_valid(&c));
    c.count=8; CHECK(config_valid(&c));
    c.count=9; CHECK(!config_valid(&c));
    reset();
    c.gain=24; CHECK(!config_valid(&c));
    c.gain=300; CHECK(config_valid(&c));
    c.gain=301; CHECK(!config_valid(&c));
    c.gain=25; c.dead=501; CHECK(!config_valid(&c));
    c.dead=500; c.bias[2]=-30001; CHECK(!config_valid(&c));
    c.bias[2]=30000; CHECK(config_valid(&c));
    c.invert=8; CHECK(!config_valid(&c));
    c.invert=7; c.interval=2001; CHECK(!config_valid(&c));
    c.interval=200;c.map[48]=19; CHECK(!config_valid(&c));
    c.map[48]=18;c.auto_zero=2;CHECK(!config_valid(&c));
    c.auto_zero=1;c.mode=5; CHECK(!config_valid(&c));
    c.mode=0;c.long_press=2; CHECK(!config_valid(&c));
    c.long_press=0;c.stick=6;CHECK(!config_valid(&c));
}

static void native(void)
{
    reset();
    for (int i=0; i<64; ++i) {
        pad.lx=i;pad.ly=255-i;pad.rx=i+5;pad.ry=i+18;
        pad.l2=i*4;pad.r2=255-i*2;
        uint32_t orig=(unsigned)i<<10|PS|(i&1?TOUCH:0);
        CHECK(frame(orig,1)==orig);
        CHECK(!memcmp(&out.pad,&pad,sizeof pad));
    }
    c.home=HOME_ONE;c.keys[0]=14;c.count=1;
    CHECK(frame(PS|L3|R3,1)==(PS|L3|R3));
    CHECK(frame(CROSS|CIRCLE,10)==(PS|CIRCLE));
    CHECK(frame(0,1)==PS);
    CHECK(!buttons_due(&b,t+118999));
    CHECK(buttons_due(&b,t+119000));
    CHECK(frame(0,119)==0);
    CHECK(frame(CROSS,10)==PS);
    CHECK(frame(CROSS,5000)==PS);
    CHECK(b.activations==2);
    CHECK(frame(0,1)==0);
    c.long_press=1;
    CHECK(frame(CROSS,5)==PS);
    CHECK(frame(0,1499)==PS);
    CHECK(frame(0,1)==0);
    buttons_clear(&b,1);
    CHECK(frame(CROSS|SQUARE,2)==SQUARE);
    CHECK(frame(CROSS,500)==0);
    CHECK(!frame(0,2));
    CHECK(frame(CROSS,1)==PS);
    CHECK(b.activations==4);
    reset();
    c.home=HOME_ONE;c.count=1;c.keys[0]=16;
    CHECK(frame(TOUCH,1)==PS);
    CHECK(frame(TOUCH|OPTIONS,121)==(PS|OPTIONS));
    CHECK(frame(PS,1)==PS);
}

static void all_shortcuts(void)
{
    for (int k=0; k<INPUTS; ++k) {
        reset();
        c.home=HOME_ONE;c.count=1;c.keys[0]=k;
        uint32_t mask=logical_bit(k);
        if (k>=LOGICAL) {
            unsigned i=k-LOGICAL;
            r.held=r.available=1u<<i;
            mask=r.binds[i]=CROSS;
        }
        CHECK(config_valid(&c));
        CHECK(frame(mask,1)==PS);
        CHECK(out.home_down && b.activations==1);
        for (int j=0; j<200; ++j) CHECK(frame(mask,1)==PS);
        r.held=0;
        CHECK(frame(0,1)==0 && b.activations==1);
    }
    for (int a=0; a<LOGICAL; ++a)
        for (int k=0; k<LOGICAL; ++k) {
            if (a==k) continue;
            reset();
            c.home=HOME_CHORD;c.count=2;c.keys[0]=a;c.keys[1]=k;
            CHECK(frame(logical_bit(a),5)==0);
            CHECK(frame(logical_bit(a)|logical_bit(k),32)==PS);
            CHECK(frame(logical_bit(k),150)==0);
            CHECK(frame(logical_bit(k)|logical_bit(a),5)==0);
            CHECK(frame(0,5)==0);
            CHECK(b.activations==1);
        }
}

static void chords(void)
{
    reset();
    c.home=HOME_CHORD;c.count=2;c.keys[0]=1;c.keys[1]=2;
    CHECK(frame(L3|DOWN,10)==DOWN);
    CHECK(frame(L3|R3|DOWN,30)==(PS|DOWN));
    CHECK(frame(L3,20)==PS);
    CHECK(frame(0,20)==PS);
    CHECK(frame(0,80)==0);
    CHECK(frame(R3,2)==0);
    CHECK(!buttons_due(&b,t+64999));
    CHECK(buttons_due(&b,t+65000));
    CHECK(frame(R3,65)==R3);
    CHECK(frame(R3,10)==R3);
    CHECK(!frame(0,10));
    CHECK(!frame(L3,5));
    CHECK(frame(0,9)==L3);
    CHECK(frame(0,15)==L3);
    CHECK(frame(0,1)==0);
    CHECK(frame(L3|PS,10)==PS);
    CHECK(frame(L3|PS,500)==(PS|L3));
    CHECK(frame(L3|R3|TRIANGLE,5)==(PS|TRIANGLE));
    CHECK(b.activations==2);
    buttons_clear(&b,0);
    c.keys[2]=10;c.keys[3]=11;c.count=4;
    CHECK(!frame(L3|R3|R1,1));
    CHECK(frame(L3|R3|R1|L1,13)==PS);
    CHECK(!frame(0,121));
}

static void sequence(void)
{
    reset();
    c.home=HOME_ORDER;c.count=3;c.keys[0]=14;c.keys[1]=14;c.keys[2]=13;c.interval=300;
    CHECK(frame(CROSS,100)==CROSS);
    CHECK(frame(CROSS,40)==CROSS && b.position==1);
    CHECK(!frame(0,40));
    CHECK(frame(CROSS,100)==CROSS && b.position==2);
    CHECK(!frame(0,10));
    CHECK(frame(CIRCLE,50)==PS);
    CHECK(!frame(0,150));
    CHECK(frame(CROSS,10)==CROSS && b.position==1);
    CHECK(!frame(0,300) && b.position==0);
    for (int i=0; i<3; ++i) { CHECK(frame(CROSS,20)==CROSS); CHECK(!frame(0,30)); }
    CHECK(frame(CIRCLE,30)==PS);
    CHECK(!frame(0,140));
    CHECK(frame(CROSS,10)==CROSS);
    CHECK(!frame(0,10));
    CHECK(frame(SQUARE,5)==SQUARE && b.position==0);
    CHECK(!frame(0,10));
    CHECK(frame(CROSS|R3,1)==(CROSS|R3) && !b.position);
    CHECK(!frame(0,10));
    CHECK(frame(CROSS,1)==CROSS && b.position==1);
    CHECK(!frame(0,50));
    r.available=r.held=1u<<31;
    CHECK(frame(0,50)==0 && b.position==0);
    r.held=0;
    CHECK(!frame(0,20));
    c.count=8;
    for (int i=0; i<8; ++i)c.keys[i]=i;
    for (int i=0; i<8; ++i) {
        CHECK(frame(1u<<i,40)==(i==7?PS:1u<<i));
        CHECK(frame(0,20)==(i==7?PS:0u));
    }
    CHECK(!frame(0,110));
}

static void physical(void)
{
    reset();
    c.home=HOME_ORDER;c.count=2;c.keys[0]=LOGICAL;c.keys[1]=LOGICAL+31;
    r.available=0x80000001;r.binds[0]=CROSS;r.binds[31]=TRIANGLE;
    r.held=1;
    CHECK(frame(CROSS,3)==CROSS && b.position==1);
    r.held=0; CHECK(!frame(0,3));
    r.held=1u<<31; CHECK(frame(TRIANGLE,1)==PS && b.activations==1);
    r.held=0; CHECK(!frame(0,180));
    c.home=HOME_CHORD;
    r.held=1;CHECK(frame(CROSS,2)==0);
    r.held=0;CHECK(frame(0,2)==CROSS);
    CHECK(!frame(0,16));
    r.held=1;CHECK(frame(CROSS,1)==0);
    r.held|=1u<<31;
    CHECK(frame(CROSS|TRIANGLE,1)==PS);
    r.held=0;CHECK(!frame(0,160));
    c.home=HOME_ONE;c.keys[0]=14;c.count=1;
    c.map[LOGICAL]=14;
    r.held=1; CHECK(frame(CROSS,30)==PS);
    r.held=0; CHECK(!frame(0,120));
    c.home=HOME_AUTO;c.count=0;
    r.held=1;r.binds[0]=PS;
    CHECK(frame(PS,50)==CIRCLE);
    r.home=1;
    CHECK(frame(PS,50)==(PS|CIRCLE));
    r.home=0;c.map[LOGICAL]=0;
    CHECK(frame(PS,50)==PS);

    reset();
    r.available=3;r.binds[0]=r.binds[1]=CROSS;
    c.map[LOGICAL]=13;
    r.held=3;CHECK(frame(CROSS,1)==(TRIANGLE|CROSS));
    r.held=1;CHECK(frame(CROSS,1)==TRIANGLE);
    r.held=0;CHECK(!frame(0,1));
    c.home=HOME_ONE;c.count=1;c.keys[0]=LOGICAL;
    r.held=3;CHECK(frame(CROSS,1)==(PS|CROSS));
    r.held=2;CHECK(frame(CROSS,130)==CROSS);
    reset();
    c.home=HOME_CHORD;c.count=2;c.keys[0]=LOGICAL;c.keys[1]=LOGICAL+1;
    r.available=3;r.binds[0]=CROSS;r.binds[1]=SQUARE;
    c.map[14]=13;
    r.held=1;CHECK(!frame(CROSS,1));
    r.held=0;CHECK(frame(0,5)==TRIANGLE);
    CHECK(!frame(0,20));
}

static void mapping(void)
{
    for (int i=0; i<INPUTS; ++i) {
        for (int m=0; m<=UNMAPPED; ++m) {
            reset();
            uint32_t before=logical_bit(i);
            if (i>=LOGICAL) {
                r.held=r.available=1u<<(i-LOGICAL);
                before=r.binds[i-LOGICAL]=SQUARE;
            }
            uint32_t after=m?logical_bit(m-1):before;
            c.map[i]=m;
            pad.l2=(before&L2)?204:0;pad.r2=(before&R2)?220:0;
            CHECK(frame(before,1)==after);
            CHECK(frame(before|PS,1)==(after|PS));
            if (!(after&L2))CHECK(!out.pad.l2);
            if (!(after&R2))CHECK(!out.pad.r2);
            if (m==9 && !(before&L2)) CHECK(out.pad.l2==255);
            if (m==10 && !(before&R2)) CHECK(out.pad.r2==255);
            r.held=0;pad.l2=pad.r2=0;
            CHECK(!frame(0,5));
        }
    }
    reset();
    c.map[14]=14;c.map[13]=15;
    CHECK(frame(CROSS,1)==CIRCLE);
    CHECK(frame(CIRCLE,1)==CROSS);
    CHECK(frame(CIRCLE|CROSS,1)==(CIRCLE|CROSS));
    c.map[14]=9;
    CHECK(frame(CROSS,1)==L2 && out.pad.l2==255);
    c.map[8]=15; pad.l2=139;
    CHECK(frame(L2,1)==CROSS && out.pad.l2==0);
    reset();
    c.home=HOME_ONE;c.count=1;c.keys[0]=9;
    pad.r2=12;CHECK(!frame(0,2) && out.pad.r2==0);
    pad.r2=239;CHECK(frame(R2,1)==PS && out.pad.r2==0);
}

static void arcade(void)
{
    reset();r.arcade=1;
    pad.lx=0;pad.ly=255;
    CHECK(frame(0,10)==(LEFT|DOWN) && out.pad.lx==128 && out.pad.ly==128);
    pad.lx=84;pad.ly=180;
    CHECK(frame(0,10)==(LEFT|DOWN));
    pad.lx=88;pad.ly=168;
    CHECK(!frame(0,10));
    pad.lx=59;pad.ly=196;
    CHECK(!frame(0,10));
    CHECK(!frame(LEFT|RIGHT|UP|DOWN,50));
    CHECK(frame(LEFT|RIGHT|DOWN|CROSS|L2,50)==(DOWN|CROSS|L2) && out.pad.l2==255);
    pad.lx=255;pad.ly=0;
    c.stick=STICK_LEFT;
    CHECK(!frame(0,1) && out.pad.lx==255 && out.pad.ly==0);
    c.stick=STICK_RIGHT;
    CHECK(!frame(0,1) && out.pad.rx==255 && out.pad.ry==0 && out.pad.lx==128);
    c.stick=STICK_BOTH;
    CHECK(frame(0,1)==(RIGHT|UP) && out.pad.lx==255 && out.pad.ly==0);
    c.stick=STICK_OFF;
    CHECK(!frame(0,1) && out.pad.lx==255 && out.pad.ly==0);
    c.stick=STICK_DPAD;c.map[14]=5;c.map[13]=7;
    pad.lx=pad.ly=128;
    CHECK(!frame(CROSS|CIRCLE,1));
    CHECK(frame(CROSS,1)==UP);
    CHECK(frame(CIRCLE,1)==DOWN);
    c.home=HOME_ONE;c.count=1;c.keys[0]=5;
    pad.lx=250;
    CHECK(frame(0,1)==PS);
    CHECK(frame(CROSS,1)==(PS|UP));
}

static void lever_sources(void)
{
    reset();r.arcade=1;
    pad.rx=pad.ry=0;
    CHECK(!frame(0,1) && out.pad.rx==128 && out.pad.ry==128);
    pad.rx=pad.ry=128;
    CHECK(!frame(0,1));
    pad.rx=255;pad.ry=0;
    CHECK(frame(0,1)==(RIGHT|UP) && out.pad.rx==128 && out.pad.ry==128);
    pad.lx=0;pad.ly=255;
    CHECK(!frame(0,1));
    CHECK(frame(CROSS,1)==CROSS);
    reset();
    pad.rx=0;pad.ry=255;
    CHECK(!frame(0,1) && out.pad.rx==0 && out.pad.ry==255);
    c.lever=LEVER_RIGHT;
    CHECK(frame(0,1)==(LEFT|DOWN) && out.pad.rx==128 && out.pad.ry==128);
    c.stick=STICK_LEFT;
    CHECK(!frame(0,1) && !out.pad.lx && out.pad.ly==255);
    c.lever=LEVER_LEFT;c.stick=STICK_DPAD;
    pad.lx=0;pad.ly=0;
    CHECK(frame(0,1)==(LEFT|UP) && !out.pad.rx && out.pad.ry==255);
    c.lever=LEVER_PAD;
    CHECK(frame(RIGHT,1)==RIGHT && out.pad.lx==128 && out.pad.rx==128);
    c.map[14]=5;c.map[13]=7;
    CHECK(frame(CROSS|CIRCLE|LEFT,1)==LEFT);
    c.lever=7;
    CHECK(!config_valid(&c));
    c.lever=LEVER_RIGHT;
    uint8_t data[CONFIG_SIZE];pack_config(&c,data);
    CHECK(data[11]==0x32);
    Config next;defaults(&next);
    CHECK(unpack_config(&next,data)&&next.lever==LEVER_RIGHT&&next.stick==STICK_DPAD);
    data[11]=0x41;CHECK(!unpack_config(&next,data));
    data[11]=0x38;CHECK(!unpack_config(&next,data));
}

static void randomized(int count)
{
    reset();uint32_t seed=3219876;
    for (int i=0; i<count; ++i) {
        if (!(i%40)) {
            reset();
            c.home=next32(&seed)%4;
            if (c.home)c.count=c.home==1?1:2+next32(&seed)%(c.home==2?3:7);
            for (int j=0; j<c.count; ++j)c.keys[j]=(j*3+i)%INPUTS;
            c.stick=next32(&seed)%6;c.lever=next32(&seed)%4;
            for (int j=0; j<INPUTS; ++j)c.map[j]=next32(&seed)%19;
            for (int j=0; j<PHYSICAL; ++j)r.binds[j]=logical_bit(next32(&seed)%17);
            r.available=UINT32_MAX;r.home=1;
            CHECK(config_valid(&c));
        }
        pad.lx=next32(&seed);pad.ly=next32(&seed);
        r.held=next32(&seed);
        uint32_t in=(next32(&seed)&ALL_KEYS)|PS;
        uint32_t result=frame(in,next32(&seed)%300);
        CHECK(!(result&~ALL_KEYS));
        CHECK(result & PS);
        if (c.stick>=STICK_DPAD) {
            CHECK((result&(LEFT|RIGHT))!=(LEFT|RIGHT));
            CHECK((result&(UP|DOWN))!=(UP|DOWN));
        }
        CHECK(b.position<STEPS && !buttons_due(&b,t));
    }
}

/* Controle sem Home: SELECT + START segurados por um segundo. */
static uint32_t due(long delta_ms)
{
    /* Placas que só enviam pacotes quando algo muda dependem do relógio. */
    CHECK(!buttons_due(&b,t+1000*delta_ms-1));
    CHECK(buttons_due(&b,t+1000*delta_ms));
    return frame(pad.buttons,delta_ms);
}

static void held(void)
{
    const uint32_t pair=CREATE|OPTIONS;
    reset();
    /* Sem a permissão do perfil, nada muda na versão anterior. */
    CHECK(frame(pair,10)==pair);
    CHECK(frame(pair,3000)==pair && !b.activations && !buttons_due(&b,t+9000000));
    CHECK(!frame(0,10));

    r.hold=pair;
    CHECK(!frame(pair,10));
    CHECK(!frame(pair,400) && !out.home_down);
    CHECK(due(600)==PS && out.home_down && b.activations==1);
    CHECK(frame(pair,4000)==PS && b.activations==1);
    CHECK(frame(OPTIONS,5)==0 && !out.home_down);
    CHECK(!frame(OPTIONS,900));
    CHECK(!frame(0,5) && !buttons_due(&b,t+9000000));

    /* Soltar logo que dispara ainda gera um toque inteiro do PS. */
    CHECK(!frame(pair,10));
    CHECK(due(1000)==PS);
    CHECK(frame(0,1)==PS);
    CHECK(due(119)==0 && b.activations==2);

    /* Soltar antes da hora devolve o toque dos dois, sem perder nada. */
    CHECK(!frame(pair,10));
    CHECK(frame(0,400)==pair);
    CHECK(due(65)==0 && b.activations==2);
    CHECK(!frame(pair,10));
    CHECK(frame(0,3)==pair);
    CHECK(due(16)==0);
    CHECK(!frame(pair,10));
    CHECK(frame(CREATE,300)==pair);
    CHECK(due(65)==CREATE);
    CHECK(frame(pair,30)==pair);
    CHECK(frame(pair,3000)==pair && b.activations==2);
    CHECK(!frame(0,10));
}

static void held_order(void)
{
    const uint32_t pair=CREATE|OPTIONS;
    reset();r.hold=pair;
    /* O Create sozinho espera um pouco, para o menu do PS5 não abrir quando
     * os dois dedos não chegam no mesmo instante. */
    CHECK(!frame(CREATE,10));
    CHECK(!frame(pair,140));
    CHECK(due(1000)==PS);
    CHECK(!frame(0,130));
    CHECK(!frame(CREATE,10));
    CHECK(due(150)==CREATE);
    CHECK(frame(CREATE,900)==CREATE);
    CHECK(!frame(pair,20));
    CHECK(due(1000)==PS);
    CHECK(!frame(0,130));
    CHECK(!frame(CREATE,10));
    CHECK(frame(0,90)==CREATE);
    CHECK(due(90)==0);
    CHECK(!frame(CREATE,10));
    CHECK(frame(0,2)==CREATE);
    CHECK(due(16)==0);
    CHECK(!frame(CREATE,10));
    CHECK(frame(OPTIONS,40)==pair);
    CHECK(due(40)==OPTIONS);
    CHECK(!frame(0,10));
    /* O Options é do jogo e nunca atrasa. */
    CHECK(frame(OPTIONS,10)==OPTIONS);
    CHECK(frame(OPTIONS,500)==OPTIONS);
    CHECK(!frame(pair,10));
    CHECK(due(1000)==PS && b.activations==3);
    CHECK(!frame(0,130));
}

static void held_others(void)
{
    const uint32_t pair=CREATE|OPTIONS;
    reset();r.hold=pair;
    /* Outra tecla desfaz o atalho. Tudo passa até soltar os dois. */
    CHECK(!frame(pair,10));
    CHECK(frame(pair|CROSS,500)==(pair|CROSS));
    CHECK(frame(pair,10)==pair);
    CHECK(frame(pair,5000)==pair && !b.activations);
    CHECK(!frame(0,10));
    CHECK(frame(L1|R1,10)==(L1|R1));
    CHECK(frame(L1|R1|pair,10)==(L1|R1|pair));
    CHECK(frame(pair,3000)==pair && !b.activations);
    CHECK(!frame(0,10));
    CHECK(frame(CREATE|TOUCH,10)==(CREATE|TOUCH));
    CHECK(!frame(0,10));
    CHECK(!frame(CREATE,10));
    CHECK(frame(CREATE|L2,10)==(CREATE|L2));
    CHECK(!frame(0,10));
    /* O direcional passa e não atrapalha. */
    CHECK(frame(pair|UP,10)==UP);
    CHECK(frame(pair|LEFT,500)==LEFT);
    CHECK(frame(pair,500)==PS);
    CHECK(frame(pair|DOWN|SQUARE,10)==(PS|DOWN|SQUARE));
    CHECK(!frame(0,130));
    /* O PS verdadeiro passa a qualquer momento e desfaz o atalho. */
    CHECK(frame(PS,10)==PS && !out.home_down);
    CHECK(frame(PS|pair,10)==(PS|pair) && !out.home_down);
    CHECK(frame(pair,3000)==pair);
    CHECK(!frame(0,20));
    CHECK(!frame(pair,20));
    CHECK(frame(PS|pair,900)==(PS|pair) && !out.home_down);
    CHECK(!frame(0,20) && b.activations==1);
}

static void held_state(void)
{
    const uint32_t pair=CREATE|OPTIONS;
    /* Vale a função que o jogador deu ao botão, não a posição do fio. */
    reset();r.hold=pair;
    r.available=0x3ff;
    for (int i=0;i<8;++i) r.binds[i]=1u<<(8+i);
    r.binds[8]=CREATE;r.binds[9]=OPTIONS;
    c.map[LOGICAL+4]=1;c.map[LOGICAL+5]=4;
    c.map[LOGICAL+8]=UNMAPPED;c.map[LOGICAL+9]=UNMAPPED;
    r.held=0x300;
    CHECK(!frame(pair,10));
    CHECK(!frame(pair,3000) && !b.activations);
    r.held=0;CHECK(!frame(0,10));
    r.held=0x30;
    CHECK(!frame(r.binds[4]|r.binds[5],10));
    CHECK(due(1000)==PS && b.activations==1);
    r.held=0;CHECK(!frame(0,130));
    /* Um botão da placa sem função não conta como outra tecla. */
    r.binds[20]=0;r.available|=1u<<20;
    r.held=0x30|1u<<20;
    CHECK(!frame(r.binds[4]|r.binds[5],10));
    CHECK(due(1000)==PS && b.activations==2);

    /* Botões já presos quando o perfil recomeça não disparam. */
    reset();r.hold=pair;
    buttons_clear(&b,1);
    CHECK(frame(pair,10)==pair);
    CHECK(frame(pair,3000)==pair && !b.activations);
    CHECK(!frame(0,10));
    CHECK(!frame(pair,10));
    buttons_clear(&b,0);
    CHECK(!buttons_due(&b,t+9000000));
    /* Perder a permissão no meio devolve os botões na hora. */
    CHECK(!frame(pair,10));
    r.hold=0;
    CHECK(frame(pair,300)==pair && !buttons_due(&b,t+9000000));
    CHECK(frame(pair,3000)==pair && !b.activations);
    CHECK(!frame(0,10));
    /* Um atalho escolhido pelo jogador substitui o automático. */
    r.hold=pair;c.home=HOME_ONE;c.count=1;c.keys[0]=1;
    CHECK(frame(pair,10)==pair);
    CHECK(frame(pair,3000)==pair && !b.activations);
    CHECK(!frame(0,10));

    /* GameCube: Z + START. Nenhum dos dois atrasa sozinho. */
    reset();r.hold=R1|OPTIONS;
    CHECK(frame(R1,10)==R1);
    CHECK(frame(R1,700)==R1);
    CHECK(!frame(R1|OPTIONS,10));
    CHECK(due(1000)==PS);
    CHECK(!frame(0,130));
    CHECK(frame(CREATE,10)==CREATE);
    CHECK(frame(CREATE|OPTIONS,10)==(CREATE|OPTIONS));
    CHECK(frame(CREATE|OPTIONS,3000)==(CREATE|OPTIONS) && b.activations==1);
}

/* Sequências sorteadas contra um segundo modelo, escrito só pelas regras
 * que a página promete. O relógio anda em passos de até 7 ms, como no laço. */
static void held_random(int count)
{
    const uint32_t pair=CREATE|OPTIONS;
    static const uint32_t pool[]={0,0,CREATE,OPTIONS,CREATE|OPTIONS,CREATE|OPTIONS,CREATE|OPTIONS,
        CREATE|OPTIONS|UP,CREATE|OPTIONS|CROSS,CROSS,LEFT,CREATE|L2,OPTIONS|R1,PS,PS|CREATE|OPTIONS};
    uint32_t seed=77120391,in=0,hits=0;
    int64_t since=0,fired=0,only=0;  /* os dois juntos, disparo, Create sozinho */
    int spoiled=0,done=0,shown=0;    /* desfeito, disparou, já visto pelo jogo */
    reset();r.hold=pair;
    for (int i=0;i<count;++i) {
        for (int gap=next32(&seed)%(i&1?1500:60)+1;gap>0;gap-=7) {
            uint32_t seen=frame(in,gap>7?7:gap),now=in&pair;
            if (since && !done && t-since>=1000000) {
                done=1;fired=t;++hits;
            }
            int ps=fired && (t-fired<120000 || (done==1 && now==pair));
            CHECK(b.activations==hits && out.home_down==ps);
            CHECK(!!(seen&PS)==(ps || !!(in&PS)));
            CHECK((seen&~(pair|PS))==(in&~(pair|PS)));
            if (since || done) CHECK(!(seen&pair) || b.replay_end);
            else if (now==OPTIONS || spoiled) CHECK((seen&now)==now);
            else if (now==CREATE) CHECK(!!(seen&CREATE)==(shown || t-only>=150000) || b.replay_end);
        }
        uint32_t last=in&pair;
        in=pool[next32(&seed)%(sizeof pool/sizeof *pool)];
        uint32_t now=in&pair;
        int other=!!(in&~(pair|DIRECTIONS));
        frame(in,1);
        if (since && !done && t-since>=1000000 && now==pair && !other) { done=1;fired=t;++hits; }
        if (done && now!=pair) done=2;
        if (!now) since=done=spoiled=0;
        else if (!done) {
            if (now!=pair) { if (since) { since=0;spoiled=1; } }
            else if (other) { since=0;spoiled=1; }
            else if (!since && !spoiled) since=t;
        }
        if (now!=CREATE || last!=CREATE) { only=t;shown=0; }
        if (now==CREATE && other) shown=1;
        if (in) continue;
        /* Nada pode ficar preso depois de soltar tudo. */
        for (int j=0;j<40;++j) frame(0,7);
        CHECK(!frame(0,1) && !buttons_due(&b,t+9000000) && b.activations==hits);
    }
    CHECK(hits>(uint32_t)count/40);
}

int main(int argc,char **argv)
{
    held();held_order();held_others();held_state();
    held_random(argc>1?atoi(argv[1])/4:20000);
    validation();native();all_shortcuts();chords();sequence();physical();mapping();arcade();lever_sources();
    randomized(argc>1?atoi(argv[1]):100000);
    printf("OK %lu verificações de Home, mapeamento e arcade\n",checks);
}
