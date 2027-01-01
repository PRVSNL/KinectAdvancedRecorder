<p align="center"><img src="docs/icon.png" width="120" alt="Kinect Advanced Recorder icon"></p>

<h1 align="center">Kinect Advanced Recorder</h1>

<p align="center">View, record and export Kinect point clouds on Windows and Mac, in up to 4K.</p>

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
- **Background removal** and cleanup of floating specks
- **Point clouds for Blender:** every frame as a `.ply` file, with an import script
- **3D scanning** to PLY, OBJ, STL or GLB
- **NDI output** for TouchDesigner and phones
- **Frame generation:** 60 to 150 fps from the Kinect's 30
- **Two Kinects at once** (experimental, Windows only)

| Video export | Background removal | Two Kinects | Settings |
| :---: | :---: | :---: | :---: |
| ![Video export](docs/images/output.png) | ![Background removal](docs/images/background-removal.png) | ![Two Kinects](docs/images/two-kinects.png) | ![Settings](docs/images/settings.png) |

## Installation

Each version has its own page with steps and requirements:

| | Windows | Mac |
| --- | --- | --- |
| **Instructions** | [Windows version](windows/README.md) | [Mac version](mac/README.md) |
| **Computer** | Windows 10 or 11 | Apple Silicon, macOS 12 or newer |
| **Kinect** | Kinect v2 (Xbox One) or Kinect 360 | Kinect v2 (Xbox One) |
| **Two Kinects at once** | Yes, experimental | No |
| **Body tracking** | Yes | Only in recordings made on Windows |
| **Records `.xef` with** | Microsoft's Kinect SDK | Its own recorder |

## Quick start

1. Click **Live Kinect**, or drop a `.xef` file into the window.
2. Pick a style in the **Look** tab.
3. Drag to turn the view and scroll to zoom.
4. Press **Record video**. **Record .xef** saves the raw Kinect data instead, so you can film it again later from any angle.

Everything else is in the [guide](docs/GUIDE.md).

## What is in this project

| Folder | What is in it |
| --- | --- |
| [`windows`](windows) | The Windows version |
| [`mac`](mac) | The Mac version and its installer |
| [`docs`](docs) | The guide and pictures |
| [`third_party`](third_party) | Libraries by others, used by both |

## License

The code is under the [MIT License](LICENSE). Libraries and tools by others keep their own licenses, listed in [THIRD-PARTY.md](THIRD-PARTY.md).

Not affiliated with or endorsed by Microsoft. Kinect, Xbox and Windows are trademarks of Microsoft. NDI is a registered trademark of Vizrt NDI AB.
