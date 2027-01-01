/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "motion.h"

/* Velocidade angular e gravidade são enviadas em campos separados. A correção
 * de inclinação só ajusta o quatérnio e nunca gera uma velocidade na mira. */
static float length2(const float v[3])
{
    return v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
}

static int unit_gravity(const float g[3], float v[3])
{
    float s = length2(g);
    if (!(s >= .81f && s <= 1.21f)) return 0;
    float scale = 1.f / __builtin_sqrtf(s);
    for (int i=0; i<3; ++i) v[i] = g[i] * scale;
    return 1;
}

static void normalize(float q[4])
{
    float n = length2(q) + q[3]*q[3];
    if (!(n > 1e-9f && n < 16.f)) {
        q[0]=q[1]=q[2]=0.f;
        q[3]=1.f;
        return;
    }
    float scale = 1.f / __builtin_sqrtf(n);
    for (int i=0; i<4; ++i) q[i] *= scale;
}

void motion_reset(Motion *m)
{
    *m = (Motion){.pose={.q={0,0,0,1}, .g={0,1,0}}, .up={0,1,0}};
}

void motion_center(Motion *m)
{
    m->pose.q[0]=m->pose.q[1]=m->pose.q[2]=0.f;
    m->pose.q[3]=1.f;
    if (!unit_gravity(m->pose.g, m->up)) {
        m->up[0]=m->up[2]=0.f;
        m->up[1]=1.f;
    }
}

void calibration_begin(Motion *m, int64_t t)
{
    m->cal = (Calibration){.state=CAL_WAIT, .start=t};
}

void calibration_expire(Motion *m, int64_t t)
{
    if (m->cal.state == CAL_WAIT && t - m->cal.start > 3500000)
        m->cal.state = CAL_NO_DATA;
}

int motion_fresh(const Motion *m, int64_t t)
{
    return m->tracking && t >= m->last && t - m->last < IMU_STALE_US;
}

/* Só substituir a calibração anterior após uma janela inteira de repouso.
 * Aceita desvio estático do giroscópio (até 29,5 °/s, dentro do limite de ±30 °/s
 * da configuração) e escala não unitária de acelerômetro de clones, rejeitando
 * movimento real pela variação das leituras durante a janela. */
static int calibrate(Calibration *cal, const Reading *r, int64_t t, int32_t result[3])
{
    if (cal->state != CAL_WAIT || t - cal->start < 350000) return 0;
    if (!cal->n) cal->first = t;
    float norm = length2(r->g);
    if (r->gravity && (norm < .04f || norm > 16.f)) {
        cal->state = CAL_MOVED;
        return 0;
    }
    float g_tol = norm > 1.f ? .12f * __builtin_sqrtf(norm) : .12f;
    for (int i=0; i<3; ++i) {
        float v = r->dps[i];
        if (!cal->n) {
            cal->lo[i] = cal->hi[i] = v;
            cal->last_g[i] = r->g[i];
        }
        if (v < cal->lo[i]) cal->lo[i] = v;
        if (v > cal->hi[i]) cal->hi[i] = v;
        if (absf32(v) > 29.5f || cal->hi[i]-cal->lo[i] > 3.5f ||
            (r->gravity && absf32(cal->last_g[i]-r->g[i]) > g_tol)) {
            cal->state = CAL_MOVED;
            return 0;
        }
        cal->sum[i] += v;
    }
    if (++cal->n < 32 || t - cal->first < 1500000) return 0;
    for (int i=0; i<3; ++i)
        result[i] = rounded(cal->sum[i] * 1000.f / cal->n);
    cal->state = CAL_DONE;
    return 1;
}

/* Estimar uma só vez por conexão, sem escrita em disco. A média dos
 * primeiros e últimos instantes deve concordar sobre a direção da gravidade.
 * É impossível distinguir uma guinada constante muito lenta de um offset
 * sem referência externa. Esta ajuda é opcional e limitada a 0,65 grau/s. */
static void rest_window(Still *z, const Reading *r, int64_t t)
{
    if (!r->gravity || z->ready) return;
    float a=length2(r->g);
    if (a<.85f || a>1.17f || length2(r->dps)>2.25f) {
        z->count=0;
        return;
    }
    if (!z->count) {
        *z=(Still){.begin=t};
        for (int i=0; i<3; ++i) z->start_g[i]=z->end_g[i]=r->g[i];
    }
    ++z->count;
    for (int i=0; i<3; ++i) {
        float delta=r->dps[i]-z->mean[i];
        z->mean[i]+=delta/z->count;
        z->m2[i]+=delta*(r->dps[i]-z->mean[i]);
        if (t-z->begin<250000)
            z->start_g[i]+=(r->g[i]-z->start_g[i])/z->count;
        z->end_g[i]+=(r->g[i]-z->end_g[i])*.08f;
        if (absf32(r->g[i]-z->start_g[i])>.045f) {
            z->count=0;
            return;
        }
    }
    if (t-z->begin<1500000 || z->count<48) return;
    if (length2(z->mean)>.65f*.65f) { z->count=0; return; }
    for (int i=0; i<3; ++i) {
        if (z->m2[i]/z->count>.24f*.24f || absf32(z->end_g[i]-z->start_g[i])>.006f) {
            z->count=0;
            return;
        }
    }
    for (int i=0; i<3; ++i) z->bias[i]=rounded(z->mean[i]*1000);
    z->ready=1;
}

static void oriented_g(const float raw[3], uint8_t invert, float g[3])
{
    g[0] = (invert & 4u) ? -raw[0] : raw[0];
    g[1] = raw[1];
    g[2] = (invert & 1u) ? -raw[2] : raw[2];
}

static void tilt_start(Motion *m, const Reading *r, uint8_t invert)
{
    float raw[3], a[3], *q = m->pose.q;
    m->up[0]=m->up[2]=0.f;
    m->up[1]=1.f;
    q[0]=q[1]=q[2]=0.f;
    q[3]=1.f;
    if (!r->gravity) return;
    oriented_g(r->g, invert, raw);
    if (!unit_gravity(raw,a)) return;
    if (a[1] < -.99999f) { q[0]=1.f; q[3]=0.f; return; }
    q[0]=-a[2];
    q[2]= a[0];
    q[3]= 1.f+a[1];
    normalize(q);
}

static void cross(const float a[3], const float b[3], float c[3])
{
    c[0] = a[1]*b[2] - a[2]*b[1];
    c[1] = a[2]*b[0] - a[0]*b[2];
    c[2] = a[0]*b[1] - a[1]*b[0];
}

static void correct_tilt(const Motion *m, const Reading *r, uint8_t invert, float w[3])
{
    float raw[3], a[3], up[3], v[3], u[3], expected[3], error[3];
    if (!r->gravity || length2(w) > .09f) return;
    oriented_g(r->g, invert, raw);
    if (!unit_gravity(raw, a)) return;
    oriented_g(m->up, invert, up);
    const float *q = m->pose.q;
    /* Vetor vertical no referencial do controle, usando o inverso de q. */
    cross(q,up,v);
    cross(q,v,u);
    for (int i=0; i<3; ++i) expected[i] = up[i] + 2.f*(u[i] - q[3]*v[i]);
    cross(a,expected,error);
    float gain = m->source == SOURCE_DS3 ? 8.f : .75f;
    for (int i=0; i<3; ++i) w[i] += error[i] * gain;
}

static void integrate(float q[4], const float w[3], float dt)
{
    if (!(dt>0.f)) return;
    /* Pequenos passos limitam o erro em giros rápidos. O fator cúbico de
     * tan(θ/2) evita um desvio sistemático de ângulo sem precisar de libm. */
    float n2 = length2(w);
    if (n2==0.f) return;
    int parts = 1;
    while (n2*dt*dt > .01f*parts*parts && parts<64) parts *= 2;
    float half = .5f*dt/parts;
    float factor = half*(1.f+n2*half*half/3.f);
    for (int k=0; k<parts; ++k) {
        float v[3], s=q[3];
        cross(q,w,v);
        q[3] -= factor * (w[0]*q[0]+w[1]*q[1]+w[2]*q[2]);
        for (int i=0; i<3; ++i) q[i] += factor * (s*w[i]+v[i]);
        normalize(q);
    }
}

/* O instante do sensor pode dar a volta, faltar nos clones ou andar em outra
 * frequência (ex.: clones Switch a ~180 Hz com contador d[1] de 5 ms).
 * Na falta de um contador compatível com o tempo real, usar o relógio do host. */
static float elapsed(Motion *m, const Packet *p, int64_t t)
{
    if (!motion_fresh(m,t) || p->source!=m->source) return 0;
    float host = (float)(t - m->last);
    if (host > 50000.f) return 0;
    if (p->clock_bits && p->clock_bits==m->clock_bits && !m->clock_broken) {
        uint32_t delta = p->stamp-m->stamp;
        if (p->clock_bits==16) delta &= 65535;
        if (p->clock_bits==8) delta &= 255;
        float sensor = (float)delta*p->tick_us;
        if (sensor>=200.f && sensor<=40000.f && sensor<=host*3.f+6000.f*p->count) {
            m->sensor_sum += sensor;
            m->host_sum += host;
            if (++m->clock_n >= 24) {
                if (m->host_sum > 0.f &&
                    (m->sensor_sum > m->host_sum * 1.30f ||
                     m->sensor_sum < m->host_sum * 0.75f)) {
                    m->clock_broken = 1;
                    return host*.000001f;
                }
                m->sensor_sum = m->host_sum = 0.f;
                m->clock_n = 0;
            }
            return sensor*.000001f;
        }
    }
    return host*.000001f;
}

int motion_process(Motion *m, const Config *c, const Packet *p, int64_t t, int32_t result[3])
{
    calibration_expire(m, t);
    if (!p || !p->count || p->count > MAX_SAMPLES || !p->source ||
        p->source>=SOURCE_COUNT || c->mode==IMU_OFF) return 0;
    for (int k=0; k<p->count; ++k) {
        for (int i=0; i<3; ++i)
            if (!(absf32(p->data[k].dps[i])<=5000.f && absf32(p->data[k].g[i])<=32.f))
                return 0;
    }
    float dt = elapsed(m,p,t) / p->count;
    if (!motion_fresh(m,t) || m->source != p->source) {
        if (m->tracking && m->cal.n && m->cal.state == CAL_WAIT) m->cal.state = CAL_NO_DATA;
        if (m->source!=p->source) {
            m->still=(Still){0};
            m->sensor_sum=m->host_sum=0.f;
            m->clock_n=m->clock_broken=0;
        }
        else if (!m->still.ready) m->still.count=0;
        /* Após uma falha breve, reter o último ângulo sem integrar o tempo
         * ausente. Reinicializar só em troca de fonte ou hiato prolongado. */
        if (!m->tracking || m->source!=p->source || t<m->last || t-m->last>2000000)
            tilt_start(m, &p->data[0], c->invert);
    }
    m->tracking = 1;
    m->source = p->source;
    m->last = t;
    m->stamp = p->stamp;
    m->clock_bits = p->clock_bits;
    m->samples += p->count;
    int saved = 0;
    Pose *pose = &m->pose;
    for (int i=0; i<3; ++i) pose->rad[i] = 0.f;
    for (int k=0; k<p->count; ++k) {
        const Reading *a = &p->data[k];
        float w[3];
        saved |= calibrate(&m->cal,a,t,result);
        int auto_zero=c->auto_zero && !c->bias[0] && !c->bias[1] && !c->bias[2];
        if (auto_zero && m->cal.state!=CAL_WAIT && p->source!=SOURCE_DS3)
            rest_window(&m->still,a,t);
        for (int i=0; i<3; ++i) {
            pose->g[i] = a->gravity ? a->g[i] : (i==1 ? 1.f : 0.f);
            m->raw[i] = a->dps[i];
            int offset=auto_zero && m->still.ready ? m->still.bias[i] : c->bias[i];
            float d = a->dps[i] - offset * .001f;
            if (absf32(d)<=c->dead*.01f) d=0.f;
            if (c->invert & (1u<<i)) d=-d;
            w[i] = limitf(d*(c->gain*.01f)*DEG_TO_RAD, -40.f, 40.f);
            pose->rad[i] += w[i]/p->count;
        }
        correct_tilt(m,a,c->invert,w);
        integrate(pose->q,w,dt);
    }
    return saved;
}
