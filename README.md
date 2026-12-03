# RenderProbe

An Unreal Engine editor plugin that renders meshes and materials under fixed, repeatable conditions in an isolated preview world, and returns the results as files: captured images, per-slot material shader statistics, and image comparisons with diagnostics.

## Who it is for

The primary user is an AI agent. An agent submits a render job, waits for it to finish, and reads the images and `result.json` from the output directory instead of looking at the editor viewport. The same functions are planned to be callable by people from Blueprint and Python, but there is no dedicated UI.

Planned entry points, all sharing one core:

- An MCP toolset: `RunJob` (job JSON string), `RunJobFile` (job JSON file path) and `GetJobSchema` (requires the engine's experimental `ToolsetRegistry` plugin; the rest of the plugin loads without it)
- An editor subsystem (Blueprint and Python): `RunJob` (job structure), `RunJobFile` (job JSON file path) and `GetJobSchema`
- A commandlet: `-run=RenderProbe` (job JSON file path, or writes the job schema to a file)

## Commandlet

Run a job:

```
UnrealEditor-Cmd.exe <Project>.uproject -run=RenderProbe -job=<job JSON file> [-out=<output folder>] -AllowCommandletRendering -unattended
```

Write the job schema (the same JSON that `GetJobSchema` returns) without running a job:

```
UnrealEditor-Cmd.exe <Project>.uproject -run=RenderProbe -schema=<schema file to write>
```

- `-job=<file>` reads the job from a JSON file and runs it. Quote paths that contain spaces: `-job="C:/My Jobs/job.json"`.
- `-out=<folder>` is optional and replaces the job's `outputDir`.
- `-schema=<file>` cannot be combined with `-job=` or `-out=`.
- `-AllowCommandletRendering` is required for any job that captures images or measures statistics, including a job whose items only measure statistics (no mesh). Without it the commandlet does not render and the engine creates no material resources; the result gets a `RenderingUnavailable` diagnostic and is not ok. A process without an RHI (`-nullrhi`) gets the same diagnostic. With the switch the commandlet also simulates and captures Niagara systems.
- A job with `stats` on but without the switch gets one top-level `RenderingUnavailable` diagnostic for statistics and no statistics, instead of a `StatsUnavailable` diagnostic per material.

The result is written to `<outputDir>/result.json` as with the other entry points, and is also printed to the log.

Exit codes:

| Code | Meaning |
|------|---------|
| 0 | The job ran and the result is ok, or the schema was written |
| 1 | The job ran but the result is not ok (diagnostics or dissimilar comparisons); this includes a job file that cannot be read or parsed |
| 2 | Nothing ran: missing or invalid arguments, or the schema file could not be written |

## Profile

A profile describes the scene a job renders in: the base rig (directional light, sky light, sky atmosphere, floor), the capture's post process settings (`postProcess`, the engine's `FPostProcessSettings`), Lumen, the environment levels streamed into the preview world, and where the subject is placed.

### Exposure

Each capture takes its exposure from one of three sources, chosen in this order. The chosen source is written to each subject's `exposureSource` in `result.json`, so a job can confirm that it rendered with the intended exposure (a misspelled key in the job JSON is ignored without an error).

1. `Profile`: the profile's `postProcess` overrides `autoExposureMethod`. Its post process settings are used as they are, and the world is not looked at.
2. `World`: the world's volumes fix the exposure (see below). The capture leaves the exposure settings untouched, and the engine applies the volumes' values the same way it does in the game.
3. `Manual`: neither of the above, because the world has no volume that sets the exposure. The capture uses the manual exposure method, and turns physical camera exposure off unless the profile overrides it.

The world's exposure is classified from the enabled post process volumes of the capture world that override at least one of the auto exposure method, the minimum brightness and the maximum brightness:

- None: there is no such volume.
- Fixed: every such volume is unbound, has a blend weight of 1, and overrides both the minimum and the maximum brightness with the same value; all of them use the same value; and every volume that overrides the method uses a method other than manual. When no volume overrides the method, the project's default method (`r.DefaultFeature.AutoExposure.Method`) must not be manual either, because the manual method does not read the minimum and maximum brightness. With equal bounds the engine goes straight to that exposure, so the same job gives the same image.
- Unsupported: any other combination. The plugin cannot guarantee what exposure the blended volumes give.

A mismatch is not resolved silently. The subject is not captured and gets an `UnresolvedExposure` diagnostic when:

- the profile does not override the method and the world is unsupported (detail names the volume and the reason, or the project default when that is the reason), or
- the profile overrides the minimum or maximum brightness without the method and the world is fixed, because the capture would follow the world and still apply the profile's range. Override the method in the profile as well to make the profile the source.

### Capture count

Every capture renders the scene at least three times and writes only the last render. The minimum follows from how the exposure reaches a render. Materials that read the inverse exposure (for example the `EyeAdaptationInverse` expression) get it from the second render on, because the first render fills the exposure buffer. Local lights that blend toward the inverse exposure (`InverseExposureBlend`), and the pre-exposure of a non-manual exposure method, use the exposure the GPU computed and the engine read back: a render's read-back exposure is taken in by the post processing of the next render, so the third render is the earliest that lights with it. With fewer renders, such a light is captured brighter by the exposure factor. With Lumen, the count is `lumen.convergenceCaptures + 1` when that is larger.

Between renders the capture waits for the GPU to finish the previous render, so the read-back exposure has arrived before the next render starts, on every run. Just before the final render the plugin checks that the read-back exposure has reached the capture; if it has not, the final render is skipped, the subject is not captured, and it gets an `ExposureNotReady` diagnostic.

## Time

`timeline` is a job field that lists the moments every subject is captured at:

- `startSeconds` (default `0`), `endSeconds` (default `0`) and `stepSeconds` (default `0`): the moments run from `startSeconds` to `endSeconds`, both included, `stepSeconds` apart. When start and end are equal there is one moment and `stepSeconds` is not read.
- `simulationStepSeconds` (default `1/60`): the tick interval of Niagara simulations.

The job is rejected with an `InvalidJob` diagnostic unless every value is finite, start is not negative, end is not less than start, the simulation step is positive, and, when end is greater than start, the step is positive and end minus start is a whole multiple of it. Every moment must also be a whole multiple of the simulation step, so that the simulation reaches each moment in whole ticks.

For each subject the preview world starts at time 0 and moves forward to each moment in turn. At every moment the time materials read (the game time and real time of the `Time` material expression) is that moment, so an animated material (a panner, a pulse, a flipbook) is captured once per moment. Niagara systems are simulated tick by tick with the world time set to each tick's moment. The time applies only to the job's own preview world and changes no process-wide state.

Files:

- `<item>__<camera>__f<index>.png` for every moment, also when there is only one. The index starts at 0 and is padded with zeros to the digits of the moment count. The moment's time in seconds is in the capture's `timeSeconds` in the result.
- `<item>__<camera>__sheet.png` when there are two or more moments and every moment of that camera was captured: a contact sheet of the moments in time order, row by row, in a grid of `ceil(sqrt(N))` columns. The sheet has the job's resolution, so each frame is scaled down into its cell.
- `diff/<compare>__<camera>__f<index>.png` for comparisons, which run per moment.

## Niagara

An item can show a Niagara system with or instead of a mesh:

- `niagara`: the Niagara system asset path. An item needs a mesh, a Niagara system, or `bStats`.
- `niagaraParameters`: user parameter name to JSON value. The name may be written with or without the `User.` prefix. Values by parameter type: float - a number; int - a whole number; bool - `true` or `false`; vector 2/3/4 and position - an array of 2/3/4/3 numbers; color - an array of 3 (RGB, alpha 1) or 4 (RGBA) linear numbers; enum - an entry name or its value; material, static mesh, texture and object - an asset path whose asset is of that type. Other types (data interfaces, matrices, quaternions) cannot be set. A name that the system does not have, a value that does not fit, or an asset that does not load gives an `InvalidNiagaraParameter` diagnostic naming the parameter, the expected type and the value given, and the item is not captured.
- `niagaraBounds`: `{min, max}` in the item's local space, used to frame the system with a `FitBounds` camera. Without it the camera uses the system's fixed bounds, and failing that the union of the emitters' fixed bounds when every enabled emitter has them. When none of these is available, a `FitBounds` camera gives a `NiagaraBoundsUnavailable` diagnostic and does not capture; an `Explicit` camera still captures. The camera frames the union of the mesh bounds and these bounds.
- `niagaraVisibility`: `Include` (default) draws Niagara with everything else, `Exclude` draws no Niagara, and `Only` draws the Niagara components alone. It applies to the item's own system and to the Niagara components of environment levels. `Only` still keeps the sky, the sky atmosphere and the lights; it does not give an isolated effect on a black or transparent background.

Niagara components of environment levels that activate automatically are run with the same settings as the subject's system (no scalability culling, no maximum simulation time) and are reset to their start for every subject.

Limits:

- GPU simulations are ticked through a temporary view, because the engine does not tick GPU Niagara for scene captures. GPU modules that read the scene depth, the view uniforms or the global distance field do not get the values of the capture camera.
- Niagara needs `fx.Niagara.Batcher.TickFlush.Mode` to be 1, since queued GPU ticks otherwise cannot be run before a capture. When it is not 1, an item with a Niagara system gets a `NiagaraUnavailable` diagnostic and is not captured; environment Niagara components are captured without being simulated and the result gets one `NiagaraUnavailable` diagnostic that lists them.
- The commandlet captures Niagara as the editor does when it runs with `-AllowCommandletRendering`; the engine creates no FX system for a commandlet world, so the plugin creates one for its preview world.

## What a job waits for before capturing

Before the first capture, the plugin waits for shader compilation to finish:

- the materials of every subject (`items`), including the materials of its Niagara system,
- the scripts and GPU compute shaders of every subject's Niagara system, and
- every other material the scene draws, including those of environment Niagara components: the rig floor, the actors of streamed environment levels, decals, light functions, and post process materials of the world's volumes and of the profile.

All waits share one limit, `waitTimeoutSeconds`. A subject whose materials or Niagara system are still compiling at the limit is not captured and gets a `Timeout` diagnostic. A Niagara system whose activation waits for shaders or pipeline states is activated again until it runs; a subject system still inactive at the limit gets a `Timeout` diagnostic and is not captured, and environment systems still inactive at the limit are listed in one `Timeout` diagnostic. If scene materials are still compiling at the limit, the result gets one `Timeout` diagnostic that lists them, and the captures go ahead with the scene as it is.

## Repeatability

Running the same job twice gives the same pixels, also with a non-manual exposure method or local lights that blend toward the inverse exposure, because every capture waits for the read-back exposure (see "Capture count"). The one exception: Lumen and other stochastic lighting and shadowing effects can differ slightly from run to run. For pixel-exact comparisons, use a profile with Lumen turned off, and run the job twice first to confirm that the lighting of the scene itself repeats.

Comparisons capture every compared subject twice at each moment to check that the render repeats; the second capture renders the same simulation state again and does not simulate again. Niagara systems repeat from run to run only when their simulation is deterministic: the plugin does not fix random seeds, so a system needs its own deterministic setting (fixed random seed) for two runs of a job to give the same particles.

## Status

Under development. This version is a skeleton: the modules load but provide no functionality yet.

## License

MIT. See [LICENSE](LICENSE).
