/* Four credential slots at the end of the existing settings sector.
   The salt is independent of future firmware builds once stored here.
   Slots hold only a salted verifier; no plaintext or Basic token. */
#define CRED_OFF 0x3F00u
#define CRED_END 0x4000u
#define CRED_MAGIC 0x44525750u
#define CRED_VER 1u
#define PW_MIN 8
#define PW_MAX 64
typedef struct {
    u32 magic, ver;
    unsigned char salt[16], digest[32];
    u32 sum, check;
} cred_t;
typedef char cred_size_must_be_64[(sizeof(cred_t)==64)?1:-1];

static u32 cred_sum(const cred_t *p)
{
    const unsigned char *b=(const unsigned char *)p;
    u32 sum=2166136261u;
    for (unsigned i=0;i<56;i++) sum=(sum^b[i])*16777619u;
    return sum;
}
static int cred_valid(const cred_t *p)
{
    return p->magic==CRED_MAGIC && p->ver==CRED_VER && p->sum==~p->check && p->sum==cred_sum(p);
}
static int cred_equal(const cred_t *a, const cred_t *b)
{
    const unsigned char *x=(const unsigned char *)a,*y=(const unsigned char *)b;
    unsigned diff=0;
    for (unsigned i=0;i<sizeof(*a);i++) diff|=x[i]^y[i];
    return diff==0;
}
static void cred_copy(cred_t *a,const cred_t *b)
{
    unsigned char *x=(unsigned char *)a;
    const unsigned char *y=(const unsigned char *)b;
    for (unsigned i=0;i<sizeof(*a);i++) x[i]=y[i];
}
static int cred_blank(const cred_t *p)
{
    const unsigned char *b=(const unsigned char *)p;
    for(unsigned i=0;i<sizeof(*p);i++) if(b[i]!=255) return 0;
    return 1;
}
/* Read all slots. Legacy boot events and torn records are ignored as
   credentials. Any non-erased slot after a gap or any invalid occupied
   slot prevents ordinary append; compact on a later authenticated change. */
static int cred_scan(cred_t *last, u32 *next)
{
    int append_ok=1, found=0, gap=0;
    last->magic=0; *next=CRED_END;
    for (u32 a=CRED_OFF;a<CRED_END;a+=sizeof(cred_t)) {
        cred_t rec;
        if (fw_part_read(5,a,&rec,sizeof(rec))) { *next=CRED_END; return -1; }
        if (cred_blank(&rec)) {
            if (!gap) { *next=a; gap=1; }
        } else {
            if (cred_valid(&rec)) { cred_copy(last,&rec); found=1; }
            else append_ok=0;
            if (gap) append_ok=0;
        }
    }
    if (!append_ok) *next=CRED_END;
    return found;
}
static int cred_write(u32 addr,const cred_t *rec)
{
    cred_t rb;
    if(addr<CRED_OFF || addr>=CRED_END || (addr&63) || !cred_valid(rec)) return 0;
    if(fw_part_read(5,addr,&rb,sizeof(rb)) || !cred_blank(&rb)) return 0;
    fw_flash_prot(0);
    int rc=fw_part_write(5,addr,rec,sizeof(*rec));
    fw_flash_prot(3);
    return !rc && !fw_part_read(5,addr,&rb,sizeof(rb)) && cred_equal(rec,&rb);
}
