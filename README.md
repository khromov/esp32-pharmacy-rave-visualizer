# Pharmacy Rave Visualizer

A pharmacy sign that went to a rave. It listens to your music and dances to the beat.

![All eleven scenes, one after another](scenes.gif)

It runs on the [Waveshare ESP32-S3-Touch-AMOLED-1.43C](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.43C), a small round screen with microphones. Play some music near it. Tap the screen for the next scene.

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
