/*
 * alpine_bt_attiny85.ino - AUX + controle Bluetooth para radios Alpine com M-Bus
 *
 * Finge ser um CD-changer M-Bus para que o radio libere a entrada de audio
 * do changer. Sem LCD, sem UART, sem EEPROM. O audio NAO passa pelo ATtiny.
 *
 * Protocolo e sequencias de resposta baseados em:
 *   github.com/picohari/atmega128_alpine-mbus-emulator (Harald W. Leschner, GPL)
 *   www.hohensohn.info/mbus
 * Licenca: GPL-3.0
 *
 * ATtiny85, 5 V, oscilador interno 8 MHz (o codigo desliga o CKDIV8 sozinho)
 *
 *   pino 7  PB2  IN   coletor de Q2 (invertido: 1 = barramento em nivel baixo)
 *   pino 6  PB1  OUT  base de Q1 via 4k7 (1 = puxa o barramento para GND)
 *   pino 5  PB0  PROXIMA     pulso alto de 100 ms
 *   pino 2  PB3  ANTERIOR    pulso alto de 100 ms
 *   pino 3  PB4  PLAY/PAUSE  pulso alto de 100 ms
 *                Cada saida: 1k -> LED de um PC817 -> GND. O transistor do
 *                PC817 fica no lugar do botao da placa Bluetooth.
 *                Para testar sem a placa: 1k -> LED comum -> GND.
 *   pino 8  VCC  +5 V, com 100 nF junto ao pino
 *   pino 4  GND
 *   pino 1  RESET 10k para +5 V
 *
 * Bit no barramento: pulso baixo de 0,6 ms = "0", 1,8 ms = "1", periodo 3 ms.
 * Quadro: nibbles, MSB primeiro; ultimo nibble = (XOR dos anteriores + 1) & 0xF.
 */

#include <stdint.h>

#ifndef HOST_TEST
#ifndef F_CPU
#define F_CPU 8000000UL
#endif
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/power.h>
#include <avr/sleep.h>
#include <avr/wdt.h>

#define PIN_OUT PB1
#define PIN_IN  PB2
#define PIN_NEXT PB0
#define PIN_PREV PB3
#define PIN_PLAY PB4

/* Ajuste fino do RC interno: meca um bit em PB1 no osciloscopio (3,00 ms).
 * Bit longo demais -> valor positivo; curto demais -> negativo. */
#define OSCCAL_TRIM 0

#define BUS_IS_LOW()  ((PINB >> PIN_IN) & 1)
#define BUS_PULL()    (PORTB |=  (1 << PIN_OUT))
#define BUS_RELEASE() (PORTB &= (uint8_t)~(1 << PIN_OUT))
#define BT_ON(pin)    (PORTB |= (1 << (pin)))
#define BT_OFF()      (PORTB &= (uint8_t)~((1 << PIN_NEXT) | (1 << PIN_PREV) | (1 << PIN_PLAY)))
#endif

/* ---- Tempos, em ticks de 100 us ---------------------------------------- */
#define T_ZERO      6    /* pulso de "0"                                    */
#define T_ONE      18    /* pulso de "1"                                    */
#define T_BIT      30    /* periodo do bit                                  */
#define T_MIN       3    /* menor pulso aceito                              */
#define T_SPLIT    12    /* a partir daqui e "1"                            */
#define T_MAX      26    /* maior pulso aceito                              */
#define T_EOP      34    /* linha livre por 3,4 ms = fim do quadro          */
#define T_GAP      42    /* linha livre antes de transmitir                 */
#define T_HALFSEC  5000  /* 500 ms: repeticao do quadro "tocando"           */
#define TX_RETRIES 5

/* Botoes do Bluetooth, em passos de 10 ms */
#define BT_PULSE     10   /* 100 ms: aperto curto                           */
#define BT_GAP       15   /* 150 ms entre apertos                           */
#define BT_PLAY_GAP 100   /* 1 s entre apertos de play: em algumas placas o
                             aperto duplo rediscia o ultimo numero          */

#define MAXN 18          /* nibbles por quadro, com folga                   */

/* ---- Compartilhado entre a interrupcao e o laco principal --------------- */
static volatile uint8_t rx_len;         /* >0: quadro valido em rx_buf      */
static uint8_t          rx_buf[MAXN];
static volatile uint8_t tx_len;         /* >0: quadro a enviar em tx_buf    */
static uint8_t          tx_buf[MAXN];
static volatile uint8_t half_sec;
static volatile uint8_t tick10;         /* a cada 10 ms                     */

static uint8_t checksum(const uint8_t *b, uint8_t n)
{
    uint8_t x = 0;
    while (n--) x ^= *b++;
    return (uint8_t)(x + 1) & 0x0F;
}

/* ---- Camada fisica: chamada a cada 100 us ------------------------------- */
static void bus_tick(void)
{
    static uint8_t  prev, level, was_low, low_t, quiet, bits, err;
    static uint8_t  tx_on, tx_bit, tx_t, tx_width, tx_try;
    static uint8_t  shift, tmp[MAXN];
    static uint16_t sub;
    static uint8_t  sub10;

    uint8_t raw = BUS_IS_LOW();
    if (raw == prev) level = raw;       /* filtro: 2 amostras iguais */
    prev = raw;

    if (++sub >= T_HALFSEC) { sub = 0; half_sec = 1; }
    if (++sub10 >= 100) { sub10 = 0; tick10 = 1; }

    if (tx_on) {                                        /* --- transmissao */
        if (tx_t == 0) {
            uint8_t nib = tx_buf[tx_bit >> 2];
            tx_width = (nib & (8 >> (tx_bit & 3))) ? T_ONE : T_ZERO;
            BUS_PULL();
        } else if (tx_t == tx_width) {
            BUS_RELEASE();
        } else if (tx_t > tx_width + 3 && level) {
            /* soltamos a linha e ela continua baixa: o radio tambem fala.
             * Desiste agora e repete quando a linha ficar livre. */
            tx_on = 0; err = 1; bits = 1; was_low = 1; low_t = 0; quiet = 0;
            if (++tx_try >= TX_RETRIES) { tx_try = 0; tx_len = 0; }
            return;
        }
        if (++tx_t >= T_BIT) {
            tx_t = 0;
            if (++tx_bit >= (uint8_t)(tx_len << 2)) {
                tx_on = 0; tx_try = 0; tx_len = 0;
                bits = 0; err = 0; was_low = 0; quiet = 0;
            }
        }
        return;
    }

    if (level) {                                        /* --- recepcao    */
        if (!was_low) { was_low = 1; low_t = 0; }
        if (low_t < 255) low_t++;
        quiet = 0;
        return;
    }

    if (was_low) {                      /* fim do pulso: decide o bit */
        was_low = 0;
        if (low_t < T_MIN || low_t > T_MAX || bits >= MAXN * 4) {
            err = 1;
            if (!bits) bits = 1;
        } else {
            shift = (uint8_t)(shift << 1) | (low_t >= T_SPLIT);
            if ((bits & 3) == 3) tmp[bits >> 2] = shift & 0x0F;
            bits++;
        }
    }

    if (quiet < 255) quiet++;

    if (quiet == T_EOP && bits) {       /* fim do quadro */
        uint8_t n = bits >> 2;
        if (!err && !(bits & 3) && n >= 3 && !rx_len
            && checksum(tmp, n - 1) == tmp[n - 1]) {
            uint8_t i;
            for (i = 0; i < n; i++) rx_buf[i] = tmp[i];
            rx_len = n;
        }
        bits = 0; err = 0;
    }

    if (tx_len && quiet >= T_GAP) { tx_on = 1; tx_bit = 0; tx_t = 0; }
}

/* ---- Emulacao do changer ------------------------------------------------- */
enum { F_PONG, F_ACK_BOOT, F_ACK, F_DISC, F_CHANGED, F_CHANGING, F_STATE };
enum { ST_STOP, ST_PAUSE, ST_PLAY };

static uint8_t state = ST_STOP;
static uint8_t last_mode = 2;           /* 1 = tocando, 2 = pausado         */
static uint8_t disc = 1, track = 1;     /* track em BCD                     */
static uint8_t mm, ss, odd;             /* tempo em BCD                     */
static uint8_t f_repeat;                /* 0, 4 = REPEAT, 8 = REPEAT ALL    */
static uint8_t f_mix;                   /* 0, 2 = M.I.X., 8 = SCAN          */

/* ---- Botoes da placa Bluetooth ------------------------------------------ */
#define BTQ 16
static uint8_t bt_queue[BTQ], bt_qn;    /* proxima/anterior, na ordem       */
static uint8_t bt_want, bt_sent;        /* 1 = celular deve estar tocando   */

static void bt_skip(uint8_t pin, uint8_t times)
{
    while (times-- && bt_qn < BTQ) bt_queue[bt_qn++] = pin;
}

/* Compara a faixa pedida com a atual. Mesma faixa = "anterior": o celular
 * volta ao inicio da musica, e um segundo aperto vai para a de tras. */
static void bt_track(uint8_t from, uint8_t to)
{
    int8_t d = (int8_t)((to >> 4) * 10 + (to & 15))
             - (int8_t)((from >> 4) * 10 + (from & 15));
    if (d > 49)  d -= 99;               /* 01 -> 99 e "anterior"            */
    if (d < -49) d += 99;               /* 99 -> 01 e "proxima"             */
    if (d > 0) bt_skip(PIN_NEXT, (uint8_t)d);
    else       bt_skip(PIN_PREV, d ? (uint8_t)-d : 1);
}

/* Chamada a cada 10 ms: um aperto por vez */
static void bt_poll(void)
{
    static uint8_t pulse, gap, play_gap;

    if (play_gap) play_gap--;
    if (pulse) {
        if (--pulse == 0) { BT_OFF(); gap = BT_GAP; }
    } else if (gap) {
        gap--;
    } else if (bt_qn) {
        uint8_t i;
        BT_ON(bt_queue[0]);
        bt_qn--;
        for (i = 0; i < bt_qn; i++) bt_queue[i] = bt_queue[i + 1];
        pulse = BT_PULSE;
    } else if (bt_want != bt_sent && !play_gap) {
        bt_sent = bt_want;              /* o radio repete play e pausa: so   */
        BT_ON(PIN_PLAY);                /* a mudanca de estado gera aperto   */
        pulse = BT_PULSE;
        play_gap = BT_PLAY_GAP;
    }
}

#define QSIZE 6
static uint8_t queue[QSIZE], qn;

static void push(uint8_t f) { if (qn < QSIZE) queue[qn++] = f; }

static uint8_t *put(uint8_t *p, uint8_t bcd)
{
    *p++ = bcd >> 4;
    *p++ = bcd & 0x0F;
    return p;
}

static void build(uint8_t f)
{
    uint8_t *p = tx_buf, n, i;

    *p++ = 9;                                   /* origem: changer          */
    switch (f) {
    case F_PONG:                                /* 98                       */
        *p++ = 8;
        break;
    case F_ACK_BOOT:                            /* 9F00006                  */
    case F_ACK:                                 /* 9F00001                  */
        *p++ = 0xF;
        for (i = 0; i < 4; i++) *p++ = 0;
        *p++ = (f == F_ACK) ? 1 : 6;
        break;
    case F_DISC:                                /* 9Cd01 99 99 99 0         */
        *p++ = 0xC; *p++ = disc;
        p = put(p, 0x01); p = put(p, 0x99); p = put(p, 0x99); p = put(p, 0x99);
        *p++ = 0;
        break;
    case F_CHANGED:                             /* 9B9dtt 0rm 0 1           */
    case F_CHANGING:                            /* 9B9dtt 1rm 0 1           */
        *p++ = 0xB; *p++ = 9; *p++ = disc;
        p = put(p, track);
        *p++ = (f == F_CHANGING);
        *p++ = f_repeat; *p++ = f_mix; *p++ = 0; *p++ = 1;
        break;
    default:                                    /* 99x tt 01 mm ss rm 0 f   */
        *p++ = 9;
        *p++ = (state == ST_PLAY) ? 4 : (state == ST_PAUSE) ? 3 : 2;
        p = put(p, track); p = put(p, 0x01); p = put(p, mm); p = put(p, ss);
        *p++ = f_repeat; *p++ = f_mix; *p++ = 0;
        *p++ = last_mode | ((state == ST_STOP) ? 8 : 0);
        break;
    }
    n = (uint8_t)(p - tx_buf);
    *p = checksum(tx_buf, n);
    tx_len = n + 1;                             /* libera para a interrupcao */
}

static void set_state(uint8_t s)
{
    state = s;
    if (s == ST_PLAY)  last_mode = 1;
    if (s == ST_PAUSE) last_mode = 2;
    bt_want = (s == ST_PLAY);
}

static uint8_t bcd_inc(uint8_t v)
{
    return ((v & 0x0F) == 9) ? (uint8_t)(v + 7) : (uint8_t)(v + 1);
}

static void handle(void)
{
    const uint8_t *b = rx_buf;
    uint8_t n = rx_len - 1;                     /* sem o checksum           */

    if (b[0] != 1) return;                      /* so interessa o radio     */

    if (n == 2 && b[1] == 8) { push(F_PONG); return; }          /* 18 ping  */

    qn = 0;                                     /* comando novo: descarta fila */

    if (n == 2 && b[1] == 9) {                                  /* 19       */
        push(F_ACK_BOOT); push(F_DISC);
    } else if (n == 5 && b[1] == 1 && b[2] == 1) {              /* 111xy    */
        if (b[3] == 4) {                        /* 1114x parar / desligar   */
            set_state(ST_STOP); push(F_STATE);
        } else if (b[3] == 8 && (b[4] == 1 || b[4] == 2)) {     /* retomar  */
            set_state(b[4] == 1 ? ST_PLAY : ST_PAUSE);
            push(F_CHANGED); push(F_ACK); push(F_DISC); push(F_STATE);
        } else if (b[3] == 0 && b[4] == 1) {    /* 11101 play               */
            set_state(ST_PLAY); push(F_STATE);
        } else if (b[3] == 0 && b[4] == 2) {    /* 11102 pause              */
            set_state(ST_PAUSE); push(F_STATE);
        } else {
            push(F_ACK);                        /* FF, FR, fim de scan      */
        }
    } else if (n == 8 && b[1] == 1 && b[2] == 3) {              /* 113dttff */
        uint8_t t = (uint8_t)(b[4] << 4) | b[5];
        uint8_t newdisc = b[3] && b[3] != disc;
        if (b[4] == 0xA || b[4] == 0xB) {       /* M.I.X.: A = proxima, B = anterior */
            if (b[4] == 0xA) track = (track == 0x99) ? 0x01 : bcd_inc(track);
            bt_skip(b[4] == 0xA ? PIN_NEXT : PIN_PREV, 1);
            mm = ss = odd = 0;
            set_state(ST_PLAY);
            push(F_CHANGED); push(F_ACK); push(F_STATE);
            return;
        }
        if (b[3] > 9 || b[4] > 9) { push(F_ACK); return; }
        if (newdisc) disc = b[3];
        if (!newdisc && t) bt_track(track, t);
        track = (newdisc || !t) ? 0x01 : t;
        mm = ss = odd = 0;
        set_state((b[7] & 2) ? ST_PAUSE : ST_PLAY);
        push(newdisc ? F_CHANGING : F_CHANGED); push(F_ACK); push(F_STATE);
    } else if (n == 8 && b[1] == 1 && b[2] == 4) {
        /* 114rm000: o radio repete ate ver os modos no quadro de estado */
        f_repeat = b[3] & 0x0C;
        f_mix    = b[4] & 0x0A;
        push(F_STATE);
    }
}

static void app_poll(void)
{
    if (rx_len) { handle(); rx_len = 0; }
    if (tick10) { tick10 = 0; bt_poll(); }

    if (half_sec) {
        half_sec = 0;
        if (state == ST_PLAY) {
            odd ^= 1;
            if (!odd) {
                ss = bcd_inc(ss);
                if (ss == 0x60) { ss = 0; mm = bcd_inc(mm); if (mm == 0x90) mm = 0; }
            }
            if (!qn && !tx_len) push(F_STATE);  /* mantem o audio aberto    */
        }
    }

    if (qn && !tx_len) {
        uint8_t i, f = queue[0];
        qn--;
        for (i = 0; i < qn; i++) queue[i] = queue[i + 1];
        build(f);
    }
}

/* ---- ATtiny85 ------------------------------------------------------------ */
#ifndef HOST_TEST
ISR(TIMER0_COMPA_vect) { bus_tick(); }

int main(void)
{
    MCUSR = 0;
    wdt_disable();
    clock_prescale_set(clock_div_1);            /* 8 MHz com fuses de fabrica */
    OSCCAL += OSCCAL_TRIM;

    PORTB = 0;
    DDRB  = (1 << PIN_OUT) | (1 << PIN_NEXT) | (1 << PIN_PREV) | (1 << PIN_PLAY);

    TCCR0A = (1 << WGM01);                      /* CTC                      */
    TCCR0B = (1 << CS01);                       /* /8 -> 1 us               */
    OCR0A  = 99;                                /* 100 us                   */
    TIMSK  = (1 << OCIE0A);

    wdt_enable(WDTO_500MS);
    set_sleep_mode(SLEEP_MODE_IDLE);
    sei();

    for (;;) {
        wdt_reset();
        app_poll();
        sleep_mode();                           /* acorda no proximo tick   */
    }
}
#endif
