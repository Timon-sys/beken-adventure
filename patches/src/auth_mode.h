/* Four append-only mode records in the unused space after SETS. A regular
   settings-sector erase compacts these records. Blank/corrupt => auth on. */
#define AUTH_MODE_OFF 0x30E0u
#define AUTH_MODE_END 0x3100u
#define AUTH_OPEN 0x4F50454Eu
#define AUTH_LOCK 0x4C4F434Bu

/* Caller holds journal lock once the server has started.
   Return zero for read error or invalid record layout. */
static int auth_mode_read(int *off, u32 *next)
{
    u32 rec[8];
    *off=0; *next=AUTH_MODE_END;
    if (fw_part_read(5,AUTH_MODE_OFF,rec,sizeof(rec)) != 0) return 0;
    int mode=0;
    for (int i=0;i<8;i+=2) {
        u32 v=rec[i], check=rec[i+1];
        if (v==~0u && check==~0u) {
            if (*next==AUTH_MODE_END) *next=AUTH_MODE_OFF+(u32)i*4;
        } else {
            if (*next!=AUTH_MODE_END || check!=~v || (v!=AUTH_OPEN && v!=AUTH_LOCK)) {
                *next=AUTH_MODE_END;
                return 0;
            }
            mode=(v==AUTH_OPEN);
        }
    }
    *off=mode;
    return 1;
}

static int auth_mode_append(u32 addr, int off)
{
    u32 data[2], rb[2];
    if (addr<AUTH_MODE_OFF || addr>=AUTH_MODE_END || (addr&7)) return 0;
    if (fw_part_read(5,addr,rb,sizeof(rb)) || rb[0]!=~0u || rb[1]!=~0u) return 0;
    data[0]=off?AUTH_OPEN:AUTH_LOCK; data[1]=~data[0];
    fw_flash_prot(0);
    int rc=fw_part_write(5,addr,data,sizeof(data));
    fw_flash_prot(3);
    return !rc && !fw_part_read(5,addr,rb,sizeof(rb)) && rb[0]==data[0] && rb[1]==data[1];
}

/* Transition to protected mode: request closure from the threads that own
   live descriptors. The server owns pending descriptors until hand-off. */
static void auth_switch(lite_t *t, int off, int force)
{
    long l=fw_irq_off();
    int vp=0, ap=0, sp=0;
    if (force || (t->auth_off && !off)) {
        vp=PEND;
        PEND=0;
        ap=(STOPREQ>>8)&255;
        sp=(STOPREQ>>16)&255;
        STOPREQ=(STOPREQ & ~(0xff00u|SNAP_MASK)) | 1 | AUTH_STOP_AUDIO;
        t->auth_epoch++;
    }
    t->auth_off=off;
    fw_irq_on(l);
    if (vp) fw_close(vp-1);
    if (ap) fw_close(ap-1);
    if (sp) fw_close(sp-1);
}

static __attribute__((noinline)) void auth_runtime(lite_t *t,int off)
{
    auth_switch(t,off,0);
}
