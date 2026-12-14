# Stereoscopic 3D

Sunshine can pack each captured frame into a stereo pair before it is encoded.
The default is off, and a stream with 3D mode disabled is unchanged.

This is aimed at Apple Silicon Macs streaming to Moonlight and a pair of glasses
that expect side-by-side video. TCL NXTWEAR S 3D mode wants a 3840x1080 frame:
1920x1080 for each eye. Its 2D mode wants 1920x1080, which this feature packs as
half side-by-side (each eye squeezed into 960x1080).

## Why the depth network is not on the encode path

A useful 2D-to-3D picture needs a depth map, then a warp that builds the other eye.

Depth Anything V2 Small, the model already used by the IINA immersive player, takes
about 25–35 ms per frame on an M-series Neural Engine (Apple's own figures are
32.8 ms on an M1 Max and 24.6 ms on an M3 Max for the float16 Core ML package).
That is a fine rate for depth, and it is not 60 fps. Waiting for it inside capture
would miss the frame budget and add a frame of latency on top of VideoToolbox.

The warp itself is cheap. The encode thread always warps the frame it has, on the
GPU, from the newest depth map. Depth Anything runs beside that thread, one
prediction at a time, on the Neural Engine so it does not compete with VideoToolbox
for the GPU. Until the first map arrives, and whenever no model is installed, the
warp uses luminance plus a ground-plane gradient. That is the same split the IINA
player uses: inference is asynchronous, and the side-by-side shader never blocks.

Larger Depth Anything models are slower and, for Base and Large, not licensed for
general use. Depth Pro 2 is faster on an M4 and temporally stable, but its Core ML
package is a different, stateful interface and its weights are under Apple's
research license. A package that has an image input and a depth output can still
be selected by path. Depth Anything V2 Small is the preset that matches the
glasses workflow and the license that can be redistributed (Apache-2.0). The
weights are not in this repository.

Other machines keep the same packing and the luminance warp on the CPU. They do
not load Core ML. Enabling convert mode there still produces a stereo frame, at a
higher CPU cost.

## Install a depth model on the Mac

Download Apple's float16 package
[coreml-depth-anything-v2-small](https://huggingface.co/apple/coreml-depth-anything-v2-small)
and put `DepthAnythingV2SmallF16.mlpackage` in one of:

- `~/.config/sunshine/models/`
- `~/Library/Application Support/Sunshine/models/`
- `~/Library/Application Support/com.colliderli.iina/Models/` (reuses an IINA install)
- the path in `SUNSHINE_DEPTH_MODEL`

The first load compiles the package and keeps the result in
`~/.config/sunshine/models`. That takes a few seconds and is not on the
streaming path. The log line names the package, the input size, and the Neural
Engine. If nothing is found, the log says so and luminance depth is used.
If you replace a package and the picture does not change, delete the matching
`.mlmodelc` in that folder so it is compiled again.

Set `stereo_depth_model` to `luma` to skip the network. Set it to
`depth-anything-3` only after a Depth Anything 3 Small `.mlpackage` is in one of
those directories. A full path selects that file.

## Moonlight and the glasses

1. In Sunshine, set 3D mode to **2D to 3D**, or add an application named
   `3D Desktop` whose stereo mode is `convert`. The macOS app template includes
   that entry for new installs. Global mode can stay disabled so a normal Desktop
   stream stays flat.
2. In Moonlight, add a custom resolution.
   - **3840x1080** for NXTWEAR S 3D mode (full side-by-side, 1920x1080 per eye).
   - **1920x1080** for half side-by-side, including the glasses' 2D mode.
3. Stream at 60 fps. The host captures one 2D view, not a stretched 3840-wide
   desktop, then builds the pair at the size Moonlight requested.
4. On the glasses, hold the control for about two seconds to enter 3D mode.
   A full side-by-side frame watched in 2D mode looks like the same scene twice.
   If the eyes are reversed, enable **Swap eyes**.

Top-and-bottom is available for clients that request a tall frame such as
1920x2160. A wide 3840x1080 request stays full side-by-side, because that is the
frame the glasses are decoding.

Depth strength `0` duplicates the picture. `55` is the comfortable default and
matches the IINA player's standard shift (about 3.3 percent of the picture
width). `100` is 6 percent. Convergence `0` puts mid-depth on the screen.
Positive convergence pulls the scene forward.

Absolute mouse and touch coordinates are folded per eye, so a click in either
half lands on the same place on the desktop. Relative mouse movement is unchanged.

## What this does not do

- HDR capture is converted through 8-bit BGRA before the warp. The glasses'
  3D mode is a 1080p side-by-side signal; the warp is built for that.
- Windows and Linux hardware encoders do not run the Metal warp. The software
  encoder on those hosts can still compose on the CPU when 3D mode is on.
- The depth map updates slower than the video. Fast motion can be a few tens of
  milliseconds ahead of the disparity. That is the cost of keeping encode at
  60 fps.
- No model weights are downloaded by Sunshine.
