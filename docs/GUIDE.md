# Guide

[Back to the main page](../README.md)

## Layout

```text
Top bar      Open, Live Kinect, Record. The arrows close the timeline and the settings panel.
Right side   Tabs: Look, Adjust, Camera, Accessories, Output, Tools, System, Settings
Keys         Tab hide everything | N settings panel | T timeline | F11 fullscreen
             F9 record video | F10 record .xef | F12 save image
             Space play | I start | O end | K camera key
             L lock view | R reset view | W A S D Q E fly (Shift = faster)
Mouse        left or middle drag orbit | right drag or Shift+drag pan | wheel zoom
             double-click a spot to follow it | Ctrl+double-click to stop
             right-click for a menu: angles, saved views, look, antialiasing, fullscreen
Resize       drag the edge of the settings panel or the timeline; double-click it to reset
```

## Numbers

Drag a slider to change it, or click its number, type a value and press Enter.
System > Reset all settings returns to first-start settings and keeps your saved presets.

## Follow a face or spot (Camera)

Pick a spot, for example a face, and the camera stays centred on it. In a recording the app
tracks the whole clip first, so the smoothing has no delay. Live, it follows with a small delay.
"Follow the nearest head" uses the Kinect's body tracking and needs a body stream in the file.
Raise Steadiness for a gimbal feel. The line under the timeline shows where tracking is sure.

## Looks

Raw is Kinect Studio's grey point cloud: 0.5 to 8 m, brightness repeating every 4 m.
The other Kinect Studio looks use its own formulas too. Color also drops "ghost" points,
which Kinect Studio does not do (Adjust > Color > Remove color ghosts).
The calibration stored in each .xef by Kinect Studio is used automatically.
Afterimage is under My presets. My presets are kept in %APPDATA%\KinectCloud\presets.txt.
Adjust > Points > Scatter removes the plus-shaped line and moire in straight-on views.

## 4K with more points

Fine 4K (top bar) renders in 4K with points that keep their pixel size, so they are smaller and
spread apart. Then raise Density in Adjust > Points. The preview shows the 4K frame shrunk to
fit. The two parts are also separate switches: Output > Finer points, Full-size preview.

## Gimbal (Camera)

Lock rotation X, Y, Z: when the Kinect itself turns, the scene is turned back and stays in its
original position. Works live, in recordings and in exports. It needs a room with some shape in
view: one bare wall is not enough. "Hold position" also undoes carrying the Kinect around.

## 3D scan (Tools)

Fit the blue box around the object, press Start scanning, and walk slowly around it, or turn the
object with the table outside the box. Finish, then Save 3D model as PLY, OBJ, STL or GLB.
All open in Blender with File > Import, in metres. Also works on recordings.
Turn on Nothing moves to scan one side with the Kinect on a stand. It suits flat or plain
things, such as a wall relief, where normal scanning slips.
Shiny, black and see-through things scan badly, because the Kinect cannot measure them.

## NDI (Tools)

Shares the view on your network as "Kinect Advanced Recorder": NDI In TOP in TouchDesigner,
or an NDI viewer app on a phone on the same Wi-Fi. For phones choose the 540p size. If the phone lists Kinect
Advanced Recorder but the app says "waiting for a viewer", allow it in Windows Firewall.
Uses the NDI library from TouchDesigner, NDI Tools or https://ndi.link/NDIRedistV6

## Frame generation (Tools)

2x to 5x moves the points between sensor frames, for 60 to 150 fps. Live, it adds one sensor
frame (1/30 s) of delay. Very fast hands can still smear a little.

## Settings

```text
UI scale     70 to 200 %. Also Ctrl and + or -, and Ctrl + 0 for 100 %.
Displays     Clone the view to another monitor, or move it there. The small arrow in the corner
             of the view pops it out as its own window; drag it to any monitor. F11 there fills
             that screen, Esc puts it back. Also in the right-click menu: Duplicate to, Pop out.
Also here    color themes, default file types, default Kinect, microphone, headphones, encoder.
```

## Sound (Output)

Record sound adds a microphone to videos. .xef recordings get a .wav with the same name; keep
the two together and the app plays and exports them together. Automatic picks the Kinect's own
microphones if Windows lists them, else the Windows default. They are quiet: try Mic boost
15 to 25 dB. Listen live plays the microphone back at once; use headphones, or it howls.
Sound delay lines sound and picture up. Clap once on camera to check.

## Transparent video and pictures (Output > Video > File type)

ProRes 4444 is one .mov for After Effects, Premiere, DaVinci Resolve or Final Cut. PNG pictures
gives one numbered .png per frame in a folder of its own. Both work with Record video and with
Export every frame. Turn Transparent off for a black background. Sound goes into the .mov, or
beside the pictures as a .wav. ProRes and PNG are made by the processor: if a live recording
repeats frames, record .xef and export it instead.

## Background removal (Tools)

Live: press Learn the empty room and leave the picture; it starts after 5 seconds. Recording:
Learn from the whole clip. The Kinect must stand still. Raise Margin if bits of wall or floor
remain. The .xef always keeps everything; what was learned is saved next to it as a .room file.

## Remove specks (Tools)

Removes loose dots that hang in the air, in the view, videos, pictures, NDI, point clouds and 3D
scans. Raise Speck size to drop bigger clumps, lower it if small things you want to keep
disappear. The .xef always keeps everything.

## Point cloud sequence (Tools)

Open a recording, set Start and End, press Export point clouds. You get one .ply per frame with
the colors, looks and points you see. In Blender (3.2 or newer) open the Scripting tab, open
load_in_blender.py from that folder, press Run, then play. Run it again after reopening a saved
.blend file, and turn on Render > Lock Interface before rendering an animation.

## Two Kinects, experimental (Tools)

Only one Kinect v2 (Xbox One) together with one Kinect 360 (v1). Two of the same kind are not
supported. Needs the Kinect SDK 2.0 and the Kinect SDK 1.8, both power adapters, and a separate
USB controller for each Kinect.
Choose which one is in front and where the other stands. Then press Line up with my body and
stand where both see all of you, facing the front one, moving your arms slowly. Fine-tune by hand.
Record .xef saves two recordings: NAME.xef and NAME_Kinect360.xef, with NAME.pair for their
positions. Keep them together and open NAME.xef to see them merged. Show picks both or one.
These use the app's own recorder, so Kinect Studio may refuse them.

## Accessories

Frustum, floor, cube and bodies stay out of the video and NDI unless "Show in recording" is on.

## Live Kinect frame rate

In dim light the Kinect's color camera slows to 15 fps. Depth stays at 30.

## Recording

Output > Save to sets the folder. When you stop, a box asks for a name and folder.
"Export every frame" renders offline and never drops a frame.
The camera icon beside Record video saves a picture of the view without the interface.
.xef with color writes about 160 MB per second. With the Kinect SDK 2.0 installed it uses
Microsoft's own recording service. Without it, a built-in recorder is used; those files open
here, but Kinect Studio may refuse them. Raw .xrf always needs the SDK.
If the SDK is not found, set its folder under System > Kinect SDK.

## Batch export

```text
KinectAdvancedRecorder.exe --export out.mp4 --from 2 --to 12 --preset 9 --set out.res=1 --set out.fps=60 take1.xef
```

## If something fails

Logs are in %APPDATA%\KinectCloud (ffmpeg.log, xefrecorder.log, ksconvert.log).
