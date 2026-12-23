# What the console says

This is the stock firmware on the serial port, 115200 baud, 8N1. The shell is RT-Thread's `msh`. Type slowly or send one character at a time, because it loses characters when they come in too fast. [`scripts/sh.py`](scripts/sh.py) takes care of that.

If your boot log shows `sw_ver=10.12.16.01_240611`, you probably have the same firmware as me. [`patches/check_dump.py`](patches/check_dump.py) can tell you for sure.

> Your own log contains your Wi-Fi password, the camera's ID and its cloud keys in plain text. They're all zeros here.

## Boot log

Everything the camera printed in the first 28 seconds after a `reboot`. I replaced this camera's own secrets with zeros and left out the empty lines. It ends while the camera is still trying to reach its cloud, and it would go on like that forever.

```
 reboot
reboot system
V(0.1.3)
CPSR:0x000000D3
R0:0x00000000
R1:0x0E330001
R2:0x00000100
R3:0x00000000
R4:0x003FC5B4
R5:0x00903617
R6:0x00000006
R7:0x00000000
R8:0xDEADBEEF
R9:0xDEADBEEF
R10:0x00000000
R11:0xDEADBEEF
R12:0x00000000
R13:0x004270D8
R14(LR):0x00088CCD
[I/FAL] Fal(V0.4.0)success
[I/OTA] RT-Thread OTA package(V0.2.4) initialize success.
[E/OTA] (ota_main:290) App verify failed! Need to recovery factory firmware.
go os_addr(0x10000)..........
 \ | /
- RT -     Thread Operating System
 / | \     3.1.0 build Jun 12 2024
 2006 - 2018 Copyright by rt-thread team
[FUNC]rwnxl_init
[bk]tx_txdesc_flush
[FUNC]calibration_main
get rfcali_mode:0
tssi_th:b-145, g-130
fit n20 tab with dist:2
fit n20 tab with dist:2
fit n20 tab with dist:2
txpwr table for ble ch0/19/39 inused
NO TXID found in flash, use lpf i&q:17, 17
rwnx_tpc_pa_map_init
[FUNC]ps_init
[FUNC]func_init_extended OVER!!!
lwIP-2.0.2 initialized!
set dac vol:65 - indx:11,dig:30,ana:1a
set adc vol: 80 - 80
igmp_mac_filter add 224.0.0.1 00:00:00:00:00:00
register station wlan device sucess!
igmp_mac_filter add 224.0.0.1 00:00:00:00:00:00
register soft-ap wlan device sucess!
beken wlan hw init
drv_pm_init
[D/FAL] (fal_flash_init:63) Flash device |             beken_onchip | addr: 0x00000000 | len: 0x00400000 | blk_size: 0x00001000 |initialized finish.
[D/FAL] (fal_flash_init:63) Flash device |         beken_onchip_crc | addr: 0x00000000 | len: 0x00400000 | blk_size: 0x00001000 |initialized finish.
[D/FAL] (fal_partition_init:176) Find the partition table on 'beken_onchip_crc' offset @0x0000edcc.
[I/FAL] ==================== FAL partition table ====================
[I/FAL] | name       | flash_dev        |   offset   |    length  |
[I/FAL] -------------------------------------------------------------
[I/FAL] | bootloader | beken_onchip_crc | 0x00000000 | 0x0000f000 |
[I/FAL] | app        | beken_onchip_crc | 0x00010000 | 0x00130000 |
[I/FAL] | download   | beken_onchip     | 0x00154000 | 0x000a9000 |
[I/FAL] =============================================================
[I/FAL] RT-Thread Flash Abstraction Layer (V0.4.0) initialize success.
creat jpegdec thread!
------------------------->vbat_detect_test[I/1970-01-01 00:00:00.344] [ut_xciot.c      /01120] : ---adc channel:0---
tc_entity_init
ROMFS File System initialized!
FLASH File System initialzation failed!
msh />SD File System initialzation failed!
Enter normal mode...
app_init finished
start watch dog
rt_hw_wdg_start time=10000 threshold=2000
ferhtuj
---------------->xc_main, sw_ver=10.12.16.01_240611![I/1970-01-01 00:00:00.912] [ut_gpio.c       /00924] : ut_gpio_init
[I/1970-01-01 00:00:00.918] [ut_gpio.c       /00931] : creat ut_manage thread!
usb in
-------------------------------------------SD outsert
[The next lines print this camera's identity: device id, signkey, lslat, scode and the saved Wi-Fi name and password. All zeroed here. Yours are different.]
hex:0000000
ascii: 0000000
hex:0000000
ascii: 0000000
[I/1970-01-01 00:00:01.029] [ut_xciot.c      /00640] : cfg_buf: [iot]
did = 0000000
signkey = 0000000
lslat = 0000000
scode = 0000000
gdomain = prod.glbs.xcthings.com
gipaddr = 47.240.1.244,47.252.5.225,8.209.77.49,39.108.59.60
, len = 208
[I/1970-01-01 00:00:01.056] [ut_xciot.c      /00641]: cfg:(208):
0000  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00 |................|
0010  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00 |................|
0020  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00 |................|
0030  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00 |................|
0040  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00 |................|
0050  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00 |................|
0060  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00 |................|
0070  00 00 67 64 6f 6d 61 69  6e 20 3d 20 70 72 6f 64 |..gdomain = prod|
0080  2e 67 6c 62 73 2e 78 63  74 68 69 6e 67 73 2e 63 |.glbs.xcthings.c|
0090  6f 6d 0a 67 69 70 61 64  64 72 20 3d 20 34 37 2e |om.gipaddr = 47.|
00a0  32 34 30 2e 31 2e 32 34  34 2c 34 37 2e 32 35 32 |240.1.244,47.252|
00b0  2e 35 2e 32 32 35 2c 38  2e 32 30 39 2e 37 37 2e |.5.225,8.209.77.|
00c0  34 39 2c 33 39 2e 31 30  38 2e 35 39 2e 36 30 0a |49,39.108.59.60.|
[ALWAY] [1970-01-01 08:00:01.145] [avsdk_init  /02327] [iot             ]:AVSDK VER: 3.00.02.27_240329, build:Mar 29 2024-15:23:13
[ALWAY] [1970-01-01 08:00:01.157] [osal_init   /00124] [osal            ]:OSAL_VER:1.00.01.64_240206, Mar 28 2024-17:23:18
[INFO ] [1970-01-01 08:00:01.168] [osal_mq_sysi/00757] [osal.thread     ]:osal_mq_sysinit(6), rc:0
[INFO ] [1970-01-01 08:00:01.176] [vtask_init  /00325] [xlogic          ]:Vtask_init
[INFO ] [1970-01-01 08:00:01.183] [osal_plat_th/00314] [plat_RTT        ]:osal_plat_thr_init,name=vtask_wor,stack_size=4096
[INFO ] [1970-01-01 08:00:01.194] [vtask_init  /00346] [xlogic          ]:wait vtask start!
[ALWAY] [1970-01-01 08:00:01.214] [vtask_loop  /00153] [xlogic          ]:create vtask
[INFO ] [1970-01-01 08:00:01.242] [vtask_init  /00350] [xlogic          ]:vtask_work, rc =0
[INFO ] [1970-01-01 08:00:01.242] [osal_plat_th/00314] [plat_RTT        ]:osal_plat_thr_init,name=unpack,stack_size=4096
[INFO ] [1970-01-01 08:00:01.249] [osal_plat_th/00314] [plat_RTT        ]:osal_plat_thr_init,name=xrpc.r,stack_size=4096
[INFO ] [1970-01-01 08:00:01.259] [osal_plat_th/00314] [plat_RTT        ]:osal_plat_thr_init,name=xrpc.w,stack_size=4096
[I/1970-01-01 00:00:01.273] [ut_dev_ipc_cmd.c/00171] : +++++++++++++++++++++++++++++++timer offset read ok 60
[INFO ] [1970-01-01 08:00:01.280] [get_wifi_con/08131] [iot             ]:ssid = 0000000, password = 0000000
ap_name: LLM_0000000
[E/1970-01-01 00:00:01.292] [ut_xciot.c      /00709] : *************************wifi start****************************
[D/1970-01-01 00:00:01.303] [dev.flash       /00446] :    0 |  Bootloader | owner:0 | 0x00000000 | 0x0000F000
[D/1970-01-01 00:00:01.313] [dev.flash       /00446] :    1 | Application | owner:0 | 0x00011000 | 0x00143000
[D/1970-01-01 00:00:01.322] [dev.flash       /00446] :    2 |      (null) | owner:0 | 0x00000000 | 0x00000000
[D/1970-01-01 00:00:01.332] [dev.flash       /00446] :    3 | RF Firmware | owner:0 | 0x00010000 | 0x00001000
[D/1970-01-01 00:00:01.341] [dev.flash       /00446] :    4 |    NET info | owner:0 | 0x001FF000 | 0x00001000
[D/1970-01-01 00:00:01.351] [dev.flash       /00446] :    5 |   xc config | owner:0 | 0x001F0000 | 0x00005000
[E/1970-01-01 00:00:01.361] [ut_xciot.c      /00723] : read wifi error,rc:-1
[I/1970-01-01 00:00:01.367] [ut_xciot.c      /00724] : -----------------------------------read wifi error-------------------------------
[I/1970-01-01 00:00:02.379] [ut_xciot.c      /00740] : creat ble work thread!
[I/1970-01-01 00:00:02.379] [video.c         /00633] : -------->xc_jpeg_stream
[I/1970-01-01 00:00:02.381] [dev_ble         /00302] : start ble
video_transfer_init 3
video_transfer_main entry
video transfer send type:3
camera_intfer_init,a5a50002-ffffffff
open I2C1
status:0
i2c write time out break
SIM130A_DEV  id_data: 42
 i2c write time out break
HI704_DEV id_data is : 0x42
HI257_DEV id_data is : 0x42
i2c write time out break
SP2519_DEV  id_data: 42
 SP0A39_DEV  id_data_h: 0
 SP0A39_DEV  id_data: 42
 SP0A20_DEV  id_data: 42
 0A28 id_data:42
SP0828_DEV id_data is : 0x42
SP0A19_DEV  id_data: 42
 GC2035_DEV  id_data: 42
 BF20A6_DEV  id_data: 42
 GC0307_DEV  id_data: 42
 GC0308_DEV  id_data: 42
 2145  id_data: 42
 0312 id_data:42
0311 id_data:42
0328c id_data:42
0309 id_data:42
0329 id_data:62
camera_intf_config_senser
in
out
GC0329C init finish
vbuf opened
PPI_type is : 1
[I/1970-01-01 00:00:02.638] [video.c         /00639] : start web camerar
[I/1970-01-01 00:00:02.638] [video.c         /00518] : mjpeg_server_thread
[I/1970-01-01 00:00:02.640] [video.c         /00644] : creat mjpeg_server_thread!
+++++++++++++++++++++++++++++++++++++++++++++++++++++audio_start
	+++++++++++++++++++++++++++++++++++++++++++++++++++++audio_start  success
	[I/1970-01-01 00:00:02.659] [mic_audio.c     /00150] : record encoder start
statfs failed for path->[/sd]
creat tfrecord_server_thread!
[INFO ] [1970-01-01 08:00:02.672] [avsdk_set_se/02293] [iot             ]:cmd_cap=30, file_cap=15, audio_cap=20, video_cap=5
[INFO ] [1970-01-01 08:00:02.683] [avsdk_set_wn/02283] [iot             ]:snd_wnd=12, rcv_wnd=12
[D/1970-01-01 00:00:02.691] [ut_xciot.c      /00855] : IRC SET OK
[I/1970-01-01 00:00:02.698] [ut_xciot.c      /00940] : backup len:0
[I/1970-01-01 00:00:02.766] [mic_audio.c     /00162] : record encoder start len=320
adc-buf:00900fc8, adc-buf-len:5120, ch:1
audio_device_mic_opened
adc-buf:00900fc8, adc-buf-len:5120, ch:1
set adc channel 1
audio_device_mic_set_channel:1
set adc sample rate 8000
audio_device_mic_set_rate:8000
ble start no ble name
ble name:BK7231BT-01, 00:00:00:00:00:00
-----rw_main task init----
-----rw_main  start----
gapm_cmp_evt_handler operation = 0x1, status = 0x0
gapm_cmp_evt_handler operation = 0x3, status = 0x0
[I/1970-01-01 00:00:03.395] [dev_ble         /00184] : ble_event_callback, event=0
[I/1970-01-01 00:00:03.403] [dev_ble         /00189] : STACK INIT OK
ble create new db
ble_env->start_hdl = 0x7
gapm_cmp_evt_handler operation = 0x1b, status = 0x0
[I/1970-01-01 00:00:03.417] [dev_ble         /00184] : ble_event_callback, event=11
[I/1970-01-01 00:00:03.425] [dev_ble         /00243] : CREATE DB SUCCESS
[I/1970-01-01 00:00:03.431] [dev_ble         /00324] : start ble stack success
[INFO ] [1970-01-01 08:00:04.438] [get_wifi_con/08131] [iot             ]:ssid = 0000000, password = 0000000
[I/1970-01-01 00:00:04.438] [dev_ble         /00332] : ble name=LLM_0000000
appm start advertising
[I/1970-01-01 00:00:06.814] [video.c         /00623] : conn_num(0),is_ap_up(0),is_conn_plat(0),is_need_mov_detecte(1),yyyfff(0),is_jpegdec_start(0),g_xvideo.isCS(0)
[DRV_WLAN]drivers\wlan\drv_wlan.c L904 beken_wlan_control cmd: case WIFI_INIT!
_wifi_softap: ssid:LLM_0000000 key:0000000
lr:9eb69
 1382: sending broadcast_deauth:5
Soft_AP_start
[saap]MM_RESET_REQ
[bk]tx_txdesc_flush
[saap]ME_CONFIG_REQ
rw_msg_send_me_config_req ps_on is 1
set_ps_mode_cfm:911 1 0 0
[saap]ME_CHAN_CONFIG_REQ
[saap]MM_START_REQ
[csa]csa_in_progress[0:0]-clear
mm_add_if_req_handler:0
hapd_intf_add_vif,type:3, s:0, id:0
apm start with vif:0
me_set_ps_disable:795 1 0 1 0 0
me_set_ps_disable_req_handler 0!!
me_set_ps_disable 0 1
me_set_ps_disable2 1 1
set_ps_mode_cfm:911 1 5 0
exit dtim ps!
------beacon_int_set:100 TU
set_active param 0
[msg]APM_STOP_CFM
update_ongoing_1_bcn_update
mm_set_vif_state_req_handler
vif_idx:0, ch_idx:0, bcmc_idx:2
update_ongoing_1_bcn_update
hapd_intf_add_key CCMP
add is_broadcast_ether_addr
sta:255, vif:0, key:1
add hw key idx:1
uap_ip_start
configuring interface uap (with Static IP)
using static ip...
please use rtthread dncp start server
[DHCP] dhcpd_start: ap
[DHCP] ip_start: [192.168.9.20]
[DHCP] ip_end: [192.168.9.100]
[DHCP] dhcp_server_start(): starting new DHCP server
[DHCP] dhcp_server_start(): starting DHCP server
def netif is no ap's netif, sending boardcast or no-subnet ip packets may failed
sending broadcast_deauth:5
zz
[ALWAY] [1970-01-01 08:00:08.241] [avsdk_start /03135] [iot             ]:call avsdk_start in!
[ALWAY] [1970-01-01 08:00:08.249] [iot_dev_loca/00131] [iot.dev.localsrv]:==============iot_dev_localsrv_udp_start================
[INFO ] [1970-01-01 08:00:08.260] [pprpc_create/03393] [pprpc           ]:pprpc(0x9202bc) create
[INFO ] [1970-01-01 08:00:08.270] [osal_plat_th/00314] [plat_RTT        ]:osal_plat_thr_init,name=upnpc,stack_size=4096
[INFO ] [1970-01-01 08:00:08.279] [osal_plat_th/00314] [plat_RTT        ]:osal_plat_thr_init,name=ppmq,stack_size=4096
[ALWAY] [1970-01-01 08:00:08.290] [avsdk_start /03138] [iot             ]:call avsdk_start out=0!
avs[ALWAY] [1970-01-01 08:00:08.299] [upnpc_work  /00618] [iot.dev.upnpc   ]:========osal_tcp_server,rc=0========
[INFO ] [1970-01-01 08:00:08.308] [upnpc_work  /00626] [iot.dev.upnpc   ]:========waiting for client's request=======[ALWAY] [1970-01-01 08:00:08.319] [iot_dev_glbs/00148] [iot.dev.glbs    ]:===iot.dev.glbs state(IDLE->INIT)===
[ALW=
AY] [1970-01-01 08:00:08.328] [iot_dev_glbs/00148] [iot.dev.glbs    ]:===iot.dev.glbs state(INIT->RUN_TCP)===
[ALWAY] [1970-01-01 08:00:08.339] [iot_dev_glbs/00148] [iot.dev.glbs    ]:===iot.dev.glbs state(RUN_TCP->RUN_UDP)===
dk_start, rc:0(Hunky dory)
playback_play_queue init success----
[I/1970-01-01 00:00:10.653] [video.c         /00623] : conn_num(0),is_ap_up(1),is_conn_plat(0),is_need_mov_detecte(1),yyyfff(0),is_jpegdec_start(0),g_xvideo.isCS(0)
[I/1970-01-01 00:00:15.018] [video.c         /00623] : conn_num(0),is_ap_up(1),is_conn_plat(0),is_need_mov_detecte(1),yyyfff(0),is_jpegdec_start(0),g_xvideo.isCS(0)
[I/1970-01-01 00:00:19.384] [video.c         /00623] : conn_num(0),is_ap_up(1),is_conn_plat(0),is_need_mov_detecte(1),yyyfff(0),is_jpegdec_start(0),g_xvideo.isCS(0)
[ERROR] [1970-01-01 08:00:22.217] [osal_gethost/00659] [osal.socket     ]:gethostbyname, return NULL
[ALWAY] [1970-01-01 08:00:22.217] [iot_dev_glbs/00251] [iot.dev.glbs    ]:===iot.dev.glbs try: udp://47.240.1.244:53====
[INFO ] [1970-01-01 08:00:22.225] [pprpc_create/03393] [pprpc           ]:pprpc(0x920c70) create
[ERROR] [1970-01-01 08:00:22.237] [pprpc_udp_wr/02039] [pprpc           ]:Failed to osal_udp_sendto, rc:118
[I/1970-01-01 00:00:23.748] [video.c         /00623] : conn_num(0),is_ap_up(1),is_conn_plat(0),is_need_mov_detecte(1),yyyfff(0),is_jpegdec_start(0),g_xvideo.isCS(0)
[INFO ] [1970-01-01 08:00:24.236] [pprpc_call_c/04844] [pprpc           ]:[pprpc_xglbs](0x920c70) call(GetServers), seq:0, run:2002ms, rc:-5
[ERROR] [1970-01-01 08:00:24.237] [iot_dev_glbs/00285] [iot.dev.glbs    ]:Failed to iot_dev_glbs_run pprpc_call_ctrl2bin_cmd(GetServers), rc:-5
[INFO ] [1970-01-01 08:00:24.249] [pprpc_delete/03534] [pprpc           ]:pprpc(0x920c70) delete 1
[INFO ] [1970-01-01 08:00:24.358] [pprpc_delete/03548] [pprpc           ]:pprpc delete 2
[INFO ] [1970-01-01 08:00:24.358] [pprpc_delete/03552] [pprpc           ]:pprpc delete 3
[INFO ] [1970-01-01 08:00:24.362] [pprpc_delete/03558] [pprpc           ]:pprpc delete 4
[INFO ] [1970-01-01 08:00:24.370] [pprpc_delete/03567] [pprpc           ]:pprpc delete 5
[INFO ] [1970-01-01 08:00:24.378] [pprpc_delete/03570] [pprpc           ]:pprpc delete 6
[INFO ] [1970-01-01 08:00:24.385] [pprpc_delete/03577] [pprpc           ]:pprpc delete 7
[INFO ] [1970-01-01 08:00:24.393] [pprpc_delete/03580] [pprpc           ]:pprpc delete done
[ALWAY] [1970-01-01 08:00:24.401] [iot_dev_glbs/00251] [iot.dev.glbs    ]:===iot.dev.glbs try: tcp://47.240.1.244:53====
[INFO ] [1970-01-01 08:00:24.412] [pprpc_create/03393] [pprpc           ]:pprpc(0x920c70) create
[ERROR] [1970-01-01 08:00:26.421] [osal_tcp_con/01366] [osal.socket     ]:Failed to connect timeout
[ERROR] [1970-01-01 08:00:26.421] [pprpc_connec/03682] [pprpc           ]:Failed to osal_tcp_connect, rc:-5
[ERROR] [1970-01-01 08:00:26.428] [iot_dev_glbs/00266] [iot.dev.glbs    ]:Failed to iot_dev_glbs_run pprpc_connect
[INFO ] [1970-01-01 08:00:26.438] [pprpc_delete/03534] [pprpc           ]:pprpc(0x920c70) delete 1
[INFO ] [1970-01-01 08:00:26.546] [pprpc_delete/03548] [pprpc           ]:pprpc delete 2
[INFO ] [1970-01-01 08:00:26.546] [pprpc_delete/03552] [pprpc           ]:pprpc delete 3
[INFO ] [1970-01-01 08:00:26.550] [pprpc_delete/03558] [pprpc           ]:pprpc delete 4
[INFO ] [1970-01-01 08:00:26.558] [pprpc_delete/03567] [pprpc           ]:pprpc delete 5
[INFO ] [1970-01-01 08:00:26.566] [pprpc_delete/03570] [pprpc           ]:pprpc delete 6
[INFO ] [1970-01-01 08:00:26.573] [pprpc_delete/03577] [pprpc           ]:pprpc delete 7
[INFO ] [1970-01-01 08:00:26.581] [pprpc_delete/03580] [pprpc           ]:pprpc delete done
[ALWAY] [1970-01-01 08:00:26.589] [iot_dev_glbs/00251] [iot.dev.glbs    ]:===iot.dev.glbs try: udp://47.252.5.225:53====
[INFO ] [1970-01-01 08:00:26.600] [pprpc_create/03393] [pprpc           ]:pprpc(0x920c70) create
[ERROR] [1970-01-01 08:00:26.611] [pprpc_udp_wr/02039] [pprpc           ]:Failed to osal_udp_sendto, rc:118
[I/1970-01-01 00:00:28.113] [video.c         /00623] : conn_num(0),is_ap_up(1),is_conn_plat(0),is_need_mov_detecte(1),yyyfff(0),is_jpegdec_start(0),g_xvideo.isCS(0)
[INFO ] [1970-01-01 08:00:28.611] [pprpc_call_c/04844] [pprpc           ]:[pprpc_xglbs](0x920c70) call(GetServers), seq:0, run:2002ms, rc:-5
[ERROR] [1970-01-01 08:00:28.612] [iot_dev_glbs/00285] [iot.dev.glbs    ]:Failed to iot_dev_glbs_run pprpc_call_ctrl2bin_cmd(GetServers), rc:-5
[INFO ] [1970-01-01 08:00:28.624] [pprpc_delete/03534] [pprpc           ]:pprpc(0x920c70) delete 1
[INFO ] [1970-01-01 08:00:28.733] [pprpc_delete/03548] [pprpc           ]:pprpc delete 2
[INFO ] [1970-01-01 08:00:28.733] [pprpc_delete/03552] [pprpc           ]:pprpc delete 3
[INFO ] [1970-01-01 08:00:28.737] [pprpc_delete/03558] [pprpc           ]:pprpc delete 4
[INFO ] [1970-01-01 08:00:28.745] [pprpc_delete/03567] [pprpc           ]:pprpc delete 5
[INFO ] [1970-01-01 08:00:28.753] [pprpc_delete/03570] [pprpc           ]:pprpc delete 6
[INFO ] [1970-01-01 08:00:28.760] [pprpc_delete/03577] [pprpc           ]:pprpc delete 7
[INFO ] [1970-01-01 08:00:28.768] [pprpc_delete/03580] [pprpc           ]:pprpc delete done
[ALWAY] [1970-01-01 08:00:28.776] [iot_dev_glbs/00251] [iot.dev.glbs    ]:===iot.dev.glbs try: tcp://47.252.5.225:53====
[INFO ] [1970-01-01 08:00:28.787] [pprpc_create/03393] [pprpc           ]:pprpc(0x920c70) create
// this then just kept going like this forever (this log also had no Internet-Connected AP nearby because i didnt trust it XD)
```

The `App verify failed!` line looks scary, but my cameras print it on every boot and run fine. The list of sensor names is the camera trying one driver after another until the GC0329 answers.

## help

```
msh />help
RT-Thread shell commands:
mac              - set_or_read_mac
rxsens           - do_rx_sens
txevm            - do_tx_evm
linkkey          - load config file
HD               - "HD"
sysdump          - sys dump
video            - video
wifi_demo        - wifi_demo command
rfcali_show_data - rfcali show data
rfcali_cfg_tssi_g - rfcali cfg tssi
rfcali_cfg_rate_dist - rfcali cfg rate_dist
rfcali_cfg_mode  - rfcali cfg mode
rfcali_cfg_tssi_b - rfcali cfg tssi
audio_dump       - audio_dump
wdg_stop         - wdg_stop
wdg_refresh      - wdg_refresh
wdg_start        - wdg_start
reboot           - reboot system
set_log          - set_log on or off
stack            - rt_hw_stack_print
mic_aec_play     - test aec play
resetenv         - Reset all envrionment variable to default.
getvalue         - Get an envrionment variable by name.
saveenv          - Save all envrionment variables to flash.
printenv         - Print all envrionment variables.
setenv           - Set an envrionment variable.
netio_init       - netio server
ntp_sync         - Update time by NTP(Network Time Protocol)
ping             - ping network host
mqtt_unsubscribe - mqtt unsubscribe topic
mqtt_subscribe   - mqtt subscribe topic
mqtt_publish     - mqtt publish message to specified topic
mqtt_stop        - stop mqtt client
mqtt_start       - startup mqtt client
mq_pub_test      - publish mqtt msg
psram_mem_api_test - psram_mem_api_test
list_fd          - list file descriptor
list_device      - list device in system
list_timer       - list timer in system
list_mempool     - list memory pool in system
list_memheap     - list memory heap in system
list_msgqueue    - list message queue in system
list_mailbox     - list mail box in system
list_mutex       - list mutex in system
list_event       - list event in system
list_sem         - list semaphore in system
list_thread      - list thread
version          - show RT-Thread version information
help             - RT-Thread shell help.
free             - Show the memory usage in the system.
time             - Execute command with time.
ps               - List threads in the system.
netstat          - list the information of TCP / IP
dns              - list the information of dns
ifconfig         - list the information of network interfaces
echo             - echo string to file
df               - disk free
mkfs             - format disk with file system
mkdir            - Create the DIRECTORY.
pwd              - Print the name of the current working directory.
cd               - Change the shell working directory.
rm               - Remove(unlink) the FILE(s).
cat              - Concatenate FILE(s)
mv               - Rename SOURCE to DEST.
cp               - Copy SOURCE to DEST.
ls               - List information about the FILEs.
fal              - FAL (Flash Abstraction Layer) operate.
date             - get date and time or set [year month day hour min sec]
wifi             - wifi command
```

Some notes, from trying them and from reading the code:

- `fal read` works. `fal write` and `fal erase` say they worked, but don't change anything.
- `HD` is a stress test that never ends. Only a reset gets you out.
- `rxsens` and `txevm` are radio test commands. `rxsens` stops normal Wi-Fi operation.
- `wifi w0 join <name> <password>` joins a network, but the stock firmware forgets it after a reboot. Lite saves it.
- `reboot` resets the chip, and that's enough to get into the bootloader without CEN if your tool is quick.

## wifi help

```
msh />wifi help
wifi help     - Help information
wifi cfg SSID PASSWORD - Setting your router AP ssid and pwd
wifi          - Do the default wifi action
wifi wlan_dev scan
wifi wlan_dev join SSID PASSWORD
wifi wlan_dev bjoin BSSID PASSWORD
wifi wlan_dev ap SSID [PASSWORD]
wifi wlan_dev up
wifi wlan_dev down
wifi wlan_dev rssi
wifi wlan_dev status
```

## fal probe

```
msh />fal probe
No flash device or partition was probed.
Usage: fal probe [dev_name|part_name]   - probe flash device or partition by given name.
[I/FAL] ==================== FAL partition table ====================
[I/FAL] | name       | flash_dev        |   offset   |    length  |
[I/FAL] -------------------------------------------------------------
[I/FAL] | bootloader | beken_onchip_crc | 0x00000000 | 0x0000f000 |
[I/FAL] | app        | beken_onchip_crc | 0x00010000 | 0x00130000 |
[I/FAL] | download   | beken_onchip     | 0x00154000 | 0x000a9000 |
[I/FAL] =============================================================
```

## ps

```
msh />ps
thread   pri  status      sp     stack size max used left tick  error
-------- ---  ------- ---------- ----------  ------  ---------- ---
ppmq5      5  suspend 0x00436cdc 0x004378f0 0x00001000    54%    0x00000005 000
upnpc4     5  suspend 0x00435c2c 0x00436a78 0x00001000    19%    0x0000000a 000
ble        6  suspend 0x00434c94 0x004357b8 0x00000c00    26%    0x00000005 000
tfrecord   5  suspend 0x004342e4 0x00434a18 0x00000800    09%    0x0000000a 000
audio_en   5  suspend 0x00432fe4 0x00433f00 0x00001000    15%    0x00000001 000
jpeg_str   5  suspend 0x0042ff94 0x00432668 0x00002800    07%    0x00000007 000
video_in   4  suspend 0x0042fae4 0x0042fe18 0x00000400    32%    0x00000001 000
ble work  20  suspend 0x0042f020 0x0042f730 0x00000800    42%    0x00000006 000
xrpc.w3    5  suspend 0x0042df34 0x0042ee28 0x00001000    21%    0x00000003 000
xrpc.r2    5  suspend 0x0042ce84 0x0042dd40 0x00001000    10%    0x00000007 000
unpack1    5  suspend 0x0042bdd4 0x0042cc88 0x00001000    08%    0x0000000a 000
vtask_wo   5  suspend 0x0042ac7c 0x0042bb68 0x00001000    17%    0x0000000a 000
ut_manag   5  suspend 0x0042a064 0x0042abb0 0x00000c00    22%    0x00000009 000
core_thr   2  suspend 0x00429770 0x00429ea8 0x00000800    18%    0x00000005 000
wpas_thr   5  suspend 0x00428538 0x004293f0 0x00000fa0    05%    0x00000005 000
kmsgbk     3  suspend 0x00427258 0x004279d0 0x00000800    06%    0x00000005 000
tshell    20  ready   0x00425170 0x00427018 0x00002000    10%    0x00000001 000
saradc_i  18  suspend 0x004230c0 0x00425030 0x00002000    02%    0x00000003 000
jpegdec    5  suspend 0x00422b9c 0x00422f00 0x00000400    15%    0x0000000a 000
tcpip      4  suspend 0x0042227c 0x004229a8 0x00000800    37%    0x00000001 000
tidle     31  ready   0x00404f38 0x004050c0 0x00000200    23%    0x00000020 000
timer      5  suspend 0x004051f4 0x00406170 0x00001000    35%    0x00000004 000
```

`ppmq5`, `xrpc.*`, `unpack1`, `upnpc4` and `vtask_wo` belong to the cloud part. `jpeg_str` is the capture thread that Lite hooks into.

## list_device

```
msh />list_device
device           type         ref count
-------- -------------------- ----------
flash0   Block Device         0
rtc      RTC                  0
wdt      Miscellaneous Device 0
sys_ctrl Miscellaneous Device 0
sd0      Block Device         0
gpio     Miscellaneous Device 0
disk0    Block Device         0
ap       Network Interface    0
w0       Network Interface    0
voice    Pipe                 1
mic      Sound Device         1
sound    Sound Device         0
uart2    Character Device     2
uart1    Character Device     0
```

## netstat

```
msh />netstat
Active PCB states:
Listen PCB states:
#0 local port 20190 state: LISTEN
TIME-WAIT PCB states:
Active UDP PCB states:
#0 0 0.0.0.0:20190 <==> 0.0.0.0:0
#1 0 0.0.0.0:67 <==> 0.0.0.0:0
```

Port 20190 is the vendor's protocol. With Lite it's closed, and port 8080 is open instead.

## ifconfig

```
msh />ifconfig
network interface: ap
MTU: 1500
MAC: 00 00 00 00 00 00
FLAGS: UP LINK_UP ETHARP BROADCAST IGMP
ip address: 192.168.9.252
gw address: 192.168.9.252
net mask  : 255.255.255.0
network interface: w0 (Default)
MTU: 1500
MAC: 00 00 00 00 00 00
FLAGS: UP LINK_DOWN ETHARP BROADCAST IGMP
ip address: 0.0.0.0
gw address: 0.0.0.0
net mask  : 0.0.0.0
dns server #0: 192.168.9.252
dns server #1: 192.168.9.252
```

`ap` is the camera's own hotspot, `w0` is your Wi-Fi. The MAC addresses are zeroed.

## version

```
msh />version
 \ | /
- RT -     Thread Operating System
 / | \     3.1.0 build Jun 12 2024
 2006 - 2018 Copyright by rt-thread team
current firmware name: (NULL), version: (NULL), timestamp: 0
```

## fal write, the liar

```
msh />fal write 0x41000 171 205 239 190
Write data success. Start from 0x00041000, size is 4.
Write data: 171 205 239 190 .
msh />fal read 0x41000 16
Read data success. Start from 0x00041000, size is 16. The data is:
Offset (h) 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F
[00041000] FF FF FF FF FF FF FF FF FF FF FF FF FF FF FF FF ................
```

It says success and shows the bytes, and then they aren't there. `fal erase` does the same.

## The rest we tried

| Command | What happened |
|---|---|
| `wifi w0 scan` | lists the networks around you with MAC, signal and channel. The speed column is always 0 |
| `wifi w0 status` | network name, MAC, channel and signal. Without a connection, the signal is a made-up number like `1381412` |
| `wifi w0 rssi` | same thing, `rssi=1442888`. Great reception! |
| `wifi ap down` | turns the camera's hotspot off |
| `wifi` | `ssid is null or bssid is invalid/disabled` when no network is set |
| `dns` | the two DNS servers |
| `ping` | works for other devices on the network, but the camera can't ping itself |
| `printenv` | `[Flash]ENV isn't initialize OK.` |
| `df` | `dfs_statfs failed.` |
| `ls /` | `flash0`, `flash1`, `sd` and `romfs`. The two flash folders are empty, `sd` is the SD card |
| `mqtt_start` | starts a sample MQTT client, which prints `connect err!`. `mqtt_stop` didn't print anything of its own |
| `video` | `video open/close`. `video open` starts the camera |
| `set_log`, `set_log off`, `set_log 0` | print nothing, and the console keeps talking |
| `wifi_demo` | nothing |

I have no output saved from the other commands. Be careful with `mkfs`, `rm`, `resetenv`, `saveenv` and the `rfcali_cfg` ones, going by their descriptions they change or delete things.
