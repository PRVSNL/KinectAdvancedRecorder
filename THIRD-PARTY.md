# Third-party software

## In the source code

| Name | License | Where |
| --- | --- | --- |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT | [third_party/imgui/LICENSE.txt](third_party/imgui/LICENSE.txt) |
| [GLFW](https://www.glfw.org) | zlib/libpng | [third_party/glfw/LICENSE.md](third_party/glfw/LICENSE.md) |
| [miniaudio](https://miniaud.io) | Public domain or MIT-0 | [third_party/miniaudio/LICENSE](third_party/miniaudio/LICENSE) |
| [OpenGL header](https://github.com/KhronosGroup/OpenGL-Registry) by Khronos | MIT | [third_party/gl](third_party/gl), Mac only |

The built app also contains [zlib](https://zlib.net) (zlib license). The `.xef` layout follows the notes in KinectXEFTools by Isaac Wang (MIT).

## Ideas

No code was taken from these projects, but they deserve the credit:

- **Remove specks** uses the same idea as the radius outlier filter of [Open3D](https://github.com/isl-org/Open3D) (MIT): a point with too few neighbours is a stray.
- [Kinect Lab](https://github.com/cobanov/kinect-lab) by Mert Cobanov (MIT) inspired this tool and the **Nothing moves** option for 3D scans.

## In the Windows download

`ffmpeg.exe` is a separate program that the app starts to write video files. It is the unmodified "essentials" build of FFmpeg 9.0.2 from [gyan.dev](https://www.gyan.dev/ffmpeg/builds/), under the **GNU General Public License, version 3**. The license text is in the download as `ffmpeg-LICENSE.txt`. The source code is at [ffmpeg.org](https://ffmpeg.org/download.html), and the libraries built into it are listed at gyan.dev.

## Downloaded by the Mac installer

The installer builds [libfreenect2](https://github.com/OpenKinect/libfreenect2) (Apache 2.0 or GPL 2), the open source Kinect driver. Through Homebrew it gets GLFW, libusb, libjpeg-turbo, CMake and [ffmpeg](https://ffmpeg.org) (GPL).

## Not included

The Kinect SDKs (Microsoft) and the NDI library (Vizrt NDI AB) are not part of this project. The app uses them if they are installed on your computer.
