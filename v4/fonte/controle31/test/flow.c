/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "api.h"

static void usb4(void)
{
    prepare_usb(0,0,0x054c,0x09cc,USB_DS4);
    int s=register_usb(0,0);
    uint8_t data[64]={1,128,128,128,128,8};
    data[13]=64;
    data[22]=32;
    report_usb(0,0,data,sizeof data);
    advance(5000);
    CHK(strstr(get_profile(s),"\"sensor\":1"));
    CHK(PROFILE[s].imu.samples==1);
    CHK(last_frame[s].motion.g[1]==1);
    CHK(last_frame[s].motion.rad[0]>.067);
    data[7]=1;
    report_usb(0,0,data,sizeof data);
    CHK(last_frame[s].buttons==PS);
    data[7]=0;
    report_usb(0,0,data,sizeof data);
    CHK(!last_frame[s].buttons);
    drop(s);
}

static void arcade(void)
{
    prepare_usb(1,0,0x0079,0x0006,USB_HID);
    const uint8_t desc[]={5,1,9,4,0xa1,1,9,0x30,9,0x31,0x15,0,
                         0x26,255,0,0x75,8,0x95,2,0x81,2,5,9,0x19,1,0x29,16,
                         0x15,0,0x25,1,0x75,1,0x95,16,0x81,2,0xc0};
    Hid *ctx=(Hid *)(usb_sub(1,0)+0x54);
    int ok=FN(0x1e70,int(*)(Hid *,const uint8_t *,int,int,int,const char *))
           (ctx,desc,sizeof desc,0x79,6,"USB Arcade");
    CHK(ok);
    int s=register_usb(1,0);
    uint8_t packet[]={128,128,0,0};
    report_usb(1,0,packet,sizeof packet);
    advance(5000);
    CHK(strstr(get_profile(s),"\"sensor\":0"));
    CHK(PROFILE[s].keys.available==65535);
    Config c=PROFILE[s].config;
    c.stick=STICK_BOTH;
    c.home=HOME_ONE;c.count=1;c.keys[0]=LOGICAL+3;
    c.map[LOGICAL+1]=16;
    save(s,&c);
    packet[0]=0;
    packet[1]=255;
    packet[2]=2;
    report_usb(1,0,packet,sizeof packet);
    advance(5000);
    Frame *f=&last_frame[s];
    CHK(f->buttons==(SQUARE|LEFT|DOWN));
    CHK(f->lx==0 && f->ly==255);
    packet[2]=8;
    report_usb(1,0,packet,sizeof packet);
    CHK(f->buttons==(PS|LEFT|DOWN));
    packet[2]=0;
    report_usb(1,0,packet,sizeof packet);
    advance(125000);
    CHK(f->buttons==(LEFT|DOWN));
    CHK(strstr(get_profile(s),"\"hits\":1"));
    drop(s);
}

int main(int argc, char **argv)
{
    if (argc<2) return 2;
    mount_elf(1,argv[1]);
    usb4();
    arcade();
    unmount_elf();
    printf("OK %lu verificações de entrada USB e perfil\n",verify_count);
}
