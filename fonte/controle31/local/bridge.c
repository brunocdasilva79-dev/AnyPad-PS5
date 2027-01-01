/* SPDX-License-Identifier: GPL-3.0-or-later
 * Adaptador sem E/S para o laboratório local. Compilado para wasm32.
 * As unidades e as rotinas de movimento e atalho são as mesmas do ELF.
 */
#include "motion.h"
#include "buttons.h"

static uint8_t bytes[513];
static int32_t view[41];
static Motion motion;
static Config cfg;
static Factory factory;
static Buttons keys;
static RawKeys raw;
static Pad held;
static Mapped mapped;
static uint32_t revision;

uint8_t *input_buffer(void){return bytes;}
int32_t *output_buffer(void){return view;}

void local_start(void)
{
    motion_reset(&motion);
    defaults(&cfg);
    factory=(Factory){0};
    keys=(Buttons){0};
    raw=(RawKeys){.available=65535,.arcade=1};
    held=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
    mapped=(Mapped){.pad=held};
    revision=1;
}

int local_config(void)
{
    Config next=cfg;
    if (!unpack_config(&next,bytes) || next.mode==IMU_DS5 || motion.cal.state==CAL_WAIT) return 0;
    if (next.mode!=cfg.mode || next.auto_zero)
        for (int i=0;i<3;i++)next.bias[i]=0;
    if (next.mode!=cfg.mode) motion_reset(&motion);
    else {
        motion.cal=(Calibration){0};
        if (next.auto_zero!=cfg.auto_zero) motion.still=(Still){0};
    }
    cfg=next;
    buttons_clear(&keys,!!(held.buttons|raw.held));
    ++revision;
    return 1;
}

void local_action(int id, double us)
{
    int64_t t=(int64_t)us;
    if (id==4) {
        /* Nunca passar a calibração de um controle real para outro, nem
         * misturá-la com as leituras de exemplo. */
        motion_reset(&motion);
        factory=(Factory){0};
        for (int i=0;i<3;++i) cfg.bias[i]=0;
        ++revision;
    } else if (id==3) {
        for (int i=0;i<3;++i)cfg.bias[i]=0;
        motion.cal=(Calibration){0};
        motion.still=(Still){0};
        ++revision;
    } else if (motion_fresh(&motion,t) && motion.cal.state!=CAL_WAIT) {
        if (id==1) motion_center(&motion);
        if (id==2) calibration_begin(&motion,t);
    }
}

static void push(Packet *sample,double us)
{
    int32_t offset[3];
    sony_adjust(sample,&factory);
    if (motion_process(&motion,&cfg,sample,(int64_t)us,offset)) {
        for(int i=0;i<3;++i) cfg.bias[i]=offset[i];
        cfg.auto_zero=0;
        motion.still=(Still){0};
        motion_center(&motion);
        ++revision;
    }
}

int local_factory(int type,int usb,int size)
{
    if (size<1 || size>(int)sizeof bytes) return 0;
    return sony_factory(&factory,type,usb,bytes,size);
}

int local_input(int type,int usb,int size,double us)
{
    if (size<1 || size>(int)sizeof bytes || cfg.mode==IMU_OFF) return 0;
    if (cfg.mode==IMU_DS4) type=SOURCE_DS4;
    if (cfg.mode==IMU_DS5) type=SOURCE_DS5;
    if (cfg.mode==IMU_SWITCH && type!=SOURCE_SWITCH_R) type=SOURCE_SWITCH;
    Packet data;
    int ok=0;
    switch(type) {
    case SOURCE_DS4: case SOURCE_DS5:
        ok=sensor_sony(&data,type,usb,bytes,size);break;
    case SOURCE_SWITCH: case SOURCE_SWITCH_R:
        ok=sensor_switch(&data,type==SOURCE_SWITCH_R,bytes,size);break;
    case SOURCE_STEAM:
        ok=sensor_steam(&data,bytes,size);break;
    case SOURCE_DS3:
        ok=sensor_ds3(&data,bytes,size);break;
    }
    if (ok) push(&data,us);
    return ok;
}

/* Esta fonte é explicitamente uma simulação. Movimento em volta do eixo X. */
void local_example(float dps,float sy,float sz,double us)
{
    if (cfg.mode==IMU_OFF) return;
    Packet data={.source=cfg.mode==IMU_SWITCH?SOURCE_SWITCH:SOURCE_DS4,
                 .count=1};
    data.data[0]=(Reading){.dps={dps-.245f,.122f,.183f},.gravity=1,.g={0,sy,sz}};
    push(&data,us);
}

void local_bind(unsigned k,uint32_t mask)
{
    if (k<PHYSICAL) raw.binds[k]=mask&ALL_KEYS;
}
void local_pad(uint32_t mask,uint32_t hid,int arcade,int lx,int ly,int rx,int ry,
               int l2,int r2,double us)
{
    held=(Pad){.buttons=mask&ALL_KEYS,.lx=lx,.ly=ly,.rx=rx,.ry=ry,.l2=l2,.r2=r2};
    raw.held=hid;
    raw.arcade=!!arcade;
    buttons_map(&keys,&cfg,&held,&raw,(int64_t)us,&mapped);
}

void local_read(double us)
{
    int64_t t=(int64_t)us;
    calibration_expire(&motion,t);
    if (buttons_due(&keys,t)) buttons_map(&keys,&cfg,&held,&raw,t,&mapped);
    view[0]=motion_fresh(&motion,t);
    view[1]=motion.source;
    view[2]=motion.samples;
    view[3]=motion.cal.state;
    view[4]=motion.cal.state==CAL_DONE?100:motion.cal.state==CAL_WAIT?
        (int)limitf((t-motion.cal.start)/18500.f,0,99):0;
    view[5]=motion.still.ready;
    for(int i=0;i<3;++i) {
        view[6+i]=cfg.bias[i];
        view[9+i]=view[0]?rounded(motion.pose.rad[i]*1000.f/DEG_TO_RAD):0;
        view[12+i]=view[0]?rounded(motion.pose.g[i]*1000.f):0;
        view[36+i]=view[0]?rounded(motion.raw[i]*1000.f):0;
    }
    for(int i=0;i<4;++i)view[15+i]=rounded(motion.pose.q[i]*10000.f);
    view[19]=revision;
    view[20]=mapped.pad.buttons;
    view[21]=!!(mapped.pad.buttons&PS);
    view[22]=keys.activations;
    view[23]=keys.position;
    view[24]=cfg.auto_zero;
    view[25]=held.buttons|mapped.axis;
    view[26]=raw.held;
    view[27]=held.lx;view[28]=held.ly;view[29]=held.rx;
    view[30]=held.ry;view[31]=held.l2;view[32]=held.r2;
    view[33]=mapped.pad.lx;view[34]=mapped.pad.ly;
    view[35]=!!factory.source;
    view[39]=mapped.pad.rx;view[40]=mapped.pad.ry;
}
