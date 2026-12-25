# Changelog

What changed in Lite, newest first. All of it ran on my three cameras at some point, but not every version ran on every camera. Some versions were only test builds.

## v7.44

- **Fixed:** the web page loaded slowly. The camera sent the 9 KB start page in about 225 tiny pieces. Now it collects the text and sends about 9 bigger ones. On camera 1 the page went from typically 127 ms to 39 ms, and the slowest load from 709 ms to 98 ms.
- **Fixed:** the browser's request for a tab icon got the whole start page as an answer. Now it gets an empty reply.

## v7.43

- **Fixed:** videos made from the camera's pictures looked stretched. The JPEG header had 640x480 in the field for the pixel shape, so players showed 4:3 pictures as 16:9. This affected snapshots, the stream, timelapse pictures and recordings. Old files on the card stay as they are.

## v7.42

- **Fixed:** the temperature and battery readings could freeze until the next reboot. Both use the same ADC. If they got in each other's way, the vendor code left the ADC open after a timeout, and nothing could use it again. Now they take turns, and a timeout cleans up after itself. On v7.40 it locked up after 169 fast readings in one test. On v7.42 I got 8951 readings in 5 minutes without a failure.
- **New:** the camera measures its temperature right after booting and shows it on `/temp`.

## v7.41

- **New:** timelapse. It saves a picture to the SD card every 1 to 86400 seconds. It's off after a reboot, and it can't run at the same time as a video recording.

## v7.40

- **Removed:** dumping all sensor registers at once. It could hang the sensor bus until the camera was completely without power. Reading single registers still works.

## v7.38 and v7.39

- **Fixed:** a failed read from the image sensor could be reported as successful. After a timeout, the vendor's I2C driver also kept a pointer to memory that was no longer in use.
- **Fixed:** the chip rebooted over and over if the sensor didn't answer. Now it boots without a picture, and you can still open the web page.

## v7.35 to v7.37

- **New:** a boot log on `/boots`. It survives reboots and shows up to 50 events.
- The status on the start page is shorter, with the technical details folded away. All settings can now be reached from the page.

## v7.33 and v7.34

- **Fixed:** gaps in the sound while recording to the SD card. The card can block for over half a second, but the microphone buffer only held 320 ms. It now holds 800 ms at 8 kHz. Higher sample rates can still lose some sound.
- **Fixed:** the vendor code threw away sound when the microphone delivered less than a full block.

## v7.32

- **New:** recordings can be cut into files of 60 to 600 seconds.
- **Fixed:** the vendor's recorder didn't check whether it got more memory for its index. That could have gone wrong with long files.
- **Fixed:** the sound length in the AVI header was twice the real one.
- **Fixed:** every finished recording erased a flash sector to save the time. Now that happens once an hour at most.

## v7.29 to v7.31

- **New:** login with a user name and password. It can be switched off, and the password can be changed in the browser.
- **New:** uptime, the reason for the last start and the camera's ID on the status page, and a shutdown button.

## v7.27 and v7.28

- **New:** microphone gain with a slider, sample rates from 8 to 48 kHz, and an option for sound at half the data rate (G.711 µ-law).
- **Fixed:** recordings always claimed 8 kHz sound, whatever the microphone was set to.

## v7.25 and v7.26

- **New:** dim mode for the blue LED. From v7.26 on, it also works while the camera connects at boot.
- Small network packets go out right away instead of waiting for a reply to the previous ones. This was meant to make the stream smoother.

## v7.22 to v7.24

- **Fixed:** flat gray pictures in the dark. If a picture came out smaller than the minimum size, the JPEG encoder kept raising the quality until it reached a step that only gives gray. Lite now stops it before that. It took three versions to stop it early enough.

## v7.21

- **Fixed:** a stuck sensor bus stayed stuck until a reboot. The camera part now restarts by itself. Since v7.38, a failed register read no longer triggers that restart.

## v7.20

- **Fixed:** sensor registers sometimes read as 0 or got written to the wrong place. A second vendor thread was using the sensor at the same time to switch between day and night. Now only one thread talks to it.
- **Fixed:** the night setting didn't stay. The same thread overwrote it within a second.

## v7.19

- **Fixed:** a typo in a setting could write to a random sensor register. Every number is checked now.
- **Fixed:** a browser connection that sends nothing blocked everyone else for 3 seconds. Now it's 1 second.

## v7.17

- **Fixed:** flip and mirror added up with every click. The same setting now always gives the same picture, also after a reboot.

## v7.14, v7.16 and v7.18

- **New:** chip temperature on `/temp`. I calibrated it against a thermal camera. Every chip is a bit different, so since v7.18 each camera can have its own calibration.

## v7.15

- **New:** settings can be saved, so they are still there after a reboot.

## v7.12 and v7.13

- **New:** Wi-Fi signal, a network scan and the stream's data rate on `/net`.

## v7.10 and v7.11

- **Fixed:** recordings of 0 bytes and damaged folders on the SD card. The SD driver never finished its last write, so a reboot threw it away. The first attempt in v7.10 wasn't enough, v7.11 fixed it.
- **Fixed:** picture and sound in a recording had slightly different lengths. Each file now gets its real frame rate.
- **Fixed:** a failed upload could destroy the old file with the same name. Uploads no longer overwrite anything.

## v7.9

- **New:** file browser for the SD card on `/files`.
- **Fixed:** recordings played 40 % too fast. The vendor code always wrote 10 pictures per second into the file, but the camera makes about 7.

## v7.4 to v7.7

- **Fixed:** the JPEG encoder got stuck, and the picture with it. This happened when the minimum picture size was too high for a dark or plain scene. A watchdog now goes back to the default quality, and restarts the camera part if that doesn't help.
- **Fixed:** the picture was darker after the camera part restarted, because it came back with a different exposure setting than at boot.

## v7.2 and v7.3

- **New:** the camera has its own name in the router.
- **New:** a double click on the button opens the rescue hotspot.
- **Fixed:** the first pictures after a wake-up were washed out. The camera is always on by default now.

## v7 and v7.1

- **New:** web page with the settings, JPEG quality, and bigger picture buffers.

## v6 to v6.5

- **New:** sound, alone or together with the video.
- **Fixed:** the camera recorded without being asked. Now it only records when you tell it to, in the browser or with the button.

## v4 and v5

- **New:** snapshots, SD recording and the battery reading.
- **Fixed:** the camera talked to servers on the internet and used Chinese time. It now asks the router for the time and uses German time.

## v2 and v3

- **Fixed:** the camera forgot the Wi-Fi after a reboot.
- **Fixed:** the setup hotspot opened next to a working Wi-Fi connection, because the camera checked for its cloud and not for Wi-Fi.
- **Fixed:** the stream paused for 1 to 2 seconds. With the cloud code idle and Wi-Fi power saving off, those pauses were gone in a 60 second test. Longer tests later showed pauses caused by my router, see the [README](README.md).
- The serial console is quiet.

## v1

- First version: the video as MJPEG over HTTP, without cloud and without the motion detection that stopped the stream.
