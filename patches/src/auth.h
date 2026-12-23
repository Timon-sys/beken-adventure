/* Each build gets a fresh 192-bit random password. The tool embeds only
   SHA256(salt || base64("cam:" + password)). Never accept an empty template. */
#include "sha256.h"
static const volatile unsigned char auth_slot[49] __attribute__((used,section(".rodata.auth"))) = {0};

static int field_eq(const char *p, int n, const char *lower)
{
    while (n-- > 0) {
        char ch = *p++;
        if (ch >= 'A' && ch <= 'Z') ch += 32;
        if (!*lower || ch != *lower++) return 0;
    }
    return !*lower;
}

static void wipe_secret(void *ptr,unsigned n)
{
    volatile unsigned char *p=(volatile unsigned char *)ptr;
    while(n--) *p++=0;
}

static void auth_hash(const unsigned char *salt,const char *token,int n,unsigned char *md)
{
    struct sha256 s;
    sha256_init(&s);
    sha256_update(&s,salt,16);
    sha256_update(&s,token,n);
    sha256_sum(&s,md);
    wipe_secret(&s,sizeof(s));
}

static int verify_basic(const char *p, int n)
{
    unsigned char md[32], salt[16];
    volatile unsigned diff = 0;
    lite_t *t=ST;
    int custom=cred_valid(&t->credential);
    if ((!custom && auth_slot[0]!=1) || n<16 || n>92 || (n&3)) return 0;
    for (int i=0;i<16;i++) salt[i]=custom?t->credential.salt[i]:auth_slot[1+i];
    auth_hash(salt,p,n,md);
    for (int i=0;i<32;i++) diff|=md[i]^(custom?t->credential.digest[i]:auth_slot[17+i]);
    wipe_secret(md,sizeof(md));
    return diff==0;
}

/* Given already validated ASCII, compute the same canonical Basic token
   that a browser sends. 4 bytes for "cam:" plus at most PW_MAX bytes. */
static void make_credential(cred_t *out,const unsigned char *pw,int n)
{
    static const char b64[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    unsigned char raw[4+PW_MAX];
    char token[((4+PW_MAX+2)/3)*4];
    raw[0]='c'; raw[1]='a'; raw[2]='m'; raw[3]=':';
    for (int i=0;i<n;i++) raw[4+i]=pw[i];
    int total=4+n, used=0;
    for (int i=0;i<total;i+=3) {
        unsigned a=raw[i], b=i+1<total?raw[i+1]:0, c=i+2<total?raw[i+2]:0;
        token[used++]=b64[a>>2];
        token[used++]=b64[((a&3)<<4)|(b>>4)];
        token[used++]=i+1<total?b64[((b&15)<<2)|(c>>6)]:'=';
        token[used++]=i+2<total?b64[c&63]:'=';
    }
    out->magic=CRED_MAGIC; out->ver=CRED_VER;
    int custom=cred_valid(&ST->credential);
    for(int i=0;i<16;i++) out->salt[i]=custom?ST->credential.salt[i]:auth_slot[1+i];
    auth_hash(out->salt,token,used,out->digest);
    out->sum=cred_sum(out); out->check=~out->sum;
    wipe_secret(raw,sizeof(raw)); wipe_secret(token,sizeof(token));
}

/* Scan complete header lines only, never the URL or an upload body.
   A custom header on irreversible controls prevents cross-site form submits. */
static int authorized(const char *b, int end, int *confirmed)
{
    int seen = 0, good = 0, line = 0, start = 0;
    *confirmed = 0;
    for (int i=0; i<=end; i++) {
        if (b[i] != '\r') {
            if ((unsigned char)b[i] < 32 && b[i] != '\t') return -1;
            continue;
        }
        if (b[i+1] != '\n' || i == start) return -1;
        if (line++) {
            int k = start, j = i;
            if (b[k]==' ' || b[k]=='\t') return -1;
            while (k<i && b[k]!=':') k++;
            if (k == i || k == start || b[k-1]==' ' || b[k-1]=='\t') return -1;
            int p = k+1;
            while (p<j && (b[p]==' ' || b[p]=='\t')) p++;
            while (j>p && (b[j-1]==' ' || b[j-1]=='\t')) j--;
            if (field_eq(b+start,k-start,"authorization")) {
                if (seen++ || j-p<6 || !field_eq(b+p,6,"basic ")) return -1;
                p += 6;
                while (p<j && b[p]==' ') p++;
                good=verify_basic(b+p,j-p);
            } else if (field_eq(b+start,k-start,"x-lite-confirm")) {
                if (*confirmed || j-p != 1 || b[p]!='1') return -1;
                *confirmed = 1;
            } else if (field_eq(b+start,k-start,"sec-fetch-site") && field_eq(b+p,j-p,"cross-site")) {
                return -1;
            }
        }
        start = ++i + 1;
    }
    return seen == 1 && good;
}

/* Only the management namespace stays protected when Basic Auth is off. */
static int auth_route(const char *req)
{
    return prefix(req,"GET /auth") || prefix(req,"POST /auth");
}

static int read_request(int c, char *req, int cap, int *confirmed)
{
    int n = 0, end;
    u32 start = fw_tick();
    for (;;) {
        int r = fw_recv(c, req+n, cap-1-n, 0);
        if (r <= 0) return 0;
        n += r;
        req[n] = 0;
        end = find_hdr_end(req,n);
        if (end >= 0) break;
        if (n == cap-1 || fw_tick()-start >= 2000) {
            sends(c,"HTTP/1.0 431 Request Header Fields Too Large\r\nConnection: close\r\n\r\n");
            return 0;
        }
    }
    int valid=authorized(req,end,confirmed);
    if (valid<0 || ((!ST->auth_off || auth_route(req)) && !valid)) {
        sends(c,"HTTP/1.0 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"Lite camera\"\r\n"
                "Cache-Control: no-store\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        return 0;
    }
    return n;
}


/* Strict body framing for password changes. Unlike the older upload
   parser, reject duplicate lengths, transfer coding and malformed values.
   No arithmetic can grow beyond the fixed maximum. */
static int password_length(const char *req,int end)
{
    int seen=0, len=-1,start=0,line=0;
    for (int i=0;i<=end;i++) if (req[i]=='\r') {
        if (line++) {
            int k=start, p, j=i;
            while(k<i && req[k]!=':') k++;
            p=k+1;
            while(p<j && (req[p]==' ' || req[p]=='\t')) p++;
            while(j>p && (req[j-1]==' ' || req[j-1]=='\t')) j--;
            if (field_eq(req+start,k-start,"transfer-encoding") ||
                field_eq(req+start,k-start,"content-encoding") ||
                field_eq(req+start,k-start,"expect")) return -1;
            if (field_eq(req+start,k-start,"content-length")) {
                if (seen++ || p==j) return -1;
                len=0;
                for(;p<j;p++) {
                    if (req[p]<'0' || req[p]>'9') return -1;
                    len=len*10+req[p]-'0';
                    if (len>PW_MAX) return -2;
                }
            }
        }
        start=++i+1;
    }
    return len;
}

static void auth_change_password(int c,char *req,int n,int confirmed)
{
    unsigned char pw[PW_MAX];
    int end=find_hdr_end(req,n), len, have;
    if (!confirmed) {
        sends(c,"HTTP/1.0 403 Forbidden\r\nConnection: close\r\n\r\nX-Lite-Confirm: 1 required\n");
        return;
    }
    if (end<0) goto invalid;
    len=password_length(req,end);
    if (len==-2) {
        sends(c,"HTTP/1.0 413 Payload Too Large\r\nConnection: close\r\n\r\nPassword maximum 64 bytes\n");
        return;
    }
    have=n-end-4;
    if (len<PW_MIN || len>PW_MAX || have>len) goto invalid;
    for(int i=0;i<have;i++) pw[i]=(unsigned char)req[end+4+i];
    u32 start=fw_tick();
    while(have<len) {
        int r=fw_recv(c,pw+have,len-have,0);
        if (r<=0 || fw_tick()-start>2000) goto invalid;
        have+=r;
    }
    for(int i=0;i<len;i++) if(pw[i]<32 || pw[i]>126) goto invalid;
    if (pw[0]==' ' || pw[len-1]==' ') goto invalid;
    {
        cred_t rec;
        make_credential(&rec,pw,len);
        wipe_secret(pw,sizeof(pw));
        wipe_secret(req,n);
        int was_off=ST->auth_off;
        if (credential_set(ST,&rec)) {
            auth_switch(ST,ST->auth_off,1);
            sends(c,HDR_TEXT);
            sends(c,"Password saved. Sign in again as cam with your new password.\n");
            if (was_off && !ST->auth_off) sends(c,"Authentication was re-enabled because the mode could not be saved.\n");
        } else {
            sends(c,"HTTP/1.0 503 Service Unavailable\r\nConnection: close\r\n\r\nPassword save unverified; previous login kept in RAM. Keep initial LOGIN.txt for recovery.\n");
        }
        wipe_secret(&rec,sizeof(rec));
        return;
    }
invalid:
    wipe_secret(pw,sizeof(pw));
    sends(c,"HTTP/1.0 400 Bad Request\r\nConnection: close\r\n\r\nUse 8-64 printable ASCII characters without leading or trailing spaces, with exact Content-Length.\n");
}

static void auth_control(int c, const char *req, int html, int confirmed)
{
    lite_t *t=ST;
    if (prefix(req,"GET /auth ")) {
        page_begin(c,html);
        sends(c,t->auth_off?"HTTP authentication: OFF (all ordinary endpoints are open)\n":
                            "HTTP authentication: ON\n");
        if (html) sends(c,
            "</pre><p>Disabling authentication grants anyone on the reachable network access to the camera, streams and controls. "
            "Only use in an isolated trusted LAN. Enabling it again disconnects live streams.</p>"
            "<button onclick=\"setAuth(1)\">Enable authentication</button> "
            "<button onclick=\"setAuth(0)\">Disable authentication</button>"
            "<p id=authResult></p><h3>Change password (user: cam)</h3>"
            "<label>New password <input type=password id=newPw minlength=8 maxlength=65 autocomplete=new-password></label> "
            "<label>Repeat <input type=password id=repeatPw minlength=8 maxlength=65 autocomplete=new-password></label> "
            "<button type=button onclick=\"changePw()\">Save password</button>"
            "<p>8-64 printable ASCII characters; no leading or trailing spaces.</p>"
            "<p id=pwResult></p><script>function setAuth(on){"
            "if(!on&&!confirm('Allow anyone on the reachable network to access this camera?'))return;"
            "var el=document.getElementById('authResult');el.textContent='Saving...';"
            "fetch('/auth?on='+on,{method:'POST',credentials:'same-origin',headers:{'X-Lite-Confirm':'1'}})"
            ".then(function(r){return r.text().then(function(s){el.textContent=s;if(r.ok)location.reload()})})"
            ".catch(function(){el.textContent='No confirmation received'})}"
            "function changePw(){var a=document.getElementById('newPw'),b=document.getElementById('repeatPw'),"
            "el=document.getElementById('pwResult'),v=a.value;"
            "if(v.length<8||v.length>64||/[^ -~]/.test(v)||v.charAt(0)===' '||v.charAt(v.length-1)===' '){"
            "el.textContent='Use 8-64 printable ASCII characters without outer spaces';return}"
            "if(v!==b.value){el.textContent='Passwords do not match';return}"
            "if(!confirm('Change the password? Current streams will disconnect.'))return;"
            "el.textContent='Saving...';fetch('/auth/password',{method:'POST',credentials:'same-origin',"
            "headers:{'X-Lite-Confirm':'1','Content-Type':'text/plain'},body:v})"
            ".then(function(r){return r.text().then(function(s){el.textContent=s;if(r.ok){a.value='';b.value=''}})})"
            ".catch(function(){el.textContent='No confirmation received; check the login before retrying'})}"
            "</script><pre>");
        page_end(c,html);
    } else {
        int off=prefix(req,"POST /auth?on=0 "), on=prefix(req,"POST /auth?on=1 ");
        if (!off && !on)
            sends(c,"HTTP/1.0 400 Bad Request\r\nConnection: close\r\n\r\nUse GET /auth or POST /auth?on=0 or 1\n");
        else if (!confirmed)
            sends(c,"HTTP/1.0 403 Forbidden\r\nConnection: close\r\n\r\nX-Lite-Confirm: 1 required\n");
        else if (auth_mode_set(t,off)) {
            sends(c,HDR_TEXT);
            sends(c,off?"HTTP authentication OFF (saved)\n":"HTTP authentication ON (saved)\n");
        } else
            sends(c,"HTTP/1.0 503 Service Unavailable\r\nConnection: close\r\n\r\nFlash save unverified; authentication ON for this runtime. Check again after reboot.\n");
    }
}
