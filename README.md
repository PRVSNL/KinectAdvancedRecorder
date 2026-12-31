<p align="center"><img src="docs/icon.png" width="120" alt="Kinect Advanced Recorder icon"></p>

<h1 align="center">Kinect Advanced Recorder</h1>

<p align="center">View, record and export Kinect point clouds on Windows, in up to 4K.</p>

<p align="center">
  <a href="../../releases/latest"><b>Download</b></a> ·
  <a href="docs/GUIDE.md">Guide</a> ·
  <a href="LICENSE">MIT License</a>
</p>

![Kinect Advanced Recorder](docs/images/App-Screenshot.png)

## Features

- **Live or recorded:** use a connected Kinect, or open `.xef` files from Kinect Studio
- **Move the camera freely** in 3D, live and in recordings
- **Video up to 4K** as MP4, MOV or MKV, with sound, encoded on your graphics card
- **Transparent video** as ProRes 4444 or PNG pictures
- **Background removal**
- **Point clouds for Blender:** every frame as a `.ply` file, with an import script
- **3D scanning** to PLY, OBJ, STL or GLB
- **NDI output** for TouchDesigner and phones
- **Frame generation:** 60 to 150 fps from the Kinect's 30
- **Two Kinects at once** (experimental)

| Video export | Background removal | Two Kinects | Settings |
| :---: | :---: | :---: | :---: |
| ![Video export](docs/images/output.png) | ![Background removal](docs/images/background-removal.png) | ![Two Kinects](docs/images/two-kinects.png) | ![Settings](docs/images/settings.png) |

## Installation

1. **Install the Kinect driver.** You can skip this if you only open recordings.
   - Kinect v2 (Xbox One): [Kinect for Windows SDK 2.0](https://www.microsoft.com/en-us/download/details.aspx?id=44561)
   - Kinect 360 (v1): [Kinect for Windows SDK 1.8](https://www.microsoft.com/en-us/download/details.aspx?id=40278)
2. **Download** `KinectAdvancedRecorder.zip` from the [latest release](../../releases/latest).
3. **Unzip the whole folder.** Keep all the files together.
4. **Run** `KinectAdvancedRecorder.exe`.

The app is not code-signed, so Windows may show a warning. If you downloaded it from this page, choose **More info**, then **Run anyway**.

### What you need

- Windows 10 or 11, 64-bit
- A graphics card with OpenGL 4.5
- For live use: a Kinect v2 with its power adapter and a USB 3 port, or a Kinect 360 with its power adapter

## Quick start

1. Click **Live Kinect**, or drop a `.xef` file into the window.
2. Pick a style in the **Look** tab.
3. Drag to turn the view and scroll to zoom.
4. Press **Record video**. **Record .xef** saves the raw Kinect data instead, so you can film it again later from any angle.

Everything else is in the [guide](docs/GUIDE.md).

## Two Kinects

This is experimental. It only works with **one Kinect v2 and one Kinect 360 together**. Two of the same kind are not supported.

## Build it yourself

On Linux, or in WSL on Windows:

```sh
sudo apt install g++-mingw-w64-x86-64 libz-mingw-w64-dev
bash build.sh
```

This makes `build-win/KinectAdvancedRecorder.exe`. Put `ffmpeg.exe` and `XefRecorder.exe` from the release next to it.

## License

The code is under the [MIT License](LICENSE). Libraries and tools by others keep their own licenses, listed in [THIRD-PARTY.md](THIRD-PARTY.md).

Not affiliated with or endorsed by Microsoft. Kinect, Xbox and Windows are trademarks of Microsoft. NDI is a registered trademark of Vizrt NDI AB.
