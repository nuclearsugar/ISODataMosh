# User Manual

## Signal Chain Breakdown
This FFGL plugin begins by analyzing the incoming video using either the MPEG-4 Part 2 or MPEG-2 codec to extract motion vectors and residual image data. Scene cut detection manages the transition of motion and residuals between cuts. The motion vectors are manipulated by the Mosh Core before passing through three stages: Mosh Drift, Mosh Mods, and Mosh Looper. The codec then reconstructs the datamoshed visuals using previous frames, modified motion vectors, and residual data. Live Refresh techniques selectively reintroduce source imagery throughout the process to control the digital decay. Finally the Output section determines how the datamoshed visuals are composited with the synchronized source video.

Minimum version of Resolume required: v7.03.0

## Tips
- **Low frame rate?** Open up the "Engine" section. Make sure you're using "Engine Type: GPU". Then reduce the "Engine Rez" slider until your frame rate stabilizes. Then reduce to "Motion Quality: Fast".
- **Visuals getting too datamoshed?** Open up the "Live Refresh" section. The Stale sliders will refresh any pixels which zero movement. The Detect sliders will refresh any pixels which have movement. The Blocks slider will refresh chunks randomly. The Frame slider will refresh the whole canvas. The Slice slider will sweep the canvas to refresh it.
- **Want even more glitches?** Set to "Engine FPS: Manual" and then tweak the "Manual Max FPS: 30". This will limit how many frames are fed into the datamosh engine, which makes more artifacts appear in the visuals.
- **Want to refresh the mosh to the beat?** Set to "Behavior: On Trigger" and then tap the "Reset + Trigger" button to the beat.
- **Want a clip to melt into the next clip?** Put this plugin on the layer that plays both clips. Then the "Cut Dectection" feature allows for this classic datamosh effect. Occasionally this feature can be triggered by flashing or super fast visuals, and in that case you can lower the "Detect Diff" slider or disable the "Detect Cut" checkbox.
- **Want to know more about a slider?** Open up the "Help" section. A description will be shown for the last slider which was moved.
<br><br>

# Sliders & Buttons
## Live Refresh
- **Stale Thresh:** Watches for moshed areas with no movement. Raise this slider to ignore small changes in brightness or color.
- **Stale Fade:** Sets how long stationary moshed areas take to fade back to the live video. Set this slider to zero for a hard cut.
- **Stale Hold:** Sets how long moshed areas must remain static before "Stale Fade" begins.
- **Detect Motion:** Refreshes moshed areas only where the live video moves. Raise this slider to detect smaller movements.
- **Detect Rate:** Sets how often "Detect Motion" checks for movement. Set this slider to zero for real-time refreshing.
- **Blocks:** Refreshes the moshed visuals with randomly scattered 16×16 blocks from the live video.
- **Frame:** Refreshes the whole moshed frame with the live video at regular intervals.
- **Slice Mode:** "Manual Trigger" will start a sweep via the "Slice Trigger" button. "Auto Trigger" to auto repeat the sweep at regular intervals.
- **Slice Axis:** "Rows" refreshes horizontal bands. "Columns" refreshes vertical bands. "Radial" refreshes rings of blocks.
- **Slice Direction:** "Forward" sweeps along the chosen axis. "Backward" reverses it. "Ping-Pong" travels out and back before pausing. "Ping-Pong Delay" pauses at both ends.
- **Slice Duration:** Sets how long a slice takes to travel across the frame in one direction.
- **Slice Delay:** Sets how long to pause between each sweep across the frame.
- **Slice Offset:** Shifts the sweep along its axis. Move this slider to manually refresh slices across the frame.
- **Slice Trigger:** Tap to perform one complete sweep across the frame or hold to repeat continuously.
- **Mask Refresh:** Limits refreshes based on the average brightness of each block in the live video.
- **Mask Thresh:** Sets the brightness cutoff from 0% (black) to 100% (white).

## Cut Detection
- **Detect Cut:** Watches the live video for hard cuts. When a cut is detected, motion between the two scenes is ignored and allows the existing mosh to carry across the cut.
- **Detect Diff:** Sets the cut sensitivity. At 100%, smaller abrupt changes can trigger it. Lower this slider if flashes or rapid movement are triggering it.
- **Handoff Residual:** Sets how long "Residual Total" takes to return from zero to your slider setting after a detected cut.
- **Handoff Motion:** Sets how long the outgoing scene’s movement takes to transition into the incoming scene’s movement after a detected cut.

## Mosh Activate
- **Behavior:** "Continuous" applies datamosh processing at all times. "On Trigger" displays live video until you tap the "Trigger Mosh" button.
- **Trigger Mosh:** Tap to start moshing.
- **Reset Mosh:** Refreshes the whole frame with the live video.
- **Reset + Trigger Mosh:** Refreshes the whole frame with the live video and then restarts datamosh processing.
- **Reset Time:** Sets the duration of the crossfade from moshed visuals to the live video.

## Mosh Core
- **Codec:** MPEG-4 Part 2 results in more fluid datamoshing and is the traditional choice. MPEG-2 results in DVD style datamoshing with heavily saturated colors and smearing.
- **Passes:** Sets how many times the same motion and residual corrections are applied to each datamoshed frame.
- **Mosh Density:** Sets the percentage of motion vectors affected by the Mosh Core settings.
- **Motion Amt:** Controls the strength of movement applied to the datamoshed visuals.
- **Motion Hold:** Controls how much movement from previous frames carries over into the current frame.
- **Motion Grid:** Averages movement across square groups of blocks. Raise this slider to make larger areas move together.
- **Motion Step:** Rounds horizontal and vertical movement to increments of up to 32 pixels. Raise this slider for more pronounced, stepped movement.
- **Motion Thresh:** Ignores movement smaller than the selected distance, from 0 to 32 pixels.
- **Texture Detail:** Controls how much fine detail is preserved within each 8×8 block. 
- **Residual Total:** Controls how much the codec corrects the datamoshed visuals to match the live video after applying movement.  
- **Residual Color:** Controls how much color is corrected. Lower this slider to let colors from previous frames linger while brightness continues to update.  
- **Residual Luma:** Controls how much brightness is corrected. Lower this slider to let shadows and highlights from previous frames linger while color continues to update.  
- **Freeze Motion:** Hold to repeat the current movement while color and brightness corrections continue to update.  
- **Freeze All:** Hold to continuously repeat the current movement and color/brightness corrections.

## Mosh Drift
- **Position X/Y:** Adds continuous horizontal or vertical movement to the moshed visuals.
- **Scale:** Continuously zooms in/out the moshed visuals around the anchor.
- **Scale X/Y:** Continuously scales the moshed visuals horizontally or vertically around the anchor.
- **Rotation:** Continuously rotates the moshed visuals around the anchor.
- **Anchor X/Y:** Sets the center point for "Scale" and "Rotation".

## Mosh Mods - Bay 1/2/3
- **B# Trigger:** Hold to manually activate the mod. This overrides the latch.
- **B# Latch:** Keeps the mod active.
- **B# Latch Random:** Controls how frequently the mod is randomly activated. Set this slider to zero to keep the mod continuously active. Raise this slider for less frequent activations.
- **B# Latch Burst:** Sets how many frames the latch remains open.
- **B# Mod Mix:** Controls the balance between the original movement and the mod result.

## Mosh Mods - Signal Flow
- **Stage 1/2/3:** Displays the current processing order of the three "Mod Bays". These readouts automatically update when the "Bays Order "is changed.
- **Bays Order:** Sets the order in which the three "Mod Bays" are processed.
- **Bays Mix:** Controls the balance between the movement entering the first bay and the result leaving the last bay.
- **Signal Order:** Sets the processing order of Drift, Mods, and Looper.
- **Random Bay 1/2/3:** Tap to randomly select a mod for the corresponding bay.
- **Random All:** Tap to randomly select Mods for all three bays at once, without duplicates.

## Mosh Looper
- **Capture Loop:** Tap to record movement in the background for the number of frames specified by "Loop Length".
- **Play Loop:** Hold to apply the recorded movement to the current visuals.
- **Capture + Play:** Press to record and then immediately preview movement. Keep holding to loop the recording once complete.
- **Loop Length:** Sets how many frames of movement are recorded.
- **Loop Speed:** Sets the playback speed of the recorded movement.
- **Loop Mix:** Controls the balance between live movement and recorded movement during playback.
- **Loop Direction:** "Forward" plays movement in the order it was recorded. "Reverse" plays it backward. "Ping-Pong" alternates between forward and backward playback.

## Output
- **Alpha Mode:** "Opaque" makes the moshed visuals fully visible. "Input Alpha" applies the live video’s alpha channel to the moshed visuals.
- **Output Mode:** "Only Mosh" shows the moshed visuals. "Mosh + Source (M+S)" blends the moshed visuals over the live video using the "M+S Blend" settings. "Source/Alpha + Mosh" layers the live video on top of the moshed visuals.
- **M+S Blend:** Sets the blend mode when using the "Mosh + Source (M+S)" option.

## Engine
- **Engine Monitor:** Shows the real-time frame rate of the datamosh engine.
- **Engine Status**: Shows which engine is running. Any errors or warnings will show here.
- **Engine Type:** GPU processing uses OpenGL (Windows) and Metal (Mac). If the GPU cannot run, the plugin will auto switch to CPU.
- **Engine Rez:** Scales the live video dimensions. Lower settings make larger blocks and reduce the compute overhead.
- **Engine FPS:** "Auto" captures every available frame. "Manual" limits the capture rate using "Manual Max FPS".
- **Manual Max FPS:** Sets a cap on the frame rate of the datamosh engine.
- **Motion Quality:** Determines how thoroughly the encoder searches for movement between frames, affecting the appearance of moshed trails.
- **Codec Quality:** Controls how much fine detail the encoder preserves. Lower settings can produce more visible blocks and rougher color gradients.

## Mosh Mods
- **Acceleration Punch:** Gives each change in motion an extra push.
- **Adaptive Motion Tiles:** Groups consistent motion into large tiles and splits conflicting motion into smaller tiles.
- **Address Scramble:** Randomly reassigns motion among blocks within each tile.
- **Advected Motion Memory:** Carries past movement along with the current flow.
- **Angle Fold:** Folds motion directions into a wedge around the chosen axis.
- **Angle Multiply:** Multiplies motion angles while preserving speed.
- **Average:** Smooths each block’s movement by averaging it over recent frames.
- **Axis Cross Modulation:** Lets horizontal and vertical motion influence each other’s strength.
- **Axis Desync:** Delays horizontal and vertical motion independently.
- **Band Noise:** Adds a different random push to each band.
- **Bit Memory:** Retains bits of past motion so movement sticks and then jumps.
- **Bit Permutation:** Reorders the bits that encode each movement.
- **Carry Bleed:** Transfers motion between axes in steps.
- **Cell Boundary Flow:** Adds movement along the borders of irregular cells.
- **Checker Counterflow:** Reverses, flips, or rotates motion in alternating checkerboard squares.
- **Coherent Motion:** Keeps movement where neighboring blocks agree on a direction.
- **Coherent Noise:** Adds smoothly changing noise to the motion.
- **Curl Boost:** Strengthens little swirls already present in the source motion.
- **Curl Noise:** Adds curling currents from an animated noise field.
- **Delay:** Applies an earlier frame’s motion to the current image.
- **Differential Drift:** Carries a portion of one block’s motion into the next along a scan line.
- **Dipole:** Bends trails between two opposing forces.
- **Displace X:** Shifts motion left or right.
- **Displace X Progressive:** Increases horizontal displacement over successive active frames.
- **Displace Y:** Shifts motion up or down.
- **Displace Y Progressive:** Increases vertical displacement over successive active frames.
- **Divergence Shape:** Adjusts how strongly neighboring blocks spread apart or converge.
- **Dominant Heading:** Aligns blocks with the most common direction while preserving their speeds.
- **Fall Down:** Allows downward and horizontal motion while filtering out upward motion.
- **Fall Up:** Allows upward and horizontal motion while filtering out downward motion.
- **Fault Lines:** Splits the frame into parallel strips that slide past each other.
- **Field Scroll:** Scrolls the motion grid so movement appears elsewhere in the frame.
- **Flow Decompose:** Separates rotation, expansion, and overall movement.
- **Global Motion Reject:** Removes movement shared across the frame.
- **Gravity:** Accumulates vertical movement and adds a steady bias on each active frame.
- **Gravity Invert:** Builds up vertical motion in the opposite direction from Gravity.
- **Gray-Code Motion:** Uses Gray code to turn changes in motion into abrupt jumps.
- **Heading Archive:** Takes the direction of a movement from one moment and its speed from another.
- **Heading Gate:** Changes the strength of movement within a selected angular sector.
- **Heading Transplant:** Borrows direction from a block offset horizontally and speed from a block offset vertically.
- **Invert:** Flips both the horizontal and vertical movement.
- **Jerk Bursts:** Looks for a sudden change in acceleration and adds a burst in that direction.
- **Kinetic Motion Memory:** Amplifies motion where strong movement recently occurred.
- **Local Motion Contrast:** Adjusts how much each block’s motion differs from its neighbors.
- **Mirror X:** Mirrors the movement from left to right and flips its horizontal direction.
- **Mirror Y:** Mirrors the movement from top to bottom and flips its vertical direction.
- **Motion Centroid Pull:** Pulls trails toward or around the center of the strongest motion.
- **Motion Compass:** Snaps motion to a fixed number of headings while keeping its speed.
- **Motion Contour:** Steers motion along or across boundaries where speed or direction changes.
- **Motion Echo Multi-Tap:** Combines movement from several moments in the past.
- **Motion Entropy:** Adds disturbances where nearby blocks point in many different directions.
- **Motion Erode:** Thins moving regions by testing the weakest nearby movement.
- **Motion Hysteresis:** Activates motion above one speed and keeps it active until it drops below a lower speed.
- **Motion Islands:** Groups connected blocks with similar movement and transforms each qualifying group together.
- **Motion Kaleidoscope:** Repeats and mirrors the motion in wedges around a center.
- **Motion Magnifier:** Spreads motion from one region over a larger area.
- **Motion Peak Memory:** Keeps the strongest recent movement in each block.
- **Motion Onset Burst:** Gives the start of a movement a short boost.
- **Motion Palette:** Reduces motion to a small set of speeds and directions drawn from the footage.
- **Motion Ranked:** Scales or rotates a fraction of the fastest or slowest blocks.
- **Motion Ratchet:** Snaps headings into angular steps that favor one turning direction.
- **Motion Relay:** Passes strong movement from one cell to the next in the selected direction.
- **Motion Sequencer:** Changes how motion behaves in a repeating eight-step pattern.
- **Motion Sort:** Rearranges motion vectors in sorted order within each region.
- **Motion Spread:** Lets stronger motion spread into neighboring blocks.
- **Motion Spring:** Makes each block follow new motion like a spring.
- **Motion Tape Flutter:** Creates a fluttering effect by continuously varying the motion delay.
- **Motion Weave:** Interlaces movement from two offset regions.
- **Orbit Attractor:** Steers movement toward a ring around the chosen center and adds rotation.
- **Pan to Spin:** Turns the frame’s overall movement into a spin or radial push around the center.
- **Polar Field Remap:** Wraps the motion grid around a center.
- **Polar Misread:** Reinterprets horizontal and vertical movement as angle and distance, or converts them the other way.
- **Radial:** Isolates motion toward, away from, or around the center.
- **Random:** Adds random offsets to both axes of each block’s motion.
- **Random Fastest:** Adds random kicks to blocks moving near the frame’s top speed.
- **Random X:** Adds a random horizontal offset to each block.
- **Random Y:** Adds a random vertical offset to each block.
- **Recursive Motion Tiles:** Samples the motion as repeating tiles at several scales and blends them together.
- **Reverse:** Reverses each block’s movement in place.
- **Ring Buffer:** Repeats past motion by feeding it back through a circular buffer.
- **Rotate 180:** Takes each block’s movement from the opposite point across the center.
- **Rotate 180 Negative:** Borrows motion from the opposite point across the center and reverses it.
- **Scan Delay:** Increases motion delay gradually across the frame.
- **Shake 1:** Adds a running average of the whole frame’s movement to each block.
- **Shake 2:** Makes the blocks follow one common movement averaged over recent frames.
- **Shake 3:** Adds the current frame’s average movement to every block.
- **Shear:** Varies horizontal motion by row and vertical motion by column.
- **Sign Fault Map:** Flips the direction of one or both axes in scattered patches.
- **Slice Hori-Bottom:** Shifts movement sideways in the bottom half of the frame.
- **Slice Hori-Top:** Shifts movement sideways in the top half of the frame.
- **Slice Vert-Left:** Shifts movement vertically in the left half of the frame.
- **Slice Vert-Right:** Shifts movement vertically in the right half of the frame.
- **Spatial Smear:** Averages neighboring motion along a chosen direction.
- **Speed Blur Fastest:** Averages motion over time in the faster-moving blocks.
- **Speed Blur Slowest:** Averages motion over time in the slower-moving blocks.
- **Speed Constant:** Sets all motion above a minimum speed to the same speed.
- **Speed Fold:** Folds increasing input speeds into a repeating rise and fall.
- **Speed Inversion:** Speeds up slower blocks and slows down faster ones.
- **Speed Multiply:** Scales motion on both axes.
- **Speed Multiply Fastest:** Multiplies movement above a cutoff relative to the fastest block.
- **Speed Multiply Slowest:** Multiplies movement below a cutoff relative to the fastest block.
- **Speed Palette:** Snaps movement into a chosen number of speed levels.
- **Speed Rank Remap:** Assigns each block a new speed based on its rank in the frame.
- **Speed Turn:** Turns faster motion through a larger angle.
- **Speed Window:** Changes the strength of motion within a selected speed range.
- **Spiral Drain:** Pulls trails toward a center and adds a twist.
- **Split Phase:** Alternates between horizontal-only and vertical-only motion.
- **Staggered Hold:** Holds movement in tiles that update at different times.
- **Stop:** Stops motion on both axes while allowing image updates.
- **Stop X:** Zeros horizontal motion and lets vertical movement through.
- **Stop Y:** Zeros vertical motion and lets horizontal movement through.
- **Stretch Vert:** Turns diagonal movement into vertical trails by removing horizontal motion.
- **Stripe Conveyor:** Adds movement along parallel strips.
- **Stuck Bit Patches:** Forces one bit of each motion value to stay high or low in scattered patches.
- **Swap:** Swaps horizontal and vertical motion.
- **Temporal Comb:** Replays delayed movement with its direction preserved or inverted.
- **Temporal Quilt:** Gives each tile a different motion delay and periodically reshuffles the delays.
- **Tile Spin:** Spins motion around the center of each tile.
- **Transforming Echo:** Rotates and scales past motion with each echo.
- **Traveling Ripple:** Sends a traveling wave across the motion field.
- **Tunnel Bands:** Adds alternating inward and outward movement in concentric bands.
- **Twitch:** Creates quick horizontal or vertical kicks by emphasizing one axis at a time.
- **Vector Bit Planes:** Keeps or removes a selected range of bits from each motion value.
- **Vector Hash Remap:** Maps similar input vectors to a repeatable new direction and speed.
- **Vector Median:** Smooths isolated jumps by replacing each block’s motion with the neighborhood median.
- **Vector Rotate:** Turns every motion vector through the selected angle.
- **Vector Wrap:** Wraps movement values into a repeating range on the chosen axes.
- **Vector XOR:** Flips the selected bits in each motion value.
- **Viscous Flow:** Spreads stored movement into neighboring blocks over time.
- **Vortex:** Adds a circular push around an adjustable center.
- **Vortex Lattice:** Creates a grid of vortices.
- **Wave 1:** Varies horizontal and vertical motion in waves across the grid.
- **Wave 2:** Adds waves to existing motion, speeding up some bands and slowing others.
- **Wave 3:** Creates fine ripples by varying motion from row to row and column to column.
- **Wave 4:** Changes movement gradually over the width and height of the frame.
- **Wave Interference:** Overlays traveling waves at several angles and frequencies.
- **Zero Max:** Stops blocks moving above a speed threshold.
- **Zero Min:** Stops blocks moving below a speed threshold.
- **Zoom:** Pushes motion toward or away from the center of the frame.
- **Zoom Hori:** Pushes the left and right halves in opposite horizontal directions and removes vertical motion.
- **Zoom Progressive:** Strengthens the zoom over successive active frames.
- **Zoom Slice Hori:** Zooms the top and bottom halves in opposite directions.
- **Zoom Vert:** Pushes the top and bottom halves in opposite vertical directions and removes horizontal motion.
