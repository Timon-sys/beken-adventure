/* 0x83054 returns 1 for the vendor's off state. The long-press callback
   toggles it, so never call it twice. ut_man handles the actual GPIO sleep. */
#define fw_power_off_state ((int (*)(void))0x83055)
static int power_prepare(lite_t *t)
{
    long l=fw_irq_off();
    if (t->power_busy || (STOPREQ & LONG_BIT)) { fw_irq_on(l); return 0; }
    t->power_busy=1;
    STOPREQ &= ~REC_BIT;
    t->tl_s=0;
    fw_irq_on(l);
    for (int i=0;i<30 && (AVI_H || t->rec_busy || t->tl_busy);i++) fw_delay(100);
    if (AVI_H || t->rec_busy || t->tl_busy) { t->power_busy=0; return 0; }
    if (t->rec_flush_failed || !sd_flush()) {
        t->rec_flush_failed=0; /* report the failed close on this attempt */
        t->power_busy=0;
        return 0;
    }
    return 1;
}
static void power_request(int c, int sleep)
{
    lite_t *t=ST;
    if (!t || fw_power_off_state() || !power_prepare(t)) {
        sends(c,"HTTP/1.0 409 Conflict\r\nConnection: close\r\n\r\nPower change cancelled: busy, recording still open or SD flush failed.\n");
        http_close(c);
        return;
    }
    int ok=j_event(&t->journal,sleep?J_SLEEP:J_REBOOT,fw_time(0),FLAGS&2);
    sends(c,"HTTP/1.0 202 Accepted\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n");
    sends(c,sleep?"Shutdown requested (deep sleep).\n":"Reboot requested.\n");
    if (!ok) sends(c,"Event log unavailable.\n");
    http_close(c);
    fw_delay(300);
    if (sleep) {
        if (!fw_power_off_state()) fw_btn_long(0); /* 0x83088 ignores its argument */
    } else fw_reboot(0,0);
    fw_delay(2000);
    if (!fw_power_off_state()) t->power_busy=0;
}
