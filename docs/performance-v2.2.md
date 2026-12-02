# Out on Parole 2.2 performance

## Test setup

Intel Core i7-3770, NVIDIA GTX 760 (2 GB), Windows, 1920Ãƒâ€”1080 High. The instrumented native game replayed equivalent 1,120-frame walking and driving sequences through traffic. VSync was off, the first 81 frames were discarded, and simulation advanced one fixed 60 Hz step per rendered frame to match camera and traffic motion. OpenGL elapsed queries measured the 3D renderer and post-processing. Draw counts cover custom 3D draws, excluding the raylib HUD. Each multidraw is one API call with multiple subdraws.

| Scene | Avg FPS old Ã¢â€ â€™ new | 1% low old Ã¢â€ â€™ new | 0.1% low old Ã¢â€ â€™ new | GPU ms old Ã¢â€ â€™ new | Worst frame ms old Ã¢â€ â€™ new | Draw calls / subdraws |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Walking, 14:00 | 157.74 Ã¢â€ â€™ 156.50 | 128.05 Ã¢â€ â€™ 125.05 | 125.10 Ã¢â€ â€™ 117.76 | 6.20 Ã¢â€ â€™ 6.25 | 7.99 Ã¢â€ â€™ 8.49 | 313 / 740 |
| Driving, 14:00 | 152.76 Ã¢â€ â€™ 151.91 | 121.73 Ã¢â€ â€™ 121.38 | 118.21 Ã¢â€ â€™ 117.81 | 6.33 Ã¢â€ â€™ 6.37 | 8.46 Ã¢â€ â€™ 8.49 | 335 / 768 |
| Walking, 23:00 | 78.02 Ã¢â€ â€™ 122.63 | 58.65 Ã¢â€ â€™ 98.90 | 57.68 Ã¢â€ â€™ 97.43 | 12.72 Ã¢â€ â€™ 8.00 | 17.34 Ã¢â€ â€™ 10.26 | 297 / 723 |
| Driving, 23:00 | 65.84 Ã¢â€ â€™ 105.28 | 46.81 Ã¢â€ â€™ 79.41 | 46.32 Ã¢â€ â€™ 77.97 | 14.91 Ã¢â€ â€™ 9.29 | 21.59 Ã¢â€ â€™ 12.83 | 330 / 762 |

Means for simulation work were 1.38Ã¢â‚¬â€œ2.16 ms before and 1.41Ã¢â‚¬â€œ1.95 ms after across these replays. CPU wall time around render submission includes driver waits and can overlap GPU work. Low FPS numbers are the reciprocal of the mean frame time in the slowest sample group. The 0.1% column represents the slowest single frame in each sample. The benchmark does not cover weaker hardware or Linux GPU performance.

## CPU threads and frame pacing

A separate 1080p nighttime drive used the normal accumulator. The main thread used 72.4% of one logical core before and 33.4% after over four-second samples. The second-busiest thread used 45.2% and 9.7%. The other monitored threads were each at or below 1.2%. These are scheduling samples from the running process, with CPU time summed across kernel and user mode. No new gameplay worker was added.

The accumulator already clamps elapsed time to 100 ms, so it can run up to six fixed ticks to catch up. In the paced sample, frames carrying three or more steps fell from 32 to 18 out of 1,120. The six-step spikes still appeared in both runs. The update preserves the fixed timestep and input ordering. It reduces the measured rendering bottleneck without a change in gameplay timing policy.

## Matched vehicle paint captures

![v2.1 and v2.2 paint comparison at the same camera angles](screenshots/paint-v2.2.webp)

## Architecture and bottleneck

The engine builds as several C translation units. It unpacks models and generates procedural texture layers, about 1.78 million city vertices and 1.04 million triangles once at launch. It uploads static world buffers, releases the temporary CPU meshes, and uses spatial collision queries and frustum-culled chunk multidraws during play. Window or preset changes can rebuild render targets. Traffic signals upload a small texture only on changes. Physics and simulation run on the main thread. Audio output uses a device thread and the recording path has a worker. City texture generation uses six startup jobs.

In a separate driving ablation, disabling only streetlight shading for measurement reduced GPU time from 15.51 to 9.87 ms. Disabling dynamic lights alone produced 12.50 ms. The shipping renderer keeps both lighting paths and uses a conservative world-space grid to skip out-of-range lights before the exact per-light tests. Reusing the selected streetlights also avoids a second nearest-lamp search when rendering glow. Draw counts stayed the same across the matched scenes. Fixed-camera night screenshots were pixel-identical above the fixtures and differed by about 0.000001 per color channel below them.

The shadow pass still renders nearby moving casters. The main pass still draws into the multisampled target before one color resolve and post-processing. The explicit OpenGL finish call is gated by the developer benchmark environment variable. Selectively compiling the car and pedestrian code with -O2 shortened simulation but produced 104.86 FPS at night versus 105.28 FPS with -Oz in the matched drive. The instrumented binary grew by about 16 KB, so production compiler settings stayed in place.

See [NVIDIA Graphics Pipeline Performance](https://developer.nvidia.com/gpugems/gpugems/part-v-performance-and-practicalities/chapter-28-graphics-pipeline-performance), [OpenGL timer queries](https://wikis.khronos.org/opengl/Query_Object), [OpenGL multisample resolves](https://wikis.khronos.org/opengl/Framebuffer), and [GCC optimization options](https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html).
