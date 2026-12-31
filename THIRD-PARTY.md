# Third-party software

## In the source code

| Name | License | Where |
| --- | --- | --- |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT | [third_party/imgui/LICENSE.txt](third_party/imgui/LICENSE.txt) |
| [GLFW](https://www.glfw.org) | zlib/libpng | [third_party/glfw/LICENSE.md](third_party/glfw/LICENSE.md) |
| [miniaudio](https://miniaud.io) | Public domain or MIT-0 | [third_party/miniaudio/LICENSE](third_party/miniaudio/LICENSE) |

The built app also contains [zlib](https://zlib.net) (zlib license). The `.xef` layout follows the notes in KinectXEFTools by Isaac Wang (MIT).

## In the release download

`ffmpeg.exe` is a separate program that the app starts to write video files. It is the unmodified "essentials" build of FFmpeg 9.0.2 from [gyan.dev](https://www.gyan.dev/ffmpeg/builds/), under the **GNU General Public License, version 3**. The license text is in the download as `ffmpeg-LICENSE.txt`. The source code is at [ffmpeg.org](https://ffmpeg.org/download.html), and the libraries built into it are listed at gyan.dev.

## Not included

The Kinect SDKs (Microsoft) and the NDI library (Vizrt NDI AB) are not part of this project. The app uses them if they are installed on your PC.
