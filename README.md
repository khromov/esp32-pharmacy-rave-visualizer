# Pharmacy Rave Visualizer

Pharmacy rave visualizer for the [Waveshare ESP32-S3-Touch-AMOLED-1.43C](https://www.waveshare.com/esp32-s3-touch-amoled-1.43c.htm?&aff_id=202794) (affiliate link). Reacts to music via the microphone. Tap the screen to change scenes.

![All eleven scenes, one after another](scenes.gif)

## Install

You need [arduino-cli](https://arduino.github.io/arduino-cli/latest/installation/) with the `esp32` core, version 3.3.11.

```sh
git clone --recurse-submodules https://github.com/khromov/esp32-pharmacy-rave-visualizer.git
cd esp32-pharmacy-rave-visualizer
./build.sh /dev/cu.usbmodem101
```

Change the last part to your board's port.

## Make your own scene

See [SCENES.md](SCENES.md). You can try scenes on your computer, no board needed.

## Thanks

The screen, touch and microphone code comes from [PopkaStudio](https://github.com/PopaSpinka/PopkaStudio).
