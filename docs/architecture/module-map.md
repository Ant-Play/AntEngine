# Module Map

Milestone 1 extends the first Runtime modules with the application foundation,
logging, assertions, time utilities, and the first platform window path.

## Runtime

### Core

Path: `engine/Runtime/Core`

Responsibilities:

- engine name and version
- UE-like assertions through `ANT_CHECK`, `ANT_VERIFY`, and `ANT_ENSURE`
- logging categories through `ANT_LOG`, `ANT_CLOG`, and `LogCategory`
- monotonic time utilities through `PlatformTime`, `TimeSpan`, `Timeout`, and `App`
- no dependency on Math, rendering, scene, editor, or game modules

### Math

Path: `engine/Runtime/Math`

Responsibilities:

- full-name math types such as `Vector2`, `Vector3`, and `Vector4`
- small tested math operations
- no dependency on rendering, scene, editor, or game modules

### Application

Path: `engine/Runtime/Application`

Responsibilities:

- platform-neutral application and window interfaces
- normalized keyboard, mouse, and window events
- Windows application and window implementation for the first platform
- `EngineLoop` lifecycle: pre-init, init, per-frame tick, exit
- no renderer, scene, editor, or gameplay ownership

## Programs

### Sandbox

Path: `programs/Sandbox`

Responsibilities:

- first executable smoke test and runtime playground
- proves Core, Math, and Application can be linked into a program
- runs through `EngineLoop` and supports `--smoke` for automated checks
- becomes the early runtime playground before the editor exists

## Tests

Path: `tests`

Responsibilities:

- CTest-driven checks
- focused tests per Runtime module
- no dependency on Sandbox
