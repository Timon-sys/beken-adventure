/* Dedicated Lite journal partition, two independent 4 KiB NOR sectors.
   Only append verified 16-byte events. When active sector fills, erase the
   older sector, leaving the newest events in the previous active sector.
   No settings-sector erases or rewrites; fixed last-50 RAM view. */
#define J_PART 2
#define J_SECTOR 4096u
#define J_SIZE (2u*J_SECTOR)
#define J_KEEP 50
#define J_BOOT_TIME 5  /* reserved boot-code slot, retains current boot count */
#define J_REBOOT  8
#define J_SLEEP   9
#define J_BUTTON 10
#define J_CLEAR  11
#define J_TAG 0xBC000000u
#define J_SYNC 0x01000000u
#define J_COUNT 0xFFFFFu
#define BOOT_CODE (*(volatile unsigned char *)0x3f9068)
__attribute__((used)) static const char journal_partition_name[]="Lite journal";
typedef struct { u32 data, seq, stamp, check; } event_t;
typedef struct {
    event_t items[J_KEEP];
    u32 next, boots, seq;
    int count, fault, ready;
    volatile int busy;
    unsigned char cause, prev_reboot, time_pending;
} journal_t;

static void j_lock(journal_t *j)
{
    for (;;) {
        long l=fw_irq_off();
        int old=j->busy; j->busy=1; fw_irq_on(l);
        if (!old) return;
        fw_delay(1);
    }
}
static void j_release(journal_t *j)
{
    long l=fw_irq_off(); j->busy=0; fw_irq_on(l);
}
static u32 j_check(const event_t *e)
{
    return ~(e->data ^ ((e->seq<<7)|(e->seq>>25)) ^
             ((e->stamp<<13)|(e->stamp>>19)) ^ 0x4c495445u);
}
static int j_valid(const event_t *e)
{
    unsigned code=(e->data>>20)&15;
    return (e->data&0xFE000000u)==J_TAG && code<=J_CLEAR &&
           e->check==j_check(e);
}
static int j_empty(const event_t *e)
{
    return e->data==~0u && e->seq==~0u && e->stamp==~0u && e->check==~0u;
}
static int j_newer(u32 a,u32 b) { return (int)(a-b)>0; }
/* Select newest 50 by order of append, not by RTC (which can jump). */
static void j_insert(journal_t *j,const event_t *e)
{
    int i=0;
    while (i<j->count && j_newer(e->seq,j->items[i].seq)) i++;
    if (i<j->count && j->items[i].seq==e->seq) return;
    if (j->count==J_KEEP) {
        if (!i) return;
        for (int k=1;k<j->count;k++) j->items[k-1]=j->items[k];
        j->count--; i--;
    }
    for (int k=j->count;k>i;k--) j->items[k]=j->items[k-1];
    j->items[i]=*e; j->count++;
}
static void j_apply_clear(journal_t *j)
{
    int first=0;
    for (int i=0;i<j->count;i++) if (((j->items[i].data>>20)&15)==J_CLEAR) first=i;
    if (first) {
        for (int i=first;i<j->count;i++) j->items[i-first]=j->items[i];
        j->count-=first;
    }
}
static int j_read(u32 off,event_t *e)
{
    e->data=e->seq=e->stamp=e->check=0;
    return off<=J_SIZE-sizeof(*e) && fw_part_read(J_PART,off,e,sizeof(*e))==0;
}
static int j_write(u32 off,const event_t *e)
{
    event_t rb;
    if (!j_read(off,&rb) || !j_empty(&rb)) return 0;
    fw_flash_prot(0);
    fw_part_write(J_PART,off,e,sizeof(*e));
    fw_flash_prot(3);
    return j_read(off,&rb) && rb.data==e->data && rb.seq==e->seq &&
           rb.stamp==e->stamp && rb.check==e->check;
}
static int j_erase(u32 off)
{
    if (off!=0 && off!=J_SECTOR) return 0;
    fw_flash_prot(0);
    fw_part_erase(J_PART,off,J_SECTOR);
    fw_flash_prot(3);
    event_t records[16];
    for (u32 p=off;p<off+J_SECTOR;p+=sizeof(records)) {
        for (int i=0;i<16;i++) records[i].data=records[i].seq=records[i].stamp=records[i].check=0;
        if (fw_part_read(J_PART,p,records,sizeof(records))) return 0;
        for (int i=0;i<16;i++) if (!j_empty(&records[i])) return 0;
    }
    return 1;
}
static int j_event_locked(journal_t *j,unsigned code,u32 now,int synced)
{
    if (!j->ready || j->fault) return 0;
    u32 count=j->boots;
    if (code<J_REBOOT && code!=J_BOOT_TIME && count<J_COUNT) count++;
    if (code==J_CLEAR) count=0;
    if (now<1577836800u || now==~0u) now=0;
    event_t e={J_TAG | (now && synced?J_SYNC:0) | (code<<20) | count,j->seq+1,now,0};
    e.check=j_check(&e);
    /* next is an absolute offset; 4096/8192 means current bank full.
       The other sector is chosen by the active bank end. */
    u32 off=j->next;
    if (off==J_SECTOR || off==J_SIZE) {
        u32 other=off==J_SECTOR?J_SECTOR:0;
        if (!j_erase(other)) { j->fault=1; return 0; }
        off=other;
    }
    if (!j_write(off,&e)) { j->fault=1; return 0; }
    j->next=off+sizeof(e); j->seq=e.seq; j->boots=count;
    if (code==J_CLEAR) { j->count=0; j->time_pending=0; }
    j_insert(j,&e);
    return 1;
}
static int j_event(journal_t *j,unsigned code,u32 now,int synced)
{
    j_lock(j); int ok=j_event_locked(j,code,now,synced); j_release(j); return ok;
}
static void j_start(journal_t *j,unsigned char reason,u32 now,int synced)
{
    j_lock(j);
    if (j->ready) { j_release(j); return; }
    j->cause=reason;
    u32 used[2]={0,0}, latest=0;
    int active=0, have=0;
    event_t records[16];
    for (int bank=0;bank<2;bank++) {
        u32 base=(u32)bank*J_SECTOR;
        for (u32 p=0;p<J_SECTOR;p+=sizeof(records)) {
            for (int i=0;i<16;i++) records[i].data=records[i].seq=records[i].stamp=records[i].check=0;
            if (fw_part_read(J_PART,base+p,records,sizeof(records))) { j->fault=1; break; }
            for (int i=0;i<16;i++) {
                event_t *e=&records[i];
                if (j_empty(e)) continue;
                used[bank]=p+(i+1)*sizeof(*e);
                if (j_valid(e)) {
                    j_insert(j,e);
                    if (!have || j_newer(e->seq,latest)) { have=1; latest=e->seq; active=bank; }
                } else if ((e->data&J_TAG)!=J_TAG) {
                    /* Not a plausible partially programmed Lite tag. Fail closed
                       rather than erase unexpected vendor/OTA data. */
                    j->fault=1;
                }
            }
        }
    }
    if (have) {
        j->seq=latest; j->boots=j->items[j->count-1].data&J_COUNT;
        j_apply_clear(j);
        for (int i=j->count-1;i>=0;i--) {
            unsigned code=(j->items[i].data>>20)&15;
            if (code==J_BOOT_TIME) continue;
            j->prev_reboot=code==J_REBOOT;
            break;
        }
    }
    /* If no valid events, prefer a partly used bank, otherwise bank 0.
       A full active bank is denoted by its end; erased bank 1 at offset
       4096 is never selected here unless it already contains a record. */
    if (!have && !used[0] && used[1]) active=1;
    j->next=(u32)active*J_SECTOR+used[active];
    j->ready=1;
    j->time_pending=j_event_locked(j,reason<=4?reason:7,now,synced);
    j_release(j);
}
/* The original boot is durable even without NTP. Append one estimate rather
   than rewriting a programmed NOR record or retaining a growing history. */
static void j_boot_time(journal_t *j,u32 now,u32 uptime)
{
    if (now==~0u || now<1577836800u+uptime) return;
    j_lock(j);
    if (j->time_pending) {
        j->time_pending=0;
        j_event_locked(j,J_BOOT_TIME,now-uptime,1);
    }
    j_release(j);
}
static const char *event_name(unsigned code)
{
    switch(code) {
    case 0: return "boot: no wake flag";
    case 1: return "boot: reboot (reset source unspecified)";
    case 2: return "boot: GPIO wake flag";
    case 3: return "boot: RTC wake";
    case 4: return "boot: USB wake";
    case J_BOOT_TIME: return "boot time estimate (NTP)";
    case J_REBOOT: return "HTTP reboot requested";
    case J_SLEEP: return "HTTP shutdown requested";
    case J_BUTTON: return "long press power request";
    case J_CLEAR: return "log cleared";
    default: return "boot: unknown";
    }
}
