# Kinect Advanced Recorder for Mac

[Back to the main page](../README.md)

The Mac version of Kinect Advanced Recorder: see an Xbox One Kinect (Kinect v2) as a live 3D point cloud, and record it
as video, pictures, `.xef` files, 3D models or point clouds. It has the same interface as the Windows version.

## What you need

- A Mac with Apple Silicon, such as an M2 MacBook Pro, and macOS 12 or newer
- An Xbox One Kinect with the **Kinect adapter** (the box with its own power plug and USB cable)
- If your Mac only has USB-C ports: a USB-C to USB-A adapter that supports **USB 3** (5 Gb/s)
- [Homebrew](https://brew.sh)

## Install

1. Download `KinectAdvancedRecorder-Mac.zip` from the [latest release](../../../releases/latest) and unzip it.
2. Open **Terminal**, type `bash ` with a space after it, drag `install.sh` into the window and
   press Return.
3. It asks whether you want NDI too. Type `y` if you send the view to TouchDesigner, OBS or a phone.
4. Wait. It downloads and builds everything, then opens the app.

The app is in the Applications folder inside your home folder. Keep the hidden folder `.kinect-recorder-build` in your
home folder: the app uses the driver inside it.

## Start

1. Plug the Kinect's power in first, then USB straight into the Mac, without a hub.
2. Open the app and click **Live Kinect**. The first start can take a minute or two.

Recordings and pictures go to `Movies/Kinect Advanced Recorder`, unless you pick another folder under **Output**.

## Where things are

| Tab | What it does |
|---|---|
| Look | Color, infrared, rainbow, shaded and more, the Afterimage preset, and your own presets |
| Adjust | Point size and density, exposure, effects, clean edges, crop |
| Camera | Views, lens, mirror, motion lock (gimbal), follow a spot, camera moves |
| Accessories | Frustum, floor, cube |
| Output | MP4, MOV, ProRes and PNG with transparency, up to 4K. Sound, pictures and `.xef` recording |
| Tools | 3D scan, NDI, background removal, speck removal, point clouds for Blender, frame generation |
| Settings | Second display, color themes, devices, interface size |

## Shortcuts

| Keys | |
|---|---|
| Cmd+R | Record video |
| Cmd+E | Record `.xef` |
| Cmd+S | Save a picture |
| Cmd+F | Full screen |
| Tab, N, T | Hide everything, the panel or the timeline |
| R | Reset the view |

## Different from Windows

- No body tracking on the live Kinect. That part exists only in Microsoft's Windows software, so skeletons, body colors
  and following a head need a recording made on Windows. Following a clicked spot works.
- One Kinect at a time, and only the Xbox One model.
- `.xef` files follow the format of Microsoft's Kinect Studio. They hold no skeletons or sensor telemetry, because the
  Mac driver does not give those. In Kinect Studio, use the 2D view to see infrared.

## If it does not connect

- Unplug the Kinect's **power** for 10 seconds, not only its USB cable.
- Use another cable or port. A charging cable or a USB 2 adapter is too slow.
- Close every other app that uses the Kinect.
- To see what the driver says, run this in Terminal:
  `"$HOME/Applications/Kinect Advanced Recorder.app/Contents/MacOS/KinectAdvancedRecorder"`

## Repair older recordings

Recordings made with the first Mac version do not open in Kinect Studio. This writes one again in the right format:

```sh
"$HOME/Applications/Kinect Advanced Recorder.app/Contents/MacOS/KinectAdvancedRecorder" --repair old.xef new.xef
```

## Remove

Delete `Kinect Advanced Recorder` from Applications and the folder `.kinect-recorder-build` from your home folder.

The code is under the [MIT License](../LICENSE). Libraries by others keep their own licenses, listed in
[THIRD-PARTY.md](../THIRD-PARTY.md).
