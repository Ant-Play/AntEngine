# Module Map

Milestone 0 creates the first Runtime modules and the first executable program.

## Runtime

### Core

Path: `engine/Runtime/Core`

Responsibilities:

- engine name and version
- base runtime utilities as they are introduced
- no dependency on Math, rendering, scene, editor, or game modules

### Math

Path: `engine/Runtime/Math`

Responsibilities:

- full-name math types such as `Vector2`, `Vector3`, and `Vector4`
- small tested math operations
- no dependency on rendering, scene, editor, or game modules

## Programs

### Sandbox

Path: `programs/Sandbox`

Responsibilities:

- first executable smoke test
- proves Core and Math can be linked into a program
- becomes the early runtime playground before the editor exists

## Tests

Path: `tests`

Responsibilities:

- CTest-driven checks
- focused tests per Runtime module
- no dependency on Sandbox
