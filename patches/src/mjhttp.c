/*
 * mjhttp.c - injected "Lite" plaintext MJPEG-over-HTTP server for the BK7252 cam.
 * Placed at logical 0x17A700 (erased flash after the app image).
 * Built as Thumb (ARMv5TE). Calls firmware functions through absolute
 * Thumb addresses (bit0 = 1), so no relocations into the firmware are needed.
 *
 *   GET /stream -> multipart/x-mixed-replace MJPEG (HTTP Basic, private LAN only)
 *   GET /stop   -> closes the active stream
 *   GET /wifi   -> save Wi-Fi to flash + join;  GET /set -> camera params;  POST /reboot
 *   GET /       -> status / help text
 */

typedef unsigned int u32;

/* ---- firmware functions (logical addresses, Thumb) ---- */
#define fw_socket     ((int (*)(int, int, int))0xD6A19)
#define fw_bind       ((int (*)(int, const void *, int))0xD6911)
#define fw_listen     ((int (*)(int, int))0xD6999)
#define fw_accept     ((int (*)(int, void *, int *))0xD68A5)
#define fw_send       ((int (*)(int, const void *, int, int))0xD69E1)
#define fw_recv       ((int (*)(int, void *, int, int))0xD69A9)
#define fw_setsockopt ((int (*)(int, int, int, const void *, int))0xD6969)
#define fw_close      ((int (*)(int))0xD163B)
#define fw_thread_create  ((void *(*)(const char *, void (*)(void *), void *, u32, u32, u32))0xCFF69)
#define fw_thread_startup ((int (*)(void *))0xD0151)
#define fw_delay      ((int (*)(int))0xD00E5)
#define fw_irq_off    ((long (*)(void))0x12E43D)
#define fw_irq_on     ((void (*)(long))0x12E1D9)
#define fw_bufalloc   ((void (*)(void))0x7D689)          /* original call we replaced */
#define fw_media_out  ((void (*)(int, int, const void *, int, int, int))0x7D479)
#define fw_wlan_connect ((int (*)(void *, void *, const char *))0xE824F)  /* rt_wlan connect(dev, info, pw) */
#define fw_wifi_save  ((void (*)(const void *))0x7EC45)   /* write {ssid[32],pw[32]} + magic, part 5 @0x3000 */
#define fw_wifi_load  ((int (*)(void *))0x7EC09)          /* 0 = valid record read                       */
#define fw_wifi_join  ((int (*)(const char *, const char *))0x7C5E9) /* STA join on "w0"                 */
#define fw_cam_flip   ((void (*)(int))0xC3BE9)            /* dev_on_ipc_FlipSet: GC0329 reg 0x17, shadow 0x40AA32:
                                                               1 = boot default, 2/3/4 = XOR mirror/upside-down/both,
                                                               5 = rewrite; so we always send 1 first (cam_flip)  */
#define fw_cam_night  ((void (*)(int))0xC5195)            /* sensor day(0)/night(1) mode                  */
#define fw_cam_ppifps ((int (*)(int, int))0xC43F5)        /* ppi 0=QVGA 1=VGA, fps idx 0..2 (3 = keep)    */
#define fw_cam_reg    ((void (*)(int, int))0xC3B35)       /* raw sensor i2c register write                */
#define fw_reboot     ((void (*)(int, char **))0xC8BD9)   /* msh "reboot"                                 */
#define fw_dev_find   ((void *(*)(const char *))0xCE18D)  /* rt_device_find                               */
#define fw_gpio_cfg   ((void (*)(int, int))0xE686D)       /* gpio config (pin, mode 0 = output)          */
#define fw_gpio_out   ((void (*)(int, int))0xE6885)       /* gpio write                                    */
#define fw_led_on     ((void (*)(void))0x82E51)           /* original "LED solid on" (GPIO2 = 1)           */
#define LOGLEVEL (*(volatile int *)0x40331C)               /* osal/avsdk log threshold (-1 = silent)       */
#define fw_frame_out  ((void (*)(const void *, int))0x7D511) /* original per-frame fn incl. SD AVI recorder  */
#define fw_ap_mode    ((int (*)(int))0x9EB55)             /* 1 = switch to AP mode (STA off), 0 = back    */
#define fw_ap_start   ((int (*)(const char *, const char *))0x7C641) /* start SoftAP on "ap" device       */
#define fw_ntp_sync   ((u32 (*)(void))0xCB9F9)            /* ntp_sync_to_rtc: returns local time, 0 = fail */
#define fw_cs_audio   ((int (*)(const void *, int))0x7D2C5) /* original call in audio_enc: CS audio append */
#define fw_adc_vol    ((void (*)(int))0xC6E49)            /* mic driver: analog ADC gain, 0..0x7C, reg 0x802B34 [26:20] */
#define fw_mic_rate   ((void (*)(int))0xC7435)            /* audio_device_mic_set_rate (rt_device_control cmd 3) */
#define fw_gwavi_open ((void *(*)(void *, int, int, const char *, int, int *))0x7E379)
#define MIC_GAIN_REG  (*(volatile u32 *)0x802B34)
#define TIME_OK  (*(volatile int *)0x404190)              /* set by ntp sync; recorder needs it            */
#define SD_MOUNTED (*(volatile unsigned char *)0x4043B4)  /* set by boot/hotplug after mounting the SD card; the
                                                             old frame_out recorded whenever this was 1      */
#define AVI_H    (*(volatile int *)0x4041E0)              /* open AVI handle (0 = no file open)            */
#define AVI_FPS  (*(volatile int *)0x400118)              /* fps the recorder hands to gwavi_open (0x7D570) */
#define fw_btn_attach ((void (*)(void *, int, void *))0xCDA4D) /* MultiButton button_attach(h, event, cb) */
#define fw_btn_long   ((void (*)(void *))0x83089)         /* original back-button LONG_PRESS_START (power) */
#define fw_blink      ((void (*)(int))0x83325)            /* ut_man LED blink step                          */
#define fw_tick       ((u32 (*)(void))0xCE069)            /* rt_tick_get (ms)                               */
#define AVI_T0   (*(volatile u32 *)0x404278)              /* recorder: tick when the current file was opened */
#define REC_THR  (*(volatile int *)0x400110)
#define fw_malloc     ((void *(*)(u32))0x8F349)           /* rt_malloc (system heap 0x900000..0x940000)     */
#define fw_hmalloc    ((void *(*)(u32))0xC94E5)           /* allocator the firmware uses for the frame buffer */
#define fw_hfree      ((void (*)(void *))0xC94F5)
#define fw_free       ((void (*)(void *))0x8F38B)         /* rt_free (0xCF82C), ignores 0                  */
#define fw_getframe   ((int (*)(void *, int))0xC5D91)     /* wait for next JPEG into buf (max len)          */
#define fw_cam_prestop ((void (*)(void))0xC4399)          /* first step of the firmware's own camera pause  */
#define fw_cam_close  ((int (*)(void))0xC5D2D)            /* video buffer close + camera intf deinit        */
#define fw_cam_open   ((int (*)(void))0xC5C79)            /* video buffer open + camera intf init           */
#define BUF_GLOBAL (*(unsigned char * volatile *)0x404270) /* capture loop reloads this every frame         */
#define HEAP_POOL  (*(volatile u32 *)(0x411E10 + 24))     /* system memheap: pool size                      */
#define HEAP_AVAIL (*(volatile u32 *)(0x411E10 + 28))     /*                 available                     */
#define HEAP_MAXU  (*(volatile u32 *)(0x411E10 + 32))     /*                 max used                      */
#define JPEG_TMAX  (*(volatile u32 *)0x80A008)            /* HW JPEG encoder: target bytes/frame, upper     */
#define JPEG_TMIN  (*(volatile u32 *)0x80A00C)            /*                                     lower     */
#define VBUF       (*(volatile u32 *)0x404460)            /* video buffer reader struct (0xC5D90)        */
#define fw_sem_give ((int (*)(u32))0x8F001)               /* rtos sem release (as 0xC5B6C uses it)       */
#define fw_i2c_read   ((int (*)(void *, void *, int, void *))0x871E9) /* sddev_read(handle, buf, n, op)  */
#define fw_i2c_write ((int (*)(void *, const void *, int, void *))0x87221)
#define CAM_I2C_H  (*(void * volatile *)0x4008F4)         /* sensor I2C device handle (as used by 0xC3B34)  */
#define CAM_I2C_OP ((volatile unsigned char *)0x40AA2D)   /* op struct: [0] slave id, [1] register          */              /* recorder start threshold: 100 = last open failed */
#define BAT_PCT  (*(volatile int *)0x404140)              /* battery % from the vbat ADC task (ch 0)       */
#define BAT_AVG  (*(volatile int *)0x404138)              /* averaged ADC mV at the pin                    */
#define IS_AP_UP (*(volatile unsigned char *)0x3F8CBC)    /* ut_man's "setup AP is up" flag                */
#define UT_RESTART_CNT (*(volatile int *)0x40016C)        /* ut_man "restart sta" counter (>=100 = idle)   */
#define SENSOR_TYPE (*(volatile unsigned char *)0x40AA33) /* camera driver's sensor type, 'c' = GC0329       */
#define UT_REJOIN_CNT  (*(volatile unsigned char *)0x404108) /* ut_man delayed-rejoin countdown            */

/* ---- state: 3 words of the (now unused) jpegdec/motion param block ---- */
/* 0x40015C holds the pointer to the heap-allocated state block (0 until lite_init) */
#define fw_part_read  ((int (*)(int, u32, void *, u32))0x9E015)   /* (part, off, buf, len)   */
#define fw_part_write ((int (*)(int, u32, const void *, u32))0x9DFA1)
#define fw_part_erase ((int (*)(int, u32, u32))0x9DF2D)           /* (part, off, len)        */
#define fw_flash_prot ((void (*)(int))0x9E089)                     /* 0 = unlock, 3 = lock    */
#include "credentials.h"
#include "journal.h"
#define NREG 32
typedef struct {
    unsigned char *buf[2];       /* ping-pong frame buffers                                   */
    u32 bufsize;                 /* size of each                                               */
    int nbuf;                    /* 2 = double buffered, 1 = fallback (synchronous)            */
    volatile int idx;            /* buffer the capture loop currently fills                    */
    volatile const unsigned char *mb_buf;  /* frame handed to the sender                       */
    volatile int mb_len;         /* 0 = sender idle                                            */
    volatile int stream;         /* active stream fd+1 (owned by the sender thread)            */
    volatile u32 frames_cap, frames_sent, since_wake;
    volatile u32 fps_cap10, fps_sent10;     /* fps x10, updated each second by the LED thread  */
    volatile int active;         /* camera running                                             */
    volatile u32 last_need;      /* tick of the last moment someone needed frames              */
    volatile int idle_ms;        /* grace before idling, 0 = never idle                        */
    volatile u32 qmin, qmax;     /* JPEG target window in bytes, 0 = firmware default          */
    volatile u32 dirty;          /* settings to apply in the capture thread                    */
    volatile int flip, night, ppi, fps;
    volatile int cur_page, nreg;
    unsigned char rp[NREG], rr[NREG], rv[NREG];  /* sensor reg log: page, reg, value           */
    volatile u32 rd_cmd;         /* sensor read request: bit31 = pending, bit30 = retired dump flag,
                                    bits 8..15 = page, 0..7 = reg; capture thread clears it    */
    volatile int rd_val;         /* single read result, -1 = I2C error                         */
    volatile int rd_reserved;    /* retired dump field; keep existing state layout              */
    volatile int ppifps_res;     /* last FUN_000c43f4 result (1 = sensor not in its table)     */
    volatile int reg_fail;       /* failed sensor writes during the last register apply        */
    volatile int auto_night;     /* day/night wanted by the vendor ut_man thread: mode + 1, 0 = none */
    int auto_done;               /* auto_night value last applied by the capture thread             */
    volatile u32 auto_calls;     /* how often ut_man asked (every loop, measured ~1.3x per second)  */
    volatile u32 reg_dropped;    /* register writes removed from the replay log after an I2C error  */
    volatile int chip_id;        /* sensor reg 0x00 (page 0) read once after boot, -1 unknown  */
    unsigned char rd_reserved_buf[256]; /* retired dump buffer; preserve state offsets */
    volatile u32 last_frame;     /* tick of the last frame from the encoder                    */
    volatile int wd_stage;       /* encoder watchdog: 0 ok, 1 window lowered, 2 restart asked   */
    volatile int kick;           /* 1 = capture thread must restart the camera (set by watchdog) */
    volatile int bus_reset;      /* 1 = restart the camera: a sensor read/write failed (I2C stuck) */
    volatile u32 bus_resets;
    volatile u32 wd_jams, wd_restarts;
    volatile int wd_off;         /* 1 = watchdog disabled by the user                              */
    volatile int wd_susp;        /* 1 = user's window suspended by the watchdog (boot window in use) */
    volatile u32 def_min, def_max;   /* encoder window as the firmware set it at boot           */
    volatile int qstep;          /* encoder quality step of the last frame (0..31), -1 = unknown     */
    volatile u32 gray_frames;    /* frames that came out at step 0 (flat gray)                       */
    volatile int qguard;
    volatile int mic_gain;       /* wanted analog mic gain 0..0x7C, -1 = leave the boot value      */
    int mic_gain_done;           /* last value applied by the audio thread (-1 = none)             */
    volatile int mic_rate;       /* wanted mic sample rate (Hz)                                    */
    volatile int mic_rate_cur;   /* rate the mic runs at now                                       */
    volatile int aud_ulaw_pend, aud_ulaw;   /* /audio client wants G.711 mu-law                     */
    unsigned char ulaw_buf[480];         /* hold kbmin at 0 while the step is <= this (starts at 3, self-raises) */
    volatile u32 fps100;         /* capture fps x100, measured over 10 s (0 = not yet)              */
    void *long_btn;              /* button handle for a deferred long press (power-off)            */
    volatile int wl_up;          /* Wi-Fi link state as last seen by ut_man (lite_sta_up)           */
    volatile u32 wl_since, wl_joins, wl_drops;
    int rs_min, rs_max, rs_sum, rs_n;   /* RSSI statistics: one sample per /net?raw=1 request      */
    volatile u32 tx_bytes;       /* bytes of video stream sent (sender thread)                      */
    volatile u32 tx_kbps;        /* stream data rate over the last second, kbit/s                   */
    int tslope, toff;            /* /temp calibration: C = raw * tslope / 10000 + toff / 10         */
    volatile u32 audio_bytes, audio_kbps;
    volatile int rec_busy, power_busy, rec_flush_failed;
    journal_t journal;
    volatile int auth_off;
    volatile u32 auth_epoch;
    cred_t credential;
    int cred_fault;
    volatile u32 segment_s;
    volatile int avi_busy;
    volatile u32 avi_audio_errors, avi_short_segments, avi_net_drops;
    u32 avi_file_segment_s, avi_clock_tick;
    int avi_index_full;
    /* Diagnostic counters only; no persistent writes. */
    volatile u32 mic_partial_reads, mic_incomplete_reads, mic_ring_overwrite_bytes;
    volatile u32 mic_read_max_ms, mic_handler_max_ms, mic_block_interval_max_ms, mic_blocks;
    u32 mic_last_block_tick;
    int mic_last_block_valid;
    volatile u32 tl_s, tl_last, tl_count;  /* volatile session only; seconds, last tick, saved images */
    volatile int tl_busy, tl_error;
    u32 boot_temp_raw, boot_temp_tick, boot_temp_n;  /* averaged once per boot, 0 = unavailable */
    /* Only the HTTP server owns these fields; never used by media threads. */
    int http_fd, http_len, http_failed; /* fd+1, 0 = no response */
    unsigned char http_buf[1400];
} lite_t;
#define RD_PEND 0x80000000u
#define RD_DUMP 0x40000000u
#define ST (*(lite_t * volatile *)0x40015C)
#define D_FLIP 1
#define D_NIGHT 2
#define D_PPIFPS 4
#define D_REG 8
#define D_Q 16
#define KB_LIMIT (40 * 1024)     /* 40/40 ran stable in tests; 44 and up stalled the encoder */
#define WD_DEFAULT_MS 5000       /* no frame this long: boot window back into the encoder   */
#define WD_RESTART_MS 15000      /* still none: restart the camera                           */
#define PEND    (*(volatile int *)0x400160)  /* stream fd + 1 waiting for the sender to attach it */
#define STOPREQ (*(volatile int *)0x400164)  /* set by /stop                      */
#define LEDMODE (*(volatile unsigned char *)0x40015A) /* 0 = on when connected, 1 = off when connected, 2 = dim (padding byte) */
#define FLAGS   (*(volatile unsigned char *)0x40015B) /* bit0 temp AP, bit1 ntp done, bits2..7 ntp retry cooldown */
#define TEMPAP  (FLAGS & 1)
/* STOPREQ word (IRQ-locked RMW): bit0 = stop video stream (consumed by the sender), bits 1..7 = active audio fd+1 (audio thread),
   bits 8..15 = pending audio client fd+1, bits 16..23 = snapshot client fd+1, bit24 = SD recording requested */
#define REC_BIT 0x01000000u
#define SNAP_MASK 0x00ff0000u
#define RESCUE_BIT 0x02000000u
#define AUTH_STOP_AUDIO 0x08000000u
#define ADC_BUSY_BIT 0x10000000u  /* shared SAR ADC, also used before Lite init */
#define LONG_BIT   0x04000000u                               /* long press waiting for the AVI to close */                               /* rescue AP requested (button double click) */
#define RESCUE_SSID 0x40A950                                 /* firmware setup AP name "LLM_xxxx_xxxxxx" (filled at boot) */
#define RESCUE_PW   0x40A982                                 /* firmware setup AP password "12345678" */

#define PORT 8080
#define SOL_SOCKET 0xfff
#define SO_REUSEADDR 0x0004
#define SO_SNDTIMEO 0x1005
#define SO_RCVTIMEO 0x1006
#define IPPROTO_TCP 6
#define TCP_NODELAY 0x01

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }

static int send_counted(int fd, const void *p, int n, volatile u32 *counter)
{
    const char *b = (const char *)p;
    while (n > 0) {
        int r = fw_send(fd, b, n, 0);
        if (r <= 0) return -1;
        if (counter) *counter += (u32)r;
        b += r; n -= r;
    }
    return 0;
}

static int sendall(int fd, const void *p, int n) { return send_counted(fd,p,n,0); }
static char *utoa_(char *o, u32 v);
static u32 udivmod(u32 n, u32 d, u32 *rem);
#define udivmod_ udivmod
/* Coalesce HTTP text in the existing heap state, not the server's stack.
   The sender, snapshot and audio threads use sendall/send_counted directly.
   A failed flush is sticky until the next accepted connection. */
static void http_begin(int fd)
{
    lite_t *t = ST;
    t->http_fd = fd + 1; t->http_len = 0; t->http_failed = 0;
}
static int http_failed(int fd)
{
    lite_t *t = ST;
    return t && t->http_fd == fd + 1 && t->http_failed;
}
static int http_flush(int fd)
{
    lite_t *t = ST;
    if (!t || t->http_fd != fd + 1) return 0;
    if (t->http_failed) return -1;
    if (t->http_len) {
        int n = t->http_len;
        t->http_len = 0;                    /* never resend a partially sent chunk */
        if (sendall(fd, t->http_buf, n) < 0) { t->http_failed = 1; return -1; }
    }
    return 0;
}
static int http_finish(int fd)
{
    int r = http_flush(fd);
    lite_t *t = ST;
    if (t && t->http_fd == fd + 1) {
        t->http_fd = 0; t->http_len = 0; t->http_failed = 0;
    }
    return r;
}
static void http_close(int fd) { http_finish(fd); fw_close(fd); }
static int sends(int fd, const char *s)
{
    lite_t *t = ST;
    int n = slen(s);
    if (!t || t->http_fd != fd + 1) return sendall(fd, s, n);
    if (t->http_failed) return -1;
    while (n > 0) {
        int room = sizeof(t->http_buf) - t->http_len;
        int k = n < room ? n : room;
        for (int i = 0; i < k; i++) t->http_buf[t->http_len+i] = (unsigned char)s[i];
        t->http_len += k; s += k; n -= k;
        if (t->http_len == sizeof(t->http_buf) && http_flush(fd) < 0) return -1;
    }
    return 0;
}

static int prefix(const char *s, const char *p)
{
    while (*p) { if (*s++ != *p++) return 0; }
    return 1;
}

/* unsigned to decimal without a divide instruction (Thumb-1 has none) */
static char *utoa_(char *o, u32 v)
{
    static const u32 pw[] = {1000000000u, 100000000u, 10000000u, 1000000u, 100000u,
                             10000u, 1000u, 100u, 10u, 1u};
    int started = 0;
    for (int i = 0; i < 10; i++) {
        char d = '0';
        while (v >= pw[i]) { v -= pw[i]; d++; }
        if (d != '0' || started || i == 9) { *o++ = d; started = 1; }
    }
    return o;
}

static void set_timeouts(int fd, int sec)
{
    int tv[2]; tv[0] = sec; tv[1] = 0;
    fw_setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, tv, 8);
    fw_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, tv, 8);
}

static const char HDR_STREAM[] =
    "HTTP/1.0 200 OK\r\n"
    "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
    "Cache-Control: no-cache\r\n"
    "Connection: close\r\n\r\n";
static const char HDR_TEXT[] =
    "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n";
static const char HELP[] =
    "\nendpoints:\n"
    "  GET /stream                      MJPEG stream\n"
    "  GET /stop                        end stream\n"
    "  GET /snapshot                    one JPEG (image/jpeg)\n"
    "  GET /audio                       mic as streaming WAV (PCM s16le, mono, rate see micrate)\n"
    "  GET /audio?fmt=ulaw              same as G.711 mu-law: half the data (8 bit per sample)\n"
    "  GET /live                        browser page: video + audio\n"
    "  GET /rec?on=1 | /rec?on=0        SD card recording (AVI, /sd/YYYYMMDD/HH/, see segment)\n"
    "  GET /files                       list all files on the SD card (download / delete / upload)\n"
    "  GET /net                         Wi-Fi live values (browser page, plain text for curl); /net?scan=1\n"
    "  GET /temp                        chip temperature (raw ADC + calibrated C)\n"
    "                                   min/avg/max: one RSSI sample per request, nothing in the background\n"
    "  GET /dl?f=/sd/PATH               download a file\n"
    "  GET /rm?f=/sd/PATH&yes=1         delete a file or an empty folder (not while recording)\n"
    "  POST /up?f=/sd/PATH              upload, raw body (curl --data-binary @FILE); not while recording\n"
    "  back button: short click         start/stop SD recording\n"
    "  LED: solid = Wi-Fi ok (dark with led=off), slow blink = connecting or AP mode\n"
    "  button: click = SD recording on/off, double click = rescue AP (LLM_..., pw 12345678,\n"
    "          http://192.168.9.252:8080/ until reboot), long press = power off\n"
    "  GET /ap?ssid=NAME&pw=PASS        temporary AP until reboot (pw 8..31), camera at 192.168.9.252\n"
    "  GET /wifi?ssid=NAME&pw=PASS      save to flash + join now (max 31 chars each)\n"
    "  GET /set?q=low|mid|high|max|default   JPEG window: 4..10, 8..20, 16..32, 24..40 KB, or boot window\n"
    "  GET /set?kbmin=N&kbmax=N         raw JPEG window in KB, not clamped (above 40 or a window the scene\n"
    "                                   can't meet stalls the encoder; the watchdog falls back after 5 s)\n"
    "  GET /set?wd=0|1                  encoder watchdog off / on (default on)\n"
    "  GET /set?idle=S                  stop the sensor after S s without clients (0 = never, default)\n"
    "  GET /set?flip=N                  orientation: 1 normal, 2 mirror, 3 upside-down, 4 rotated 180\n"
    "  GET /set?night=0|1|-1            sensor day/night mode (-1 = auto, the vendor schedule; default)\n"
    "  GET /set?res=vga|qvga            resolution (experimental)\n"
    "  GET /set?fps=0|1|2               exposure preset: 0 long (dim light, slow), 1 boot default (~7 fps),\n"
    "                                   2 fast (sensor init values, ~10 fps, darker in dim light)\n"
    "  GET /set?host=NAME               DHCP hostname (1..24 of a-z 0-9 -, capitals become lowercase; empty = default)\n"
    "  GET /set?reg=0xAA&val=0xVV       raw sensor register write (GC0329: page reg 0xFE, 0 or 1)\n"
    "  GET /set?led=on|off|dim          LED when connected: solid on, dark (blinks while offline), or dim\n"
    "                                   (dim: everything as with on, but through the weak pull-up)\n"
    "  GET /set?micgain=N               analog mic gain 0..0x7C (bits 4..6 coarse 0..7, 0..3 fine 0..12)\n"
    "  GET /timelapse?interval=S        save JPEG every 1..86400 s to /sd/timelapse; 0 stops (RAM only)\n"
    "  GET /set?segment=S               target AVI segment 60..600 seconds, next file; may rotate earlier for RAM\n"
    "  GET /set?micrate=N               mic sample rate: 8000 (default) 11025 12000 16000 22050 24000\n"
    "                                   32000 44100 48000; also used for new AVI files\n"
    "  GET /set?tslope=N&toff=M         /temp calibration: C = raw * N / 10000 + M / 10 (default 693, -340)\n"
    "  GET /set?save=1 | save=0         store flip/night/res/fps/JPEG/idle/LED/temp cal as boot default / forget them\n"
    "  GET /set?ntp=1                   resync time from 192.168.178.1\n"
    "  GET /set?log=-1..6               cloud-sdk console log level (-1 = silent, default)\n"
    "  GET /auth                        authentication settings (always requires login)\n"
    "  POST /auth?on=0|1                disable/enable Basic Auth; requires login and X-Lite-Confirm: 1\n"
    "  POST /auth/password              change password (8..64 printable ASCII bytes, raw body); requires login and X-Lite-Confirm: 1\n"
    "  GET /boots                       recent boot and power events\n"
    "  POST /shutdown, /reboot, /boots/reset   require X-Lite-Confirm: 1\n";

static void zero(void *p, int n) { char *b = (char *)p; while (n--) *b++ = 0; }

static void scopy(char *d, const char *s, int max)   /* max includes NUL */
{
    int i = 0;
    if (s) while (i < max - 1 && s[i]) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* find key=value in the query of "GET /path?k=v&k2=v2 HTTP/1.x"; url-decodes into out.
   returns 1 if found */
static int qparam(const char *req, const char *key, char *out, int max)
{
    const char *q = req;
    while (*q && *q != ' ' && *q != '\r') q++;         /* skip the method ("GET") */
    if (*q == ' ') q++;
    while (*q && *q != '?' && *q != ' ' && *q != '\r') q++;
    if (*q != '?') return 0;
    q++;
    while (*q && *q != ' ' && *q != '\r') {
        const char *k = key, *p = q;
        while (*k && *p == *k) { p++; k++; }
        if (!*k && *p == '=') {
            int n = 0;
            p++;
            while (*p && *p != '&' && *p != ' ' && *p != '\r' && n < max - 1) {
                char c = *p++;
                if (c == '+') c = ' ';
                else if (c == '%' && hexv(p[0]) >= 0 && hexv(p[1]) >= 0) {
                    c = (char)(hexv(p[0]) * 16 + hexv(p[1])); p += 2;
                }
                out[n++] = c;
            }
            out[n] = 0;
            return 1;
        }
        while (*q && *q != '&' && *q != ' ' && *q != '\r') q++;
        if (*q == '&') q++;
    }
    return 0;
}

/* Strict: optional '-', then decimal or 0x-hex, nothing else, at most 7 digits (no overflow).
   1 = ok and *out set, within lo..hi. "zz", "", "1e3", "abc" are all rejected. */
static int pnum(const char *s, int lo, int hi, int *out)
{
    int neg = 0, v = 0, n = 0;
    if (*s == '-') { neg = 1; s++; }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        for (; hexv(*s) >= 0; s++, n++) v = v * 16 + hexv(*s);
    } else
        for (; *s >= '0' && *s <= '9'; s++, n++) v = v * 10 + (*s - '0');
    if (*s || n == 0 || n > 7) return 0;
    if (neg) v = -v;
    if (v < lo || v > hi) return 0;
    *out = v;
    return 1;
}

static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

/* ---- hostname (DHCP option 12) ----
   The firmware's netif init (0xE2224) sets netif->hostname (netif+0x30) to the flash string
   "rtthread" (0x16D085). We point it at a heap buffer holding our name. The name is stored in
   the Wi-Fi sector (partition 5, sector 0x3000) at offset 0x3080: magic "HOST" + name[32].
   fw_wifi_save erases that sector, so every save rewrites the hostname record after it.
   The firmware's factory reset (rest_start) erases the sector too -> default name again. */
#define HOST_OFF   0x3080
#define HOST_MAGIC 0x54534F48u                                     /* "HOST" */
#define HOST_DEFAULT_STR 0x16D085                                  /* "rtthread" in flash */
#define HOST_MAX 24                                                /* fits the DHCP REQUEST option space */

static int host_load(char *out)           /* out[33]; 1 = saved name found */
{
    u32 rec[9];
    zero(rec, sizeof(rec));
    fw_part_read(5, HOST_OFF, rec, sizeof(rec));
    if (rec[0] != HOST_MAGIC) { out[0] = 0; return 0; }
    scopy(out, (const char *)&rec[1], HOST_MAX + 1);
    return out[0] != 0;
}

static void host_write(const char *name)  /* sector must already be erased (after fw_wifi_save) */
{
    u32 rec[9];
    zero(rec, sizeof(rec));
    rec[0] = HOST_MAGIC;
    scopy((char *)&rec[1], name, HOST_MAX + 1);
    fw_flash_prot(0);
    fw_part_write(5, HOST_OFF, rec, sizeof(rec));
    fw_flash_prot(3);
}

/* temporary AP until reboot (used by /ap and the rescue double click). The driver gives the AP
   the fixed address 192.168.9.252 (0xC831C). */
static void ap_start(const char *ssid, const char *pw)
{
    { long l3 = fw_irq_off(); FLAGS = FLAGS | 1; fw_irq_on(l3); }
    UT_RESTART_CNT = 100;
    UT_REJOIN_CNT = 0;
    IS_AP_UP = 1;            /* ut_man: AP already up, don't start/stop its own */
    fw_ap_mode(1);           /* same sequence ut_man uses for its setup AP      */
    fw_ap_start(ssid, pw);
}

/* Persisted settings: one record at partition 5 offset 0x30C0, next to the hostname (0x3080) and
   the Wi-Fi record (0x3000), all in one 4 KB sector. Every save rewrites the sector, so all three
   saves go through p5_commit, which writes back the records it was not asked to change. */
#define SETS_OFF   0x30C0
/* v3 packs the optional segment duration into the upper 10 bits of idle_ms.
   3600000 ms fits in 22 bits; older v1/v2 records keep their exact layout. */
#define IDLE_MASK 0x003FFFFFu
#define SEG_DEFAULT 60u
#define SEG_MAX 600u
#define SETS_MAGIC 0x53544553u                                     /* "SETS" */
typedef struct {
    u32 magic;
    signed char flip, night;
    unsigned char ppi, fps, led, ver, micgain, micrate;   /* v7.27: mic gain + 1, rate index + 1 (0 = not set) */
    u32 qmin, qmax, idle_ms;
    short tslope, toff;                                            /* v2; 0 = default calibration */
    u32 sum;
} sets_t;                     /* 32 bytes. v1 (v7.15..v7.17) was 28: no tslope/toff, sum in word 6 */
static u32 sets_idle(const sets_t *s) { return s->idle_ms & IDLE_MASK; }
static u32 sets_segment(const sets_t *s) {
    u32 n=s->ver==3?(s->idle_ms>>22):0;
    return n>=SEG_DEFAULT && n<=SEG_MAX?n:SEG_DEFAULT;
}
static const int MIC_RATES[9] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
#define TSLOPE_DEF 693                                             /* user fit on cam2, v7.16 */
#define TOFF_DEF   (-340)

static u32 sets_sum(const sets_t *x, int words) { const u32 *w = (const u32 *)x; u32 a = 0x5EED; int i; for (i = 0; i < words; i++) a = (a << 5) + a + w[i]; return a; }

static int sets_load(sets_t *x)           /* 1 = valid record (v2, or v1 read with default calibration) */
{
    const u32 *w = (const u32 *)x;
    zero(x, sizeof(*x));
    fw_part_read(5, SETS_OFF, x, sizeof(*x));
    if (x->magic != SETS_MAGIC) return 0;
    if (x->ver == 2) return x->sum == sets_sum(x, 7) && x->idle_ms<=3600000u;
    if (x->ver == 3) return x->sum == sets_sum(x,7) && sets_idle(x)<=3600000u &&
         (x->idle_ms>>22)>=SEG_DEFAULT && (x->idle_ms>>22)<=SEG_MAX;
    if (x->ver == 1 && w[6] == sets_sum(x, 6)) { x->tslope = 0; x->toff = 0; return 1; }
    return 0;
}

#include "auth_mode.h"

/* All ordinary settings erases preserve the selected auth mode. The caller
   holds the journal lock when ST exists. */
static int p5_commit_locked(char *wrec, const char *host, sets_t *st, lite_t *owner, int off, const cred_t *cred)
{
    if (wrec) fw_wifi_save(wrec);         /* erases the whole sector, writes the Wi-Fi record */
    else { fw_flash_prot(0); fw_part_erase(5, 0x3000, 0x40); fw_flash_prot(3); }
    if (host && host[0]) host_write(host);
    if (st) {
        st->magic = SETS_MAGIC; st->ver = (st->idle_ms>>22)?3:2; st->sum = sets_sum(st, 7);
        fw_flash_prot(0);
        fw_part_write(5, SETS_OFF, st, sizeof(*st));
        fw_flash_prot(3);
    }
    int cred_ok=1;
    if (cred && cred_valid(cred)) {
        cred_ok=cred_write(CRED_OFF,cred);
        /* If a write tears, try another erased slot before declaring failure. */
        if (!cred_ok) cred_ok=cred_write(CRED_OFF+sizeof(cred_t),cred);
    }
    if (owner) { owner->cred_fault=!cred_ok; }
    int mode_ok=!off || auth_mode_append(AUTH_MODE_OFF,1);
    int rb;
    u32 next;
    return cred_ok && mode_ok && auth_mode_read(&rb,&next) && rb==off;
}

static void p5_commit(char *wrec, const char *host, sets_t *st)
{
    lite_t *owner=ST;
    if (owner) j_lock(&owner->journal);
    int off=owner?owner->auth_off:0;
    cred_t old;
    u32 next;
    const cred_t *cred=owner?&owner->credential:0;
    if (!owner && cred_scan(&old,&next)==1) cred=&old;
    if (!p5_commit_locked(wrec,host,st,owner,off,cred) && owner) auth_runtime(owner,0);
    if (owner) j_release(&owner->journal);
}

/* Append without an erase in the usual case. If the four records are full,
   use the existing settings save path, preserving Wi-Fi, host and boot log. */
static int auth_mode_set(lite_t *t, int off)
{
    int rb, ok;
    u32 next;
    j_lock(&t->journal);
    if (auth_mode_read(&rb,&next) && rb==off) ok=1;
    else if (next<AUTH_MODE_END) ok=auth_mode_append(next,off);
    else {
        char rec[64], host[33];
        sets_t st;
        zero(rec,sizeof(rec));
        int hw=fw_wifi_load(rec)==0, hh=host_load(host), hs=sets_load(&st);
        ok=p5_commit_locked(hw?rec:0,hh?host:0,hs?&st:0,t,off,&t->credential);
    }
    /* A failed update must never turn protection off in RAM. Report a
       persistence failure even if RAM can already be protected. */
    auth_runtime(t,ok?off:0);
    j_release(&t->journal);
    return ok;
}

/* Only called after the request body has been fully validated and hashed.
   The first four successful changes can append without erasing Wi-Fi/settings.
   When slots are full or contain legacy journal data, preserve other records
   through the existing settings commit. Verify the resulting credential. */
static int credential_set(lite_t *t, const cred_t *candidate)
{
    cred_t rb;
    u32 next;
    int ok=0;
    j_lock(&t->journal);
    int n=cred_scan(&rb,&next);
    if (n>=0) {
        if (n==1 && cred_equal(&rb,candidate)) ok=1;
        else if (next<CRED_END) ok=cred_write(next,candidate);
        else {
            char rec[64], host[33];
            sets_t st;
            zero(rec,sizeof(rec));
            int hw=fw_wifi_load(rec)==0, hh=host_load(host), hs=sets_load(&st);
            int saved=p5_commit_locked(hw?rec:0,hh?host:0,hs?&st:0,t,t->auth_off,candidate);
            /* A mode write can fail independently of a successful pass change. */
            if (!saved) auth_runtime(t,0);
            ok=1;
        }
        n=cred_scan(&rb,&next);
        if (n==1 && cred_equal(&rb,candidate)) {
            /* Verified flash is authoritative even if the driver reported an error. */
            cred_copy(&t->credential,candidate);
            t->cred_fault=0;
            ok=1;
        } else {
            ok=0;
            if (cred_valid(&t->credential) && (n!=1 || !cred_equal(&rb,&t->credential))) {
                /* Try to restore the prior known-good verifier if compaction lost it.
                   Scan accepts good records after a torn slot. */
                int restored=0;
                for (u32 a=CRED_OFF;a<CRED_END;a+=sizeof(cred_t))
                    if (cred_write(a,&t->credential)) { restored=1; break; }
                t->cred_fault=!(restored && cred_scan(&rb,&next)==1 && cred_equal(&rb,&t->credential));
            } else t->cred_fault=(n<0);
        }
    } else t->cred_fault=1;
    j_release(&t->journal);
    return ok;
}

static void save_wifi(const char *ssid, const char *pw)
{
    char rec[64], host[33];
    sets_t st;
    int hh = host_load(host), hs = sets_load(&st);
    zero(rec, 64);
    scopy(rec, ssid, 32);
    scopy(rec + 32, pw, 32);
    p5_commit(rec, hh ? host : 0, hs ? &st : 0);
}

static void host_save(const char *name)   /* "" = back to the default name */
{
    char rec[64];
    sets_t st;
    int hw, hs = sets_load(&st);
    zero(rec, 64);
    hw = fw_wifi_load(rec) == 0;
    p5_commit(hw ? rec : 0, name, hs ? &st : 0);
}

static void sendnum(int c, int v);
static u32 udivmod(u32 n, u32 d, u32 *rem);
static void sendhex2(int c, int v);
static void send_sets(int c, const sets_t *x)
{
    sends(c, "flip="); sendnum(c, x->flip); sends(c, " night="); sendnum(c, x->night);
    sends(c, x->ppi ? " res=vga" : " res=qvga"); sends(c, " fps="); sendnum(c, x->fps);
    if (x->qmax) { sends(c, " jpeg="); sendnum(c, (int)(x->qmin >> 10)); sends(c, ".."); sendnum(c, (int)(x->qmax >> 10)); sends(c, "KB"); }
    else sends(c, " jpeg=default");
    sends(c, " idle="); sendnum(c, (int)udivmod(sets_idle(x), 1000, 0)); sends(c, "s led="); sends(c, x->led == 2 ? "dim" : x->led ? "off" : "on");
    if (x->tslope) { sends(c, " tslope="); sendnum(c, x->tslope); sends(c, " toff="); sendnum(c, x->toff); }
    else sends(c, " temp=default");
    if (x->micgain) { sends(c, " micgain="); sendhex2(c, x->micgain - 1); }
    sends(c, " segment="); sendnum(c, sets_segment(x)); sends(c,"s");
    if (x->micrate >= 2 && x->micrate <= 9) { sends(c, " micrate="); sendnum(c, MIC_RATES[x->micrate - 1]); }
}

static void sets_save(sets_t *st)         /* 0 = forget the saved settings */
{
    char rec[64], host[33];
    int hw, hh = host_load(host);
    zero(rec, 64);
    hw = fw_wifi_load(rec) == 0;
    p5_commit(hw ? rec : 0, hh ? host : 0, st);
}

static const char HEXD[] = "0123456789abcdef";

/* current name: saved one, else "litecam-" + last two MAC bytes */
static void host_name(char *nif, char *out)
{
    if (host_load(out)) return;
    scopy(out, "litecam-", 33);
    if (nif) {
        unsigned char m4 = (unsigned char)nif[0x37 + 4], m5 = (unsigned char)nif[0x37 + 5];
        out[8] = HEXD[m4 >> 4]; out[9] = HEXD[m4 & 15]; out[10] = HEXD[m5 >> 4]; out[11] = HEXD[m5 & 15]; out[12] = 0;
    }
}

/* point netif->hostname at our buffer (allocated once) and fill it; returns the buffer or 0 */
static char *host_apply(void)
{
    char *d = (char *)fw_dev_find("w0"), *nif, *buf, tmp[33];
    long l;
    if (!d) return 0;
    nif = *(char **)(d + 0x38);
    if (!nif) return 0;
    buf = *(char **)(nif + 0x30);
    if (!((u32)buf >= 0x900000 && (u32)buf < 0x940000)) {      /* still the firmware default */
        buf = (char *)fw_malloc(HOST_MAX + 1);
        if (!buf) return 0;
        zero(buf, HOST_MAX + 1);
    }
    host_name(nif, tmp);
    l = fw_irq_off();                     /* lwIP may read it from the tcpip thread */
    scopy(buf, tmp, HOST_MAX + 1);
    *(char **)(nif + 0x30) = buf;
    fw_irq_on(l);
    return buf;
}

static int host_valid(const char *s)      /* RFC 1123 label: a-z 0-9 '-', not at the ends */
{
    int n = 0;
    for (; s[n]; n++) {
        char ch = s[n];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-')) return 0;
    }
    return n >= 1 && n <= HOST_MAX && s[0] != '-' && s[n - 1] != '-';
}

/* Wi-Fi STA up = netif LINK_UP flag (same test as "wifi w0 status") and an IPv4 address */
static char *sta_netif(void)
{
    char *d = (char *)fw_dev_find("w0");
    if (!d) return 0;
    char *nif = *(char **)(d + 0x38);
    if (!nif || !(nif[0x3d] & 4) || *(u32 *)(nif + 4) == 0) return 0;
    return nif;
}

/* start/stop SD recording; without a time sync it records anyway (camera clock as-is) */
static void rec_set(int on)
{
    long l = fw_irq_off();
    if (on && ST && (ST->power_busy || ST->tl_s || ST->tl_busy || (STOPREQ & LONG_BIT))) { fw_irq_on(l); return; }
    STOPREQ = on ? (STOPREQ | REC_BIT) : (STOPREQ & ~REC_BIT);
    fw_irq_on(l);
    if (on && !TIME_OK) TIME_OK = 1;
}

static void rec_state_main(int c)
{
    if (!(STOPREQ & REC_BIT)) sends(c, "off");
    else if (AVI_H) sends(c, "on, writing file");
    else if (!TIME_OK) sends(c, "on, waiting for time sync");
    else if (!SD_MOUNTED) sends(c, "on, no SD card mounted (insert one)");
    else if (REC_THR == 100) sends(c, "on, file open FAILED (card missing or full?), retrying");
    else sends(c, "on, starting");
    sends(c, SD_MOUNTED ? "   sd: mounted\n" : "   sd: not mounted\n");
    if (ST) {
        sends(c,"segment target: "); sendnum(c,ST->segment_s); sends(c," s");
        if (AVI_H) { sends(c," (current file: "); sendnum(c,ST->avi_file_segment_s); sends(c," s)"); }
    }
}
static void rec_state_diag(int c,int html)
{
    if (ST) {
        sends(c,html?"early rotations: ":"; early rotations: "); sendnum(c,ST->avi_short_segments);
        sends(c,html?"\nAVI audio errors: ":"; AVI audio errors: "); sendnum(c,ST->avi_audio_errors);
        sends(c,html?"\nlive audio congestion disconnects: ":"; live audio congestion disconnects: "); sendnum(c,ST->avi_net_drops); sends(c,"\n");
    }
}

static void rec_state(int c)
{
    rec_state_main(c);
    rec_state_diag(c,0);
}

/* quality presets in bytes per frame; capped to the buffer size minus a margin */
static void set_quality(lite_t *t, const char *q)
{
    u32 cap = t->bufsize - 6 * 1024, lo, hi;
    if (streq(q, "low"))       { lo = 4 * 1024;  hi = 10 * 1024; }
    else if (streq(q, "mid"))  { lo = 8 * 1024;  hi = 20 * 1024; }
    else if (streq(q, "high")) { lo = 16 * 1024; hi = 32 * 1024; }
    else if (streq(q, "max"))  { lo = 24 * 1024; hi = KB_LIMIT; }
    else { t->qmin = 0; t->qmax = 0; return; }      /* "default": firmware's 10..35 KB */
    if (hi > cap) hi = cap;
    if (lo > hi) lo = hi;
    t->qmin = lo; t->qmax = hi;
}

/* the window the firmware gave the encoder at boot (captured on the first frame) */
static void quality_boot(lite_t *t)
{
    JPEG_TMAX = t->def_max ? t->def_max : 0x6400;
    JPEG_TMIN = t->def_min ? t->def_min : 0x2800;
}

static void sendnum(int c, int v)
{
    char b[12], *o = b;
    if (v < 0) { *o++ = '-'; v = -v; }
    o = utoa_(o, (u32)v); *o = 0;
    sends(c, b);
}

static int contains(const char *h, const char *n)
{
    for (; *h; h++) { const char *a = h, *b = n; while (*b && *a == *b) { a++; b++; } if (!*b) return 1; }
    return 0;
}

static const char HDR_HTML[] =
    "HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n";
#define LITE_VERSION "v7.44 (2026-12-25)"

static const char HTML_HEAD1[] =
    "<!doctype html><meta name=viewport content=\"width=device-width\"><title>";
static const char HTML_HEAD2[] =
    " | lite-cam " LITE_VERSION "</title>"
    "<style>body{font:14px monospace;background:#111;color:#ddd;margin:12px}a{color:#7cf;margin-right:10px}"
    "h3{color:#fc6;margin:14px 0 4px}input{width:90px;background:#222;color:#ddd;border:1px solid #555}"
    "form{display:inline-block;margin:2px 14px 2px 0}pre{white-space:pre-wrap}"
    ".status-list,.controls{max-width:84ch;overflow-wrap:anywhere}"
    ".status-list section{margin:0 0 5px}.status-list h4{color:#7cf;font:inherit;font-weight:bold;margin:0 0 2px}"
    ".status-list pre{margin:0;font-size:13px;line-height:1.2;overflow-wrap:anywhere}.status-list details{margin:4px 0 7px}"
    ".status-list summary{cursor:pointer;color:#7cf}.status-list details pre{margin:3px 0 0}</style><body>";

static void sends_esc(int c, const char *s);
static void page_begin(int c, int html)
{
    sends(c, html ? HDR_HTML : HDR_TEXT);
    if (html) {
        char *d = (char *)fw_dev_find("w0"), *nif = d ? *(char **)(d + 0x38) : 0, *hn = nif ? *(char **)(nif + 0x30) : 0;
        sends(c, HTML_HEAD1);
        sends_esc(c, hn ? hn : "cam");          /* tab title = hostname, tells the cameras apart */
        sends(c, HTML_HEAD2);
        sends(c, "<pre>");
    }
}

static void page_end(int c, int html)
{
    if (html) sends(c, "</pre><p><a href=\"/\">&larr; back to the camera page</a></body>");
}

static void sends_esc(int c, const char *s)       /* user text inside HTML/<pre> */
{
    char b[2] = {0, 0};
    for (; *s; s++) {
        if (*s == '<') sends(c, "&lt;"); else if (*s == '&') sends(c, "&amp;"); else if (*s == '>') sends(c, "&gt;");
        else { b[0] = *s; sends(c, b); }
    }
}

static void sendhex2(int c, int v)
{
    static const char hx[] = "0123456789abcdef";
    char b[5] = {'0', 'x', hx[(v >> 4) & 15], hx[v & 15], 0};
    sends(c, b);
}

/* wait until the capture thread has applied the marked settings; 1 = applied */
static int wait_applied(lite_t *t, u32 bits)
{
    int ms = 1500;
    while (ms > 0) { if (!(t->dirty & bits)) return 1; fw_delay(20); ms -= 20; }
    return 0;
}

/* ask the capture thread for a sensor read; wakes the camera if idle. 1 = done */
static __attribute__((noinline)) int req_read(lite_t *t, u32 cmd)
{
    int ms = 5000;
    if ((cmd & RD_DUMP) || t->rd_cmd) return 0;    /* no bulk reads; previous request still owned by capture */
    t->rd_cmd = cmd | RD_PEND;
    while (ms > 0 && t->rd_cmd) { fw_delay(20); ms -= 20; }
    return t->rd_cmd == 0;
}

/* found and not empty (empty form fields count as "not given") */
static int qval(const char *req, const char *key, char *out, int max)
{
    return qparam(req, key, out, max) && out[0];
}

/* New segment setting accepts only an exact ASCII decimal value (2-3 digits).
   Reject duplicated keys, escaped bytes and oversized values. */
static int segment_query(const char *req,int *value) {
    const char *q=req;
    while (*q && *q!=' ') q++;
    if (*q) q++;
    while (*q && *q!='?' && *q!=' ') q++;
    if (*q!='?') return 0;
    int seen=0;
    for (q++; *q && *q!=' ' && *q!='\r'; ) {
        const char *p=q;
        while (*p && *p!='&' && *p!=' ' && *p!='\r') p++;
        if (p-q>=8 && prefix(q,"segment=")) {
            if (seen++ || p-q<10 || p-q>11) return -1;
            int n=0;
            for (const char *v=q+8;v<p;v++) {
                if (*v<'0'||*v>'9') return -1;
                n=n*10+*v-'0';
            }
            if (n<SEG_DEFAULT || n>SEG_MAX) return -1;
            *value=n;
        }
        q=p; if (*q=='&') q++;
    }
    return seen;
}

static void sendx10(int c, u32 v)          /* 123 -> "12.3" */
{
    u32 r, q = udivmod_(v, 10, &r);
    char b[16], *o = b;
    o = utoa_(o, q); *o++ = '.'; *o++ = (char)('0' + r); *o = 0;
    sends(c, b);
}

static const char INDEX_HTML[] =
    "<h3>video / audio</h3><a href=\"/live\">live page</a> | <a href=\"/stream\">/stream</a> | "
    "<a href=\"/snapshot\">/snapshot</a> | <a href=\"/audio\">/audio</a> | <a href=\"/audio?fmt=ulaw\">mu-law (half data)</a> | <a href=\"/stop\">stop stream</a>"
    "<br>mic rate: <a href=\"/set?micrate=8000\">8 kHz</a> | <a href=\"/set?micrate=11025\">11.025 kHz</a> | <a href=\"/set?micrate=12000\">12 kHz</a> | <a href=\"/set?micrate=16000\">16 kHz</a><br><a href=\"/set?micrate=22050\">22.05 kHz</a> | <a href=\"/set?micrate=24000\">24 kHz</a> | <a href=\"/set?micrate=32000\">32 kHz</a> | <a href=\"/set?micrate=44100\">44.1 kHz</a> | <a href=\"/set?micrate=48000\">48 kHz</a>"
    "<br><small>PCM: 16-bit mono (fixed); mu-law stream: 8-bit companded.<br>Stop recording before changing rate.</small>"
    "<br>mic gain: <input type=range id=mg min=0 max=103 style=\"width:18em;vertical-align:middle\" oninput=\"mgl()\" onchange=\"mgs()\"> "
    "<span id=mgv>reading...</span> <small id=mgr></small><br><small>Release to apply. Right = louder. Save to keep.</small>"
    /* level 0..103 runs through every valid gain byte in order: coarse 0..7 (bits 4..6) x fine 0..12 (bits 0..3) */
    "<script>function mgx(){var l=+mg.value;return (l/13|0)*16+l%13}"
    "function mgh(r){return '0x'+(r<16?'0':'')+r.toString(16)}"
    "function mgl(){mgv.textContent=mgh(mgx())+'  (level '+mg.value+' of 103)'}"
    "function mgs(){mgr.textContent='...';fetch('/set?micgain='+mgh(mgx())).then(function(r){return r.text()})"
    ".then(function(t){var m=t.match(/micgain[^\\n<]*/);mgr.textContent=m?m[0]:'no reply'})"
    ".catch(function(){mgr.textContent='camera not reachable'})}"
    "fetch('/status').then(function(r){return r.text()}).then(function(t){var m=t.match(/analog gain 0x([0-9a-f]+)/);"
    "if(m){var r=parseInt(m[1],16);mg.value=(r>>4)*13+Math.min(r&15,12);mgl()}else mgv.textContent='?'})</script>"
    "<h3>SD recording</h3><a href=\"/rec?on=1\">start</a> | <a href=\"/rec?on=0\">stop</a> | <a href=\"/rec\">state</a> | "
    "<a href=\"/files\">files on the card</a>"
    " <small>(short back-button click toggles)</small><br><small>SD: prefer 8 kHz, streams off. Higher rates or live streams may cause gaps.</small><br>"
    "<form action=\"/set\">Segment duration (60-600 s) <input name=segment type=number min=60 max=600 required> <button>set</button></form>"
    "<br><small>Next file; may rotate early to protect heap. Save to keep.</small>"
    "<h3>timelapse</h3><form action=\"/timelapse\">Snapshot every <input name=interval type=number min=1 max=86400 value=30 required> s <button>start</button></form><br>"
    "<a href=\"/timelapse?interval=0\">stop</a> | <a href=\"/timelapse\">state</a> | /sd/timelapse (not saved)"
    "<h3>JPEG quality</h3><a href=\"/set?q=low\">low</a> | <a href=\"/set?q=mid\">mid</a> | <a href=\"/set?q=high\">high</a> | "
    "<a href=\"/set?q=max\">max</a> | <a href=\"/set?q=default\">default</a><br>"
    "<form action=\"/set\">KB min <input name=kbmin> max <input name=kbmax> <button>set window</button> <small>(not clamped)</small></form><br>"
    "encoder watchdog: <a href=\"/set?wd=1\">on</a> | <a href=\"/set?wd=0\">off</a><br>"
    "<h3>camera power</h3><a href=\"/set?idle=0\">always on (default)</a> | <a href=\"/set?idle=5\">on demand, 5 s</a><br>"
    "<form action=\"/set\">idle after <input name=idle> s <button>set</button></form>"
    "<h3>image</h3>flip: <a href=\"/set?flip=1\">normal</a> | <a href=\"/set?flip=2\">mirror</a> | <a href=\"/set?flip=3\">upside-down</a> | "
    "<a href=\"/set?flip=4\">rotated 180</a> <br>night: <a href=\"/set?night=0\">day</a> | "
    "<a href=\"/set?night=1\">night</a> | <a href=\"/set?night=-1\">auto</a> <br>res: <a href=\"/set?res=vga\">vga</a> | <a href=\"/set?res=qvga\">qvga</a>"
    " <br>fps preset: <a href=\"/set?fps=0\">0 (long exposure)</a> | <a href=\"/set?fps=1\">1 (default, ~7 fps)</a> | <a href=\"/set?fps=2\">2 (fast, ~10 fps)</a>"
    "<h3>sensor registers (GC0329, page select = reg 0xfe)</h3>"
    "<form action=\"/set\">write reg <input name=reg placeholder=0x13> val <input name=val placeholder=0x40> <button>write</button></form><br>"
    "<form action=\"/get\">read reg <input name=reg placeholder=0x03> page <input name=page placeholder=0> <button>read</button></form><br>"
    "Single reads on pages 0 and 1."
    "<h3>LED</h3><a href=\"/set?led=on\">solid when Wi-Fi ok</a> | <a href=\"/set?led=off\">dark when Wi-Fi ok</a> | <a href=\"/set?led=dim\">dim (blackout)</a>"
    "<h3>persistent settings</h3>Kept after saving:<br>flip, night, resolution, fps preset, JPEG quality, idle, LED,<br>temperature calibration, mic gain/rate, segment duration.<br>Not saved: sensor registers, cloud log level, watchdog (on at boot).<br>"
    "<a href=\"/set?save=1\">save persisted settings to flash</a> | <a href=\"/set?save=0\">forget saved settings</a>"
    "<h3>network</h3><a href=\"/net\">Wi-Fi live view</a> | <a href=\"/net?scan=1\">scan networks</a> | "
    "<a href=\"/temp\">chip temperature</a><br><form action=\"/wifi\">Wi-Fi ssid <input name=ssid> pw <input name=pw type=password> "
    "<button>save + join</button></form><br><form action=\"/ap\">temp AP ssid <input name=ssid> pw <input name=pw> "
    "<button>start AP</button></form><br><form action=\"/set\">hostname <input name=host> <button>save</button> "
    "<small>(empty = default; reboot)</small></form><br><a href=\"/set?ntp=1\">resync time</a>"
    "<h3>temperature calibration</h3><form action=\"/set\">slope <input name=tslope type=number min=1 max=9999 placeholder=693 required> "
    "offset <input name=toff type=number min=-999 max=999 placeholder=-340 required> <button>set</button></form>"
    "<br><small>Defaults: slope 693 (0.0001 C/raw), offset -340 (0.1 C).<br>Save to keep.</small>"
    "<h3>system</h3>cloud log: <a href=\"/set?log=-1\">silent (-1)</a> | <a href=\"/set?log=0\">0</a> | "
    "<a href=\"/set?log=1\">1</a> | <a href=\"/set?log=2\">2</a> | <a href=\"/set?log=3\">3</a> | "
    "<a href=\"/set?log=4\">info (4)</a> | <a href=\"/set?log=5\">5</a> | <a href=\"/set?log=6\">all (6)</a>"
    "<h3>security</h3><a href=\"/auth\">HTTP authentication on/off + password</a> (login required)<br>"
    "<h3>system</h3><a href=\"/status\">plain-text status</a> | <a href=\"/boots\">boot log</a><br>"
    "<button onclick=\"actionCam('/boots/reset','Clear boot history and counters?')\">clear boot log</button> "
    "<button onclick=\"actionCam('/reboot','Reboot camera?')\">reboot</button> "
    "<button onclick=\"actionCam('/shutdown','Put camera to sleep? Wake locally with the button.')\">shut down</button>"
    "<p id=powerResult></p><script>function actionCam(url,q){if(!confirm(q))return;"
    "var el=document.getElementById('powerResult');el.textContent='Waiting for camera...';"
    "fetch(url,{method:'POST',headers:{'X-Lite-Confirm':'1'}}).then(function(r){return r.text()})"
    ".then(function(t){el.textContent=t}).catch(function(){el.textContent='No confirmation received'})}</script></div></body>";

/* ---- chip temperature (/temp) ----
   temp_single_get_current_temperature 0x9B768(&raw): opens "saradc" on channel 8, 5 samples,
   callback 0x9B6DC closes the ADC and gives a semaphore; waits max 1000 ms; returns 0 = ok.
   The ADC is shared with the battery measurement (timer every ~1.1 s, 0x7CF7C): a collision makes
   one reading fail, so we retry. Reference: 0x9B650 reads TXID_THERMAL (0x11111103) from the RF
   calibration in flash, default 0x118 (these cams have no TXID record, so it is never real; unused).
   C value from the user's calibration (v7.16): raw logged against a thermal camera (P1 spot on the
   package) during one warm-up from 33 to 55 C, fitted after the first 60 s: T = 0.0693 * raw - 34.0
   (14.4 steps per C, typical error 0.13 C). Outside 33..55 C it is an extrapolation. */
#define fw_temp_read ((int (*)(u32 *))0x9B769)
#define fw_battery_adc ((void (*)(void *))0x8F931)
#define fw_adc_close ((int (*)(u32))0x87189)
#define fw_adc_ctrl ((int (*)(const char *, u32, void *))0x8728D)
#define fw_temp_sem_take ((int (*)(void *, int))0x8EFDD)
#define fw_temp_sem_init ((int (*)(void *, int))0x8EFB1)
#define TEMP_HANDLE (*(volatile u32 *)0x400814)
#define TEMP_SEM (*(volatile u32 *)0x3F8C3C)

/* Both vendor users of "saradc" need exclusive ownership, not ddev refcounting.
   The gate lives in a zero-initialized RAM word available even before lite_init.
   No interrupt masking while waiting for the conversion. */
static int adc_claim(void)
{
    long l = fw_irq_off();
    int ok = !(STOPREQ & ADC_BUSY_BIT);
    if (ok) STOPREQ |= ADC_BUSY_BIT;
    fw_irq_on(l);
    return ok;
}
static void adc_release(void)
{
    long l = fw_irq_off();
    STOPREQ &= ~ADC_BUSY_BIT;
    fw_irq_on(l);
}
/* Replaces the battery/ADC worker's sole call to 0x8F930, which closes before return.
   Skip only this sample if temperature owns the ADC; the existing timer keeps running. */
__attribute__((used)) void lite_battery_adc(void *arg)
{
    if (!adc_claim()) return;
    fw_battery_adc(arg);
    adc_release();
}
/* Native temp callback closes its own handle and stores -1, but the timeout path
   returns without closing. Under IRQ lock, retire it exactly once (the callback
   also runs in IRQ context). The native ADC close disables the conversion IRQ.
   Drain a possible late semaphore signal before releasing the ownership gate. */
__attribute__((used)) int lite_temp_read(u32 *raw)
{
    int i, ret;
    *raw = 0;
    for (i = 0; !adc_claim(); i++) {
        if (i == 10) return 1;
        fw_delay(20);
    }
    /* Native temp asserts forever if lazy semaphore allocation fails.
       Preflight the same initializer so a low-memory boot remains recoverable. */
    if (!TEMP_SEM && (fw_temp_sem_init((void *)0x3F8C3C, 1) || !TEMP_SEM)) {
        adc_release();
        return 1;
    }
    ret = fw_temp_read(raw);
    if (ret) {
        long l = fw_irq_off();
        u32 h = TEMP_HANDLE;
        if (h != (u32)-1) {
            fw_adc_close(h);
            TEMP_HANDLE = (u32)-1;
            /* Same sys_ctrl cleanup as the native completion callback. */
            u32 mask = 0x1000;
            fw_adc_ctrl((const char *)0x14DB78, 0x0C123010, &mask);
        }
        fw_irq_on(l);
        if (TEMP_SEM) fw_temp_sem_take((void *)0x3F8C3C, 0);
    }
    adc_release();
    return ret;
}
static int temp_c10(u32 raw, int slope, int offset)
{
    return (int)udivmod((u32)slope * raw + 500u, 1000u, 0) + offset;
}
static void send_temp_c10(int c, int c10)
{
    if (c10 < 0) { sends(c, "-"); c10 = -c10; }
    sendx10(c, (u32)c10);
}

static void temp_page(int c, int html)
{
    u32 raw = 0;
    int i, ok = 0;
    page_begin(c, html);
    sends(c, html ? "<b>chip temperature</b>\n\n" : "chip temperature\n\n");
    http_flush(c);                              /* before the potentially slow ADC read */
    for (i = 0; i < 3 && !ok; i++) {
        if (i) fw_delay(300);                       /* the battery measurement may hold the ADC */
        ok = lite_temp_read(&raw) == 0 && raw > 0 && raw < 4096;
    }
    if (!ok) sends(c, "error: no reading (ADC busy or timeout), try again\n");
    else {
        lite_t *t = ST;
        int ts = t ? t->tslope : TSLOPE_DEF, to = t ? t->toff : TOFF_DEF;
        u32 d, r;
        int c10 = temp_c10(raw, ts, to);
        sends(c, "raw ADC value:  "); sendnum(c, (int)raw);
        sends(c, "\ntemperature:    ~");
        send_temp_c10(c, c10);
        sends(c, " C   T = 0.");
        for (d = 1000, r = (u32)ts; d; d = udivmod(d, 10, 0)) sendnum(c, (int)udivmod(r, d, &r));   /* 4 digits */
        sends(c, " x raw "); sends(c, to < 0 ? "- " : "+ "); sendx10(c, (u32)(to < 0 ? -to : to));
        sends(c, (ts == TSLOPE_DEF && to == TOFF_DEF)
              ? "  (default: fit on one camera vs a thermal camera, 33..55 C)\n"
              : "  (custom calibration)\n");
        sends(c, "\ncalibrate:      /set?tslope=693&toff=-340  (0.0001 C per raw step, 0.1 C offset),\n"
                 "                then save persisted settings to keep it over reboots\n");
    }
    {
        lite_t *t = ST;
        sends(c, "\nboot temperature: ");
        if (t && t->boot_temp_raw) {
            sends(c, "~"); send_temp_c10(c, temp_c10(t->boot_temp_raw, t->tslope, t->toff));
            sends(c, " C (raw "); sendnum(c, (int)t->boot_temp_raw);
            sends(c, ", "); sendnum(c, (int)t->boot_temp_n); sends(c, " samples, uptime ");
            sendnum(c, (int)t->boot_temp_tick); sends(c, " ms)\n");
        } else sends(c, "unavailable\n");
    }
    if (html) sends(c, "\n<a href=\"/temp\">read again</a>");
    page_end(c, html);
}

/* ---- Wi-Fi link readout (/net) ----
   bk_wlan_get_link_status 0x9E8D4(info): fills a 0x38-byte struct from the current BSS
   (+0 state, +4 RSSI dBm (signed), +8 SSID[32] (not terminated at 32), +0x28 BSSID[6],
   +0x30 channel, +0x34 security byte from vif+0x27); returns 0, or -1 without a station link.
   Uses a 0x2A-byte heap buffer that it frees. Security names follow the Beken SDK enum (the
   firmware's own printer only checks < 8), so the raw number is shown as well.
   Scan, as msh "wifi w0 scan": 0xE81A4(dev, 1) allocates dev+0x68 once and sends driver control
   0x10 (WIFI_INIT in beken_wlan_control 0xC831C: log lines only), 0xE82D8(dev, 0, &res) runs the
   normal Beken scan next to the connection (control 0x11) and waits for it; res: [0] count,
   [4] entries of 0x1C (+8 SSID ptr, +0xC BSSID, +0x14 rate bps, +0x18 channel, +0x1A RSSI);
   freed with 0xE83B4(&res). No noise floor: the driver does not expose one. */
#define fw_link_status ((int (*)(void *))0x9E8D5)
#define fw_wlan_prep   ((void (*)(void *, int))0xE81A5)
#define fw_wlan_scan   ((void (*)(void *, void *, unsigned char **))0xE82D9)
#define fw_scan_free   ((void (*)(unsigned char **))0xE83B5)

typedef struct {
    int state, rssi;
    char ssid[32];
    unsigned char bssid[6], pad[2];
    int channel;
    unsigned char sec, pad2[3];
} bk_link_t;                                        /* 0x38 bytes */

static const char *const SEC_NAMES[8] = { "open", "WEP", "WPA-TKIP", "WPA-AES", "WPA2-TKIP", "WPA2-AES", "WPA2-mixed", "auto" };

static void send_hex2(int c, unsigned char v) { char b[3]; b[0] = HEXD[v >> 4]; b[1] = HEXD[v & 15]; b[2] = 0; sends(c, b); }
static void send_mac(int c, const unsigned char *m) { int i; for (i = 0; i < 6; i++) { if (i) sends(c, ":"); send_hex2(c, m[i]); } }
static void send_ip(int c, u32 ip) { int i; for (i = 0; i < 4; i++) { if (i) sends(c, "."); sendnum(c, (int)((ip >> (8 * i)) & 255)); } }
static int memeq(const unsigned char *a, const unsigned char *b, int n) { while (n--) if (*a++ != *b++) return 0; return 1; }
static int rssi_quality(int r) { int q = 2 * (r + 100); return q < 0 ? 0 : q > 100 ? 100 : q; }
static int ch_freq(int ch) { return ch == 14 ? 2484 : 2407 + 5 * ch; }

/* reads the link, updates the RSSI statistics; 0 = no station link */
static int link_read(lite_t *t, bk_link_t *li)       /* t != 0: add the sample to the statistics */
{
    zero(li, sizeof(*li));
    if (fw_link_status(li) != 0 || li->rssi >= 0 || li->rssi < -127) return 0;
    if (t) {
        if (!t->rs_n || li->rssi < t->rs_min) t->rs_min = li->rssi;
        if (!t->rs_n || li->rssi > t->rs_max) t->rs_max = li->rssi;
        if (t->rs_n < 1000000) { t->rs_sum += li->rssi; t->rs_n++; }
    }
    return 1;
}

static void send_dur(int c, u32 ms)
{
    u32 s = udivmod(ms, 1000, 0), d = udivmod(s, 86400, 0), h, m;
    s -= d * 86400; h = udivmod(s, 3600, 0); s -= h * 3600; m = udivmod(s, 60, 0); s -= m * 60;
    if (d) { sendnum(c, (int)d); sends(c, "d "); }
    sendnum(c, (int)h); sends(c, "h "); sendnum(c, (int)m); sends(c, "m "); sendnum(c, (int)s); sends(c, "s");
}

#include "diagnostics.h"

/* plain key=value lines; the /net page polls this every second */
static void net_raw(int c, lite_t *t, const char *note)
{
    bk_link_t li;
    char ss[33];
    char *d = (char *)fw_dev_find("w0"), *nif = d ? *(char **)(d + 0x38) : 0;
    int ok = link_read(t, &li);                       /* each request is one sample (page polls 1/s) */
    sends(c, "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    if (note) { sends(c, note); sends(c, "\n"); }
    sends(c, "link="); sends(c, ok ? "1" : "0");
    if (ok) {
        scopy(ss, li.ssid, 33);
        sends(c, "\nssid="); sends(c, ss);
        sends(c, "\nbssid="); send_mac(c, li.bssid);
        sends(c, "\nch="); sendnum(c, li.channel);
        sends(c, "\nfreq="); sendnum(c, ch_freq(li.channel));
        sends(c, "\nsec="); sends(c, li.sec < 8 ? SEC_NAMES[li.sec] : "?"); sends(c, " ("); sendnum(c, li.sec); sends(c, ")");
        sends(c, "\nrssi="); sendnum(c, li.rssi);
        sends(c, "\nquality="); sendnum(c, rssi_quality(li.rssi)); sends(c, "%");
    }
    if (t && t->rs_n) {
        sends(c, "\nmin="); sendnum(c, t->rs_min);
        sends(c, "\navg="); sendnum(c, -(int)udivmod((u32)(-t->rs_sum) + (u32)t->rs_n / 2, (u32)t->rs_n, 0));
        sends(c, "\nmax="); sendnum(c, t->rs_max);
        sends(c, "\nsamples="); sendnum(c, t->rs_n);
    }
    if (nif) {
        sends(c, "\nip="); send_ip(c, *(u32 *)(nif + 4));
        sends(c, "\nmask="); send_ip(c, *(u32 *)(nif + 8));
        sends(c, "\ngw="); send_ip(c, *(u32 *)(nif + 0xC));
        sends(c, "\nmac="); send_mac(c, (const unsigned char *)nif + 0x37);
        if (*(char **)(nif + 0x30)) { sends(c, "\nhost="); sends(c, *(char **)(nif + 0x30)); }
    }
    if (t) {
        sends(c, "\nup="); if (t->wl_up) send_dur(c, fw_tick() - t->wl_since); else sends(c, "down");
        sends(c, "\njoins="); sendnum(c, (int)t->wl_joins);
        sends(c, "\ndrops="); sendnum(c, (int)t->wl_drops);
        send_rates(c,t,1);
    }
    {   /* Beken DTIM power save: state byte 0x3F8378 (4 = enable requested, 3 = radio sleeps
           between beacons); read only, to see whether it is ever on */
        int ps = *(volatile unsigned char *)0x3F8378;
        sends(c, "\npowersave="); sends(c, ps == 3 ? "ON (radio sleeps between beacons)" : ps == 0 ? "off" : "state ");
        if (ps != 3 && ps != 0) sendnum(c, ps);
    }
    sends(c, "\n");
}

static const char NET_HTML[] =
    "<b>Wi-Fi live</b> <small>(this page asks the camera once per second; min/avg/max only count while it is open "
    "or while something polls /net?raw=1; <a href=\"/net?reset=1\">reset min/avg/max</a>, "
    "<a href=\"/net?scan=1\">scan networks around</a>)</small>\n</pre><pre id=t>...</pre>"
    "<script>function tick(){fetch('/net?raw=1').then(function(r){return r.text()}).then(function(s){"
    "document.getElementById('t').textContent=s.replace(/^(\\w+)=/gm,function(m,k){return (k+'          ').slice(0,10)})})"
    ".catch(function(){document.getElementById('t').textContent='camera not reachable'})"
    ".then(function(){setTimeout(tick,1000)})}tick()</script><pre>";

static void net_scan(int c, int html)
{
    char *d = (char *)fw_dev_find("w0");
    unsigned char *res = 0, *e, idx[64];
    bk_link_t li;
    int n = 0, i, j, mych = 0, cnt[15];
    zero(cnt, sizeof(cnt));
    if (link_read(0, &li)) mych = li.channel;
    page_begin(c, html);
    sends(c, html ? "<b>Networks around</b>  (<a href=\"/net\">back to live view</a>, <a href=\"/net?scan=1\">scan again</a>)\n\n" : "Networks around\n\n");
    if (!d) { sends(c, "error: no Wi-Fi device\n"); page_end(c, html); return; }
    http_flush(c);                              /* scan may take seconds */
    fw_wlan_prep(d, 1);
    fw_wlan_scan(d, 0, &res);
    if (!res || !res[0] || !*(unsigned char **)(res + 4)) { sends(c, "nothing found (or the scan failed)\n"); if (res) fw_scan_free(&res); page_end(c, html); return; }
    e = *(unsigned char **)(res + 4);
    n = res[0] > 64 ? 64 : res[0];
    for (i = 0; i < n; i++) idx[i] = (unsigned char)i;
    for (i = 0; i < n; i++)                          /* strongest first */
        for (j = i + 1; j < n; j++)
            if (*(short *)(e + idx[j] * 0x1C + 0x1A) > *(short *)(e + idx[i] * 0x1C + 0x1A)) { unsigned char x = idx[i]; idx[i] = idx[j]; idx[j] = x; }
    sends(c, "rssi  ch  bssid              ssid\n");
    for (i = 0; i < n; i++) {
        unsigned char *p = e + idx[i] * 0x1C;
        int r = *(short *)(p + 0x1A), ch = *(unsigned short *)(p + 0x18);
        const char *ssid = *(char **)(p + 8);
        if (r > -100) sends(c, " ");
        sendnum(c, r); sends(c, "  ");
        if (ch < 10) sends(c, " ");
        sendnum(c, ch); sends(c, "  ");
        send_mac(c, p + 0xC); sends(c, "  ");
        if (ssid && ssid[0]) sends_esc(c, ssid); else sends(c, "(hidden)");
        if (mych && memeq(p + 0xC, li.bssid, 6)) sends(c, "   <- connected");
        sends(c, "\n");
        if (ch >= 1 && ch <= 14) cnt[ch]++;
    }
    sends(c, "\nchannel use (networks per channel; neighbours within 4 channels overlap on 2.4 GHz)\n");
    for (i = 1; i <= 13; i++) {
        if (i < 10) sends(c, " ");
        sendnum(c, i); sends(c, " ");
        for (j = 0; j < cnt[i] && j < 30; j++) sends(c, "#");
        if (cnt[i]) { sends(c, " "); sendnum(c, cnt[i]); }
        if (i == mych) sends(c, "   <- this camera");
        sends(c, "\n");
    }
    fw_scan_free(&res);
    page_end(c, html);
}

static void status_auth(int c,lite_t *t)
{
    sends(c,t && t->auth_off ? "http auth: OFF (open LAN access)\n" : "http auth: ON\n");
    if (t && t->cred_fault) sends(c,"WARNING: password storage unverified; keep initial LOGIN.txt\n");
}

static void status_stream(int c,lite_t *t)
{
    sends(c, (t && t->stream) ? "stream: streaming\n" : "stream: no client\n");
}

static void status_chip(int c,lite_t *t)
{
        sends(c, "sensor chip id (page 0, reg 0x00): ");
        if (t->chip_id >= 0) { sendhex2(c, t->chip_id); sends(c, t->chip_id == 0xc0 ? " (GC0329)\n" : "\n"); }
        else sends(c, t->chip_id == -1 ? "read failed\n" : "not read yet\n");
}

static void status_encoder(int c,lite_t *t)
{
        sends(c, "  encoder registers now "); sendnum(c, JPEG_TMIN >> 10); sends(c, ".."); sendnum(c, JPEG_TMAX >> 10); sends(c, " KB");
        sends(c, ", step s="); sendnum(c, t->qstep);
        sends(c, t->qstep == 0 ? " (gray, recovering)" : (t->qstep > 0 && t->qstep <= t->qguard) ? " (kbmin held at 0 so it can't fall to gray)" : "");
        sends(c, ", guard <= "); sendnum(c, t->qguard);
        if (t->gray_frames) { sends(c, ", gray frames: "); sendnum(c, (int)t->gray_frames); }
        sends(c, "\n");
}

static void status_camera(int c,lite_t *t,int html)
{
    if (t) {
        sends(c, t->active ? "camera: active" : "camera: idle (sensor off)");
        if (t->idle_ms) { sends(c, "   mode: on demand, sensor off after "); sendnum(c, (int)udivmod((u32)t->idle_ms, 1000, 0)); sends(c, " s without clients\n"); }
        else sends(c, "   mode: always on\n");
        if (!html) status_chip(c,t);
        sends(c, "fps: captured "); sendx10(c, t->fps_cap10);
        sends(c, "  sent "); sendx10(c, t->fps_sent10);
        sends(c, t->nbuf == 2 ? "   (double buffered, " : "   (single buffer, ");
        sendnum(c, t->bufsize >> 10); sends(c, " KB each)\n");
        sends(c, "jpeg target: ");
        if (t->qmax) {
            sendnum(c, t->qmin >> 10); sends(c, ".."); sendnum(c, t->qmax >> 10); sends(c, " KB/frame");
            sends(c, t->wd_susp ? "  SUSPENDED: the encoder stalled with it, boot window in use; /set it again to retry\n" : "\n");
        } else sends(c, "firmware default (the window set at boot)\n");
        if (!html) status_encoder(c,t);
        if (t->active) {
            u32 gap = fw_tick() - t->last_frame;
            if (gap > 2000) {
                sends(c, "WARNING: no frame from the encoder for "); sendnum(c, (int)udivmod(gap, 1000, 0));
                sends(c, " s (watchdog: boot window at 5 s, camera restart at 15 s)\n");
            }
        }
        if (t->wd_off) sends(c, "encoder watchdog: OFF (/set?wd=1 turns it on)\n");
        if (t->wd_jams) {
            sends(c, "encoder watchdog: "); sendnum(c, (int)t->wd_jams); sends(c, " stall(s), ");
            sendnum(c, (int)t->wd_restarts); sends(c, " camera restart(s)\n");
        }
        if (t->bus_resets) { sends(c, "sensor bus: "); sendnum(c, (int)t->bus_resets); sends(c, " camera restart(s) after a failed I2C access\n"); }
    }
}

static void status_heap(int c)
{
    sends(c, "heap: "); sendnum(c, HEAP_AVAIL >> 10); sends(c, " KB free of "); sendnum(c, HEAP_POOL >> 10);
    sends(c, " KB (peak use "); sendnum(c, HEAP_MAXU >> 10); sends(c, " KB)\n");
}

static void status_wifi(int c)
{
    {
        char *nif = sta_netif();
        sends(c, "wifi: ");
        if (nif) {
            unsigned char *ip = (unsigned char *)(nif + 4);
            sends(c, "connected, ip ");
            for (int i = 0; i < 4; i++) { sendnum(c, ip[i]); if (i < 3) sends(c, "."); }
        } else sends(c, "not connected");
        sends(c, LEDMODE == 2 ? "   led=dim\n" : LEDMODE ? "   led=off\n" : "   led=on\n");
    }
}

static void status_mic(int c,lite_t *t)
{
        sends(c, "mic: "); sendnum(c, t->mic_rate_cur); sends(c, " Hz, 16 bit mono");
        sends(c, ", analog gain "); sendhex2(c, (int)((MIC_GAIN_REG >> 20) & 0x7F));
        sends(c, t->mic_gain >= 0 ? " (set)\n" : " (boot value)\n");
}

static void status_mic_diag(int c,lite_t *t,int html)
{
        sends(c,"mic reads: short reads "); sendnum(c,t->mic_partial_reads);
        sends(c,"; incomplete "); sendnum(c,t->mic_incomplete_reads);
        sends(c,html?"\nestimated pipe lost bytes ":"; estimated pipe lost bytes "); sendnum(c,t->mic_ring_overwrite_bytes);
        sends(c,"; PCM blocks "); sendnum(c,t->mic_blocks); sends(c,"\n");
        sends(c,"mic timing max ms: read "); sendnum(c,t->mic_read_max_ms);
        sends(c,"; block interval "); sendnum(c,t->mic_block_interval_max_ms);
        sends(c,"; handler "); sendnum(c,t->mic_handler_max_ms); sends(c,"\n");
}

static void status_ap(int c)
{
    if (TEMPAP) sends(c, "mode: temporary AP (until reboot)\n");
}

static void status_battery(int c)
{
    sends(c, "battery: "); sendnum(c, BAT_PCT);
    sends(c, "%  (adc avg "); sendnum(c, BAT_AVG); sends(c, " mV, vbat ~ 2x)\n");
}

static void status_netinfo(int c,int html)
{
    char rec[64]; zero(rec,64);
    sends(c, "saved wifi: ");
    if (fw_wifi_load(rec) == 0) { rec[31] = 0; if (html) sends_esc(c, rec); else sends(c, rec); } else sends(c, "(none)");
    {
        char *d = (char *)fw_dev_find("w0"), *nif = d ? *(char **)(d + 0x38) : 0, *hn = nif ? *(char **)(nif + 0x30) : 0;
        sends(c, "\nhostname: ");
        if (hn) sends_esc(c, hn); else sends(c, "(none)");
        sends(c, host_load(rec) ? "  (saved)" : "  (default)");
    }
    {
        bk_link_t li;
        if (link_read(0, &li)) {
            sends(c, "\nwifi signal: "); sendnum(c, li.rssi); sends(c, " dBm ("); sendnum(c, rssi_quality(li.rssi));
            sends(c, "%), channel "); sendnum(c, li.channel);

            sends(c, html ? "  <a href=\"/net\">live view</a>" : "  (/net)");
        }
    }
}

static void status_vendor_requests(int c,lite_t *t)
{
        sends(c, "vendor day/night requests: "); sendnum(c, (int)t->auto_calls); sends(c, " (applied only when they change)\n");
}

static void status_camopts(int c,lite_t *t,int html)
{
        sends(c, html?"flip=":"\nflip="); sendnum(c, t->flip);
        sends(c, " night="); sendnum(c, t->night);
        if (t->night < 0) sends(c, t->auto_done == 2 ? " (auto: night)" : t->auto_done == 1 ? " (auto: day)" : " (auto: no request yet)");
        sends(c, t->ppi ? " res=vga" : " res=qvga");
        sends(c, " fps="); sendnum(c, t->fps);
        sends(c, html?"\nsensor regs stored=":" sensor regs stored="); sendnum(c, t->nreg);
        if (t->reg_dropped) { sends(c, " (dropped after I2C errors: "); sendnum(c, (int)t->reg_dropped); sends(c, ")"); }
        sends(c, html?"\n(-1 = not set; reapplied on wake)\n":"   (-1 = not set; all re-applied after each wake)\n");
        if (!html) status_vendor_requests(c,t);
}

static void status_saved(int c)
{
        {
            sets_t st;
            sends(c, "saved boot settings: ");
            if (sets_load(&st)) send_sets(c, &st); else sends(c, "none (firmware defaults)");
            sends(c, "\n");
        }
}


/* One compact vertical list. Native details/summary; no JS or extra work
   outside a page request. The text endpoint keeps its original order. */
static void status_section(int c,const char *name)
{
    sends(c,"<section><h4>"); sends(c,name); sends(c,"</h4><pre>");
}
static void status(int c,int html)
{
    lite_t *t=ST;
    page_begin(c,html);
    if (!html) {
        sends(c,"lite-cam " LITE_VERSION "\n");
        diag_status(c,t,0); status_auth(c,t); status_stream(c,t);
        status_camera(c,t,0); status_heap(c); status_wifi(c);
        if (t) { status_mic(c,t); status_mic_diag(c,t,0); }
        status_ap(c); status_battery(c);
        sends(c,"sd rec: "); rec_state(c);
        status_netinfo(c,0);
        if (t) { send_rates(c,t,0); status_camopts(c,t,0); status_saved(c); }
        sends(c,HELP); return;
    }
    sends(c,"<strong>lite-cam " LITE_VERSION "</strong></pre><div class=status-list>");
    status_section(c,"SYSTEM");
    diag_status(c,t,0); status_auth(c,t); status_heap(c); status_battery(c);
    sends(c,"</pre></section>");
    status_section(c,"CAMERA");
    status_camera(c,t,1); if (t) status_camopts(c,t,1);
    sends(c,"</pre></section>");
    status_section(c,"AUDIO / SD");
    if (t) status_mic(c,t);
    sends(c,"sd rec: "); rec_state_main(c);
    if (t) sends(c,"\n");
    sends(c,"</pre></section>");
    status_section(c,"NETWORK");
    status_wifi(c); status_ap(c); status_stream(c,t); status_netinfo(c,1);
    if (t) send_rates(c,t,0);
    sends(c,"</pre></section>");
    if (t) {
        sends(c,"<details><summary>Diagnostics (camera / audio / SD)</summary><pre>");
        status_chip(c,t); status_encoder(c,t); status_vendor_requests(c,t);
        status_mic_diag(c,t,1); rec_state_diag(c,1);
        sends(c,"</pre></details>");
        sends(c,"<details><summary>Saved boot settings</summary><pre>");
        status_saved(c);
        sends(c,"</pre></details>");
    }
    sends(c,"</div><div class=controls>"); sends(c,INDEX_HTML);
}

/* ---- SD card file browser (/files, /dl, /rm, POST /up) ----
   Firmware POSIX file layer (dfs_posix.c), all traced from the msh commands echo/rm/cat/ls:
   open 0xD15EC(path, flags, mode), read 0xD1670, write 0xD16AC, lseek 0xD16E8, close 0xD163A,
   unlink 0xD17AE, opendir 0xD17CE, readdir 0xD183C, closedir 0xD191E. Flags are newlib's
   (echo uses 0x20A = O_CREAT|O_RDWR|O_APPEND, opendir 0x200000 = O_DIRECTORY).
   readdir returns a dirent: [0] d_type (1 file, 2 folder; FAT getdents 0xD248C), [4..] name.
   The FAT driver takes a mutex per volume ("fat%d", 0xD282C), so reading while the recorder
   writes is safe; delete and upload are still refused while recording. At most 16 descriptors
   exist (0xD072C); the listing keeps at most 4 open (3 folder levels + 1 file). */
#define fw_open     ((int (*)(const char *, int, int))0xD15ED)
#define fw_fread    ((int (*)(int, void *, int))0xD1671)
#define fw_fwrite   ((int (*)(int, const void *, int))0xD16AD)
#define fw_lseek    ((int (*)(int, int, int))0xD16E9)
#define fw_unlink   ((int (*)(const char *))0xD17AF)
#define fw_opendir  ((void *(*)(const char *))0xD17CF)
#define fw_readdir  ((unsigned char *(*)(void *))0xD183D)
#define fw_closedir ((int (*)(void *))0xD191F)
#define O_WR_CREATE_TRUNC 0x601        /* O_WRONLY | O_CREAT | O_TRUNC (only used for new names) */
#define PATHMAX 160
#define LIST_MAX 3000
#define FBUF 4096

static int recording(void) { return (STOPREQ & REC_BIT) || AVI_H; }
static int sd_capture_busy(void) { return recording() || (ST && (ST->tl_s || ST->tl_busy)); }

/* Exact frame rate of the open AVI: frames in this file / time since it opened, written before
   every frame. gwavi_open (0x7E378) keeps avih us/frame at s[1], strh scale/rate at s[0x15]/[0x16]
   and the frame count at s[0x18]; gwavi_close (0x7E808) rewrites the header from these fields
   (0x7DF30 at 0x7E8A4), so the file ends up with rate = fps x 100, scale = 100 of its own minute. */
static void avi_rate(lite_t *t)
{
    volatile u32 *g = (volatile u32 *)AVI_H;
    u32 el, n, f100;
    if (!g) return;
    el = fw_tick() - AVI_T0;
    n = g[0x18] + 1;                                /* + the frame this call adds */
    if (el >= 2000 && n >= 2 && n < 40000) f100 = udivmod(n * 100000u, el, 0);
    else f100 = t->fps100 ? t->fps100 : (u32)AVI_FPS * 100u;
    if (f100 < 100 || f100 > 6000) return;
    if (el>=2000 && el<=601000u && n>=2 && n<40000) {
        /* Exact rational duration; avoid accumulated 0.01 fps rounding
           error over long segments (AVI dwScale / dwRate). */
        g[1]=udivmod(el*1000u+n/2,n,0);
        g[0x15]=el; g[0x16]=n*1000u;
    } else {
        g[1] = udivmod(100000000u + f100 / 2, f100, 0);
        g[0x15] = 100; g[0x16] = f100;
    }
}

/* Separate Lite lock around the recorder itself. The vendor audio call
   used to copy an AVI handle before taking its mutex (close/free race).
   Both threads now obtain this lock before using AVI_H. No network I/O
   while the lock is held. */
static void avi_lock(lite_t *t) {
    for (;;) {
        long l=fw_irq_off(); int busy=t->avi_busy; t->avi_busy=1; fw_irq_on(l);
        if (!busy) return;
        fw_delay(1);
    }
}
static void avi_unlock(lite_t *t) { long l=fw_irq_off(); t->avi_busy=0; fw_irq_on(l); }
#define AVI_CLOSING (*(volatile unsigned char *)0x400114)
#define AVI_INDEX_COUNT 0x43
#define AVI_INDEX_CAP 0x40
#define AVI_INDEX_PTR 0x42
#define AVI_INDEX_MAX 4096u
#define fw_avi_add_audio ((int (*)(void *,const void *,int))0x8208B)
#define fw_avi_realloc ((void *(*)(void *,u32))0x121DA5)
#define fw_avi_header ((int (*)(void *))0x7DF31)
#define fw_record_clock ((void (*)(void))0x7EDCD)

/* Grow only near a capacity boundary and only with enough space for both
   the old allocation and a new one. On failure keep the old pointer and
   rotate before reaching the vendor's unchecked realloc. */
static void avi_try_grow(lite_t *t,volatile u32 *g) {
    u32 cap=g[AVI_INDEX_CAP], count=g[AVI_INDEX_COUNT];
    if (t->avi_index_full || cap>=AVI_INDEX_MAX || cap<64 || count<cap-64) return;
    u32 next=cap+1024;
    if (HEAP_AVAIL>=next*4+16384u) {
        void *p=fw_avi_realloc((void *)g[AVI_INDEX_PTR],next*4);
        if (p) { g[AVI_INDEX_PTR]=(u32)p; g[AVI_INDEX_CAP]=next; return; }
    }
    t->avi_index_full=1;
}
static int avi_near_limit(const volatile u32 *g) {
    return g[AVI_INDEX_CAP]<3 || g[AVI_INDEX_COUNT]>=g[AVI_INDEX_CAP]-2;
}
static void avi_record_audio(lite_t *t,const void *pcm,int len) {
    if (!AVI_H || len<=0 || (len&1)) return;
    avi_lock(t);
    volatile u32 *g=(volatile u32 *)AVI_H;
    if (g && !AVI_CLOSING) {
        if (avi_near_limit(g) || fw_avi_add_audio((void *)g,pcm,len)!=0)
            t->avi_audio_errors++;
    }
    avi_unlock(t);
}
/* PCM strh.dwLength is samples, not bytes, when dwSampleSize is 2.
   Only convert for final header serialization, never modify index data. */
__attribute__((used)) int lite_avi_header(void *handle) {
    u32 *g=(u32 *)handle;
    u32 bytes=g[0x32];
    g[0x32]=bytes>>1;
    int r=fw_avi_header(handle);
    g[0x32]=bytes;
    return r;
}
/* Retain original clock checkpoint but no longer erase flash per segment. */
__attribute__((used)) void lite_avi_clock(void) {
    lite_t *t=ST; u32 now=fw_tick();
    if (!t) return;
    if (now-t->avi_clock_tick>=3600000u) {
        fw_record_clock(); t->avi_clock_tick=now;
    }
}

/* ---- SD write transfer flush ----
   The Beken SD driver keeps a multi-block write (CMD25) open after every write (sd0 write 0x8B1B4:
   mode 0x404404 = 1, next block 0x404400) and ends it only when the next access goes elsewhere.
   sd0 control (0xC9490) ignores BLK_SYNC, so FatFs's sync never ends it either. The last write of
   every file system operation (exFAT directory entry with the size, allocation bitmap) therefore
   sits in an unfinished transfer, and a reboot, power-off or card pull discards it: 0 B files,
   deleted files still allocated, damaged folders. sd_flush() ends the transfer the way the driver
   itself does (0x8A868: wait for the card, stop) and sets the restart flag (0x400284) so the next
   read or write starts a fresh command. Same mutex as the sd0 read/write wrappers (0x404860). */
#define SD_MODE     (*(volatile unsigned char *)0x404404)   /* 1 = write transfer open */
#define SD_RESTART  (*(volatile unsigned char *)0x400284)   /* 1 = next access starts fresh */
#define SD_MUTEX    ((void *)0x404860)
#define fw_mutex_take ((int (*)(void *, int))0xCE66D)
#define fw_mutex_give ((int (*)(void *))0xCE741)
#define fw_sd_stop_write ((u32 (*)(void))0x8A869)

static int sd_flush(void)
{
    int ok = 1;
    if (!SD_MOUNTED) return 1;
    if (fw_mutex_take(SD_MUTEX, -1) != 0) return 0;
    if (SD_MODE == 1 && !SD_RESTART) {
        ok = fw_sd_stop_write() == 0;
        SD_RESTART = 1;
    }
    fw_mutex_give(SD_MUTEX);
    return ok;
}

/* Timelapse: native DFS/FAT maps O_DIRECTORY|O_CREAT to f_mkdir,
   and O_EXCL|O_CREAT to FA_CREATE_NEW. Never use O_TRUNC. */
#define TL_DIR "/sd/timelapse"
#define O_DIR 0x200000
#define O_EXCL_CREATE_WR 0xa01
static int tl_directory(void)
{
    int fd=fw_open(TL_DIR,O_DIR,0);
    if (fd<0) fd=fw_open(TL_DIR,O_DIR|0x200,0);
    return fd>=0 && fw_close(fd)==0;
}

static int tl_save(lite_t *t, const unsigned char *buf, int len, u32 tick)
{
    char path[80], *o, *suffix;
    u32 now=fw_time(0);
    if (!SD_MOUNTED || (!t->tl_count && !tl_directory())) return 1;
    scopy(path,TL_DIR "/",sizeof(path)); o=path+slen(path);
    if (now>=1577836800u && now!=~0u) {
        if (!(FLAGS&2)) { scopy(o,"rtc_",5); o+=4; }
        clock_text(o,now);
        for (;*o;o++) { if (*o==':') *o='-'; else if (*o==' ') *o='_'; }
    } else {
        scopy(o,"uptime_",8); o+=7; o=utoa_(o,tick);
    }
    suffix=o;
    int fd=-1;
    for (int i=0;i<32;i++) {
        o=suffix;
        if (i) { *o++='_'; o=utoa_(o,(u32)i); }
        scopy(o,".jpg",5);
        /* Skip existing names (including files from previous boots/clock jumps).
           Exclusive create is also required: never truncate an existing image. */
        int old=fw_open(path,0,0);
        if (old>=0) { if (fw_close(old)) return 2; continue; }
        fd=fw_open(path,O_EXCL_CREATE_WR,0);
        break;
    }
    if (fd<0) return 2;
    int ok=fw_fwrite(fd,buf,len)==len;
    if (fw_close(fd)) ok=0;
    if (!ok) fw_unlink(path);                         /* best effort remove partial file */
    return ok?0:3;
}

static __attribute__((noinline)) void timelapse_frame(lite_t *t, const unsigned char *buf, int len)
{
    if (!t->tl_s || len<=0 || (u32)len>t->bufsize || t->since_wake<=30) return;
    u32 tick=fw_tick();
    long l=fw_irq_off();
    if (!t->tl_s || t->power_busy || (STOPREQ & (REC_BIT|LONG_BIT)) || AVI_H ||
        tick-t->tl_last < t->tl_s*1000u) { fw_irq_on(l); return; }
    t->tl_busy=1; t->tl_last=tick;
    fw_irq_on(l);
    int err=tl_save(t,buf,len,tick);
    if (!sd_flush() || !SD_MOUNTED) err=4;
    l=fw_irq_off();
    if (err) { t->tl_s=0; t->tl_error=err; }
    else if (t->tl_count!=~0u) t->tl_count++;
    t->tl_busy=0;
    fw_irq_on(l);
}

static void timelapse_state(int c,lite_t *t)
{
    sends(c,"timelapse: ");
    if (t->tl_s) { sends(c,"on, every "); sendnum(c,t->tl_s); sends(c," s"); }
    else sends(c,t->tl_busy?"stopping":"off");
    sends(c,"; saved "); sendnum(c,t->tl_count); sends(c," JPEGs");
    if (t->tl_error) sends(c,"; error: SD folder/open/write/flush failed, stopped");
    sends(c,"\n");
}

static void timelapse_control(int c,int html,const char *req)
{
    lite_t *t=ST;
    page_begin(c,html);
    if (prefix(req,"GET /timelapse?interval=")) {
        const char *p=req+24;
        u32 n=0; int digits=0;
        while (*p>='0' && *p<='9' && digits<5) { n=n*10u+(*p++-'0'); digits++; }
        if (!digits || *p!=' ' || n>86400) sends(c,"timelapse error: interval must be 0..86400 seconds\n");
        else {
            long l=fw_irq_off();
            int ok=!n || (!t->tl_busy && !t->power_busy && !(STOPREQ&(REC_BIT|LONG_BIT)) && !AVI_H && !t->rec_busy && SD_MOUNTED);
            if (ok) {
                t->tl_s=n;
                if (n) { t->tl_last=fw_tick()-n*1000u; t->tl_count=0; t->tl_error=0; }
            }
            fw_irq_on(l);
            sends(c,ok?"timelapse ok\n":"timelapse error: mount SD and stop recording first\n");
        }
    } else if (!prefix(req,"GET /timelapse ")) sends(c,"timelapse error: use interval=0..86400\n");
    timelapse_state(c,t);
    page_end(c,html);
}

/* only below /sd, no "..", sane length */
static int path_ok(const char *p)
{
    int n = slen(p);
    if (n <= 4 || n >= PATHMAX - 1 || !prefix(p, "/sd/") || contains(p, "..") || contains(p, "\\") || contains(p, "//")) return 0;
    return 1;
}

static void send_url(int c, const char *s)        /* percent-encode for href / query values */
{
    char b[4];
    for (; *s; s++) {
        char ch = *s;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == '/' || ch == '.' || ch == '-' || ch == '_') { b[0] = ch; b[1] = 0; }
        else { b[0] = '%'; b[1] = HEXD[((unsigned char)ch) >> 4]; b[2] = HEXD[ch & 15]; b[3] = 0; }
        sends(c, b);
    }
}

static void send_size(int c, u32 b)
{
    if (b < 1024) { sendnum(c, (int)b); sends(c, " B"); }
    else if (b < 1048576u) { sendx10(c, udivmod(b * 10u, 1024, 0)); sends(c, " KB"); }
    else { sendx10(c, udivmod((b >> 10) * 10u, 1024, 0)); sends(c, " MB"); }
}

static int file_size(const char *path)            /* -1 = cannot open */
{
    int fd = fw_open(path, 0, 0), sz;
    if (fd < 0) return -1;
    sz = fw_lseek(fd, 0, 2);
    fw_close(fd);
    return sz;
}

static void list_dir(int c, int html, char *path, int depth, int *count, int canrm)
{
    void *d = fw_opendir(path);
    unsigned char *e;
    int base = slen(path);
    if (!d) { sends(c, "  (cannot open "); sends_esc(c, path); sends(c, ")\n"); return; }
    while (!http_failed(c) && (e = fw_readdir(d)) != 0) {
        const char *nm = (const char *)e + 4;
        int isdir = e[0] == 2;
        if (nm[0] == '.' && (nm[1] == 0 || (nm[1] == '.' && nm[2] == 0))) continue;
        if (*count >= LIST_MAX) { sends(c, "... (list cut at 3000 entries)\n"); break; }
        if (base + 1 + slen(nm) >= PATHMAX - 1) { sends(c, "  (name too long, skipped)\n"); continue; }
        path[base] = '/';
        scopy(path + base + 1, nm, PATHMAX - base - 1);
        (*count)++;
        if (isdir) {
            if (html) { sends_esc(c, path + 4); sends(c, "/"); }
            else { sends(c, "dir  "); sends(c, path + 4); sends(c, "/"); }
            if (html && canrm) { sends(c, "   <a href=\"/rm?f="); send_url(c, path); sends(c, "\">delete (if empty)</a>"); }
            sends(c, "\n");
            if (depth < 3) list_dir(c, html, path, depth + 1, count, canrm);
            else sends(c, "  (deeper folders not listed)\n");
        } else {
            int sz = file_size(path);
            if (html) {
                sends(c, "<a href=\"/dl?f="); send_url(c, path); sends(c, "\">"); sends_esc(c, path + 4); sends(c, "</a>   ");
                if (sz >= 0) send_size(c, (u32)sz); else sends(c, "?");
                if (canrm) { sends(c, "   <a href=\"/rm?f="); send_url(c, path); sends(c, "\">delete</a>"); }
            } else {
                if (sz >= 0) sendnum(c, sz); else sends(c, "?");
                sends(c, "  "); sends(c, path + 4);
            }
            sends(c, "\n");
        }
        path[base] = 0;
    }
    fw_closedir(d);
}

static const char UPLOAD_HTML[] =
    "</pre><h3>upload</h3><input type=file id=f> save as <input id=p size=40 value=\"/sd/\" style=\"width:auto\"> "
    "<button onclick=\"up()\">upload</button> <span id=s></span>"
    "<script>var P=document.getElementById('p'),S=document.getElementById('s'),F=document.getElementById('f');"
    "F.onchange=function(){if(F.files[0])P.value='/sd/'+F.files[0].name};"
    "function up(){var f=F.files[0];if(!f){S.textContent='choose a file first';return}"
    "S.textContent='uploading '+f.size+' bytes...';"
    "fetch('/up?f='+encodeURIComponent(P.value),{method:'POST',body:f}).then(function(r){return r.text()})"
    ".then(function(t){S.textContent=t;if(t.indexOf('error')<0)setTimeout(function(){location.reload()},1500)})"
    ".catch(function(e){S.textContent='failed: '+e})}</script><pre>";

static void files_page(int c, int html)
{
    char *path = (char *)fw_malloc(PATHMAX);
    int count = 0, canrm = !sd_capture_busy();
    page_begin(c, html);
    sends(c, html ? "<b>Index of /sd</b>\n" : "Index of /sd (size path)\n");
    if (!SD_MOUNTED) sends(c, "no SD card mounted\n");
    else if (!path) sends(c, "error: out of memory\n");
    else {
        if (!canrm) sends(c, "recording or timelapse is on: delete and upload disabled\n");
        sends(c, "\n");
        scopy(path, "/sd", PATHMAX);
        list_dir(c, html, path, 1, &count, canrm);
        sends(c, "\n"); sendnum(c, count); sends(c, " entries\n");
        if (html && canrm) sends(c, UPLOAD_HTML);
        if (!html) sends(c, "download: /dl?f=/sd/PATH   delete: /rm?f=/sd/PATH&yes=1\n"
                             "upload:   curl --data-binary @FILE \"http://CAM:8080/up?f=/sd/NAME\"\n");
    }
    if (path) fw_free(path);
    page_end(c, html);
}

static const char *ctype(const char *p)
{
    int n = slen(p);
    const char *x = n > 4 ? p + n - 4 : p;
    if (streq(x, ".avi") || streq(x, ".AVI")) return "video/x-msvideo";
    if (streq(x, ".jpg") || streq(x, ".JPG")) return "image/jpeg";
    if (streq(x, ".txt") || streq(x, ".TXT")) return "text/plain";
    return "application/octet-stream";
}

static void download(int c, const char *path)
{
    int fd, sz, left;
    char *buf;
    const char *base = path;
    char num_[12], *o;
    if (!path_ok(path) || !SD_MOUNTED || (fd = fw_open(path, 0, 0)) < 0) {
        sends(c, "HTTP/1.0 404 Not Found\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\nerror: no such file\n");
        return;
    }
    sz = fw_lseek(fd, 0, 2);
    buf = (char *)fw_malloc(FBUF);
    if (sz < 0 || fw_lseek(fd, 0, 0) != 0 || !buf) {
        sends(c, "HTTP/1.0 500 Error\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\nerror: cannot read file\n");
        if (buf) fw_free(buf);
        fw_close(fd);
        return;
    }
    for (o = (char *)path; *o; o++) if (*o == '/') base = o + 1;
    o = utoa_(num_, (u32)sz); *o = 0;
    set_timeouts(c, 10);
    sends(c, "HTTP/1.0 200 OK\r\nContent-Type: "); sends(c, ctype(path));
    sends(c, "\r\nContent-Length: "); sends(c, num_);
    sends(c, "\r\nContent-Disposition: attachment; filename=\""); sends(c, base);
    sends(c, "\"\r\nConnection: close\r\n\r\n");
    left = http_flush(c) < 0 ? 0 : sz;            /* headers before direct file bytes */
    while (left > 0) {
        int r = fw_fread(fd, buf, left < FBUF ? left : FBUF);
        if (r <= 0 || sendall(c, buf, r) < 0) break;
        left -= r;
    }
    fw_free(buf);
    fw_close(fd);
}

static void delete_page(int c, int html, const char *req, char *path)
{
    char yes[8];
    page_begin(c, html);
    if (!qparam(req, "f", path, PATHMAX) || !path_ok(path)) sends(c, "delete  error: need f=/sd/... (no \"..\")\n");
    else if (!SD_MOUNTED) sends(c, "delete  error: no SD card mounted\n");
    else if (sd_capture_busy()) sends(c, "delete  error: recording or timelapse is on, stop it first\n");
    else if (!qval(req, "yes", yes, 8) || !streq(yes, "1")) {
        sends(c, "delete "); sends_esc(c, path); sends(c, " ?\n\n");
        if (html) { sends(c, "<a href=\"/rm?f="); send_url(c, path); sends(c, "&yes=1\">yes, delete</a>   <a href=\"/files\">cancel</a>\n"); }
        else sends(c, "add &yes=1 to delete\n");
    } else if (fw_unlink(path) == 0) {
        sd_flush();
        sends(c, "deleted "); sends_esc(c, path); sends(c, "\n");
    } else {
        sends(c, "delete "); sends_esc(c, path);
        sends(c, "  error: failed (not found, in use, or a folder that is not empty)\n");
    }
    if (html) sends(c, "\n<a href=\"/files\">back to the file list</a>");
    page_end(c, html);
}

static int find_hdr_end(const char *b, int n)      /* index of "\r\n\r\n", -1 = none */
{
    int i;
    for (i = 0; i + 3 < n; i++) if (b[i] == '\r' && b[i + 1] == '\n' && b[i + 2] == '\r' && b[i + 3] == '\n') return i;
    return -1;
}

static int content_length(const char *b, int hend) /* -1 = missing */
{
    static const char key[] = "\ncontent-length:";
    int i, k;
    for (i = 0; i < hend; i++) {
        for (k = 0; key[k]; k++) {
            char ch;
            if (i + k >= hend) break;
            ch = b[i + k];
            if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
            if (ch != key[k]) break;
        }
        if (!key[k]) {
            const char *p = b + i + k;
            int v = 0, any = 0;
            while (*p == ' ') p++;
            while (*p >= '0' && *p <= '9') { if (v > 200000000) return -1; v = v * 10 + (*p++ - '0'); any = 1; }
            return any ? v : -1;
        }
    }
    return -1;
}

static void upload_reply(int c, const char *msg, const char *path)
{
    sends(c, "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n");
    sends(c, msg);
    if (path) sends(c, path);
    sends(c, "\n");
}

/* POST /up?f=/sd/NAME with the raw file as body (the /files page sends it with fetch) */
static void upload(int c, char *req, int n)
{
    char path[PATHMAX], *buf;
    int hend = find_hdr_end(req, n), len, have, fd, done, ok = 1;
    if (hend < 0) { upload_reply(c, "upload  error: request headers too long", 0); return; }
    req[hend] = 0;                                   /* qparam reads only the request line anyway */
    len = content_length(req, hend);
    if (!qparam(req, "f", path, PATHMAX) || !path_ok(path)) { upload_reply(c, "upload  error: need f=/sd/NAME (no \"..\")", 0); return; }
    if (len < 0) { upload_reply(c, "upload  error: no Content-Length", 0); return; }
    if (!SD_MOUNTED) { upload_reply(c, "upload  error: no SD card mounted", 0); return; }
    if (sd_capture_busy()) { upload_reply(c, "upload  error: recording or timelapse is on, stop it first", 0); return; }
    fd = fw_open(path, 0, 0);
    if (fd >= 0) { fw_close(fd); upload_reply(c, "upload  error: a file with this name exists, delete it first: ", path); return; }
    fd = fw_open(path, O_WR_CREATE_TRUNC, 0);
    if (fd < 0) { upload_reply(c, "upload  error: cannot create (does the folder exist?) ", path); return; }
    have = n - (hend + 4);
    if (have > len) have = len;
    done = 0;
    if (have > 0) { if (fw_fwrite(fd, req + hend + 4, have) != have) ok = 0; else done = have; }
    buf = (char *)fw_malloc(FBUF);
    if (!buf) ok = 0;
    set_timeouts(c, 10);
    while (ok && done < len) {
        int want = len - done, r;
        if (want > FBUF) want = FBUF;
        r = fw_recv(c, buf, want, 0);
        if (r <= 0) { ok = 0; break; }
        if (fw_fwrite(fd, buf, r) != r) { ok = 0; break; }
        done += r;
    }
    if (buf) fw_free(buf);
    fw_close(fd);
    if (!ok) fw_unlink(path);
    sd_flush();
    if (!ok) { upload_reply(c, "upload  error: transfer or write failed, partial file removed: ", path); return; }
    {
        char m[48], *o = m;
        scopy(m, "uploaded ", 48); o = m + slen(m);
        o = utoa_(o, (u32)done); scopy(o, " bytes to ", 16);
        upload_reply(c, m, path);
    }
}

#include "auth.h"
#include "power.h"
static void server(void *unused)
{
    int ls;
    char req[2048];
    char v1[40], v2[40];
    (void)unused;
    j_start(&ST->journal,BOOT_CODE,fw_time(0),FLAGS&2);
    if (FLAGS&2) j_boot_time(&ST->journal,fw_time(0),udivmod(fw_tick(),1000,0));
    { int off; u32 next;
      j_lock(&ST->journal);
      int loaded=cred_scan(&ST->credential,&next);
      if (loaded<0) { ST->credential.magic=0; ST->cred_fault=1; }
      if ((auth_slot[0]==1 || cred_valid(&ST->credential)) && loaded>=0 && auth_mode_read(&off,&next)) ST->auth_off=off;
      j_release(&ST->journal); }
    for (;;) {
        ls = fw_socket(2 /*AF_INET*/, 1 /*SOCK_STREAM*/, 0);
        if (ls >= 0) {
            int one = 1;
            unsigned char sa[16];
            zero(sa, 16);
            sa[0] = 16; sa[1] = 2;                       /* sin_len, AF_INET */
            sa[2] = PORT >> 8; sa[3] = PORT & 0xff;      /* port, network order */
            fw_setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, 4);
            if (fw_bind(ls, sa, 16) == 0 && fw_listen(ls, 2) == 0) break;
            fw_close(ls);
        }
        fw_delay(1000);
    }
    for (;;) {
        unsigned char peer[16];
        int alen = 16;
        int c = fw_accept(ls, peer, &alen);
        if (c < 0) { fw_delay(100); continue; }
        http_begin(c);
        set_timeouts(c, 3);
        {   /* Nagle off: the small boundary header of each MJPEG frame went out only after the
               client acked the previous data (delayed ACK, up to 200 ms on Windows): jitter. */
            int one = 1;
            fw_setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, 4);
        }
        {   /* the request itself: 1 s. Requests are served one at a time, so a silent connection
               (browser pre-connect) held everyone else up for the full 3 s before. */
            int tv[2]; tv[0] = 1; tv[1] = 0;
            fw_setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, tv, 8);
        }
        int confirmed;
        int n = read_request(c,req,sizeof(req),&confirmed);
        if (!n) { wipe_secret(req,sizeof(req)); http_close(c); continue; }
        if (prefix(req,"POST /auth/password ")) {
            auth_change_password(c,req,n,confirmed);
            wipe_secret(req,sizeof(req));
            http_close(c);
            continue;
        }
        if (prefix(req, "POST /up?")) {
            upload(c, req, n);
            http_close(c);
            continue;
        }
        req[find_hdr_end(req,n)] = 0;
        int html = contains(req, "text/html");
        if (prefix(req,"GET /auth/password ") || prefix(req,"GET /auth/password?")) {
            sends(c,"HTTP/1.0 405 Method Not Allowed\r\nAllow: POST\r\nConnection: close\r\n\r\nUse POST with X-Lite-Confirm: 1\n");
            http_close(c); continue;
        }
        if (auth_route(req)) { auth_control(c,req,html,confirmed); http_close(c); continue; }
        int shut = prefix(req,"POST /shutdown "), reboot = prefix(req,"POST /reboot ");
        int clear = prefix(req,"POST /boots/reset ");
        if (shut || reboot || clear) {
            if (!confirmed) sends(c,"HTTP/1.0 403 Forbidden\r\nConnection: close\r\n\r\nX-Lite-Confirm: 1 required\n");
            else if (clear) {
                if (j_event(&ST->journal,J_CLEAR,fw_time(0),FLAGS&2)) {
                    long l=fw_irq_off();
                    ST->bus_resets=0; ST->wd_restarts=0; ST->wd_jams=0;
                    fw_irq_on(l);
                    sends(c,HDR_TEXT); sends(c,"Boot log and restart counters cleared.\n");
                } else sends(c,"HTTP/1.0 503 Service Unavailable\r\nConnection: close\r\n\r\nLog not cleared: flash journal unavailable.\n");
            } else { power_request(c,shut); continue; }
            http_close(c);
            continue;
        }
        if (prefix(req,"GET /boots ")) {
            page_begin(c,html); diag_status(c,ST,1); page_end(c,html);
            http_close(c); continue;
        }
        if (prefix(req,"GET /shutdown") || prefix(req,"GET /reboot") || prefix(req,"GET /boots/reset")) {
            sends(c,"HTTP/1.0 405 Method Not Allowed\r\nAllow: POST\r\nConnection: close\r\n\r\nUse POST with X-Lite-Confirm: 1\n");
            http_close(c); continue;
        }
        if (!prefix(req,"GET /")) {
            sends(c,"HTTP/1.0 404 Not Found\r\nConnection: close\r\n\r\n");
            http_close(c); continue;
        }
        if (prefix(req, "GET /favicon.ico ") || prefix(req, "GET /favicon.ico?")) {
            sends(c, "HTTP/1.0 204 No Content\r\nConnection: close\r\n\r\n");
            http_close(c); continue;
        }
        if (prefix(req, "GET /stream")) {
            if (sends(c, HDR_STREAM) < 0 || http_finish(c) < 0) { http_close(c); continue; }
            long l = fw_irq_off();
            int old = PEND;
            PEND = c + 1;                 /* sender thread attaches it */
            fw_irq_on(l);
            if (old) fw_close(old - 1);   /* never attached: still ours to close */
            continue;
        }
        if (prefix(req, "GET /snapshot")) {
            if (c + 1 > 255 || http_finish(c) < 0) { http_close(c); continue; }
            long l = fw_irq_off();
            int old = ((u32)STOPREQ & SNAP_MASK) >> 16;
            STOPREQ = (STOPREQ & ~SNAP_MASK) | ((c + 1) << 16);
            fw_irq_on(l);
            if (old) fw_close(old - 1);
            continue;
        }
        if (prefix(req, "GET /audio")) {
            /* WAV header for the current rate: PCM s16 (format 1), or G.711 mu-law (format 7, 8 bit,
               fmt chunk 18 bytes with cbSize 0) with ?fmt=ulaw: half the data */
            unsigned char hd[46];
            lite_t *t = ST;
            u32 rate = t ? (u32)t->mic_rate : 8000;
            int ul = qval(req, "fmt", v1, 8) && streq(v1, "ulaw"), fl = ul ? 18 : 16, n = 0, i;
            u32 br = ul ? rate : rate * 2;
            static const char R[] = "RIFF\xff\xff\xff\xffWAVEfmt ";
            for (i = 0; i < 16; i++) hd[n++] = (unsigned char)R[i];
            hd[n++] = (unsigned char)fl; hd[n++] = 0; hd[n++] = 0; hd[n++] = 0;
            hd[n++] = ul ? 7 : 1; hd[n++] = 0; hd[n++] = 1; hd[n++] = 0;            /* format, mono */
            for (i = 0; i < 4; i++) hd[n++] = (unsigned char)(rate >> (8 * i));
            for (i = 0; i < 4; i++) hd[n++] = (unsigned char)(br >> (8 * i));
            hd[n++] = ul ? 1 : 2; hd[n++] = 0; hd[n++] = ul ? 8 : 16; hd[n++] = 0;   /* block align, bits */
            if (ul) { hd[n++] = 0; hd[n++] = 0; }                                       /* cbSize */
            hd[n++] = 'd'; hd[n++] = 'a'; hd[n++] = 't'; hd[n++] = 'a';
            hd[n++] = 0xff; hd[n++] = 0xff; hd[n++] = 0xff; hd[n++] = 0xff;
            if (sends(c, "HTTP/1.0 200 OK\r\nContent-Type: audio/wav\r\nCache-Control: no-cache\r\n"
                         "Connection: close\r\n\r\n") < 0 || http_finish(c) < 0 || sendall(c, hd, n) < 0 || c + 1 > 255) {
                http_close(c); continue;
            }
            long l = fw_irq_off();
            if (t) t->aud_ulaw_pend = ul;
            int old = (STOPREQ >> 8) & 0xff;
            STOPREQ = (STOPREQ & ~0xff00) | ((c + 1) << 8);
            fw_irq_on(l);
            if (old) fw_close(old - 1);
            continue;
        }
        if (prefix(req, "GET /live")) {
            sends(c, "HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"
                     "<!doctype html><title>cam</title><body style=\"margin:0;background:#111;color:#ccc;"
                     "font:14px sans-serif;text-align:center\"><img src=\"/stream\" style=\"max-width:100%\">"
                     "<br><audio src=\"/audio\" controls autoplay></audio>"
                     "<p>press play if audio does not start</p></body>");
            http_close(c);
            continue;
        }
        if (prefix(req,"GET /timelapse ") || prefix(req,"GET /timelapse?")) {
            timelapse_control(c,html,req);
        } else if (prefix(req, "GET /rec")) {
            page_begin(c, html);
            int on;
            if (qval(req, "on", v1, 8) && !pnum(v1, 0, 1, &on)) sends(c, "rec  error: use on=1 or on=0\n");
            else if (qval(req, "on", v1, 8)) {
                rec_set(on);
                sends(c, "rec = "); sendnum(c, (STOPREQ & REC_BIT) ? 1 : 0);
                sends(c, ((STOPREQ & REC_BIT) ? 1 : 0) == on ? "  ok\n" : "  error: switch did not change\n");
                if (on) { http_flush(c); fw_delay(800); }                          /* give the recorder a moment to open */
            }
            sends(c, "rec: "); rec_state(c);
            page_end(c, html);
        } else if (prefix(req, "GET /ap")) {
            int ok = qparam(req, "ssid", v1, 33) && v1[0] && qparam(req, "pw", v2, 33) && slen(v2) >= 8;
            page_begin(c, html);
            if (!ok) {
                sends(c, "ap  error: need ssid (1..31 chars) and pw (8..31 chars)\n");
                page_end(c, html); http_close(c); continue;
            }
            sends(c, "ap ssid = "); sends_esc(c, v1);
            sends(c, "  ok, switching now\nconnect to it, then http://192.168.9.252:8080/ (reboot returns to the saved Wi-Fi)\n");
            page_end(c, html);
            http_close(c);
            fw_delay(500);
            ap_start(v1, v2);
            continue;
        } else if (prefix(req, "GET /stop")) {
            {
                long l = fw_irq_off();
                STOPREQ = STOPREQ | 1;
                fw_irq_on(l);
            }
            page_begin(c, html);
            sends(c, "stop = 1  ok (stream closes with the next frame)\n");
            page_end(c, html);
        } else if (prefix(req, "GET /wifi")) {
            if (qval(req, "ssid", v1, 33)) {
                char rb[64];
                if (!qparam(req, "pw", v2, 33)) v2[0] = 0;
                save_wifi(v1, v2);
                page_begin(c, html);
                sends(c, "wifi ssid = "); sends_esc(c, v1);
                zero(rb, 64);
                if (fw_wifi_load(rb) == 0) {
                    rb[31] = 0;
                    sends(c, streq(rb, v1) ? "  ok (read back from flash: " : "  error: flash holds a different ssid (");
                    sends_esc(c, rb); sends(c, ")\n");
                } else sends(c, "  error: could not read the saved record back\n");
                sends(c, "joining now; the camera leaves this network (find it on the new one)\n");
                page_end(c, html);
                http_close(c);
                fw_delay(500);
                host_apply();
                fw_wifi_join(v1, v2);
                continue;
            }
            page_begin(c, html); sends(c, "wifi  error: ssid missing (usage: /wifi?ssid=NAME&pw=PASS)\n"); page_end(c, html);
        } else if (prefix(req, "GET /set")) {
            lite_t *t = ST;
            u32 bits = 0;
            int has_flip = 0, has_night = 0, has_pf = 0, has_reg = 0, has_q = 0, any = 0, reg_r = 0, reg_v = 0;
            page_begin(c, html);
            if (!t) { sends(c, "set  error: not ready yet\n"); page_end(c, html); http_close(c); continue; }
            /* 1) validate + store */
            if (qval(req, "host", v1, 40)) {
                char rb[33];
                any = 1;
                { char *h; for (h = v1; *h; h++) if (*h >= 'A' && *h <= 'Z') *h = (char)(*h + 32); }   /* stored lowercase */
                sends(c, "host = "); sends_esc(c, v1);
                if (v1[0] && !host_valid(v1)) sends(c, "  error: use 1..24 of a-z 0-9 and '-' (not first or last)\n");
                else {
                    char *b;
                    host_save(v1);
                    b = host_apply();
                    if (v1[0] ? !(host_load(rb) && streq(rb, v1)) : host_load(rb)) sends(c, "  error: flash read-back differs\n");
                    else {
                        sends(c, v1[0] ? "  ok (read back from flash" : "  ok (default restored");
                        if (b) { sends(c, ", now "); sends_esc(c, b); }
                        sends(c, ")\n  the router sees it with the next DHCP request: /reboot to apply now\n");
                    }
                }
            }
            if (qval(req, "flip", v1, 8)) {
                int f; any = 1;
                if (!pnum(v1, 1, 5, &f)) { sends(c, "flip = "); sends_esc(c, v1); sends(c, "  error: 1 normal, 2 mirror, 3 upside-down, 4 rotated 180\n"); }
                else { t->flip = f == 5 ? 1 : f; bits |= D_FLIP; has_flip = 1; }   /* 5 = old alias of normal */
            }
            if (qval(req, "night", v1, 8)) {
                int nv; any = 1;
                if (!pnum(v1, -1, 1, &nv)) { sends(c, "night = "); sends_esc(c, v1); sends(c, "  error: use 0 (day), 1 (night) or -1 (auto: vendor schedule)\n"); }
                else { t->night = nv; if (nv < 0) t->auto_done = 0; bits |= D_NIGHT; has_night = 1; }
            }
            if (qval(req, "res", v1, 8)) {
                any = 1;
                if (streq(v1, "vga") || streq(v1, "1")) t->ppi = 1;
                else if (streq(v1, "qvga") || streq(v1, "0")) t->ppi = 0;
                else { sends(c, "res = "); sends_esc(c, v1); sends(c, "  error: use vga or qvga\n"); }
                if (streq(v1, "vga") || streq(v1, "1") || streq(v1, "qvga") || streq(v1, "0")) { bits |= D_PPIFPS; has_pf = 1; }
            }
            if (qval(req, "fps", v1, 8)) {
                int f; any = 1;
                if (!pnum(v1, 0, 2, &f)) { sends(c, "fps = "); sends_esc(c, v1); sends(c, "  error: preset must be 0, 1 or 2\n"); }
                else { t->fps = f; bits |= D_PPIFPS; has_pf = 1; }
            }
            if (qval(req, "reg", v1, 12)) {
                any = 1;
                int r, v;
                if (!qval(req, "val", v2, 12)) sends(c, "reg  error: val missing (/set?reg=0xAA&val=0xVV)\n");
                else if (!pnum(v1, 0, 0xff, &r) || !pnum(v2, 0, 0xff, &v))
                    sends(c, "reg  error: reg and val must be 0..255 (decimal or 0x hex), nothing was written\n");
                else if (r == 0xfe) {
                    /* Logical page only; never leave the physical sensor on page 1. */
                    if (v > 1) sends(c, "reg  error: GC0329 page must be 0 or 1, nothing was written\n");
                    else { t->cur_page = v; sends(c, "reg FE  ok (page selected for following reads/writes)\n"); }
                } else {
                    int i, ok = 1;
                    long l = fw_irq_off();
                    for (i = 0; i < t->nreg; i++)
                        if (t->rp[i] == t->cur_page && t->rr[i] == r) break;
                    if (i == t->nreg) { if (t->nreg < NREG) t->nreg++; else ok = 0; }
                    if (ok) { t->rp[i] = (unsigned char)t->cur_page; t->rr[i] = (unsigned char)r; t->rv[i] = (unsigned char)v; }
                    fw_irq_on(l);
                    if (!ok) { sends(c, "reg  error: register log full (32), reboot to clear\n"); }
                    else { bits |= D_REG; has_reg = 1; reg_r = r; reg_v = v; }
                }
            }
            if (qval(req, "q", v1, 10)) {
                any = 1;
                if (streq(v1, "low") || streq(v1, "mid") || streq(v1, "high") || streq(v1, "max") || streq(v1, "default")) {
                    set_quality(t, v1); t->wd_susp = 0; bits |= D_Q; has_q = 1;
                } else { sends(c, "q = "); sends_esc(c, v1); sends(c, "  error: use low, mid, high, max or default\n"); }
            }
            int kb1 = 0, kb2 = 0;
            if ((qval(req, "kbmin", v1, 8) && !pnum(v1, 0, 1024, &kb1)) || (qval(req, "kbmax", v2, 8) && !pnum(v2, 0, 1024, &kb2))) {
                any = 1; sends(c, "kbmin/kbmax  error: whole KB, 0..1024\n");
            } else if (qval(req, "kbmin", v1, 8) || qval(req, "kbmax", v2, 8)) {
                u32 cap = t->bufsize - 6 * 1024;
                u32 lo = qval(req, "kbmin", v1, 8) ? (u32)kb1 << 10 : (t->qmin ? t->qmin : 10240);
                u32 hi = qval(req, "kbmax", v2, 8) ? (u32)kb2 << 10 : (t->qmax ? t->qmax : 35840);
                any = 1;
                /* custom values go to the encoder as typed: warnings only, no clamping */
                if (hi < 1024) { sends(c, "kbmax 0 means 'default' internally, using 1 KB\n"); hi = 1024; }
                if (hi > cap) sends(c, "warning: kbmax is above the frame buffer, bigger frames get dropped\n");
                if (hi > KB_LIMIT) sends(c, "warning: above 40 KB the encoder may stall\n");
                if (lo > hi) sends(c, "warning: kbmin is above kbmax, the hardware behaviour is unknown\n");
                if (!t->wd_off && (hi > KB_LIMIT || lo > hi)) sends(c, "         (the watchdog falls back to the boot window after 5 s; /set?wd=0 turns it off)\n");
                t->qmin = lo; t->qmax = hi; t->wd_susp = 0; bits |= D_Q; has_q = 1;
            }
            if (qval(req, "wd", v1, 8)) {
                t->wd_off = (streq(v1, "off") || streq(v1, "0")) ? 1 : 0; any = 1;
                sends(c, "wd = "); sends(c, t->wd_off ? "off  ok (a stalled encoder stays stalled until reboot)\n" : "on  ok\n");
            }
            if (qval(req, "idle", v1, 8)) {
                int sec; any = 1;
                if (!pnum(v1, 0, 3600, &sec)) { sends(c, "idle = "); sends_esc(c, v1); sends(c, "  error: seconds, 0..3600\n"); }
                else {
                    t->idle_ms = sec * 1000;
                    sends(c, "idle = "); sendnum(c, sec);
                    sends(c, t->idle_ms ? " s  ok (sensor turns off without clients)\n" : "  ok (always on, on-demand off)\n");
                }
            }
            if (qval(req, "micgain", v1, 8)) {
                int v; any = 1;
                if (!pnum(v1, 0, 0x7C, &v) || (v & 0xF) > 12)
                    sends(c, "micgain  error: 0..0x7C, bits 4..6 coarse 0..7, bits 0..3 fine 0..12 (e.g. 0x3A)\n");
                else { t->mic_gain = v; sends(c, "micgain = "); sendhex2(c, v); sends(c, "  ok (applied with the next audio chunk)\n"); }
            }
            { int sec=0, sr=segment_query(req,&sec);
              if (sr) {
                any=1;
                if (sr<0) sends(c,"segment error: seconds, 60..600\n");
                else { t->segment_s=(u32)sec; sends(c,"segment = "); sendnum(c,sec); sends(c," s ok (next file; may rotate early for RAM)\n"); }
              }
            }
            if (qval(req, "micrate", v1, 8)) {
                int v, i, ok = 0; any = 1;
                if (pnum(v1, 8000, 48000, &v)) for (i = 0; i < 9; i++) if (MIC_RATES[i] == v) ok = 1;
                if (!ok) sends(c, "micrate  error: 8000 11025 12000 16000 22050 24000 32000 44100 48000\n");
                else if (recording() || t->rec_busy) sends(c,"micrate error: stop SD recording before changing rate\n");
                else {
                    t->mic_rate = v; sends(c, "micrate = "); sendnum(c, v);
                    sends(c, "  ok (an open /audio is closed: reconnect)\n");
                }
            }
            if (qval(req, "tslope", v1, 8)) {
                int v; any = 1;
                if (!pnum(v1, 1, 9999, &v)) { sends(c, "tslope  error: 1..9999 (0.0001 C per raw step, 693 = default)\n"); }
                else { t->tslope = v; sends(c, "tslope = "); sendnum(c, v); sends(c, "  ok\n"); }
            }
            if (qval(req, "toff", v1, 8)) {
                int v; any = 1;
                if (!pnum(v1, -999, 999, &v)) { sends(c, "toff  error: -999..999 (0.1 C, -340 = default)\n"); }
                else { t->toff = v; sends(c, "toff = "); sendnum(c, v); sends(c, "  ok\n"); }
            }
            if (qval(req, "save", v1, 8)) {
                sets_t st, rb;
                any = 1;
                if (streq(v1, "1")) {
                    zero(&st, sizeof(st));
                    st.flip = (signed char)t->flip; st.night = (signed char)t->night;
                    st.ppi = (unsigned char)t->ppi; st.fps = (unsigned char)t->fps; st.led = LEDMODE;
                    st.qmin = t->qmin; st.qmax = t->qmax; st.idle_ms = (u32)t->idle_ms | (t->segment_s==SEG_DEFAULT?0:t->segment_s<<22);
                    if (t->tslope != TSLOPE_DEF || t->toff != TOFF_DEF) { st.tslope = (short)t->tslope; st.toff = (short)t->toff; }
                    if (t->mic_gain >= 0) st.micgain = (unsigned char)(t->mic_gain + 1);
                    { int i; for (i = 1; i < 9; i++) if (MIC_RATES[i] == t->mic_rate) st.micrate = (unsigned char)(i + 1); }
                    sets_save(&st);
                    if (!sets_load(&rb) || rb.flip != st.flip || rb.qmax != st.qmax || rb.idle_ms != st.idle_ms ||
                        rb.tslope != st.tslope || rb.toff != st.toff || rb.micgain != st.micgain || rb.micrate != st.micrate)
                        sends(c, "save = 1  error: flash read-back differs\n");
                    else { sends(c, "save = 1  ok (read back from flash), used from the next boot on: "); send_sets(c, &rb); sends(c, "\n"); }
                } else if (streq(v1, "0")) {
                    sets_save(0);
                    sends(c, sets_load(&rb) ? "save = 0  error: still in flash\n" : "save = 0  ok, saved settings removed (firmware defaults from the next boot on)\n");
                } else sends(c, "save  error: use save=1 (store current settings) or save=0 (forget them)\n");
            }
            if (qval(req, "led", v1, 8)) {
                any = 1;
                if (streq(v1, "on") || streq(v1, "1")) LEDMODE = 0;
                else if (streq(v1, "off") || streq(v1, "0")) LEDMODE = 1;
                else if (streq(v1, "dim")) LEDMODE = 2;
                else { sends(c, "led = "); sends_esc(c, v1); sends(c, "  error: on, off or dim\n"); v1[0] = 0; }
                if (v1[0]) {
                    if (LEDMODE != 2) fw_gpio_cfg(2, 0);    /* leaving dim: pin back to a normal output */
                    sends(c, "led = "); sends(c, LEDMODE == 2 ? "dim" : LEDMODE ? "off" : "on"); sends(c, "  ok\n");
                }
            }
            if (qval(req, "ntp", v1, 8)) {
                long l3 = fw_irq_off(); FLAGS = FLAGS & 1; fw_irq_on(l3); any = 1;
                sends(c, "ntp = resync  ok (queued, runs within ~1 s while Wi-Fi is up)\n");
            }
            if (qval(req, "log", v1, 8)) {
                int lv; any = 1;
                if (!pnum(v1, -1, 6, &lv)) { sends(c, "log = "); sends_esc(c, v1); sends(c, "  error: -1 (silent) .. 6\n"); }
                else { LOGLEVEL = lv; sends(c, "log = "); sendnum(c, LOGLEVEL); sends(c, "  ok (read back)\n"); }
            }
            /* 2) let the capture thread apply, then report with read-backs */
            if (bits) {
                long l = fw_irq_off(); t->dirty |= bits; fw_irq_on(l);
                http_flush(c);
                int applied = wait_applied(t, bits);
                const char *st = applied ? "  ok (applied)" :
                                 (!t->active ? "  ok (stored; camera idle, applied when it wakes)" :
                                  (fw_tick() - t->last_frame > 1500 ?
                                   "  error: no frames from the encoder, not applied yet (the watchdog steps in at 5 s, then it applies)" :
                                   "  error: not applied within 1.5 s"));
                if (has_flip) { static const char *const fn[] = { "normal", "mirror", "upside-down", "rotated 180" };
                    sends(c, "flip = "); sendnum(c, t->flip); sends(c, " ("); sends(c, fn[t->flip - 1]); sends(c, ")"); sends(c, st); sends(c, "\n"); }
                if (has_night) { sends(c, "night = "); sendnum(c, t->night); sends(c, st); sends(c, t->night < 0 ? "  [auto: follows the vendor day/night schedule]\n" : "\n"); }
                if (has_pf) {
                    sends(c, "res = "); sends(c, t->ppi ? "vga" : "qvga"); sends(c, ", fps preset = "); sendnum(c, t->fps);
                    if (applied && t->ppifps_res) sends(c, "  error: sensor not in the driver's res/fps table, nothing changed\n");
                    else { sends(c, st); sends(c, "\n"); }
                }
                if (has_q) {
                    sends(c, "jpeg window = ");
                    if (t->qmax) { sendnum(c, t->qmin >> 10); sends(c, ".."); sendnum(c, t->qmax >> 10); sends(c, " KB"); }
                    else sends(c, "default");
                    sends(c, st);
                    if (applied) {
                        sends(c, "  [encoder registers now "); sendnum(c, JPEG_TMIN >> 10); sends(c, ".."); sendnum(c, JPEG_TMAX >> 10);
                        sends(c, " KB]");
                    }
                    sends(c, "\n");
                }
                if (has_reg) {
                    sends(c, "reg "); sendhex2(c, reg_r); sends(c, " (page "); sendnum(c, t->cur_page); sends(c, ") = "); sendhex2(c, reg_v);
                    if (!applied) { sends(c, st); sends(c, "\n"); }
                    else if (t->reg_fail) {
                        int i, kept = 0;
                        for (i = 0; i < t->nreg; i++) if (t->rp[i] == t->cur_page && t->rr[i] == reg_r) kept = 1;
                        sends(c, kept ? "  ok, but " : "  error: I2C write failed, not stored for replay");
                        if (kept) { sendnum(c, t->reg_fail); sends(c, " older stored write(s) failed and were removed"); }
                        sends(c, "\n");
                    }
                    else if ((http_flush(c), !req_read(t, ((u32)t->cur_page << 8) | (u32)reg_r))) sends(c, "  ok (applied, read-back timed out)\n");
                    else if (t->rd_val < 0) sends(c, "  ok (applied, I2C read-back failed)\n");
                    else {
                        sends(c, "  ok, read back "); sendhex2(c, t->rd_val);
                        sends(c, t->rd_val == reg_v ? "\n" : "  (differs: the sensor changes this register itself, e.g. auto exposure)\n");
                    }
                }
            }
            if (!any) { if (html) sends(c, "no known parameter, see the camera page\n"); else sends(c, HELP); }
            page_end(c, html);
        } else if (prefix(req, "GET /net")) {
            lite_t *t = ST;
            char v[8];
            int rs = qval(req, "reset", v, 8) && t;
            if (rs) { t->rs_n = 0; t->rs_sum = 0; }
            if (qval(req, "scan", v, 8)) net_scan(c, html);
            else if (!html || qval(req, "raw", v, 8)) net_raw(c, t, rs ? "reset ok" : 0);   /* curl: the values */
            else { page_begin(c, html); sends(c, NET_HTML); page_end(c, html); }
        } else if (prefix(req, "GET /temp")) {
            temp_page(c, html);
        } else if (prefix(req, "GET /files")) {
            files_page(c, html);
        } else if (prefix(req, "GET /dl")) {
            char *pb = (char *)fw_malloc(PATHMAX);
            if (pb && qparam(req, "f", pb, PATHMAX)) download(c, pb);
            else sends(c, "HTTP/1.0 400 Bad Request\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\nerror: need f=/sd/...\n");
            if (pb) fw_free(pb);
        } else if (prefix(req, "GET /rm")) {
            char *pb = (char *)fw_malloc(PATHMAX);
            if (pb) { delete_page(c, html, req, pb); fw_free(pb); }
            else { page_begin(c, html); sends(c, "delete  error: out of memory\n"); page_end(c, html); }
        } else if (prefix(req, "GET /get")) {
            lite_t *t = ST;
            page_begin(c, html);
            int page = t ? t->cur_page : 0, r;
            if (!t) sends(c, "get  error: not ready yet\n");
            else if (qval(req, "page", v2, 8) && !pnum(v2, 0, 0xff, &page)) sends(c, "get  error: page must be 0..255\n");
            else if (page>1) sends(c, "get  error: GC0329 read page must be 0..1\n");
            else if (qparam(req, "dump", v1, 8)) {
                sends(c, "dump  error: disabled; use single register reads\n");
            } else if (qval(req, "reg", v1, 12) && !pnum(v1, 0, 0xff, &r)) {
                sends(c, "get  error: reg must be 0..255 (decimal or 0x hex)\n");
            } else if (qval(req, "reg", v1, 12)) {
                sends(c, "reg "); sendhex2(c, r); sends(c, " (page "); sendnum(c, page); sends(c, ") = ");
                http_flush(c);
                if (!req_read(t, ((u32)page << 8) | (u32)r)) sends(c, "error: I2C request busy or no answer within 5 s\n");
                else if (t->rd_val < 0) sends(c, "error: I2C read failed; try again\n");
                else { sendhex2(c, t->rd_val); sends(c, " ("); sendnum(c, t->rd_val); sends(c, ")  ok\n"); }
            } else sends(c, "get  error: use /get?reg=0xAA[&page=0|1]\n");
            page_end(c, html);
        } else if (prefix(req, "GET /status")) {
            status(c, 0);
        } else {
            status(c, html);
        }
        http_close(c);
    }
}

/* Replaces the two boot-time "bl 0x7C5E8" (STA join) calls in app main (0x7C856, 0x7C9C6):
   set our hostname before the first DHCP DISCOVER, then join as before. The saved LED mode is
   taken here too: this runs before lite_init, so the connect blink at boot was still full bright
   in dim mode (v7.25 test). */
__attribute__((used, section(".text.bjoin"))) int lite_bootjoin(const char *ssid, const char *pw)
{
    sets_t st;
    if (sets_load(&st)) LEDMODE = st.led > 2 ? 0 : st.led;
    host_apply();
    return fw_wifi_join(ssid, pw);
}

/* Replaces "bl rt_wlan_connect" at 0xE7EC2 in the msh "wifi" command:
   join as before, and if the request was accepted, save ssid/pw to flash
   (same record the app's WifiSet uses, so the camera rejoins after reboot). */
__attribute__((used, section(".text.join"))) int lite_join(void *dev, void *info, const char *pw)
{
    int r;
    host_apply();
    r = fw_wlan_connect(dev, info, pw);
    if (r == 0 && info) {
        const char *ssid = *(const char **)((char *)info + 8);
        if (ssid && ssid[0]) save_wifi(ssid, pw);
    }
    return r;
}

/* ---------------- camera control: runs only in the capture thread ---------------- */
static void apply_quality(lite_t *t)
{
    if (t->qmax && !t->wd_susp) { JPEG_TMAX = t->qmax; JPEG_TMIN = t->qmin; }
    else quality_boot(t);
}

#define fw_cam_regw   ((int (*)(int, int))0xC3B35)        /* same as fw_cam_reg, returns 0 = ok            */

/* Native I2C1 driver context (0x8be70/0x8bf0c, ISR 0x8bff0).
   Its buffer pointer was left dangling after both transfer tails. Use that
   existing word as ownership marker; no allocated mutex or extra thread.
   Native init zeros all 12 bytes before installing the interrupt. */
#define I2C1_CTRL (*(volatile u32 *)0x802300)
#define I2C1_XFER ((volatile unsigned char *)0x40aa18)
#define I2C1_PTR  (*(volatile u32 *)0x40aa1c)
#define I2C1_LEFT (*(volatile unsigned short *)0x40aa1a)
#define I2C1_DONE I2C1_XFER[10]
#define I2C1_ERR  I2C1_XFER[11]
#define I2C1_SI   (1u<<16)
#define native_i2c1_read ((int (*)(void *,int,void *))0x8bf0d)
#define native_i2c1_write ((int (*)(const void *,int,void *))0x8be71)
#define native_i2c1_irq ((void (*)(void))0x8bff1)

static int i2c1_claim(const void *p)
{
    u32 start=fw_tick();
    for (;;) {
        long l=fw_irq_off();
        if (!I2C1_PTR) { I2C1_XFER[0]=2; I2C1_DONE=0; I2C1_PTR=(u32)p; fw_irq_on(l); return 1; }
        fw_irq_on(l);
        if (fw_tick()-start>=40) return 0;
        fw_delay(1);
    }
}

/* Replaces driver table callbacks. Copy the operation (slave, register) before
   waiting; vendor callers normally share a mutable two-byte op descriptor. */
__attribute__((used)) int lite_i2c1_read(void *buf,int n,void *op)
{
    if (!buf || !op || n<=0 || n>65535) return 1;
    unsigned char a[2];
    long l=fw_irq_off(); a[0]=((unsigned char *)op)[0]; a[1]=((unsigned char *)op)[1]; fw_irq_on(l);
    if (!i2c1_claim(buf)) { if (n==1) *(unsigned char *)buf=0; return 1; }
    int r=native_i2c1_read(buf,n,a);
    if (r && n==1) *(unsigned char *)buf=0; /* vendor probe ignores return code */
    return r;
}
__attribute__((used)) int lite_i2c1_write(const void *buf,int n,void *op)
{
    if (!buf || !op || n<=0 || n>65535) return 1;
    unsigned char a[2];
    long l=fw_irq_off(); a[0]=((unsigned char *)op)[0]; a[1]=((unsigned char *)op)[1]; fw_irq_on(l);
    if (!i2c1_claim(buf)) return n;
    return native_i2c1_write(buf,n,a);
}

/* Both original tails cleared DONE before returning but did not cancel a
   timed-out transaction. The read returned ERR (initialized 0) even on
   timeout. Check completion BEFORE clearing it, detach the pointer under
   IRQ lock; on timeout disable the controller (same enable bit as native
   close), clear START/STOP/SI. Preserve clock configuration. Native next
   transfer re-enables it. Normal completed transfers do not touch MMIO. */
__attribute__((used)) int lite_i2c1_finish(int read)
{
    long l=fw_irq_off();
    int done=I2C1_DONE, left=I2C1_LEFT, err=read?I2C1_ERR:0;
    if (!done) I2C1_CTRL &= ~(I2C1_SI|7u);
    I2C1_PTR=0;
    I2C1_DONE=0;
    fw_irq_on(l);
    return read?(!done || left || err):(left?left:!done);
}

/* A late interrupt must not dereference a caller's old stack buffer.
   SI is cleared exactly as in the original handler. */
__attribute__((used)) void lite_i2c1_irq(void)
{
    if (I2C1_PTR && I2C1_XFER[0]<=1 && !I2C1_DONE) native_i2c1_irq();
    else if (I2C1_CTRL&I2C1_SI) I2C1_CTRL &= ~I2C1_SI;
}

/* Debug access uses a private operation descriptor. Bound retries and give
   STOP a millisecond to settle before the following SCCB transaction. */
static int sensor_read(int reg)
{
    unsigned char v=0, op[2]={CAM_I2C_OP[0],(unsigned char)reg};
    for (int i=0;i<2;i++) {
        int r=fw_i2c_read(CAM_I2C_H,&v,1,op);
        fw_delay(1);
        if (!r) return v;
    }
    return -1;
}

static int sensor_page(int page)
{
    unsigned char v=(unsigned char)page, op[2]={CAM_I2C_OP[0],0xfe};
    int r=fw_i2c_write(CAM_I2C_H,&v,1,op);
    fw_delay(1);
    return r;
}

/* Only failed replay writes request a pipeline restart. Debug reads return
   an error without reopening the camera; encoder stall recovery is separate. */
static void bus_trouble(lite_t *t)
{
    if (t->since_wake > 30) t->bus_reset = 1;
}

/* Replays /set?reg writes. An entry whose write fails is removed: replaying a failing write on
   every sensor change flooded the bus with 22-retry timeouts (v7.19 test, once a watchdog reset). */
static void apply_regs(lite_t *t)
{
    int i, j, last = -1, fail = 0;
    for (i = 0; i < t->nreg; ) {
        int bad = 0;
        if (t->rp[i] != last) { last = t->rp[i]; if (fw_cam_regw(0xfe, last)) { bad = 1; last = -1; } }
        if (!bad && fw_cam_regw(t->rr[i], t->rv[i])) bad = 1;
        if (!bad) { i++; continue; }
        {
            long l = fw_irq_off();
            for (j = i; j + 1 < t->nreg; j++) { t->rp[j] = t->rp[j + 1]; t->rr[j] = t->rr[j + 1]; t->rv[j] = t->rv[j + 1]; }
            t->nreg--;
            fw_irq_on(l);
        }
        fail++;
    }
    if (last != 0) fw_cam_regw(0xfe, 0); /* vendor operations expect physical page 0 */
    t->reg_fail = fail;
    t->reg_dropped += (u32)fail;
    if (fail) bus_trouble(t);
}

/* service a /get request (runs in the capture thread, camera active) */
static __attribute__((noinline)) void do_read(lite_t *t)
{
    u32 cmd=t->rd_cmd;
    int page=(cmd>>8)&0xff;
    /* Reject the retired bulk-read command even if HTTP validation is bypassed. */
    if (page>1 || (cmd&RD_DUMP)) {
        t->rd_val=-1;
        t->rd_cmd=0;
        return;
    }
    fw_delay(1);                                   /* settle prior vendor transaction */
    int bad=sensor_page(page);
    t->rd_val=bad?-1:sensor_read(cmd&0xff);
    if (page && sensor_page(0)) t->rd_val=-1;
    /* A failed debug read must not stop/reinitialize a working video stream.
       The existing encoder watchdog still handles an actual frame stall. */
    t->rd_cmd=0;
}

/* resolution + exposure preset. GC0329 ('c'): preset 0 = AEC levels 0x0A3C, 1 = 0x051E (boot default,
   0x7D928 calls 0xC43F4(1, 1)), 2 = our "fast" preset: the sensor init table's own levels
   0x02A0/0x0300/0x03C0/0x0540 (page 1 regs 0x2B..0x32), ~10 fps indoors but darker in dim light.
   0xC43F4 skips the fps part for presets >= 3, so 2 is passed as 3 and written here. */
static const unsigned char FAST_AEC[8] = { 0x02, 0xA0, 0x03, 0x00, 0x03, 0xC0, 0x05, 0x40 };
static int cam_ppifps(lite_t *t)
{
    int r, i;
    if (t->fps == 2 && SENSOR_TYPE == 'c') {
        r = fw_cam_ppifps(t->ppi, 3);
        fw_cam_regw(0xFE, 1);
        for (i = 0; i < 8; i++) if (fw_cam_regw(0x2B + i, FAST_AEC[i])) r = 2;
        fw_cam_regw(0xFE, 0);
        return r;
    }
    return fw_cam_ppifps(t->ppi, t->fps);
}

/* The vendor modes 2..4 toggle, so a mode applied twice undoes itself. Reset to the boot default
   first (mode 1), then apply the wanted mode once: the result is absolute and safe to repeat
   (live clicks, boot, every wake). 1 or 5 = normal, 2 = mirror, 3 = upside-down, 4 = 180 deg. */
static void cam_flip(int f)
{
    fw_cam_flip(1);
    if (f >= 2 && f <= 4) fw_cam_flip(f);
}

static void apply_dirty(lite_t *t, u32 d)
{
    if (d & D_PPIFPS) t->ppifps_res = cam_ppifps(t);
    if ((d & D_FLIP) && t->flip >= 0) cam_flip(t->flip);
    if (d & D_NIGHT) {                          /* own setting wins, else the vendor's day/night schedule */
        int m = t->night >= 0 ? t->night : t->auto_done - 1;
        if (m >= 0) fw_cam_night(m);
    }
    if (d & D_REG) apply_regs(t);
    if (d & D_PPIFPS) apply_quality(t);        /* ppi change re-programs the encoder */
    if (d & D_Q) apply_quality(t);             /* q=default -> boot window (quality_boot) */
}

static int needed(lite_t *t)
{
    u32 r = (u32)STOPREQ;
    return t->stream || PEND || (r & SNAP_MASK) || (r & REC_BIT) || AVI_H || t->idle_ms == 0 || t->tl_s ||
           (t->rd_cmd & RD_PEND) || t->chip_id == -2;
}

/* Called at the end of lite_frame. Stops the sensor after idle_ms without clients and
   sleeps right here (so the capture loop cannot spin on a closed video buffer), then
   restarts it the same way the firmware does at boot and re-applies all settings. */
static void idle_check(lite_t *t)
{
    u32 now = fw_tick();
    if (needed(t)) { t->last_need = now; return; }
    if (now - t->last_need < (u32)t->idle_ms) return;
    while (t->mb_len) fw_delay(5);               /* sender still owns a buffer */
    fw_cam_prestop();
    fw_cam_close();
    t->active = 0;
    while (!needed(t)) fw_delay(30);
    fw_cam_open();
    fw_delay(10);
    cam_ppifps(t);
    apply_dirty(t, D_FLIP | D_NIGHT | D_REG | D_Q);
    t->since_wake = 0;
    t->bus_reset = 0;                            /* a wake is the same restart */
    t->last_frame = fw_tick();
    t->active = 1;
    t->last_need = fw_tick();
}

/* ---------------- sender thread: owns the stream socket ---------------- */
static void sender(void *unused)
{
    (void)unused;
    for (;;) {
        lite_t *t = ST;
        long l = fw_irq_off();
        int p = PEND, stop = STOPREQ & 1;
        PEND = 0;
        STOPREQ = STOPREQ & ~1;
        fw_irq_on(l);
        if (stop && t->stream) { fw_close(t->stream - 1); t->stream = 0; }
        if (p) { if (t->stream) fw_close(t->stream - 1); t->stream = p; }
        int len = t->mb_len;
        if (!len) { fw_delay(3); continue; }
        if (t->stream) {
            int fd = t->stream - 1;
            char h[88], *o = h;
            const char *a = "\r\n--frame\r\nContent-Type: image/jpeg\r\nContent-Length: ";   /* CRLF ends the previous part */
            while (*a) *o++ = *a++;
            o = utoa_(o, (u32)len);
            *o++ = '\r'; *o++ = '\n'; *o++ = '\r'; *o++ = '\n';
            if (send_counted(fd,h,(int)(o-h),&t->tx_bytes) < 0 || send_counted(fd,(const void *)t->mb_buf,len,&t->tx_bytes) < 0) {
                fw_close(fd);
                t->stream = 0;
            } else { t->frames_sent++; }
        }
        t->mb_len = 0;                              /* buffer back to the capture thread */
    }
}

/* ---------------- LED + fps thread ---------------- */
static void ledfps(void *unused)
{
    u32 t0 = fw_tick(), c0 = 0, s0 = 0, a0 = t0, ac0 = 0, b0 = 0, audio0 = 0;
    (void)unused;
    for (;;) {
        lite_t *t = ST;
        u32 now = fw_tick();
        if (now - t0 >= 1000) {
            u32 dt = now - t0, c = t->frames_cap, s2 = t->frames_sent;
            t->fps_cap10 = udivmod((c - c0) * 10000u, dt, 0);
            t->fps_sent10 = udivmod((s2 - s0) * 10000u, dt, 0);
            t0 = now; c0 = c; s0 = s2;
            update_rates(t,&b0,&audio0,dt);
        }
        /* AVI frame rate: the recorder hands AVI_FPS (fixed 10) to gwavi_open, but the camera
           delivers ~7 fps, so files played 40% too fast and the sound drifted. Measure over 10 s
           and round; each new file (one per minute) gets the current value. */
        if (now - a0 >= 10000) {
            u32 c = t->frames_cap, f10 = udivmod((c - ac0) * 10000u, now - a0, 0);
            if (t->active && f10 >= 10) {
                u32 f = udivmod(f10 + 5, 10, 0);
                AVI_FPS = (int)(f > 30 ? 30 : f);   /* gwavi_open needs a whole number != 0 */
                t->fps100 = udivmod((c - ac0) * 100000u, now - a0, 0);
            }
            a0 = now; ac0 = c;
        }
        /* Encoder watchdog. The HW rate control stalls (no more frames) when the window can't be
           met by the scene; the capture thread then waits forever in 0xC5D90. Tests (v7.4):
           lowering only the minimum and restarting did not help, writing the boot window
           recovered within ~2 s without a restart. So:
           5 s without a frame: suspend the user's window, boot window into the encoder;
           15 s: wake the capture thread via the vbuf semaphore and restart the camera. */
        if (t->active && !t->kick && !t->wd_off) {
            u32 gap = now - t->last_frame;
            if (gap > WD_DEFAULT_MS && t->wd_stage == 0) {
                t->wd_stage = 1;
                t->wd_jams++;
                if (t->qmax) t->wd_susp = 1;
                quality_boot(t);
            } else if (gap > WD_RESTART_MS && t->wd_stage == 1) {
                u32 vb;
                long l = fw_irq_off();
                vb = VBUF;
                if (vb && *(volatile u32 *)(vb + 4)) {                     /* reader is waiting */
                    t->wd_stage = 2;
                    t->kick = 1;
                    fw_irq_on(l);
                    fw_sem_give(vb);
                } else fw_irq_on(l);
            } else if (gap > 2 * WD_RESTART_MS && t->wd_stage == 2) {
                t->wd_stage = 1;                                           /* try again */
            }
        }
        if (STOPREQ & LONG_BIT) {                   /* long press while recording: close the file */
            int w;
            long l = fw_irq_off(); t->power_busy=1; t->tl_s=0; STOPREQ = STOPREQ & ~LONG_BIT; fw_irq_on(l);
            for (w = 0; w < 30 && (AVI_H || t->tl_busy); w++) fw_delay(100);   /* capture thread closes it */
            if (t->tl_busy) { t->power_busy=0; continue; } /* never cut an unfinished JPEG write */
            sd_flush();                                /* end the open SD write transfer */
            j_event(&t->journal,J_BUTTON,fw_time(0),FLAGS&2);
            fw_btn_long(t->long_btn);                  /* then the original power-off logic */
            t->power_busy=0;
        }
        if (STOPREQ & RESCUE_BIT) {                 /* back-button double click */
            long l = fw_irq_off(); STOPREQ = STOPREQ & ~RESCUE_BIT; fw_irq_on(l);
            if (!TEMPAP) {
                const char *ss = (const char *)RESCUE_SSID, *pp = (const char *)RESCUE_PW;
                if (!ss[0]) ss = "litecam-rescue";
                if (slen(pp) < 8) pp = "12345678";
                ap_start(ss, pp);
            }
        }
        fw_delay(100);
    }
}

/* Replaces "bl 0x7D688" (frame-buffer alloc) at 0x7D6F0 in the capture thread. */
__attribute__((used, section(".text.init"))) void lite_init(void)
{
    static const u32 sizes[3] = { 0x10000, 0xC000, 0x8C00 };
    lite_t *t;
    int i;
    u32 boot_raw = 0, boot_tick = 0, boot_n = 0, boot_start = fw_tick();
    /* Capture thread entry: native driver/RTOS are up; before Lite buffers/server.
       Average five valid readings where possible; release the ADC between reads.
       Avoid starting another measurement after the one-second window; an ongoing
       native conversion can still take its existing 1000 ms timeout. */
    for (i = 0; i < 5; i++) {
        u32 raw;
        if (i) {
            if (fw_tick() - boot_start >= 900u) break;
            fw_delay(100);
            if (fw_tick() - boot_start >= 1000u) break;
        }
        if (lite_temp_read(&raw)) break;
        if (raw > 0 && raw < 4096) {
            boot_raw += raw; boot_n++; boot_tick = fw_tick();
        }
    }
    if (boot_n) boot_raw = udivmod(boot_raw + (boot_n >> 1), boot_n, 0);
    fw_bufalloc();                                  /* original 35 KB buffer -> BUF_GLOBAL */
    { long l = fw_irq_off(); PEND = 0; STOPREQ &= ADC_BUSY_BIT; FLAGS = 0; fw_irq_on(l); }
    t = (lite_t *)fw_malloc(sizeof(lite_t));
    if (!t) return;                                 /* no state: hooks fall back to doing nothing */
    zero(t, sizeof(lite_t));
    t->boot_temp_raw = boot_raw; t->boot_temp_tick = boot_tick; t->boot_temp_n = boot_n;
    t->flip = -1; t->night = -1; t->ppi = 1; t->fps = 1; t->idle_ms = 0; t->chip_id = -2; t->qstep = -1; t->qguard = 3;
    t->mic_gain = -1; t->mic_gain_done = -1; t->mic_rate = 8000; t->mic_rate_cur = 8000;
    t->tslope = TSLOPE_DEF; t->toff = TOFF_DEF; t->segment_s=SEG_DEFAULT;
    {
        sets_t st;                                  /* saved settings: applied on the first frame */
        if (sets_load(&st)) {
            t->flip = st.flip; t->night = st.night; t->ppi = st.ppi; t->fps = st.fps;
            t->qmin = st.qmin; t->qmax = st.qmax; t->idle_ms = sets_idle(&st); t->segment_s=sets_segment(&st); LEDMODE = st.led > 2 ? 0 : st.led;
            if (st.tslope) { t->tslope = st.tslope; t->toff = st.toff; }
            if (st.micgain && st.micgain <= 0x7D) t->mic_gain = st.micgain - 1;
            if (st.micrate >= 2 && st.micrate <= 9) t->mic_rate = MIC_RATES[st.micrate - 1];
            t->dirty = (st.flip >= 0 ? D_FLIP : 0) | (st.night >= 0 ? D_NIGHT : 0) |
                       ((st.ppi != 1 || st.fps != 1) ? D_PPIFPS : 0) | (st.qmax ? D_Q : 0);
        }
    }
    t->last_frame = fw_tick();
    t->active = 1;
    t->buf[0] = BUF_GLOBAL; t->bufsize = 0x8C00; t->nbuf = 1;
    for (i = 0; i < 3; i++) {                       /* biggest pair that leaves >= 48 KB free */
        u32 sz = sizes[i];
        if (sz == 0x8C00) {
            if (HEAP_AVAIL < sz + 48 * 1024) break;
            t->buf[1] = (unsigned char *)fw_hmalloc(sz);
            if (t->buf[1]) t->nbuf = 2;
            break;
        }
        if (HEAP_AVAIL + 0x8C00 < 2 * sz + 48 * 1024) continue;
        unsigned char *a = (unsigned char *)fw_hmalloc(sz);
        unsigned char *b = a ? (unsigned char *)fw_hmalloc(sz) : 0;
        if (a && b) {
            fw_hfree(t->buf[0]);
            t->buf[0] = a; t->buf[1] = b; t->bufsize = sz; t->nbuf = 2;
            BUF_GLOBAL = a;
            break;
        }
        if (a) fw_hfree(a);
    }
    t->idx = 0;
    t->last_need = fw_tick();
    ST = t;
    void *th = fw_thread_create("mjhttp", server, 0, 0x2800, 6, 10);
    if (th) fw_thread_startup(th);
    th = fw_thread_create("mjsend", sender, 0, 0x800, 6, 10);
    if (th) fw_thread_startup(th);
    th = fw_thread_create("mjled", ledfps, 0, 0x600, 9, 10);
    if (th) fw_thread_startup(th);
}

/* Replaces "bl video_buffer_read(buf, 0x8C00)" at 0x7D786: same call with our buffer size. */
__attribute__((used, section(".text.getf"))) int lite_getframe(void *buf, int maxlen)
{
    lite_t *t = ST;
    for (;;) {
        int cap = t ? (int)t->bufsize : maxlen;
        int n = fw_getframe(buf, cap);
        if (!t || (!t->kick && !t->bus_reset)) {
            /* The native encoder writes resolution into unitless JFIF density.
               JFIF APP0 immediately follows SOI. Set square pixels before any
               reader sees this private capture buffer. No length change. */
            unsigned char *b = (unsigned char *)buf;
            if (n >= 20 && n <= cap && b[0] == 0xff && b[1] == 0xd8 &&
                b[2] == 0xff && b[3] == 0xe0 &&
                b[6] == 'J' && b[7] == 'F' && b[8] == 'I' && b[9] == 'F' &&
                b[10] == 0 && b[13] == 0) {
                unsigned int app0 = ((unsigned int)b[4] << 8) | b[5];
                if (app0 >= 16 && app0 <= (unsigned int)(n - 4)) {
                    b[14] = b[16] = 0;
                    b[15] = b[17] = 1;
                }
            }
            return n;
        }
        /* Watchdog woke us out of the (otherwise endless) wait: the encoder stopped delivering.
           Same restart as an idle wake; ddev_open re-runs ejpeg_open, which resets the encoder.
           Also used after a failed sensor access (bus_reset): the restart reopens the I2C driver (cannot guarantee physical bus recovery);
           the frame just read is dropped. */
        while (t->mb_len) fw_delay(5);
        fw_cam_prestop();
        fw_cam_close();
        fw_delay(50);
        fw_cam_open();
        fw_delay(10);
        cam_ppifps(t);
        apply_dirty(t, D_FLIP | D_NIGHT | D_REG | D_Q);
        t->since_wake = 0;
        t->last_frame = fw_tick();
        if (t->kick) t->wd_restarts++; else t->bus_resets++;
        t->kick = 0;
        t->bus_reset = 0;
    }
}

/* Gray-frame guard. Measured by the user on cam1: the HW rate control has a step s (0..31, the
   quant table is ~s/16 x standard, so s = first luma value after FF DB) and moves it by 1 after
   each frame: finer if the frame was under kbmin, coarser if over kbmax. At s = 0 the table rounds
   to 0 and the frame decodes as flat gray; it stays there while that frame fits the window. This
   happens in the dark when the scene can't reach kbmin even at s = 1. So: at s <= qguard, kbmin is
   0 (a frame can't be "too small", s can't reach 0); at s = 0, kbmax is 1 KB until s is back up;
   above that the normal window. Registers are only written when they differ.
   qguard starts at 3: the hook sees a frame after the HW has already stepped on it. Measured with
   v7.23 on cam1 and cam2 (start 2): exactly 2 gray frames once per boot, then the self-raise to 3,
   then clean, so the HW is 2 frames ahead of the hook. (v7.22 used 1: looped 2,1,0,0,1,2.) If a
   frame still comes out gray right after the guard was holding, raise the limit by one (max 5). */
static void q_guard(lite_t *t, const unsigned char *b, int len)
{
    int i, st = -1, prev = t->qstep;
    u32 lo, hi;
    for (i = 0; i + 5 < len && i < 256; i++)
        if (b[i] == 0xFF && b[i + 1] == 0xDB) { st = b[i + 5]; break; }
    t->qstep = st;
    if (st < 0) return;
    if (st == 0) {
        t->gray_frames++;
        if (prev >= 1 && prev <= t->qguard && t->qguard < 5) t->qguard++;   /* guard was too late */
    }
    if (t->qmax && !t->wd_susp) { lo = t->qmin; hi = t->qmax; }
    else { lo = t->def_min ? t->def_min : 0x2800; hi = t->def_max ? t->def_max : 0x6400; }
    if (st == 0) { lo = 0; hi = 1024; }
    else if (st <= t->qguard) lo = 0;
    if (JPEG_TMIN != lo) JPEG_TMIN = lo;
    if (JPEG_TMAX != hi) JPEG_TMAX = hi;
}

/* Replaces "bl 0x7D510" at 0x7D8B0: called once per captured JPEG frame (buf = BUF_GLOBAL). */
/* Capture-thread owner; separate for ABI regression testing. */
static __attribute__((noinline)) void avi_record_frame(lite_t *t,const void *buf,int len,u32 req) {
        /* Only the recorder owners take this lock; streaming stays outside. */
        if ((req & REC_BIT) || AVI_H) {
            avi_lock(t);
            int was_open=AVI_H!=0;
            if (was_open) {
                volatile u32 *g=(volatile u32 *)AVI_H;
                u32 now=fw_tick(), old=AVI_T0;
                if ((req&REC_BIT) && now-old<t->avi_file_segment_s*1000u) avi_try_grow(t,g);
                int early=avi_near_limit(g);
                int force=!(req&REC_BIT) || early || now-old>=t->avi_file_segment_s*1000u;
                avi_rate(t);                         /* uses original file time */
                if (force) AVI_T0=now-601000u;        /* vendor threshold now 600000 ms */
                fw_frame_out(buf,len);
                if (AVI_H && force) AVI_T0=old;
                if (!AVI_H) {
                    if (early && now-old<t->avi_file_segment_s*1000u) t->avi_short_segments++;
                    if (req&REC_BIT) REC_THR=0;        /* try open on immediately following frame */
                }
            } else if ((req & REC_BIT) && t->mic_rate==t->mic_rate_cur) {
                fw_frame_out(buf,len);
            }
            if (was_open && !AVI_H) t->rec_flush_failed=!sd_flush();
            avi_unlock(t);
        }
}

__attribute__((used, section(".text.hook"))) void lite_frame(const unsigned char *buf, int len)
{
    lite_t *t = ST;
    if (!t) return;
    t->frames_cap++;
    t->since_wake++;
    t->last_frame = fw_tick();
    t->wd_stage = 0;
    if (!t->def_max) { t->def_max = JPEG_TMAX; t->def_min = JPEG_TMIN; }   /* before any /set is applied */
    long l = fw_irq_off();
    u32 req = (u32)STOPREQ;
    u32 snap_epoch=t->auth_epoch;
    t->rec_busy = (req & REC_BIT) || AVI_H;
    u32 d = t->dirty;
    t->dirty = 0;
    if ((req & SNAP_MASK) && t->since_wake > 30)    /* skip ~4 s after a wake so exposure settles */
        STOPREQ = STOPREQ & ~SNAP_MASK;
    else
        req &= ~SNAP_MASK;
    fw_irq_on(l);
    if (t->night < 0 && t->auto_night != t->auto_done) { t->auto_done = t->auto_night; d |= D_NIGHT; }
    if (d) apply_dirty(t, d);
    if (len > 0) q_guard(t, buf, len);
    if (t->since_wake > 2) {
        if (t->rd_cmd & RD_PEND) do_read(t);
        if (t->chip_id == -2) {                       /* once after boot: sensor id (page 0, reg 0) */
            fw_delay(1);
            t->chip_id = sensor_page(0)?-1:sensor_read(0);
        }
    }
    if (len > 0 && (req & SNAP_MASK)) {             /* one-shot snapshot */
        int fd = ((req & SNAP_MASK) >> 16) - 1;
        char h[112];
        char *o = h;
        const char *a = "HTTP/1.0 200 OK\r\nContent-Type: image/jpeg\r\nConnection: close\r\nContent-Length: ";
        while (*a) *o++ = *a++;
        o = utoa_(o, (u32)len);
        *o++ = '\r'; *o++ = '\n'; *o++ = '\r'; *o++ = '\n';
        if (snap_epoch==t->auth_epoch && sendall(fd, h, (int)(o - h)) == 0 && snap_epoch==t->auth_epoch) sendall(fd, buf, len);
        fw_close(fd);
    }
    {
        avi_record_frame(t,buf,len,req);
    }
    t->rec_busy = 0;
    if (t->tl_s) timelapse_frame(t,buf,len);
    if (len > 0 && t->stream && !t->mb_len) {       /* hand this buffer to the sender */
        t->mb_buf = buf;
        t->mb_len = len;
        if (t->nbuf == 2) {                         /* capture continues into the other buffer */
            t->idx ^= 1;
            BUF_GLOBAL = t->buf[t->idx];
        } else {
            while (t->mb_len) fw_delay(2);          /* single buffer: wait until sent */
        }
    }
    idle_check(t);
}

/* Replaces "bl is_conn_plat" at 0x8337A in the ut_man thread: the thread now treats
   "Wi-Fi STA has an IP" as the connected state, so the LED stops blinking and the
   firmware no longer brings up its setup SoftAP next to a working Wi-Fi link. */
__attribute__((used, section(".text.sta"))) int lite_sta_up(void)
{
    if (TEMPAP) {                    /* temp AP: no STA restart / rejoin from ut_man */
        UT_RESTART_CNT = 100;
        UT_REJOIN_CNT = 0;
        IS_AP_UP = 1;
        return 0;
    }
    {
        lite_t *t = ST;
        int up = sta_netif() != 0;
        if (t && up != t->wl_up) {               /* link tracking for /net */
            if (up) { t->wl_since = fw_tick(); t->wl_joins++; } else t->wl_drops++;
            t->wl_up = up;
        }
        if (!up) return 0;
    }
    u32 f = FLAGS;
    if (!(f & 2)) {                               /* time not synced yet */
        if (f >> 2) {                             /* cooldown running */
            long l = fw_irq_off(); FLAGS = FLAGS - 4; fw_irq_on(l);
        } else {
            u32 t = fw_ntp_sync();                /* UDP to 192.168.178.1:123, up to 10 s */
            long l = fw_irq_off();
            FLAGS = (FLAGS & 1) | (t ? 2 : (63 << 2));   /* fail: retry in ~50 s */
            fw_irq_on(l);
            if (t && ST) j_boot_time(&ST->journal,fw_time(0),udivmod(fw_tick(),1000,0));
        }
    }
    return 1;
}

/* ---- Europe/Berlin local time (CET/CEST, EU rule), no divide instruction needed ---- */
static u32 udivmod(u32 n, u32 d, u32 *rem)
{
    u32 q = 0, r = 0;
    for (int i = 31; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1);
        if (r >= d) { r -= d; q |= 1u << i; }
    }
    if (rem) *rem = r;
    return q;
}

static int is_leap(u32 y) { u32 r4, r100, r400; udivmod(y, 4, &r4); udivmod(y, 100, &r100); udivmod(y, 400, &r400);
                            return (r4 == 0 && r100 != 0) || r400 == 0; }

/* weekday of day index since 1970-01-01 (Thursday): 0 = Sunday */
static u32 wday(u32 d) { u32 r; udivmod(d + 4, 7, &r); return r; }

/* Replaces "movs r3,#0xE1; lsls r3,#7; adds r0,r3" (+8 h, China) in ntp_get_local_time 0xCB9EE. */
__attribute__((used, section(".text.tz"))) u32 lite_tz(u32 utc)
{
    u32 days = udivmod(utc, 86400, 0), base = 0, y = 1970;
    for (;;) {
        u32 yl = is_leap(y) ? 366 : 365;
        if (days < base + yl) break;
        base += yl; y++;
    }
    u32 lp = is_leap(y);
    u32 mar31 = base + 89 + lp, oct31 = base + 303 + lp;
    u32 start = (mar31 - wday(mar31)) * 86400u + 3600u;   /* last Sun Mar, 01:00 UTC */
    u32 end   = (oct31 - wday(oct31)) * 86400u + 3600u;   /* last Sun Oct, 01:00 UTC */
    return utc + ((utc >= start && utc < end) ? 7200u : 3600u);
}

/* Replaces both "bl 0xC5194" (sensor day/night) at 0x833C8 / 0x833D8 in the ut_man thread. It calls
   them on every loop (measured ~1.3x per second) from its own thread, writing 0xFE=0, 0xD1, 0xD2 while the
   capture thread may be in the middle of a page select + register read/write: wrong reads that said
   "ok", writes to the wrong page. Now only the wish is noted; the capture thread applies it when it
   changes (and not at all while /set?night is 0 or 1). */
__attribute__((used, section(".text.nauto"))) void lite_night_auto(int mode)
{
    lite_t *t = ST;
    if (!t) return;
    t->auto_night = mode ? 2 : 1;
    t->auto_calls++;
}

/* Replaces "bl led_on" at 0x83440 (connected state). */
__attribute__((used, section(".text.led"))) void lite_led_on(void)
{
    if (LEDMODE == 1) { fw_gpio_cfg(2, 0); fw_gpio_out(2, 0); }
    else fw_led_on();
}

/* G.711 mu-law of one s16 sample */
static unsigned char ulaw(int x)
{
    int sign = 0, e = 7, m;
    if (x < 0) { sign = 0x80; x = ~x; }                 /* one's complement, as G.711 / ffmpeg */
    if (x > 32635) x = 32635;
    x += 0x84;
    for (m = 0x4000; !(x & m) && e > 0; m >>= 1) e--;
    return (unsigned char)~(sign | (e << 4) | ((x >> (e + 3)) & 0x0F));
}

static int send_audio_data(int fd,const void *pcm,int len,lite_t *t) {
    if (!recording()) return send_counted(fd,pcm,len,t?&t->audio_bytes:0);
    int r=fw_send(fd,pcm,len,8);                   /* lwIP MSG_DONTWAIT (0xDB4A4) */
    if (r>0 && t) t->audio_bytes+=(u32)r;
    if (r!=len) { if (t) t->avi_net_drops++; return -1; }
    return 0;
}
static int send_ulaw(lite_t *t, int fd, const short *p, int n)     /* n samples */
{
    while (n > 0) {
        int k = n > (int)sizeof(t->ulaw_buf) ? (int)sizeof(t->ulaw_buf) : n, i;
        for (i = 0; i < k; i++) t->ulaw_buf[i] = ulaw(p[i]);
        if (send_audio_data(fd,t->ulaw_buf,k,t) < 0) return -1;
        p += k; n -= k;
    }
    return 0;
}

/* Replaces "bl gwavi_open" at 0x8200E in the recorder: the audio format struct on its stack
   ({channels, bits, rate}) has 8000 hard-coded; put the rate the mic really runs at. */
__attribute__((used, section(".text.gwav"))) void *lite_gwavi_open(void *f, int w, int h, const char *cc, int fps, int *au)
{
    lite_t *t = ST;
    if (au && t) au[2] = t->mic_rate_cur;
    u32 *g=fw_gwavi_open(f,w,h,cc,fps,au);
    if (g && t) {
        t->avi_file_segment_s=t->segment_s;
        t->avi_index_full=0;
    }
    return g;
}

/* Original audio_enc requests six 320-byte reads and discards a whole
   group if their combined length is below 1920. A blocking pipe read may
   legitimately return less than requested. Fill exactly the requested
   320 bytes before returning, preserving real sample order; no padding. */
#define fw_mic_read ((int (*)(void *,int))0xC748D)
__attribute__((used)) int lite_mic_read(void *dst,int n)
{
    lite_t *t=ST;
    if (n!=320 || !dst) return fw_mic_read(dst,n);
    int have=0;
    u32 start=fw_tick();
    while (have<n) {
        int got=fw_mic_read((unsigned char *)dst+have,n-have);
        if (got<=0 || got>n-have || (got&1)) {
            if (t) t->mic_incomplete_reads++;
            break;
        }
        if (got<n-have && t) t->mic_partial_reads++;
        have+=got;
    }
    if (t) {
        u32 ms=fw_tick()-start;
        if (ms>t->mic_read_max_ms) t->mic_read_max_ms=ms;
    }
    return have;
}
/* DMA callback's existing pipe write uses a force-write ring buffer.
   Record how many unread bytes would be overwritten; never change DMA
   configuration, input pointers or driver semantics. The ring length
   helper returns the number of readable bytes. No allocation, no I/O
   beyond the original write, no new flash access in this IRQ path. */
#define fw_pipe_write ((int (*)(void *,int,const void *,u32))0xCE33B)
#define fw_ring_data_len ((u32 (*)(const void *))0xE76FB)
__attribute__((used)) int lite_mic_pipe_write(void *pipe,int pos,const void *src,u32 n)
{
    lite_t *t=ST;
    if (t && pipe) {
        long l=fw_irq_off();
        const unsigned char *ring=(const unsigned char *)pipe+0x38;
        u32 cap=*(const volatile u32 *)(ring+12);
        if (cap==5120u || cap==12800u) {
            u32 used=fw_ring_data_len(ring);
            if (used<=cap && n>cap-used) t->mic_ring_overwrite_bytes+=n-(cap-used);
        }
        fw_irq_on(l);
    }
    return fw_pipe_write(pipe,pos,src,n);
}

/* Replaces "bl cs_append_audio(0x7D2C4)" at 0x807F0 in the audio_enc thread: called with each
   chunk of raw mic PCM (s16le, mono, 1920 bytes: 120 ms at 8 kHz). Mic gain and rate changes are
   applied here, in the thread that reads the mic, between two reads. */
__attribute__((used, section(".text.audio"))) int lite_audio(const void *pcm, int len)
{
    lite_t *t = ST;
    int rate_changed = 0;
    u32 start=fw_tick();
    if (t) {
        if (len>0) {
            if (t->mic_last_block_valid) {
                u32 ms=start-t->mic_last_block_tick;
                if (ms>t->mic_block_interval_max_ms) t->mic_block_interval_max_ms=ms;
            }
            t->mic_last_block_tick=start; t->mic_last_block_valid=1; t->mic_blocks++;
        }
        avi_record_audio(t,pcm,len);               /* SD before network or rate changes */
        if (t->mic_gain >= 0 && t->mic_gain != t->mic_gain_done) { fw_adc_vol(t->mic_gain); t->mic_gain_done = t->mic_gain; }
        if (!AVI_H && t->mic_rate != t->mic_rate_cur) { fw_mic_rate(t->mic_rate); t->mic_rate_cur = t->mic_rate; rate_changed = 1; }
    }
    long l = fw_irq_off();
    u32 r = STOPREQ;
    int p = (r >> 8) & 0xff;
    int cur = (r >> 1) & 0x7f;
    if (p && t) t->aud_ulaw = t->aud_ulaw_pend;
    STOPREQ = r & ~(0xff00u|AUTH_STOP_AUDIO);
    fw_irq_on(l);
    if ((rate_changed || (r & AUTH_STOP_AUDIO)) && cur) { fw_close(cur - 1); cur = 0; }          /* its WAV header has the old rate */
    if (p) {
        if (cur) fw_close(cur - 1);
        cur = p;
        if (cur > 127) { fw_close(cur - 1); cur = 0; }
    }
    if (cur && len > 0) {
        int r2 = (t && t->aud_ulaw) ? send_ulaw(t, cur - 1, (const short *)pcm, len >> 1) : send_audio_data(cur-1,pcm,len,t);
        if (r2 < 0) { fw_close(cur - 1); cur = 0; }
    }
    l = fw_irq_off();
    STOPREQ = (STOPREQ & ~0xfeu) | ((u32)cur << 1);
    fw_irq_on(l);
    int ret=fw_cs_audio(pcm,len);
    if (t) {
        u32 ms=fw_tick()-start;
        if (ms>t->mic_handler_max_ms) t->mic_handler_max_ms=ms;
        if (rate_changed) t->mic_last_block_valid=0;
    }
    return ret;
}

/* ---- back button (GPIO 4, MultiButton id 4) ---- */
static void lite_click(void *btn)               /* SINGLE_CLICK: toggle recording */
{
    (void)btn;
    rec_set(!(STOPREQ & REC_BIT));
}

static void lite_double(void *btn)              /* DOUBLE_CLICK: rescue AP (same name/pw as the setup AP) */
{
    long l;
    (void)btn;
    l = fw_irq_off(); STOPREQ = STOPREQ | RESCUE_BIT; fw_irq_on(l);   /* the LED thread starts it */
}

static void lite_long(void *btn)                /* LONG_PRESS_START: stop recording, then power logic */
{
    lite_t *t = ST;
    long l;
    if (!t) { rec_set(0); fw_btn_long(btn); return; }
    /* Claim the power transition atomically against HTTP shutdown. The LED
       thread waits for the AVI close and ends the SD transfer in thread context. */
    l = fw_irq_off();
    if (!t->power_busy) {
        t->long_btn = btn;
        t->tl_s = 0;
        STOPREQ = (STOPREQ & ~REC_BIT) | LONG_BIT;
    }
    fw_irq_on(l);
}

/* Replaces "bl button_attach(h, LONG_PRESS_HOLD, cb)" at 0x8313A in the GPIO init. */
__attribute__((used, section(".text.btn"))) void lite_btn_attach(void *h, int ev, void *cb)
{
    fw_btn_attach(h, ev, cb);
    fw_btn_attach(h, 3, (void *)lite_click);    /* SINGLE_CLICK  */
    fw_btn_attach(h, 4, (void *)lite_double);   /* DOUBLE_CLICK: rescue AP */
    fw_btn_attach(h, 5, (void *)lite_long);     /* LONG_PRESS_START wrapper */
}

/* Replaces both "bl led_blink(1)" in ut_man (Wi-Fi not connected): normal slow blink. */
/* Replaces the vendor's 7 "rt_pin_write(2, x)" calls for the LED (GPIO 2 has no PWM on the
   BK7252). In dim mode "on" means input with the internal pull-up: a tiny current, a faint glow,
   no CPU cost. "off" is output low as before. Other modes and pins: unchanged. */
__attribute__((used, section(".text.pinw"))) void lite_pin_write(int pin, int val)
{
    if (pin == 2 && LEDMODE == 2) {
        if (val) { fw_gpio_cfg(2, 2); return; }     /* RT-Thread mode 2 = input pull-up (BK GMODE 3) */
        fw_gpio_cfg(2, 0);
    }
    fw_gpio_out(pin, val);
}

__attribute__((used, section(".text.blink"))) void lite_blink(int a)
{
    fw_blink(a);
}
