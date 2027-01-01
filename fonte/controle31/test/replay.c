/* SPDX-License-Identifier: GPL-3.0-or-later
 * Reproduzir o fluxo Bluetooth na entrada que a 3.0.1 chama imediatamente
 * após a identificação. O DualSense oficial continua nativo no PS5.
 */
#include "bench.h"

static double error, normerr, peaks[3], maxspeed, lastrest;
static double before_sum[3],after_sum[3],rest_abs[3];
static uint64_t rest_count;
static uint32_t keys;
static int triggers;
static uint64_t compared, stale_frames;

static void verify(const uint8_t *d, uint64_t before, int stale, int64_t absolute)
{
    if (submitted[0]==before) return;
    CHK(submitted[0]==before+1);
    Frame *f=last_frame;
    CHK(f->timestamp==bench_us && f->connected);
    keys|=f->buttons;
    if (f->l2==255) triggers|=1;
    if (f->r2==255) triggers|=2;
    CHK(f->l2==d[6] && f->r2==d[7]);
    Pose *m=&f->motion;
    double sum=0;
    for (int i=0; i<4; ++i) sum+=(double)m->q[i]*m->q[i];
    CHK(isfinite(sum));
    if (fabs(sum-1)>normerr) normerr=fabs(sum-1);
    if (stale) ++stale_frames;
    else ++compared;
    for (int i=0; i<3; ++i) {
        double expected=le16(d+17+2*i)*2000.0/32768;
        double nominal=expected;
        if (generation && PROFILE[0].imu.still.ready)
            expected-=PROFILE[0].imu.still.bias[i]/1000.;
        if (fabs(expected)<=.2 || stale) expected=0;
        double value=m->rad[i]*180/M_PI;
        CHK(isfinite(value) && isfinite(m->g[i]));
        error=fmax(error,fabs(value-expected));
        peaks[i]=fmax(peaks[i],fabs(value));
        maxspeed=fmax(maxspeed,fabs(value));
        if (absolute>=160000000 && !stale) {
            lastrest=fmax(lastrest,fabs(value));
            before_sum[i]+=nominal;
            after_sum[i]+=value;
            rest_abs[i]+=fabs(value);
            if (!i) ++rest_count;
        }
        if (generation) {
            CHK(fabs(m->g[i]-le16(d+23+2*i)/8192.)<.0001);
            if (stale) CHK(value==0);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc<4) return 2;
    mount_elf(atoi(argv[1]),argv[2]);
    add_bt(0,0x054c,0x0ce6,1,"DualSense");
    FILE *stream=fopen(argv[3],"rb");
    CHK(stream!=NULL);
    uint64_t n=0, intervals=0;
    uint8_t d[78],prev[78]={0};
    int64_t when=0, last=0;
    long origin=bench_us;
    while (fread(&when,8,1,stream)==1) {
        uint16_t len;
        CHK(fread(&len,2,1,stream)==1 && len==78);
        CHK(fread(d,1,len,stream)==len && d[0]==49);
        CHK(when>=last);
        if (when-last>=IMU_STALE_US && n) ++intervals;
        /* O limite da fila despacha também entre as leituras do controle.
         * O quadro atrasado corresponde à última amostra anterior ao flush. */
        while (bench_us+1000<origin+when) {
            uint64_t before=submitted[0];
            advance(1000);
            verify(prev,before,bench_us-origin-last>=IMU_STALE_US,last);
        }
        bench_us=origin+when;
        uint64_t before=submitted[0];
        flush();
        verify(prev,before,when-last>=IMU_STALE_US,last);
        before=submitted[0];
        report_bt(0,d,len);
        ++n;
        if (generation) {
            CHK(PROFILE[0].reports==n);
            CHK(PROFILE[0].imu.samples==n);
        }
        verify(d,before,0,when);
        memcpy(prev,d,78);
        last=when;
    }
    fclose(stream);
    for (int i=1; i<=100; ++i) {
        uint64_t before=submitted[0];
        advance(1000);
        verify(prev,before,i>=90,last);
    }
    CHK(n && submitted[0]>0 && compared+stale_frames==submitted[0]);
    printf("%s  %lu amostras, %lu quadros, %lu pausas, %lu quadros em ausência de sinal\n",
           generation?"3.2.3":"3.0.1",n,submitted[0],intervals,stale_frames);
    printf("  Pico %.4f °/s (X %.4f Y %.4f Z %.4f). Erro máx. nominal %.7f °/s.\n",
           maxspeed,peaks[0],peaks[1],peaks[2],error);
    printf("  Erro máx. |q|² %.8f. Botões %08x, L2 máx. %d, R2 máx. %d. Pico após 160 s %.4f °/s.\n",
           normerr,keys,triggers&1,triggers>>1,lastrest);
    if (generation) {
        CHK(error<.001);
        CHK(normerr<1e-5);
        CHK(stale_frames==intervals+1);
        for (int i=0; i<3; ++i) CHK(last_frame[0].motion.rad[i]==0);
    }
    if (generation) {
        const Still *s=&PROFILE[0].imu.still;
        printf("  Auto %u. Correção %d, %d, %d mdps.\n",s->ready,s->bias[0],s->bias[1],s->bias[2]);
        if (rest_count) {
            for (int i=0; i<3; ++i) {
                printf("  Repouso %c, média bruta %.5f, média corrigida %.5f, |média absoluta| %.5f °/s.\n",
                       'X'+i,before_sum[i]/rest_count,after_sum[i]/rest_count,rest_abs[i]/rest_count);
            }
        }
    }
    drop(0);
    unmount_elf();
    printf("OK %lu verificações\n",verify_count);
    return 0;
}
