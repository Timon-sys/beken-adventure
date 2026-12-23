/* Same local RTC getter the AVI recorder uses. It already contains local time. */
#define fw_time ((u32 (*)(u32 *))0xD85CD)
static int is_leap(u32 y);
static void two(char *p, u32 x)
{
    u32 rem;
    p[0] = '0' + udivmod(x,10,&rem);
    p[1] = '0' + rem;
}
static void clock_text(char *out, u32 sec)
{
    static const unsigned char lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    u32 s, days=udivmod(sec,86400,&s), year=1970, month=0, len, rem;
    while (days >= (len=365+is_leap(year))) { days-=len; year++; }
    while (days >= (len=lengths[month]+(month==1 && is_leap(year)))) { days-=len; month++; }
    two(out,udivmod(year,100,&rem)); two(out+2,rem);
    out[4]='-'; two(out+5,month+1); out[7]='-'; two(out+8,days+1);
    out[10]=' '; two(out+11,udivmod(s,3600,&rem));
    out[13]=':'; two(out+14,udivmod(rem,60,&s));
    out[16]=':'; two(out+17,s); out[19]=0;
}
static int read_uid(char *uid)
{
    /* Only the public 18-character factory ID plus terminator. */
    zero(uid,19);
    if (fw_part_read(5,0x2018,uid,19) || uid[0]!='P' || uid[1]!='P' || uid[18]) return 0;
    for (int i=2;i<18;i++) {
        char c=uid[i];
        if (!((c>='0' && c<='9') || (c>='A' && c<='Z') || (c>='a' && c<='z'))) return 0;
    }
    return 1;
}
static void diag_status(int c, lite_t *t, int history)
{
    char buf[24];
    u32 now=fw_time(0);
    sends(c,"uid: "); sends(c,read_uid(buf)?buf:"unavailable");
    sends(c,"\nsystem time: ");
    if (now && now != ~0u) { clock_text(buf,now); sends(c,buf); }
    else sends(c,"unavailable");
    sends(c,(FLAGS & 2) ? " (Europe/Berlin, NTP 192.168.178.1)\n" : " (unsynced RTC)\n");
    sends(c,"uptime: "); send_dur(c,fw_tick()); sends(c,"\n");
    if (!t) return;
    journal_t *j=&t->journal;
    event_t saved[J_KEEP];
    j_lock(j);
    int count=j->count, fault=j->fault, prev_reboot=j->prev_reboot;
    u32 boots=j->boots;
    if (history) for (int i=0;i<count;i++) saved[i]=j->items[i];
    j_release(j);
    sends(c,event_name(j->cause<=4 ? j->cause : 7)); sends(c," (raw "); sendnum(c,j->cause);
    sends(c,")   boots since clear: "); sendnum(c,boots); sends(c,"\n");
    if (prev_reboot) sends(c,"previous event: HTTP reboot requested (cause unverified)\n");
    if (fault) sends(c,"boot log: flash journal unavailable; settings unaffected\n");
    if (history) {
        sends(c,"\nRecent events, oldest first (max 50 records; boot number / local time / event)\n");
        int boot=-1;
        for (int i=0;i<count;i++) {
            unsigned code=(saved[i].data>>20)&15;
            if (code==J_CLEAR) boot=-1;
            if (code<J_REBOOT && code!=J_BOOT_TIME) boot=i;
            /* A timestamp record belongs only to the preceding boot, never
               across another boot or clear. Keep it visible if that boot has
               already fallen out of the 50-record window. */
            if (code==J_BOOT_TIME && boot>=0 &&
                (saved[i].data&J_COUNT)==(saved[boot].data&J_COUNT)) continue;
            u32 stamp=saved[i].stamp;
            int synced=saved[i].data&J_SYNC, estimated=code==J_BOOT_TIME;
            if (boot==i) {
                for (int k=i+1;k<count;k++) {
                    unsigned next=(saved[k].data>>20)&15;
                    if (next==J_BOOT_TIME && (saved[k].data&J_COUNT)==(saved[i].data&J_COUNT)) {
                        stamp=saved[k].stamp; synced=1; estimated=1; break;
                    }
                    if (next<J_REBOOT || next==J_CLEAR) break;
                }
            }
            sendnum(c,saved[i].data&J_COUNT); sends(c," / ");
            if (stamp) {
                clock_text(buf,stamp); sends(c,buf);
                if (estimated) sends(c," (NTP estimate)");
                else if (!synced) sends(c," (RTC, unsynced)");
            } else sends(c,"time unavailable");
            sends(c," / "); sends(c,event_name(code)); sends(c,"\n");
        }
        sends(c,"\nCamera pipeline restarts this boot: encoder watchdog ");
        sendnum(c,t->wd_restarts); sends(c,", I2C "); sendnum(c,t->bus_resets); sends(c,"\n");
    }
}
static void send_rates(int c, lite_t *t, int raw)
{
    long l=fw_irq_off();
    u32 video=t->tx_kbps, audio=t->audio_kbps;
    fw_irq_on(l);
    sends(c,raw?"\nstream=":"\nstream: "); sendnum(c,video+audio); sends(c," kbit/s");
    sends(c,raw?"\nvideo=":"   video: "); sendnum(c,video); sends(c," kbit/s");
    sends(c,raw?"\naudio=":"   audio: "); sendnum(c,audio); sends(c," kbit/s");
}
static void update_rates(lite_t *t, u32 *b0, u32 *a0, u32 dt)
{
    u32 b=t->tx_bytes, a=t->audio_bytes;
    u32 video=udivmod((b-*b0)*8u,dt,0), audio=udivmod((a-*a0)*8u,dt,0);
    *b0=b; *a0=a;
    long l=fw_irq_off();
    t->tx_kbps=video; t->audio_kbps=audio;
    fw_irq_on(l);
}
