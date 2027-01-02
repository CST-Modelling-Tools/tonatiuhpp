View
----

.. list-table::
   :width: 100%
   :widths: 35 65
   :header-rows: 1

   * - Mouse gesture
     - Description
   * - Left drag or Alt + left drag
     - Orbit around the scene.
   * - Shift + left drag or middle drag
     - Pan, keeping the screen plane.
   * - Shift + middle drag
     - Glide horizontally, keeping camera altitude in perspective; pan in orthographic projection.
   * - Ctrl + left drag
     - Rotate, keeping the camera position.
   * - Ctrl + Shift + left drag
     - Rotate with an anchor under the cursor in perspective.
   * - Alt + Shift + left drag
     - Orbit with an anchor under the cursor in perspective.
   * - Mouse wheel
     - Zoom around the cursor.
   * - Shift + mouse wheel
     - Recenter on the cursor and zoom.
   * - Ctrl or Alt + mouse wheel
     - Zoom around the screen center.
   * - Left click
     - Select an object.
   * - Right click
     - Open view commands.

Both Shift keys now have the same function on Windows, Linux and macOS.
Click in the viewport before using a keyboard shortcut.

.. list-table::
   :width: 100%
   :widths: 35 65
   :header-rows: 1

   * - Keyboard shortcut
     - Description
   * - P
     - Toggle perspective and orthographic projection.
   * - Ctrl + Tab
     - Switch drawing mode (material, mesh, both).
   * - Ctrl + /
     - Fit the entire scene.
   * - Ctrl + .
     - Aim at selected object.
   * - Ctrl + ,
     - Default fitted view.
   * - Ctrl + 1 / 3 / 7 / 9
     - Look toward zenith / east / north / Sun.
   * - Shift + Ctrl + 1 / 3 / 7 / 9
     - Look in the opposite direction.
   * - Alt + Ctrl + direction key
     - Change direction around a scene anchor (Shift reverses direction).

Scientific analysis windows
---------------------------

Ray Tracing, Flux Analysis and Integrated Surface Power Analysis are separate
commands in the Run menu. Ray Tracing uses the current scene and optionally
displays a bounded sample of actual rays. File output is independent of the
screen sample. Select New to replace the on-screen sample, or Append in Screen
mode to retain sampled histories from the same scene with a different unused
seed. The sample is capped at 65,536 positions; changing the scene resets it.
Photon-file append and previous/next identifiers are not available.

Flux Analysis remains open while the main window is usable. Choose an eligible
surface and incident side, set the ray count, seed and U/V divisions, and run.
The heatmap, maximum cell center, cross-sections and optional coordinate TSV
describe the completed run. Supported targets have rectangular profiles on
planar, parabolic, elliptic, hyperbolic, spherical or uncapped cylindrical
surfaces. Angular coordinates are in radians; angular cells may span at most
30 degrees. The grid uses the established faceted cell-area approximation.
Append is checked after the first successful run. Repeated Run actions
combine independent raw counts and normalize using the combined number of
primary rays. The Next seed field advances automatically; an already-used
seed is skipped so the same random stream cannot be counted twice. The
total primary rays, incident hits and last seed are displayed. Uncheck
Append to start a new analysis. Changing the scene, target, side or UV
grid prevents incompatible accumulation; solar aperture grid and
illumination must also remain unchanged.

Integrated Surface Power Analysis allows adding the front and back sides of
selected optical surfaces (including descendants of groups) independently.
Specify a new result directory and a tracker-update policy, then run. Completed
results are archived by the same JSON/CSV service as the command line.
Experiment files can be opened or saved for the corresponding scene. An
experiment based on unsaved edits is a live-only descriptor rather than a
standalone replayable job. Previous results remain in the Last result tab
until a new run completes or a different project is opened.


Scene authoring
---------------

Drag one node onto a group or between siblings to move it. Its local
transform is retained; moving between differently transformed parents changes
world placement. The editor rejects ambiguous names, cycles and unsafe
tracker binding changes.

Copy a named independent surface, select a later destination group, and use
Paste Surface Link to create a reference rather than a copy. To edit the
reference separately, choose Make Linked Surface Independent and enter a new
name. Shared groups and general shared-definition editing are not supported.

Create Optical Array from Copy inserts independent copies in translated cells
in the selected parent's local coordinate system. It does not import the
historical display-only TArrayKit. Create Heliostat Field accepts pasted rows
of X Y Z coordinates (metres, relative to the selected parent), mirror width
and height, pivot height, reflectivity, slope error (mrad), and a common
global aim point. It creates planar two-axis tracked optical surfaces using
the existing tracker solver. Enabled trackers are updated automatically on
opening a project or changing its authored scene, including the sun position
and aiming point. The 3D view, ray tracing, flux and integrated surface power
analysis use the same resolved placements. Disabled trackers retain their
authored placements. Use ``--update-trackers`` for command-line traces of
these fields; the project retains its authored transforms.
