# UE Math Stage 4 P0 Runtime Algorithms Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement the P0 post-Stage-3 Math backlog: low-discrepancy sampling, runtime statistics, 2D convex hulls, and a generic octree broadphase.

**Architecture:** Keep each P0 module in a focused header under `engine/Runtime/Math/include/Ant/Math`, with one matching `tests/Math/*Tests.cpp` file. Algorithms are clean-room, deterministic, scalar-first, and independent from Application, RHI, Renderer, scene, editor, and gameplay modules.

**Tech Stack:** C++20, AntEngine Runtime Math, CMake Visual Studio 2026 presets, Catch2 `AntMathTests`.

---

## File Structure

- Create `engine/Runtime/Math/include/Ant/Math/LowDiscrepancy.h`: Halton, Van der Corput, and first-pass Sobol sequence helpers.
- Create `tests/Math/LowDiscrepancyTests.cpp`: deterministic known-value tests and range checks.
- Create `engine/Runtime/Math/include/Ant/Math/Statistics.h`: running statistics and fixed-window moving average.
- Create `tests/Math/StatisticsTests.cpp`: count/min/max/mean/variance and window eviction tests.
- Create `engine/Runtime/Math/include/Ant/Math/ConvexHull2D.h`: monotonic-chain convex hull over `Vector2`.
- Create `tests/Math/ConvexHull2DTests.cpp`: duplicate, interior, collinear, and winding tests.
- Create `engine/Runtime/Math/include/Ant/Math/Octree.h`: generic integer-id AABB octree broadphase.
- Create `tests/Math/OctreeTests.cpp`: add, box/sphere query, remove, update, clear, and duplicate-free results.
- Modify `engine/Runtime/Math/include/Ant/Math/Math.h`: include new public headers.
- Modify `engine/Runtime/Math/CMakeLists.txt`: register new public headers.
- Modify `tests/CMakeLists.txt`: register new tests.
- Modify `docs/architecture/math.md`: document the P0 additions and remaining UE Math gaps.

## Per-Task Verification

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\AntEngine\out\build\windows-vs2026\tests\Debug\AntMathTests.exe'
```

## Final Verification

```powershell
git diff --check
rg -n "FVector|FQuat|FMatrix|FRotator|FTransform|UE::Math|CoreMinimal|UnrealMath|D:\\Epic|UE_5" engine\Runtime\Math tests\Math docs\architecture\math.md
rg -n "#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)" engine\Runtime\Math
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

### Task 1: Low-Discrepancy Sampling

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/LowDiscrepancy.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/LowDiscrepancyTests.cpp`

- [ ] **Step 1: Write the failing test**

Create `tests/Math/LowDiscrepancyTests.cpp`:

```cpp
#include <Ant/Math/LowDiscrepancy.h>

#include <catch_amalgamated.hpp>

TEST_CASE("LowDiscrepancy computes Halton and Van der Corput values", "[Math][LowDiscrepancy]")
{
    CHECK(Ant::Math::VanDerCorput(0u, 2u) == Catch::Approx(0.0f));
    CHECK(Ant::Math::VanDerCorput(1u, 2u) == Catch::Approx(0.5f));
    CHECK(Ant::Math::VanDerCorput(2u, 2u) == Catch::Approx(0.25f));
    CHECK(Ant::Math::VanDerCorput(3u, 2u) == Catch::Approx(0.75f));
    CHECK(Ant::Math::Halton(1u, 3u) == Catch::Approx(1.0f / 3.0f));
    CHECK(Ant::Math::Halton2D(3u).X() == Catch::Approx(0.75f));
    CHECK(Ant::Math::Halton2D(3u).Y() == Catch::Approx(1.0f / 9.0f));
}

TEST_CASE("LowDiscrepancy computes first Sobol2D samples", "[Math][LowDiscrepancy]")
{
    CHECK(Ant::Math::Sobol2D(0u).IsNearlyEqual(Ant::Math::Vector2(0.0f, 0.0f)));
    CHECK(Ant::Math::Sobol2D(1u).IsNearlyEqual(Ant::Math::Vector2(0.5f, 0.5f)));
    CHECK(Ant::Math::Sobol2D(2u).IsNearlyEqual(Ant::Math::Vector2(0.75f, 0.25f)));
    CHECK(Ant::Math::Sobol2D(3u).IsNearlyEqual(Ant::Math::Vector2(0.25f, 0.75f)));
    CHECK(Ant::Math::Sobol2D(4u).IsNearlyEqual(Ant::Math::Vector2(0.375f, 0.375f)));
}

TEST_CASE("LowDiscrepancy samples stay inside unit interval", "[Math][LowDiscrepancy]")
{
    for (std::uint32_t index = 0u; index < 64u; ++index)
    {
        const Ant::Math::Vector2 halton = Ant::Math::Halton2D(index);
        const Ant::Math::Vector2 sobol = Ant::Math::Sobol2D(index);
        CHECK(halton.X() >= 0.0f);
        CHECK(halton.X() < 1.0f);
        CHECK(halton.Y() >= 0.0f);
        CHECK(halton.Y() < 1.0f);
        CHECK(sobol.X() >= 0.0f);
        CHECK(sobol.X() < 1.0f);
        CHECK(sobol.Y() >= 0.0f);
        CHECK(sobol.Y() < 1.0f);
    }
}
```

- [ ] **Step 2: Run red test**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
```

Expected: build fails because `Ant/Math/LowDiscrepancy.h` does not exist.

- [ ] **Step 3: Implement minimal header**

Create `LowDiscrepancy.h` with this public API:

```cpp
#pragma once

#include <Ant/Math/Vector.h>

#include <cstdint>

namespace Ant::Math
{
    float VanDerCorput(std::uint32_t index, std::uint32_t base) noexcept;
    float Halton(std::uint32_t index, std::uint32_t base) noexcept;
    Vector2 Halton2D(std::uint32_t index) noexcept;
    float Sobol1D(std::uint32_t index) noexcept;
    Vector2 Sobol2D(std::uint32_t index) noexcept;
}
```

Implementation notes:
- `VanDerCorput` returns `0.0f` when `base < 2`.
- `Halton2D(index)` uses bases 2 and 3.
- `Sobol1D` uses Gray-code radical inverse for the first dimension.
- `Sobol2D` uses a compact two-dimension direction-number path whose first five samples match the test.

- [ ] **Step 4: Register header and test**

Add `include/Ant/Math/LowDiscrepancy.h` to `engine/Runtime/Math/CMakeLists.txt`, add `#include <Ant/Math/LowDiscrepancy.h>` to `Math.h`, and add `Math/LowDiscrepancyTests.cpp` to `AntMathTests`.

- [ ] **Step 5: Run green verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\AntEngine\out\build\windows-vs2026\tests\Debug\AntMathTests.exe'
```

Expected: `AntMathTests` passes.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/LowDiscrepancy.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/LowDiscrepancyTests.cpp
git commit -m "feat: add low discrepancy sampling"
```

### Task 2: Runtime Statistics

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/Statistics.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/StatisticsTests.cpp`

- [ ] **Step 1: Write the failing test**

Create `tests/Math/StatisticsTests.cpp`:

```cpp
#include <Ant/Math/Statistics.h>

#include <catch_amalgamated.hpp>

TEST_CASE("RunningStatistics tracks count min max mean and variance", "[Math][Statistics]")
{
    Ant::Math::RunningStatistics stats;
    stats.AddSample(2.0f);
    stats.AddSample(4.0f);
    stats.AddSample(4.0f);
    stats.AddSample(4.0f);
    stats.AddSample(5.0f);
    stats.AddSample(5.0f);
    stats.AddSample(7.0f);
    stats.AddSample(9.0f);

    CHECK(stats.Count() == 8u);
    CHECK(stats.Min() == Catch::Approx(2.0f));
    CHECK(stats.Max() == Catch::Approx(9.0f));
    CHECK(stats.Mean() == Catch::Approx(5.0f));
    CHECK(stats.Variance() == Catch::Approx(4.0f));
    CHECK(stats.StandardDeviation() == Catch::Approx(2.0f));
}

TEST_CASE("MovingAverageWindow evicts old samples", "[Math][Statistics]")
{
    Ant::Math::MovingAverageWindow window(3u);
    window.AddSample(1.0f);
    window.AddSample(2.0f);
    window.AddSample(3.0f);
    CHECK(window.Count() == 3u);
    CHECK(window.Average() == Catch::Approx(2.0f));

    window.AddSample(10.0f);
    CHECK(window.Count() == 3u);
    CHECK(window.Average() == Catch::Approx(5.0f));
    CHECK(window.Min() == Catch::Approx(2.0f));
    CHECK(window.Max() == Catch::Approx(10.0f));
}

TEST_CASE("Statistics helpers reset cleanly", "[Math][Statistics]")
{
    Ant::Math::RunningStatistics stats;
    stats.AddSample(42.0f);
    stats.Reset();
    CHECK(stats.Count() == 0u);
    CHECK(stats.Mean() == Catch::Approx(0.0f));

    Ant::Math::MovingAverageWindow window(2u);
    window.AddSample(4.0f);
    window.Reset();
    CHECK(window.Count() == 0u);
    CHECK(window.Average() == Catch::Approx(0.0f));
}
```

- [ ] **Step 2: Run red test**

Run the AntMathTests target build. Expected: build fails because `Ant/Math/Statistics.h` does not exist.

- [ ] **Step 3: Implement minimal header**

Create `Statistics.h` with:

```cpp
#pragma once

#include <cstddef>
#include <deque>

namespace Ant::Math
{
    class RunningStatistics
    {
    public:
        void Reset() noexcept;
        void AddSample(float value) noexcept;
        std::size_t Count() const noexcept;
        float Min() const noexcept;
        float Max() const noexcept;
        float Mean() const noexcept;
        float Variance() const noexcept;
        float StandardDeviation() const noexcept;
    };

    class MovingAverageWindow
    {
    public:
        explicit MovingAverageWindow(std::size_t capacity);
        void Reset() noexcept;
        void AddSample(float value);
        std::size_t Capacity() const noexcept;
        std::size_t Count() const noexcept;
        float Average() const noexcept;
        float Min() const noexcept;
        float Max() const noexcept;
    };
}
```

Implementation notes:
- Use Welford accumulation for `RunningStatistics`.
- Return zero for min, max, mean, variance, and standard deviation when empty.
- Clamp `MovingAverageWindow` capacity to at least one.
- Recompute min/max over the window after eviction; P0 values correctness over micro-optimization.

- [ ] **Step 4: Register header and test**

Add the header to Math CMake and umbrella, and add `Math/StatisticsTests.cpp` to `AntMathTests`.

- [ ] **Step 5: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Statistics.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/StatisticsTests.cpp
git commit -m "feat: add runtime statistics helpers"
```

### Task 3: Convex Hull 2D

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/ConvexHull2D.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/ConvexHull2DTests.cpp`

- [ ] **Step 1: Write the failing test**

Create `tests/Math/ConvexHull2DTests.cpp`:

```cpp
#include <Ant/Math/ConvexHull2D.h>

#include <catch_amalgamated.hpp>

#include <vector>

TEST_CASE("ConvexHull2D removes duplicate and interior points", "[Math][ConvexHull2D]")
{
    const std::vector<Ant::Math::Vector2> points = {
        Ant::Math::Vector2(0.0f, 0.0f),
        Ant::Math::Vector2(1.0f, 0.0f),
        Ant::Math::Vector2(1.0f, 1.0f),
        Ant::Math::Vector2(0.0f, 1.0f),
        Ant::Math::Vector2(0.5f, 0.5f),
        Ant::Math::Vector2(1.0f, 1.0f)
    };

    const std::vector<Ant::Math::Vector2> hull = Ant::Math::ComputeConvexHull2D(points);
    REQUIRE(hull.size() == 4u);
    CHECK(hull[0].IsNearlyEqual(Ant::Math::Vector2(0.0f, 0.0f)));
    CHECK(hull[1].IsNearlyEqual(Ant::Math::Vector2(1.0f, 0.0f)));
    CHECK(hull[2].IsNearlyEqual(Ant::Math::Vector2(1.0f, 1.0f)));
    CHECK(hull[3].IsNearlyEqual(Ant::Math::Vector2(0.0f, 1.0f)));
    CHECK(Ant::Math::ComputeSignedArea2D(hull) > 0.0f);
}

TEST_CASE("ConvexHull2D reduces collinear points to endpoints", "[Math][ConvexHull2D]")
{
    const std::vector<Ant::Math::Vector2> points = {
        Ant::Math::Vector2(0.0f, 0.0f),
        Ant::Math::Vector2(1.0f, 0.0f),
        Ant::Math::Vector2(2.0f, 0.0f),
        Ant::Math::Vector2(3.0f, 0.0f)
    };

    const std::vector<Ant::Math::Vector2> hull = Ant::Math::ComputeConvexHull2D(points);
    REQUIRE(hull.size() == 2u);
    CHECK(hull[0].IsNearlyEqual(Ant::Math::Vector2(0.0f, 0.0f)));
    CHECK(hull[1].IsNearlyEqual(Ant::Math::Vector2(3.0f, 0.0f)));
}
```

- [ ] **Step 2: Run red test**

Run the AntMathTests target build. Expected: build fails because `Ant/Math/ConvexHull2D.h` does not exist.

- [ ] **Step 3: Implement monotonic chain**

Create `ConvexHull2D.h` with:

```cpp
#pragma once

#include <Ant/Math/Vector.h>

#include <vector>

namespace Ant::Math
{
    float Cross2D(const Vector2& origin, const Vector2& a, const Vector2& b) noexcept;
    float ComputeSignedArea2D(const std::vector<Vector2>& polygon) noexcept;
    std::vector<Vector2> ComputeConvexHull2D(const std::vector<Vector2>& points, float tolerance = KindaSmallNumber);
}
```

Implementation notes:
- Sort by X then Y.
- Drop nearly-equal duplicate points after sorting.
- Use monotonic chain and remove collinear interior points.
- Return counter-clockwise hull for non-collinear inputs.

- [ ] **Step 4: Register header and test**

Add the header to Math CMake and umbrella, and add `Math/ConvexHull2DTests.cpp` to `AntMathTests`.

- [ ] **Step 5: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/ConvexHull2D.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/ConvexHull2DTests.cpp
git commit -m "feat: add convex hull 2d"
```

### Task 4: Generic Octree Broadphase

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/Octree.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/OctreeTests.cpp`

- [ ] **Step 1: Write the failing test**

Create `tests/Math/OctreeTests.cpp`:

```cpp
#include <Ant/Math/Octree.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <vector>

namespace
{
    bool HasId(const std::vector<std::uint64_t>& ids, std::uint64_t id)
    {
        for (std::uint64_t candidate : ids)
        {
            if (candidate == id)
            {
                return true;
            }
        }
        return false;
    }
}

TEST_CASE("Octree inserts and queries bounds without duplicates", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Box(
        Ant::Math::Vector3(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3(100.0f, 100.0f, 100.0f)));

    octree.Add(1u, Ant::Math::Box(Ant::Math::Vector3(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3(2.0f, 2.0f, 2.0f)));
    octree.Add(2u, Ant::Math::Box(Ant::Math::Vector3(40.0f, 0.0f, 0.0f), Ant::Math::Vector3(42.0f, 2.0f, 2.0f)));

    const std::vector<std::uint64_t> hits = octree.Query(Ant::Math::Box(
        Ant::Math::Vector3(-4.0f, -4.0f, -4.0f),
        Ant::Math::Vector3(4.0f, 4.0f, 4.0f)));

    CHECK(HasId(hits, 1u));
    CHECK_FALSE(HasId(hits, 2u));
    CHECK(hits.size() == 1u);
}

TEST_CASE("Octree updates removes and clears entries", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Box(
        Ant::Math::Vector3(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3(100.0f, 100.0f, 100.0f)));

    octree.Add(7u, Ant::Math::Box(Ant::Math::Vector3(20.0f, 0.0f, 0.0f), Ant::Math::Vector3(21.0f, 1.0f, 1.0f)));
    CHECK(octree.Update(7u, Ant::Math::Box(Ant::Math::Vector3(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3(1.0f, 1.0f, 1.0f))));
    CHECK(HasId(octree.Query(Ant::Math::Box(Ant::Math::Vector3(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3(2.0f, 2.0f, 2.0f))), 7u));
    CHECK(octree.Remove(7u));
    CHECK_FALSE(octree.Remove(7u));
    CHECK(octree.Count() == 0u);

    octree.Add(8u, Ant::Math::Box(Ant::Math::Vector3::Zero(), Ant::Math::Vector3(1.0f, 1.0f, 1.0f)));
    octree.Clear();
    CHECK(octree.Count() == 0u);
}

TEST_CASE("Octree sphere query filters AABB candidates", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Box(
        Ant::Math::Vector3(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3(100.0f, 100.0f, 100.0f)));

    octree.Add(11u, Ant::Math::Box(Ant::Math::Vector3(8.0f, -1.0f, -1.0f), Ant::Math::Vector3(10.0f, 1.0f, 1.0f)));
    octree.Add(12u, Ant::Math::Box(Ant::Math::Vector3(20.0f, 0.0f, 0.0f), Ant::Math::Vector3(21.0f, 1.0f, 1.0f)));

    const std::vector<std::uint64_t> hits = octree.Query(Ant::Math::Sphere(Ant::Math::Vector3(9.0f, 0.0f, 0.0f), 2.0f));
    CHECK(HasId(hits, 11u));
    CHECK_FALSE(HasId(hits, 12u));
}
```

- [ ] **Step 2: Run red test**

Run the AntMathTests target build. Expected: build fails because `Ant/Math/Octree.h` does not exist.

- [ ] **Step 3: Implement first-pass octree**

Create `Octree.h` with:

```cpp
#pragma once

#include <Ant/Math/Geometry.h>

#include <cstdint>
#include <vector>

namespace Ant::Math
{
    class Octree
    {
    public:
        using ElementId = std::uint64_t;

        explicit Octree(const Box& worldBounds, int maxDepth = 6, int nodeCapacity = 8);
        void Clear();
        void Add(ElementId id, const Box& bounds);
        bool Update(ElementId id, const Box& bounds);
        bool Remove(ElementId id);
        std::vector<ElementId> Query(const Box& bounds) const;
        std::vector<ElementId> Query(const Sphere& sphere) const;
        std::size_t Count() const noexcept;
        const Box& WorldBounds() const noexcept;
    };
}
```

Implementation notes:
- Keep entries in the smallest child that fully contains their AABB; keep spanning entries at the current node.
- Add with an existing ID replaces the old bounds, matching `SpatialHashGrid` behavior.
- Reinsert on update.
- Sphere queries first use the sphere AABB for traversal, then filter candidates with `SphereAABBIntersection`.
- De-duplicate query results by checking the output vector before pushing.
- Rebuild nodes after remove/update if simpler; correctness and clear tests matter more than P0 micro-optimization.

- [ ] **Step 4: Register header and test**

Add the header to Math CMake and umbrella, and add `Math/OctreeTests.cpp` to `AntMathTests`.

- [ ] **Step 5: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Octree.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/OctreeTests.cpp
git commit -m "feat: add octree broadphase"
```

### Task 5: P0 Docs And Final Verification

**Files:**
- Modify: `docs/architecture/math.md`

- [ ] **Step 1: Document P0 surface**

Update `docs/architecture/math.md` to add a post-Stage-3 P0 section:

```markdown
P0 algorithm modules add:

- `LowDiscrepancy.h`: Halton, Van der Corput, and Sobol sequence helpers.
- `Statistics.h`: running statistics and fixed-window moving averages.
- `ConvexHull2D.h`: deterministic 2D convex hull construction.
- `Octree.h`: hierarchical AABB broadphase for integer IDs.
```

- [ ] **Step 2: Run final verification**

Run all final verification commands from this plan. Expected:

- `git diff --check` exits 0.
- Both `rg` scans return no matches.
- Debug build exits 0.
- CTest reports `100% tests passed`.

- [ ] **Step 3: Commit docs**

```powershell
git add docs/architecture/math.md
git commit -m "docs: update math p0 algorithm surface"
```
