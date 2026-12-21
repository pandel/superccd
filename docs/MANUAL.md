# Application Manual

This manual is built into the application: `Help > Manual` opens it in a window
of its own, with the list of sections on the left.

## Purpose

This application converts Fujifilm FinePix S3 Pro and S5 Pro `RAF` files into `DNG` files based on a merged `S/R` Super CCD workflow. It also opens FinePix F200EXR `RAW` files written by a patched firmware (experimental, see [F200EXR Files](#f200exr-files)).

The intended final output is the merged file:

- `_sr_merged.dng`

The `_s_pixels.dng` and `_r_pixels.dng` files are diagnostic companions and are also useful for understanding the merge.

## Main Workflow

1. Start the application. At the first start, choose where to create the
   [preview library](#preview-library).
2. Select a folder on the left; its RAF files are listed below the folders.
3. Select an image in the list, or switch the middle area to `Grid` and double-click
   a tile. The preview is rendered in the background.
   To find images across folders, use the search above the image list, see
   [Catalog and search](#catalog-and-search).
4. Adjust the develop and merge settings on the right. They are saved for the image
   as you go, see [Develop settings of an image](#develop-settings-of-an-image).
5. Select an output folder, or set `Same folder as the image` to write next to each
   image. Both are remembered.
6. Click `Export Preview` to save the current preview as a JPEG or 16-bit TIFF if needed.
7. Click `Convert` to export the currently previewed file.
8. Click `Convert All` to export every RAF in the list.

In the `Separate Windows` layout (see [Window Layout](#window-layout)) there are no
folders: add files with `Add RAF Files...` or by drag and drop, and the preview is
in a window of its own.

## File List

Each entry shows:

- embedded thumbnail, when available, turned upright for portrait photos
- file name
- camera model, and for F200EXR files the film simulation (Provia, Velvia,
  Astia, B&W...)
- ISO, shutter speed, and aperture
- focal length and lens model, when available
- for F200EXR files, the shooting mode (Manual, Program AE, EXR DR...) and the DR
  setting: always for EXR DR shots, where it is shown with the ISO (for example
  `EXR DR  DR400 (auto)  ISO 100`), and in other modes when it is above DR100.
  `(auto)` means the camera chose the setting.

A small gear at the top right of the thumbnail marks an image with develop settings
of its own. For such an image the thumbnail shows its developed state once it has
been opened, see [Preview library](#preview-library).

Available actions:

- `Add RAF Files...` (in the `Separate Windows` layout)
- `Remove Selected`
- `Remove All`
- right-click an image for `Properties...` and `Remove Develop Settings`

Removing an image from the list does not delete its file.

`Convert` operates on the file that is currently being previewed, not merely the last selected row.

## Output Folder

`Convert`, `Convert All`, `Export RAF` and `Export All RAF` write into the output
folder, chosen with `Select`. The folder is kept from one start to the next.

With `Same folder as the image` set, they write next to the image each file is made
from instead, and the output folder is not used. This also holds for a search result
with images from several folders. The setting is remembered.

`Export Preview` asks for its folder itself.

## Output Files

For an input like:

```text
DSCF0125.RAF
```

the application writes:

- `DSCF0125_6MP_CFA_s_pixels.dng`
- `DSCF0125_6MP_CFA_r_pixels.dng`
- `DSCF0125_6MP_CFA_sr_merged.dng`

The main file is:

- `*_sr_merged.dng`

The merged and per-plane DNG files now carry a populated EXIF IFD with the
camera capture metadata (EXIF version, color space, capture date/time,
ISO, shutter, aperture, focal length) so raw editors and other tools can
read the original capture information from the file.

## Window Layout

The `View` menu switches between two layouts. The choice, the window sizes, and
the divider positions are remembered.

- **Single Window** (default) - one window with three columns: on the left the
  folders above the image list, in the middle the preview, on the right the
  exposure tools above the settings. Drag the dividers to resize the columns.
  The buttons `Folders` and `Settings` at the ends of the bar above the preview
  (also `View > Folders and Image List` and `View > Exposure Tools and Settings`)
  put the left and the right column away and bring them back, for more room for
  the image.
- **Separate Windows** - the earlier layout: the main window holds the image list
  and the settings, and the preview and the exposure tools are windows of their
  own.

### Folders

In the single-window layout the folders are at the top of the left column, in two
parts:

- The list of places: the standard folders (`Home`, `Desktop`, `Documents`,
  `Downloads`, `Pictures`), the volumes (disks, memory cards, and connected network
  volumes; the list follows volumes that are connected or removed), your favorites,
  and the five folders used last.
- Below it, the tree of the subfolders of the selected place.

A folder chosen under `Recent` is shown where it lies: the tree starts at the place
or volume that contains it, with the folders leading to it opened.

Selecting a place or a folder in the tree replaces the image list with the RAF and
F200EXR RAW files of that folder. A folder without such files empties the list, the
grid and the preview. The last folder that held images is opened again at the next
start.

With a library open, the entry `Catalog` follows the volumes. It stands for the
catalog instead of a folder: selecting it shows every image of the catalog in the
image grid, oldest first, whether its file is within reach or not. Images whose
file is not there, or lies on a volume that is not connected, have a red frame and
show the preview the library holds; the others open with a double-click as usual.
The status line tells how many images and folders the catalog holds and how many
images are out of reach.

The catalog can be of any size: a tile gets its picture when it comes near the
visible part of the grid and gives it up again when it is scrolled far away, so a
tile may show `No thumb` for a moment after a long jump. The image list on the
left stays empty in this view. Selecting a folder or searching leaves it; a click
on `Catalog` or `View > Refresh Image List` shows it again.

Right-click a folder in the tree or in the list and choose `Open in Finder` (on
Windows `Open in Explorer`) to open it in the file browser of the system.

Right-click a folder in the tree or in the list and choose `Add to Favorites` to
keep it in the list; `Remove from Favorites` takes it out again. `Open Folder...`
opens the folder dialog of the system for any other folder, including network
folders that are not connected yet.

While a folder is being listed, a bar at the bottom of the window shows how far it
is, with a text such as `12 of 52 images are being added to the catalog` for images
the library does not know yet. The window stays usable meanwhile.

The image list follows its folder: a file copied into the folder appears in the
list once the copy is complete, and a file deleted from the folder disappears from
it. A file removed from the list by hand stays out. `View > Refresh Image List`
reads the folder again in full, which also helps on network folders that do not
report changes.

Drag and drop still adds single files to the list; the `Add RAF Files...` button is
only shown in the `Separate Windows` layout.

### Preview and image grid

The buttons `Preview` and `Grid` above the middle area (also `View > Preview` and
`View > Image Grid`, Ctrl+1 and Ctrl+2) switch it between the preview of the
selected image and a grid of tiles with all images of the list.

- `Tile size` sets the size of the tiles in four steps, from `Small` to
  `Extra large`: smaller tiles show more images at once.
- A click selects an image, as in the list; both always show the same selection.
- A double-click, or the Return key, opens the preview of the image.
- The gear on a tile marks an image with develop settings of its own, and the
  right-click menu is the one of the list.

`Other files`, next to the tile size, also shows the files of the folder that are
not raw files, such as JPEGs, marked with a small lock. Pictures show as thumbnails,
other files with their icon; XMP and sidecar files are left out. These files can be
looked at (a double-click opens a picture in the preview area, marked
`Not a raw file: view only`), but they are not in the list on the left, are not
developed, converted or exported, and never enter the catalog. With the switch on,
a folder without raw files is listed too.

While the grid is shown, selecting an image does not develop it; its preview is
rendered when the preview is opened.

While the preview is shown, the neighbor of the selected image in the list is
developed in the background, in the direction you last moved in, a moment after the
selected image is on screen. Moving on then shows that image at once instead of
after a second or two. This needs `Update preview automatically` to be on, and
memory for a second image.

The picture in the preview area is rendered in the background as well. After a
change of a develop control, or when an image has just been developed, the picture
shown before stays for a moment until the new one is ready; scrolling and zooming
are shown right away.

### Preview library

The library keeps a reduced preview (1024 pixels on the longer side) of every image
the program has shown, together with the data the image list displays.

- A folder that was listed before is listed again from the library, without opening
  its raw files, which is several times faster.
- An image shown for the first time gets the preview the camera stored in the raw
  file. An image with develop settings of its own gets a snapshot of its developed
  state when another image is selected or the program is closed; the image list and
  the image grid then show that state.
- When an image is opened, its library preview is shown at once, marked
  `Library preview`, until the image is developed.

A library is a folder named `SuperCCD Library` in a place you choose. At the first
start the program asks where to create it. The `Library` menu creates further
libraries (`New Library...`), opens another one (`Open Library...`,
`Recent Libraries`), and empties the open one (`Clear Library...`). The library
used last is opened again at the next start. Without a library the program works as
before and reads the previews from the raw files each time.

The camera preview of an image is found by the file name, size, and modification
time of the image, so it stays valid when a folder is moved, and copies of a file
share it. The snapshot of a developed image belongs to one file in one place, since
every copy can have develop settings of its own; it also counts only as long as the
sidecar file is unchanged. A library holds up to 2 GB; beyond that the previews not
used for the longest time are deleted. Previews can always be made again from the
raw files.

Images that are no longer in a folder: when a folder is listed, the image grid also
shows the images the catalog knows in that folder and that are no longer there,
from their library previews, with a red frame. They are not in the list on the left
and take no part in conversions. Selecting one shows its preview, marked
`Original file missing`. Right-click it and choose `Remove from Catalog` to drop it.

`Library > Check and Clean Up Library...` goes through every entry of the open
library and removes the previews whose image is gone, those whose image or develop
settings have changed since, and incomplete ones. It also removes the catalog
records, with their keywords and ratings, of images that are gone, and asks before
it starts. Images on a volume that is not connected, such as a network share or a
memory card, are left alone. A summary shows what was removed.

### Catalog and search

Every library has a catalog: one record for each image the program has listed, with
the date, camera, lens and exposure of the shot, and with what you note about the
image: a rating of up to five stars, a color label, and keywords. Unlike the
previews, the catalog is not limited in size, and `Clear Library...` leaves it
alone.

When an image is recorded for the first time and an XMP file lies beside it
(`DSCF1234.xmp`, as Lightroom writes it), its keywords, rating and color label are
taken over. This happens once. XMP files are never changed, and later changes to an
XMP file are not picked up: from then on the catalog is where this data lives.
Develop settings of other programs in an XMP file are not used.

While the image grid is shown, the right column, titled `Catalog`, takes the place
of the develop settings. It has the search on top and the selected images below.

`Selected images` shows the catalog record of the selected image: set the rating and
the color label, type a keyword and press Return to add it (several at once,
separated by commas; keywords in use are offered while typing), or select keywords
and click `Remove Selected`. Rating and label also show on the tile, as stars at the
lower left and a colored square at the lower right.

Several images can be selected in the grid and in the list, with Shift or Cmd/Ctrl
and a click. `Selected images` then applies to all of them: a rating or label is set
for every selected image, a keyword is added to or removed from every one, and the
other keywords of each image stay as they are. A keyword that only some of the
images have is listed with a note such as `(2 of 3)`; a rating or label that
differs reads `Mixed`.

`Search`, on top, searches the catalog with selectors: a text, a minimum rating, a
color label, an ISO value, and a keyword. Each selection narrows the result, which
is shown in the grid; `Reset` returns to the folder. The selectors offer the ISO
values and keywords the catalog holds.

`Search the catalog` above the image list does the same by typing, and finds images
in all folders the catalog knows. Type words and press Return; the matches are listed in the grid, oldest
first, up to 400 at a time. Every word has to match, without regard to case, the
file name, the folder, a keyword, the camera, the lens, the film simulation, or the
date (`2011-07` finds July 2011). Three words are special: `rating:3` asks for at
least three stars, `label:red` for a color label (red, yellow, green, blue,
purple), and `iso:400` for that ISO; `keyword:"Eva Pankok"` asks for exactly that
keyword. Matches whose file is not within reach, for
example on a volume that is not connected, are shown with a red frame. Clear the
field, or select a folder, to return to a folder.

A folder becomes known to the catalog when it is listed.
`Library > Add Folder to Catalog...` records a folder with all its subfolders in
one go, so that the search covers a whole archive. It reads a thumbnail and the
shooting data of every new image, which takes a while on a network volume, and can
be cancelled.

### Develop settings of an image

The settings of an image are kept in a sidecar file next to it, named after the
image: `DSCF5577.RAF` has `DSCF5577.superccd`. The file is written when a setting of
that image is changed, not when the image is only looked at, and it is read again
whenever the image is selected. An image without a sidecar starts from the `Default`
preset. Copy or move the sidecar together with the image to keep its settings.

In the image list, a small gear at the top right of the thumbnail marks the images
that have a sidecar. Right-click an image and choose `Remove Develop Settings` to
delete its sidecar and return the image to the `Default` preset.

Earlier versions kept the settings of all images of a folder in a hidden file,
`.superccd_settings.json`. It is no longer read and is deleted when an image of that
folder is selected.

### Compare

`Compare` above the preview (also `View > Compare`) shows the edited image next to
the original. The original is the same developed image with all develop controls
(tone, color, highlight reconstruction, sharpening) at their defaults. The S/R
merge, noise reduction, and dead pixel removal are part of both sides.

- **Off** - only the edited image.
- **Side by side** - original on the left, edited image on the right. Zoom and
  scrolling are linked.
- **Split line** - one image, original left of the line and edited right of it.
  Drag the line with the mouse.
- **Camera JPEG, side by side** and **Camera JPEG, split line** - the same two
  views with the JPEG of the camera in place of the original.

The camera JPEG is the file with the name of the raw file next to it, such as
`DSCF1234.JPG` for `DSCF1234.RAF`. It is scaled to the size of the preview, whatever
its own pixel size. Without such a file, the small preview JPEG stored inside the
raw file is shown (1440 x 960 pixels for the S5 Pro), which is soft when zoomed in.

The white balance picker and `Mark dead pixel` work on the edited image.

The preview image is centered in its area when it is smaller than the area.

Switching the preview method changes the pixel size of the preview (12 MP or
6 MP). The zoom percentage is converted at that moment, so the image keeps its
size and position on screen and the two methods can be compared directly.

### Image properties

Right-click an image in the list or in the preview and choose `Properties...` to
open a window with the properties of that file: file data, camera, exposure, lens,
and raw data. While the window is open it follows the selection in the list.

On macOS the lens of an image is taken from the tags of the system when the raw
decoder has none, as for S5 Pro files. The camera records the focal range and
maximum aperture of the lens there, not its product name.

On macOS the window also lists the tags the system reads from the file, in the
groups `Tags: Exif`, `Tags: TIFF`, and so on. Coded values are shown with their
meaning and the stored number, such as `Aperture priority (3)`. When `exiftool` is installed, on any
platform, every tag it reports follows in the groups `exiftool: EXIF`,
`exiftool: MakerNotes`, and so on; these include the maker notes. For an F200EXR
RAW dump the tags come from the camera JPEG of the same shot.

The mouse wheel scrolls the settings column and does not change a slider, spin
box, or selection box that happens to be under the pointer.

## Preview Controls

In the `Separate Windows` layout the image preview opens in a separate window from
the RAF list and settings. Resize or move it independently as needed. Its size and
position are restored the next time the application starts. Click `Show Preview`
to reopen it after closing it or to bring it to the front.

### Update Preview

Generates a preview for the selected RAF file.

### Export Preview

Saves the currently rendered preview as a `JPEG` or lossless 16-bit RGB `TIFF`.

- opens a popup to choose the destination folder
- lets you choose between `JPEG` and `16-bit TIFF`
- lets you set JPEG quality from `1` to `100`
- can export at `12 MP` or resized as `6 MP`
- writes JPEG files as `*_preview_12MP.jpg` or `*_preview_6MP.jpg`
- writes TIFF files as `*_preview_12MP.tif` or `*_preview_6MP.tif`
- exports the same preview adjustments currently shown in the app, including shadow/highlight recovery and sharpening
- requires the selected RAF file to have an up-to-date preview first

The preview source is rendered internally at 16-bit precision. Preview exports apply adjustments to that 16-bit source, and TIFF preserves the resulting 16-bit RGB values without JPEG compression. For responsive controls, the on-screen preview is first scaled to the selected zoom and then rendered to 8-bit RGB, so it can show more visible banding than the final `JPEG` or `TIFF` export.

Important behavior:

- the first preview or conversion for a RAF file is slower
- later previews of the same file are faster because the app reuses cached decoded data
- the histogram and waveform are also computed in the background
- the preview is rendered in the background: the window stays usable meanwhile, and
  a change made while a preview is being rendered starts the next one as soon as the
  running one is out of the way, so only the latest state is finished
- a new preview appears in two steps: first without noise reduction, about halfway
  through, then with it; the status line shows `Reducing noise` in between
- the finished previews of the images shown last are kept in memory (about 480 MB,
  four to five 6 MP images), so going back to one of them is immediate as long as
  its settings are unchanged
- CPU-heavy alignment, interpolation, merge, demosaic, and preview cleanup stages use the available CPU cores
- the independent `S` and `R` shots are decoded concurrently, although an individual LibRaw decode can still contain a short single-core phase

### Update preview automatically

When enabled, parameter changes trigger preview regeneration automatically after a short delay.

### How the image is developed

The preview and the preview exports are developed from a linear floating-point
image, where 1.0 is the point at which the `S` photosites clip and the `R` data
carries on above it, up to about +2.7 EV at ISO 100 and +4 EV at high ISO.

Nothing in the pipeline looks at the image to decide how bright it should be. A
frame opens at the exposure it was shot at: the base rendering was fitted to the
response of the JPEG engine of the camera, and it lands within about 0.2 EV of
the embedded camera JPEG on the S3 Pro test frames. A frame shot two stops under
looks two stops under.

All the data above `S` white stays in the image while you edit. The tone curve
approaches display white without reaching it, so no control can clip the
highlights: pushing them only compresses them.

### Tone

All controls start at 0 (Gamma at 1.00), which is the image as shot. Their ranges
and behavior follow Adobe Camera Raw, but these are this application's own
algorithms, not Adobe's.

- `Exposure`: exposure compensation in stops, from -5 to +5.
- `Contrast`: steepens or flattens the midtones, pivoting on middle gray.
- `Highlights`: negative values bring the bright areas down and reveal the `R`
  detail above `S` white. It follows areas of the image rather than single pixels,
  so texture keeps its contrast as the tones come down.
- `Shadows`: positive values lift the dark areas, also by area. The lift fades out
  below the sensor noise floor, where there is nothing left to recover but noise,
  and fine detail near that floor is held back so lifted shadows stay clean.
- `Whites`: moves the point where tones start rolling off into white.
- `Blacks`: sets the black point. Negative deepens, positive lifts.
- `Gamma`: midtone gamma, as in Levels. 1.00 leaves the image unchanged and higher
  values brighten the midtones. It does not move black or white.

### Color

The image is converted from camera color with the color matrix of the camera, so
neutral settings give natural colors. As in a camera, the tone curve works on each
channel separately, so bright saturated colors keep their strength and shift toward
yellow or white as they fill up.

- `Temperature`: the color temperature of the light, in Kelvin. Each photo opens at
  the value of the camera; higher values make the image warmer. The slider moves evenly
  in perceived color. `As Shot` returns to the camera's white balance.
- `Tint`: relative to the white balance as shot, and positive is more magenta.
- `WB picker`: turn it on, move the box over something neutral, use the mouse wheel
  to resize the box, and left-click to set Temperature and Tint.
- `Vibrance`: raises muted colors the most and protects skin tones.
- `Saturation`: scales all colors evenly, at constant lightness.

### Highlight reconstruction

Where even the `R` photosites saturate, on the sun, a bright cloud, a lamp or a strong
reflection, each channel stops at its own ceiling and the white balance pulls them
apart, which turns those highlights pink. The ceiling is measured in each file. Each
capped channel is rebuilt from the other two, and areas with two or more capped
channels fade toward neutral. Colors below their ceilings are real data and stay as
they are, however bright. The controls update live and do not re-run the merge.

- `Rebuild saturated highlights`: turn it off to see what the sensor recorded.

For F200EXR files these controls are disabled: clipped photosites are rebuilt from
the colours that did not clip while the raw data is developed, before the demosaic,
so a sunset that clipped red and green keeps the shape and colour that blue recorded.
- `Threshold`: how close to the ceiling, in percent, the repair begins. Lower it if
  pink edges remain, which can happen on frames where no ceiling could be measured.
  Raise it if bright colors near the ceiling lose saturation.
- `Neutralize`: how far areas with two or more saturated channels go toward white.
  0 keeps the recorded hue, which for a blue lamp is cyan. 100 gives pure white.

### Detail

`Sharpening` is one light luminance pass on the finished image, as the very last
step, so colors are not touched. It works on the pixels of the image, one pixel
wide, and the preview shows it as a full-size export has it: at 100% exactly, above
100% as the enlarged sharpened image, and below 100% as much weaker, since reducing
an image averages most of the fine detail away. Judge sharpening at 100%.
6 MP exports are resized first and sharpened afterwards.

`Mask` selects what each pixel is compared with:

- **Classic (1 pixel)** - its four neighbors, a fixed radius of about one pixel.
  This lifts the very finest structure.
- **Gaussian** - a soft blur of the width set with `Radius`, from 0.5 to 3.0 pixels.
  A larger radius lifts detail that is wider than a pixel, which is where Super CCD
  images carry most of theirs, and more of it remains visible when the image is
  viewed reduced. With strong sharpening a large radius leaves light and dark halos
  along edges.

The radius is given in pixels of the native 6 MP image. For the 12 MP
`Reconstruction` it is converted, so the same value sharpens the same detail in both
preview methods. Mask and radius are saved with the image and in presets; switch
the mask to compare the two.

It eases off in the two places where it would mostly raise noise: the deep shadows,
and highlights that come from the noisier `R` photosites. Midtone texture is sharpened
at full strength.

`Noise (luma)` reduces grain and `Noise (color)` removes color noise and color
blotches. Both work from the noise measured on each shot, so the same value suits
every ISO, exposure push and brightness: 50 is the statistically best strength and
100 filters twice as hard. Below 50, `Noise (luma)` leaves a weaker copy of the
camera's own fine grain, so smooth areas such as skies stay even. `Noise (color)`
works the same way below 75. At 0 nothing is filtered. Both default to 50. They apply to both preview methods and to preview
exports, not to the DNG. Changing them reuses the develop, so only the filter runs
again (about 1 s for an S3/S5 Pro file, 2 s for a 12 MP F200EXR file). See
[Noise Reduction](../README.md#noise-reduction) in the README for how it works.

### Correct isolated light/dark pixels

Corrects only strongly isolated light or dark pixels. Other pixels stay unchanged. It
affects the live preview and preview exports, but not the DNG.

### Remove dead pixels (F200EXR)

On by default. Replaces dead and hot photosites of FinePix F200EXR files from
their same-colour neighbours before demosaicing, in both pixel sets, so they do
not turn into colored dots. Two sources are used:

- the **dead pixel map** of the camera body (identified by the serial number the
  camera writes into the JPEG), saved by the app and applied to every shot of
  that camera
- clear cases found on the shot itself: a single photosite far brighter than all
  its neighbours while the photosites around it show nothing

Building the map:

- **Find in listed files** looks at every listed F200EXR file and adds the
  photosites that read high in several of them (at least 3, and a fifth of that
  camera's shots). Sensor defects sit at the same place in every shot; bright
  detail does not. A few dozen shots are enough.
- **Mark dead pixel**, then click on a dot in the preview (zoom in to 100% or
  more), adds the photosite there. Use it for dots the other two miss, such as
  dark (dead) photosites or ones on a hard edge.
- **Clear map** removes the map of the current file's camera.

The maps are JSON files in the app data folder (`sensor-defects`), one per camera
body, and can be edited or copied to another computer. Plain DNGs keep the raw
data as recorded; EXR DR DNGs are repaired.

### Preview Rotation

Rotates the preview.

- Normal, Rotate 90 CW, Rotate 180, Rotate 90 CCW
- set automatically from the orientation the camera recorded when a photo is
  selected, so portrait photos open upright; choose another value to override it
- applies to the preview and preview exports, not to the DNG

### Preview Method

Selects how the merged S/R CFA is turned into the preview and preview exports.

- `Amaze debayer` is the default. It demosaics with the AMaZE algorithm at the native
  6 MP of the sensor and keeps fine color detail best. Previews and exports are `6 MP`.
- `Reconstruction` renders on the `12 MP` diagonal grid and exports at `12 MP` or
  `6 MP`. It takes about half the time to update after a merge change.

The app starts on `Amaze debayer` each time. The method only affects the preview and
preview exports; it does not change the `6MP Raw CFA DNG` conversion.

### Preview zoom

Controls the displayed preview scale.

- the `Zoom` slider above the preview and the one in the settings are the same control
- `Fit` above the preview shows the whole image, `100%` its actual size
- the mouse wheel zooms in proportion to how far it is turned, about 6% of the
  current zoom per notch; a trackpad or a smooth wheel zooms as gently
- double-click switches between fitting the window and 100%, keeping the clicked point under the pointer
- drag with left mouse button to pan
- zoom keeps the viewport center stable

### Drag and Drop

You can drag files directly onto the file list to add them. The application accepts `.raf` files, and F200EXR `.raw` and `.am` files, dropped anywhere on the list area.

## F200EXR Files

FinePix F200EXR `RAW` files (and the `.AM` file of the second pixel set, when the
firmware writes one) are added like RAF files. The camera JPEG of the same shot is
found automatically and supplies the EXIF, the white balance and the exposure.
Depending on the shot, the two pixel sets are combined into a 12 MP image, or the
second set extends the highlights of EXR DR shots using the Transition Settings
sliders.

- `Convert` writes a Bayer DNG of the `.RAW` set. Use `Export Preview` to keep the
  12 MP result.
- `Export RAF` saves the selected file as a RAF in the FinePix S200EXR format, with
  the camera JPEG as its preview. `Export All RAF` does this for every listed
  F200EXR file. These RAFs open in Lightroom, RawTherapee and this app.
- Controls that do nothing for the selected file, such as the S/R merge sliders
  outside EXR DR, are disabled.

See [FinePix F200EXR RAW Files](../README.md#finepix-f200exr-raw-files-experimental)
in the README for the details and limitations.

## Exposure Tools

The application ships a dedicated **Exposure Tools** window that hosts in-app
**Histogram** and **Waveform** overlays for the live preview. Enable the
tools with the **Exposure tools** checkbox in the main window or with
`View > Exposure Tools`. In the `Single Window` layout they sit above the
settings. In the `Separate Windows` layout they open as an independent
top-level window, which can be moved and resized freely and is restored at
its last size and position on the next launch.

The Exposure Tools window has two tabs:

- **Histogram** - a classic RGB + luma histogram for the preview image.
- **Waveform** - a classic waveform monitor for the preview image.

Both tools are metered from the same image source the on-screen preview is
built from, so they stay in sync with the visible preview adjustments
(exposure, white balance, gamma, contrast, shadows, etc.).

### Meter visible area only

A checkbox at the bottom of the Exposure Tools window toggles between:

- **Full preview image** (default) - the tools meter the full preview image.
- **Visible area only** - the tools meter only the sub-rect currently
  visible in the Preview window (taking the current zoom and scroll
  position into account).

The "Visible area only" mode is useful when you have zoomed in on a small
part of the preview and want to check the histogram or waveform of just
that part of the image.

### Histogram tab

The histogram shows the per-channel R, G, B, and luma (Rec. 709 weighted)
distribution of the metered image, binned into 256 buckets per channel.

A **Histogram mode** dropdown in the toolbar selects the visualization:

- **All** - a single plot with the R, G, B, and luma curves overlaid.
- **RGB split** - three side-by-side plots, one per RGB channel.
- **Luma** - a single plot with the luma channel only.

Per-channel histograms are drawn in log space so shadow detail stays
visible even when the image has bright highlights. The histogram is
sampled in 8-bit-per-channel form (matching what you see on screen).

### Waveform tab

The waveform shows, for each column of the metered image, how many pixels
in that column landed in each `[0, 255]` bin, drawn with brightness
proportional to the count. This makes it easy to spot crushed shadows,
clipped highlights, and channel imbalance at a glance.

A **Waveform mode** dropdown in the toolbar selects the visualization
layout (same three modes as the histogram: **All**, **RGB split**, **Luma**).

A **Transparency** slider and spin box in the toolbar let you dial the
waveform's opacity. 0% is fully opaque, 100% is fully transparent. The
slider is useful when the waveform is on top of a busy preview and you
want to peek through it.

The waveform uses a per-column peak reference instead of a single global
peak, so a single bright column does not dim every other column in the
trace. Each column self-normalizes.

### Performance

The exposure tools are designed to stay cheap to update on every preview
redraw. They short-circuit the (relatively expensive) per-pixel sampling
pass when the cached source image and visible rect have not actually
changed, so adjusting a slider on the main window does not force a
full histogram + waveform recompute on every tick.

The image the tools are fed from is rendered on a worker thread, so a slider stays
responsive while they catch up.

The tools are off by default. Enable them with the **Exposure tools** checkbox in
the main window or with `View > Exposure Tools`; their open/closed state is
persisted across launches.

## Merge Controls

These controls affect the exported `6MP Raw CFA` result.

The `Transition Settings` group is collapsible. Click the group title to
hide or show the curve graph and the merge sliders. The collapsed/expanded
state is remembered between sessions.

### Merge start

The `S` brightness (as a percentage of the channel clip level) at which the
`S -> R` merge begins. Pixels darker than this are kept as pure `S`.

The default is 90%. `S` stays linear right up to clipping and has about 8 times less
noise than `R` at the same brightness, so a later start gives cleaner highlights.

Use it when:

- you want to push the merge later (higher value) so `S` is preserved
  longer into the highlights
- you want to bring `R` in earlier (lower value) to recover highlights sooner

The slider range is 0 to 100, but it is **non-linear**: positions 0..80
map linearly to start = 0..0.9985, and positions 80..100 use a smoothstep
curve that lets you reach start = 1.0 (no merge at all, pure `S`) with
fine control. The last 20% of the slider travel covers the last 0.15% of
S brightness — this is the range where the most useful fine-tuning lives,
because in practice the merge window either covers the clipped highlights
or it doesn't, and the meaningful change is concentrated in a very thin
slice at the top of the brightness range.

### Transition width

The width of the `S -> R` transition in `S` brightness units.

Use it when:

- `R` is too noisy at high ISO and you want a shorter, sharper handoff
- you want a longer, gentler blend between `S` and `R`

The slider range is 1 to 100. 1 is the narrowest transition the UI allows
(a small but non-zero blend region, so the merge curve is always visible
in the graph). 100 is the widest transition the algorithm allows. The end
of the transition is always clamped to stay within the valid `S` brightness
range, so the slider stays meaningful across its full range.

The transition width and the merge start work together smoothly. As the
merge start approaches 100% the window simply narrows toward the top of
the S brightness range; there is no abrupt cutoff.

### R noise reduction

Smooths the `R` pixels before merging, scaled to their measured noise. `R` has about 8
times the noise of `S`, so recovered highlights are grainy at high ISO. At 0 nothing is
filtered, which is the default. Higher values give cleaner, softer highlights. It only
touches pixels where `R` is used, and it also applies to the DNG.

### Smoothness

Eases the shape of the merge inside the transition width.

Use it when:

- the highlight transition looks too abrupt
- you want a more natural rolloff

0 produces a straight line. 100 produces a sharp exponential ramp that
approaches a 90 degree shoulder (ease-in shape).

The current defaults are intentionally tuned around a stable working result. Do not expect them to behave like generic HDR sliders.

### Transition Curve

A small graph drawn above the merge sliders that visualizes the live
`S -> R` merge curve used by the export pipeline.

- The horizontal axis is the normalized `S` brightness (0..1).
- The vertical axis is the `R` blend weight (0..1) actually applied to
  each `S` value.
- The graph is recomputed from the current `Merge start`, `Transition width`
  and `Smoothness` values and matches the exact math used by
  `SuperCCDProcessor`, so what you see is what gets written into the
  exported CFA DNG.
- A red marker on the `S` axis shows the current `Merge start` position
  to make it easy to see how close the merge window is to clipping.

Use it to find the right operating point for the merge sliders, especially
near the top of the `S` brightness range where the non-linear slider
mapping makes small changes meaningful.

### Export S/R Planes

When enabled, exports individual S and R plane DNG files alongside the merged result.

- `*_s_pixels.dng` - the S (primary/highlight) sensor response
- `*_r_pixels.dng` - the R (secondary/shadow) sensor response

These files are useful for:

- Understanding the merge behavior
- Experimenting with alternative blending approaches
- Diagnostic purposes

The main output file `*_sr_merged.dng` is always exported regardless of this setting.

### Open in RawTherapee

With this checkbox set, `Convert` hands the DNG it has written to RawTherapee, which
opens it in its editor. After `Convert All`, RawTherapee opens the output folder in
its file browser instead. The setting is remembered.

The checkbox is available when RawTherapee is installed: on macOS in `Applications`,
on Windows under `Program Files\RawTherapee` or on the `PATH`, on Linux on the
`PATH`. If it is installed somewhere else, point the application to it with
`Tools > Locate RawTherapee...`.

Every `Convert` starts RawTherapee anew, also when it is already running.

## Defaults

### Reset Defaults

Restores built-in defaults for the UI parameters.

### Save Current As Default

Stores the current GUI values with `QSettings` so they load next time.

Saved values include:

- `Merge start`
- `Transition width`
- `Smoothness`
- the Tone, Color and Detail controls
- preview method
- preview rotation
- auto-preview state

## Recommended Post-Processing

1. Open `*_sr_merged.dng` in RawTherapee.
2. Apply the included `RawTherapee profile\s3pro_dng.pp3` processing profile.
3. Use the demosaic settings that work best for this workflow.
4. Adjust exposure manually as needed.
5. Finish the image there.

Important:

- the exported DNG is currently rotated by design
- final orientation and crop are part of the expected RawTherapee workflow

### Included RawTherapee Profile

The application carries a RawTherapee processing profile, `s3pro_dng.pp3`.
`Tools > Install RawTherapee Profile...` copies it into the profile folder of
RawTherapee, which lists it as `s3pro_dng` under its processing profiles after its
next start. A different profile of that name is only replaced after a question. The
menu item is available when RawTherapee is installed. On macOS, RawTherapee has to
have been started once before, so that its settings folder exists; macOS may ask
whether this application may access the data of RawTherapee.

The profile folder is the one named in the preferences of RawTherapee, by default:

- macOS: `~/Library/Containers/com.rawtherapee.rawtherapee5/Data/Library/Application Support/RawTherapee/config/profiles`
  for the RawTherapee of rawtherapee.com, which runs in the macOS sandbox; without
  the sandbox `~/Library/Application Support/RawTherapee/config/profiles`
- Windows: `%LOCALAPPDATA%\RawTherapee\profiles`
- Linux: `~/.config/RawTherapee/profiles`

In the repository the file is here:

- `RawTherapee profile\s3pro_dng.pp3`

This is a basic correction profile intended specifically for the merged S3 Pro DNG output. It provides a starting point for:

- exposure and highlight handling
- white balance
- tone equalizer shaping
- crop and rotation
- demosaicing
- sharpening

It is a baseline profile, not a final look. You should still adjust each image as needed.
Its default crop and rotation are already built into the profile.

### Applying The Profile Manually

1. Open the converted DNG in RawTherapee, by hand or with `Open in RawTherapee`.
2. Choose `s3pro_dng` from the processing profiles, or load `s3pro_dng.pp3`.
3. Review exposure, crop, rotation, and color before exporting.

### Setting A Dynamic Default Profile In RawTherapee

If you want RawTherapee to assign this profile automatically when these files are opened:

1. Install the profile with `Tools > Install RawTherapee Profile...`.
2. In RawTherapee, open `Preferences`.
3. Set the default processing profile for raw images to `(Dynamic)`.
4. Open `Dynamic Profile Rules`.
5. Add a new rule and attach `s3pro_dng.pp3`.
6. Set the `Camera` field so it matches the metadata shown by RawTherapee for these converted S3 Pro DNG files.
7. Optionally add other conditions only if you want to narrow the rule further.
8. Order the rules intentionally, because later matching rules override earlier ones.
9. If files were already browsed before creating the rule, select them in the file browser and run `Processing Profile Operations > Reset to Default`.

According to RawPedia, dynamic rules are evaluated from top to bottom, all matching rules are combined, and later ones can override earlier ones:

- https://rawpedia.rawtherapee.com/Dynamic_processing_profiles

## Important Behavior

- The merged DNG stores the full `S + R` range and is scaled to fit 16 bits.
- Its `BaselineExposure` tag tells raw converters where `S` white is, so it opens at
  the exposure as shot with the extra highlight range available for recovery.
- Develop settings made in versions before 2.0 used different units and are not
  carried over. Their merge settings are kept.

## Known Limitations

- The application is specialized for Fujifilm S3 Pro and S5 Pro RAF files. F200EXR support is experimental.
- The GUI preview is approximate and optimized for interaction, so it can show more visible banding and lower apparent quality than the final `JPEG` or `TIFF` export.
- The repository still contains experimental code paths that are not part of the recommended workflow.

## Troubleshooting

### Preview is dark

The preview shows the exposure as shot, so an underexposed frame looks underexposed.
Raise `Exposure` or `Shadows`.

### Thumbnail says `No thumb`

The application could not extract the embedded RAF preview with the available extraction path.

### Convert does nothing

Make sure:

- a RAF file has been previewed first
- an output folder is selected, or `Same folder as the image` is set
- with `Same folder as the image`, the folder of the image can be written to

### The first preview or conversion is much slower than the next ones

That is normal. An image that was developed in advance, as the neighbor of the one
shown before, is the exception: it appears at once.

The application caches decoded `S`, `R`, and projected merge data after the first pass for a given RAF file. The first preview or conversion pays that cost. Later operations on the same file are faster.

During the first pass, the application divides its own image-processing stages
across the available CPU cores and decodes the independent `S` and `R` shots
concurrently. LibRaw may still use one core during parts of each individual
decode, so CPU usage does not necessarily remain at 100 percent for the entire
operation.

### The merged DNG opens darker than expected

Files converted by versions before 2.0 have no `BaselineExposure`, so they open dark.
Convert again, or adjust the exposure in the raw editor. A raw editor that ignores
`BaselineExposure` will also show the file dark.

## Frequently Asked Questions

### What is Super CCD SR II?

The Fujifilm Super CCD SR II is a sensor technology found in the FinePix S3 Pro camera. It uses two photodiodes per pixel site - a primary "S" (Sensitivity) diode optimized for highlight capture and a secondary "R" (Range) diode optimized for shadow detail. This application merges the separate S and R captures into a single usable raw file.

### Why does the output look dark?

The merged DNG holds the full highlight range and uses `BaselineExposure` to open at the exposure as shot. No dynamic range is given up for this.

### Why is the image rotated?

The S3 Pro captures images in a rotated orientation internally. The exported DNG retains this rotation. Rotate and crop the image in RawTherapee as part of your standard workflow.


### Can I use files from other cameras?

Only from the Fujifilm FinePix S3 Pro and S5 Pro, and, experimentally, the RAW files of a FinePix F200EXR with a patched firmware (RAFs from a FinePix S200EXR also open). Files from other cameras will not work.

### Where are my saved settings stored?

Program settings, such as the window layout and the folders used last, are stored in your user profile via Qt's QSettings. On Windows, this is typically in the Registry under `HKEY_CURRENT_USER\SuperCCD\superccd2dng`; on macOS in `~/Library/Preferences/com.superccd.superccd2dng.plist`.

The develop settings of an image are stored in a sidecar file next to the image, see [Develop settings of an image](#develop-settings-of-an-image).

### What is the Export S/R Planes option?

When enabled, this exports the individual S and R sensor responses as separate DNG files. These are useful for understanding the merge behavior or experimenting with alternative blending methods.

### Can I convert files from the command line?

Yes. Use: `superccd2dng.exe input.raf output.dng --6mp-cfa`

To display the installed program version without opening the GUI, use:

`superccd2dng.exe --version`

The short form `superccd2dng.exe -v` is also supported.

### What does the Merge start do?

This controls the S brightness at which the R (shadow) sensor starts being
blended with the S (highlight) sensor. Higher values let S clip more
before R takes over. Lower values bring R in earlier.

### What does the Transition width do?

This controls how wide the S to R transition is, measured in S brightness
units. The slider has a minimum of 1 so there is always a real (if narrow)
merge region; the end of the transition is always clamped to stay within
the valid S brightness range.

### What does the Smoothness do?

This controls how gradual the S to R transition is. Higher values create a smoother, more gradual blend. Lower values create a sharper transition.
