# Kinect Advanced Recorder for Windows

[Back to the main page](../README.md)

## What you need

- Windows 10 or 11, 64-bit
- A graphics card with OpenGL 4.5
- For live use: a Kinect v2 with its power adapter and a USB 3 port, or a Kinect 360 with its power adapter

## Install

1. **Install the Kinect driver.** You can skip this if you only open recordings.
   - Kinect v2 (Xbox One): [Kinect for Windows SDK 2.0](https://www.microsoft.com/en-us/download/details.aspx?id=44561)
   - Kinect 360 (v1): [Kinect for Windows SDK 1.8](https://www.microsoft.com/en-us/download/details.aspx?id=40278)
2. **Download** `KinectAdvancedRecorder-Windows.zip` from the [latest release](../../../releases/latest).
3. **Unzip the whole folder.** Keep all the files together.
4. **Run** `KinectAdvancedRecorder.exe`.

The app is not code-signed, so Windows may show a warning. If you downloaded it from this page, choose **More info**, then **Run anyway**.

The [guide](../docs/GUIDE.md) explains every tab and tool.

## Two Kinects

This is experimental. It only works with **one Kinect v2 and one Kinect 360 together**. Two of the same kind are not supported.

## Build it yourself

On Linux, or in WSL on Windows, run this in the `windows` folder:

```sh
sudo apt install g++-mingw-w64-x86-64 libz-mingw-w64-dev
bash build.sh
```

This makes `build-win/KinectAdvancedRecorder.exe`. Put `ffmpeg.exe` and `XefRecorder.exe` from the release next to it.

| Folder | What is in it |
| --- | --- |
| `src` | The app |
| `helper` | `XefRecorder`, which records `.xef` files through the Kinect SDK |
| `res` | The app icon and version info |
