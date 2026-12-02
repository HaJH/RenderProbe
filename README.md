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
- `-AllowCommandletRendering` is required for any job that captures images or measures statistics, including a job whose items only measure statistics (no mesh). Without it the commandlet does not render and the engine creates no material resources; the result gets a `RenderingUnavailable` diagnostic and is not ok. A process without an RHI (`-nullrhi`) gets the same diagnostic.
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

## Material time

`timeSeconds` is a job field (default `0`). Every capture of the job renders with this value as the time materials read: the game time and the real time of the `Time` material expression, in seconds. A job never advances time, so an animated material is captured at one fixed moment. To capture a different moment of a moving material (a panner, a pulse, a flipbook), run the job again with another `timeSeconds`. The value must be finite and not negative; otherwise the job is rejected with an `InvalidJob` diagnostic. The time applies only to the job's own preview world and changes no process-wide state.

## What a job waits for before capturing

Before the first capture, the plugin waits for shader compilation to finish:

- the materials of every subject (`items`), and
- every other material the scene draws: the rig floor, the actors of streamed environment levels, decals, light functions, and post process materials of the world's volumes and of the profile.

Both waits share one limit, `waitTimeoutSeconds`. A subject whose materials are still compiling at the limit is not captured and gets a `Timeout` diagnostic. If scene materials are still compiling at the limit, the result gets one `Timeout` diagnostic that lists them, and the captures go ahead with the scene as it is.

## Repeatability

Running the same job twice gives the same pixels, also with a non-manual exposure method or local lights that blend toward the inverse exposure, because every capture waits for the read-back exposure (see "Capture count"). The one exception: Lumen and other stochastic lighting and shadowing effects can differ slightly from run to run. For pixel-exact comparisons, use a profile with Lumen turned off, and run the job twice first to confirm that the lighting of the scene itself repeats.

## Status

Under development. This version is a skeleton: the modules load but provide no functionality yet.

## License

MIT. See [LICENSE](LICENSE).
