/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AP31_API_TEST_H
#define AP31_API_TEST_H
#define INTERCEPT_JSON
#include "bench.h"

static const char *call_api(int post,const char *url)
{
    char frame[512]={0};
    char *top=frame+sizeof frame;
    CHK(strlen(url)<0x188);
    strcpy(top-0x1d0,url);
    strcpy(top-0x48,post?"POST":"GET");
    api_buf[0]=0;
    FN(VA_ap_route,void(*)(void *,int,const char *,const char *,long,char *))
      (NULL,404,"application/json","",0,top);
    CHK(api_buf[0]=='{');
    return api_buf;
}
static const char *get_profile(int s)
{
    char url[64];
    snprintf(url,sizeof url,"/api/perfil?slot=%d&listen=1",s);
    return call_api(0,url);
}
static const char *action(int slot, const char *what)
{
    char url[280];
    Profile *p=&PROFILE[slot];
    int n=snprintf(url,sizeof url,"/api/perfil?slot=%d&sid=%u&rev=%u&do=%s",
                   slot,p->session,p->revision,what);
    CHK(n>0 && n<(int)sizeof url);
    return call_api(1,url);
}
static const char *change(int slot,const Config *c)
{
    /* Codificador independente para testar a API. */
    char command[8+CONFIG_SIZE*2];
    memcpy(command,"save&v=",7);
    uint8_t bytes[CONFIG_SIZE]={c->home,c->count};
    memcpy(bytes+2,c->keys,c->count<=STEPS?c->count:0);
    bytes[10]=c->long_press;
    bytes[11]=c->stick | c->lever<<4;
    bytes[12]=c->mode;
    bytes[13]=c->invert;
    bytes[14]=c->auto_zero;
    memcpy(bytes+15,c->map,INPUTS);
    memcpy(bytes+15+INPUTS,&c->gain,6);
    for (int i=0; i<CONFIG_SIZE; ++i) sprintf(command+7+i*2,"%02x",bytes[i]);
    return action(slot,command);
}
static void save(int s, const Config *c)
{
    const char *json=change(s,c);
    if (!strstr(json,"\"ok\":1")) fprintf(stderr,"%s\n",json);
    CHK(strstr(json,"\"ok\":1"));
}
#endif
