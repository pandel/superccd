# Release Notes v2.3.0

Release date: 2026-12-21

This release brings folders, preview, and settings together in one window, adds a
compare view and an image properties window, and puts the manual into the
application. It hands converted files to RawTherapee, develops the next image in
advance, and shows the whole catalog in the grid.

## Highlights

### Single-Window Layout

- The new default layout has three columns: the folders above the image list,
  the preview, and the exposure tools above the settings. The dividers can be
  dragged, and their positions and the window size are remembered.
- `View > Separate Windows` switches back to the earlier layout with a preview
  window and an exposure tools window of their own. `View > Single Window` returns.
- The folders are a list of places (standard folders, volumes including memory
  cards and connected network volumes, favorites, and the folders used last) above
  a tree of the subfolders of the selected place. `Open Folder...` reaches any
  other folder.
- Selecting a folder lists its RAF and F200EXR RAW files. A folder without such
  files empties the list, the grid and the preview. The last folder that held
  images is opened again at the next start. Drag and drop still adds single files.
- The image list follows its folder: files copied into it appear, deleted files
  disappear. `View > Refresh Image List` reads the folder again.
- `Transition Settings` now scrolls together with `Preview Controls`, in both
  layouts.

### Preview Library

- A library keeps a reduced preview of every image shown. Folders listed before
  are listed again without opening the raw files, images with develop settings
  show their developed state in the list and the grid, and an opened image shows
  its library preview until it is developed.
- The library is a folder in a place of your choice, asked for at the first start.
  The `Library` menu creates, opens, and empties libraries; the one used last is
  opened at the next start. A library holds up to 2 GB.
- Images that are no longer in a folder still show in the image grid from their
  library previews, with a red frame.
- `Check and Clean Up Library...` removes the entries of images that are gone or
  have changed, leaving alone those on volumes that are not connected.

### Catalog And Search

- Every library has a catalog with one record per image: date, camera, lens and
  exposure, and a rating, a color label and keywords of your own.
- Keywords, rating and label of an XMP file beside an image are taken over when
  the image is first recorded. XMP files are only read.
- The entry `Catalog` below the volumes shows all images of the catalog in the
  grid, also those that are not within reach. The tiles load their pictures as they
  are scrolled into view, so the size of the catalog does not matter.
- Beside the image grid, the right column edits the catalog record of the selected
  image. Rating and label show on the tiles.
- `Search the catalog` above the image list finds images in all known folders by
  file name, folder, keyword, camera, lens and date, and by `rating:`, `label:`
  and `iso:`.
- Several images can be selected to set their rating, label and keywords together.
- The `Catalog` column beside the grid also searches, with selectors for rating,
  color label, ISO and keyword.
- A folder is listed in the background, with a progress bar and a count at the
  bottom of the window.
- `Library > Add Folder to Catalog...` records a folder with its subfolders.
- Listing a folder for the first time is faster, as the shooting data is read from
  the file header without decoding the raw data.

### Image Grid

- The middle area switches between the preview and a grid of tiles with the images
  of the list (`Preview` / `Grid`, Ctrl+1 / Ctrl+2), with four tile sizes.
- A double-click on a tile opens the preview of that image.
- `Other files` also shows the files of a folder that are not raw files, marked
  with a lock; they are only shown and do not enter the catalog.

### Compare View

- `Compare` above the preview, also under `View > Compare`, shows the edited image
  next to the original: side by side with linked zoom and scrolling, or as one
  image with a split line that can be dragged.
- The comparison can also be made with the camera JPEG that lies next to the raw
  file, or with the preview JPEG inside the raw file when there is none.
- The original is the same developed image with all develop controls at their
  defaults. The S/R merge, noise reduction, and dead pixel removal are part of
  both sides.

### Image Properties

- Right-click an image in the list or in the preview and choose `Properties...` for
  a window with file, camera, exposure, lens, and raw data. It follows the
  selection while it is open.
- On macOS the window also lists the tags the system reads from the file, with
  coded values in plain text, such as `Aperture priority (3)`. The lens of an S5 Pro
  file is taken from these tags.
- With `exiftool` installed, all of its tags are listed as well, including the
  maker notes.

### Manual In The Application

- `Help > Manual` opens the manual in a window, with its sections listed on the
  left.

### Sidecar Files For Develop Settings

- The settings of an image are now kept in a sidecar file next to it
  (`DSCF5577.superccd` for `DSCF5577.RAF`), written when a setting is changed.
- The image list marks images that have a sidecar with a small gear on the
  thumbnail. `Remove Develop Settings` in the context menu deletes the sidecar.
- The hidden per-folder file `.superccd_settings.json` of earlier versions is no
  longer read and is deleted when an image of that folder is selected. Settings
  stored in it are not carried over.

### RawTherapee

- With `Open in RawTherapee` set, `Convert` opens the DNG it has written in
  RawTherapee. After `Convert All`, RawTherapee opens the output folder.
- `Tools > Install RawTherapee Profile...` copies the included profile
  `s3pro_dng.pp3` into the profile folder of RawTherapee.
- On macOS the profile goes into the sandbox container of RawTherapee, where the
  RawTherapee of rawtherapee.com looks for it. RawTherapee has to have been started
  once before.
- Both are available when RawTherapee is found on the computer.
  `Tools > Locate RawTherapee...` names it when it is installed in another place.

## Preview

- Sharpening now works in image pixels. The preview shows it as a full-size export
  has it at every zoom: no longer far too strong when zoomed out, and no longer
  missing when zoomed in.
- Sharpening has a second mask, `Gaussian`, with a radius from 0.5 to 3.0 pixels,
  beside the existing one-pixel mask. The mask can be switched to compare.
- The preview image is centered, on a dark surround.
- Switching between `Reconstruction` and `Amaze debayer` keeps the image at the
  same size and position on screen. The zoom percentage is converted, since the
  two methods render 12 MP and 6 MP.
- The preview is rendered in the background, so the window stays usable while an
  image is loading or a setting is applied. Of several quick changes only the
  latest is finished.
- The histogram and waveform are computed in the background as well.
- A new preview is shown in two steps: without noise reduction after about half
  the time, then with it.
- The finished previews of the images shown last are kept in memory, so going back
  to one of them is immediate.
- While an image is on screen, its neighbor in the direction of browsing is
  developed in the background and shown at once when it is selected.
- The visible part of the preview is rendered in the background when the image or a
  develop control changes, and the camera JPEG of the comparison is loaded in the
  background. A slider keeps moving while the picture follows.
- The mouse wheel scrolls the settings column and no longer changes a slider, spin
  box, or selection box under the pointer.

## Smaller Changes And Fixes

- The output folder is remembered. `Same folder as the image` writes converted files
  next to the image they are made from.
- A zoom slider and the buttons `Fit` and `100%` sit above the preview.
- A selected tile of the image grid shows a frame around the picture instead of a
  filled block, also for pictures in portrait format.
- The columns beside the preview can be hidden with the buttons `Folders` and
  `Settings`.
- The mouse wheel zooms the preview more gently, in proportion to its movement.
- The context menu of a folder opens it in the file browser of the system.
- A folder chosen under `Recent` is shown at its place in the folder tree, with the
  folders leading to it opened.
- The settings column keeps its scroll position when an image is loaded.
- Volumes the system keeps out of sight, such as the Time Machine share of a NAS,
  are not listed.
- `Add RAF Files...` is only shown in the `Separate Windows` layout; the folders
  take its place in the single-window layout.
- The context menu of an image has `Remove Develop Settings`.
- The last sections of the manual scroll to the top of its window like the others.

## Build

- `build_macos.sh` finds Qt 6 through `qmake`, in the Homebrew kegs `qt@6` and
  `qt`, and linked into the Homebrew prefix, and `install-deps` accepts such a Qt
  instead of installing `qt@6`.
