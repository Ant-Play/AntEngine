function(ant_add_test_executable target_name)
  add_executable(${target_name}
    ${ARGN}
    TestSupport/CatchMain.cpp
  )

  target_include_directories(${target_name} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
  )

  target_link_libraries(${target_name} PRIVATE
    Ant::Catch2
  )

  ant_configure_target(${target_name})
  add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

ant_add_test_executable(AntCoreTests
  Core/AssertTests.cpp
  Core/GuidTests.cpp
  Core/HandleTests.cpp
  Core/JsonTests.cpp
  Core/LogTests.cpp
  Core/MemoryTests.cpp
  Core/NameTests.cpp
  Core/PointerTests.cpp
  Core/PublicOwnershipBoundaryTests.cpp
  Core/ResultTests.cpp
  Core/SourceLocationTests.cpp
  Core/TimeTests.cpp
  Core/VersionTests.cpp
  TestSupport/TestMacros.h
)

target_compile_definitions(AntCoreTests PRIVATE
  ANT_ENGINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
  ANT_CORE_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Core/Public"
)

target_link_libraries(AntCoreTests PRIVATE
  Ant::Core
)

ant_add_test_executable(AntMathTests
  Math/AdvancedGeometryTests.cpp
  Math/AngleMathTests.cpp
  Math/BasicMathExpressionEvaluatorTests.cpp
  Math/BigIntegerTests.cpp
  Math/BoundsTests.cpp
  Math/BroadphaseTests.cpp
  Math/ColorTests.cpp
  Math/ColorListTests.cpp
  Math/ConvexHull2DTests.cpp
  Math/DoubleFloatTests.cpp
  Math/DynamicAABBTreeTests.cpp
  Math/DualQuatTests.cpp
  Math/GeometryTests.cpp
  Math/GeometryCoreParityTests.cpp
  Math/GeometryQueriesTests.cpp
  Math/GuardedIntTests.cpp
  Math/IntVectorTests.cpp
  Math/InterpCurveTests.cpp
  Math/IntervalRangeSetTests.cpp
  Math/FMathInterpolationTests.cpp
  Math/FloatPackerTests.cpp
  Math/LowDiscrepancyTests.cpp
  Math/MathFwdTests.cpp
  Math/MathCommonTests.cpp
  Math/MathHeaderTests.cpp
  Math/MathScalarUtilityTests.cpp
  Math/MathScalarParityTests.cpp
  Math/MatrixDeepParityTests.cpp
  Math/MatrixTests.cpp
  Math/MatrixTypesTests.cpp
  Math/MeshOccupancyTests.cpp
  Math/NarrowphaseTests.cpp
  Math/OctreeTests.cpp
  Math/PackedTypesTests.cpp
  Math/PlatformMathTests.cpp
  Math/PolynomialRootSolverTests.cpp
  Math/ProjectionFrustumTests.cpp
  Math/PrecisionCastTests.cpp
  Math/QuaternionDeepParityTests.cpp
  Math/QuaternionTests.cpp
  Math/RandomRangeTests.cpp
  Math/RandomSamplingTests.cpp
  Math/RandomStreamParityTests.cpp
  Math/NoiseTests.cpp
  Math/RealTypesTests.cpp
  Math/RenderRelativeMatrixTests.cpp
  Math/RotatorDeepParityTests.cpp
  Math/RotatorParityTests.cpp
  Math/SHMathTests.cpp
  Math/ShaderMathIncludeTests.cpp
  Math/SoAMathTests.cpp
  Math/SpatialQueryTests.cpp
  Math/SobolSpatialTests.cpp
  Math/StatisticsTests.cpp
  Math/StaticAABBTreeTests.cpp
  Math/TemplateTypeSystemTests.cpp
  Math/TransformBlendTests.cpp
  Math/TransformRelativeTests.cpp
  Math/TransformTests.cpp
  Math/TransformCalculusTests.cpp
  Math/TransformCalculus2DTests.cpp
  Math/TransformVectorizedTests.cpp
  Math/TypedInterpolationTests.cpp
  Math/VectorDeepParityTests.cpp
  Math/VectorParityTests.cpp
  Math/VectorizedMathTests.cpp
  Math/VectorTests.cpp
  Math/VectorRegisterBackendTests.cpp
  Math/VectorRegisterDoubleTests.cpp
  Math/VectorRegisterTests.cpp
  TestSupport/TestMacros.h
)

target_link_libraries(AntMathTests PRIVATE
  Ant::Core
  Ant::GeometryCore
  Ant::RenderCore
)

ant_add_test_executable(AntAssetTests
  Asset/AssetContractsTests.cpp
  Asset/AssetIdentityTests.cpp
  Asset/AssetManagerTests.cpp
  Asset/AssetRegistryTests.cpp
  Asset/AntMeshLoaderTests.cpp
)

target_compile_definitions(AntAssetTests PRIVATE
  ANT_ASSET_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Asset/Fixtures"
  ANT_SAMPLE_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject"
  ANT_ASSET_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Asset/Public"
)

target_link_libraries(AntAssetTests PRIVATE
  Ant::Asset
  Ant::Project
)

ant_add_test_executable(AntProjectTests
  Project/ProjectTests.cpp
)

target_compile_definitions(AntProjectTests PRIVATE
  ANT_SAMPLE_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject"
)

target_link_libraries(AntProjectTests PRIVATE
  Ant::Project
)

ant_add_test_executable(AntReflectionTests
  Reflection/ReflectionCoreTests.cpp
)

target_compile_definitions(AntReflectionTests PRIVATE
  ANT_REFLECTION_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Reflection/Public"
)

target_link_libraries(AntReflectionTests PRIVATE
  Ant::Reflection
)

ant_add_test_executable(AntApplicationTests
  Application/EngineLoopTests.cpp
  Application/InputEventTests.cpp
)

target_compile_definitions(AntApplicationTests PRIVATE
  ANT_APPLICATION_WINDOWS_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Application/Private/Windows"
)

target_link_libraries(AntApplicationTests PRIVATE
  Ant::Application
  Ant::Renderer
)

add_test(
  NAME EngineLoopStatusTests
  COMMAND AntApplicationTests "[Application][EngineLoop][Status]"
)

ant_add_test_executable(AntDebugUITests
  DebugUI/DebugUISystemTests.cpp
)

target_link_libraries(AntDebugUITests PRIVATE
  Ant::DebugUI
)

ant_add_test_executable(AntEditorTests
  Editor/EditorCoreTests.cpp
  Editor/AntEditorRunModeTests.cpp
)

target_include_directories(AntEditorTests PRIVATE
  ${PROJECT_SOURCE_DIR}/programs/AntEditor/src
)

target_compile_definitions(AntEditorTests PRIVATE
  ANT_ASSET_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Asset/Fixtures"
  ANT_SAMPLE_PROJECT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject"
  ANT_DEFAULT_PROJECT_FILE="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject/Sample.antproject"
  ANT_EDITOR_PROGRAM_DIR="${PROJECT_SOURCE_DIR}/programs/AntEditor"
  ANT_EDITOR_CORE_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private"
  ANT_EDITOR_IMGUI_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private/ImGui"
)

target_link_libraries(AntEditorTests PRIVATE
  Ant::EditorCore
  Ant::RHI
  Ant::Renderer
)

ant_add_test_executable(AntRHITests
  RHI/RHITests.cpp
)

target_link_libraries(AntRHITests PRIVATE
  Ant::RHI
)

ant_add_test_executable(AntNullRHITests
  RHI/NullRHITests.cpp
)

target_link_libraries(AntNullRHITests PRIVATE
  Ant::NullRHI
)

if(WIN32)
  ant_add_test_executable(AntD3D12RHITests
    RHI/D3D12CommandSubmissionTests.cpp
    RHI/D3D12DepthBufferTests.cpp
    RHI/D3D12DeferredDeletionQueueTests.cpp
    RHI/D3D12FrameResourceTests.cpp
    RHI/D3D12LifetimeSourceTests.cpp
    RHI/D3D12MeshUniformUploadTests.cpp
    RHI/D3D12MeshTransformStateTests.cpp
    RHI/D3D12PipelineKeyTests.cpp
    RHI/D3D12RenderPassSourceTests.cpp
    RHI/D3D12TextureSourceTests.cpp
  )

  target_include_directories(AntD3D12RHITests PRIVATE
    ${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Private
  )

  target_compile_definitions(AntD3D12RHITests PRIVATE
    ANT_D3D12_RHI_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Private"
    ANT_RHI_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Public"
    ANT_SHADER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/engine/Shaders/Private"
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )

  target_link_libraries(AntD3D12RHITests PRIVATE
    Ant::D3D12RHI
  )
endif()

ant_add_test_executable(AntRenderCoreTests
  RenderCore/RenderFrameTests.cpp
  RenderCore/RenderGraphTests.cpp
  RenderCore/RenderResourceTests.cpp
)

target_link_libraries(AntRenderCoreTests PRIVATE
  Ant::RenderCore
)

ant_add_test_executable(AntSceneTests
  Scene/SceneLifecycleTests.cpp
  Scene/SceneReflectionTests.cpp
)

target_link_libraries(AntSceneTests PRIVATE
  Ant::Core
  Ant::Scene
  Ant::Asset
)

add_executable(AntSceneRecycleNoAllocProbe
  Scene/SceneRecycleNoAllocProbe.cpp
)

target_link_libraries(AntSceneRecycleNoAllocProbe PRIVATE
  Ant::Core
  Ant::Scene
)

ant_configure_target(AntSceneRecycleNoAllocProbe)
add_test(NAME AntSceneRecycleNoAllocProbe COMMAND AntSceneRecycleNoAllocProbe)
add_test(
  NAME AntSceneReplacementRecycleNoAllocProbe
  COMMAND AntSceneRecycleNoAllocProbe --replacement-recycle
)

ant_add_test_executable(AntSerializationTests
  Serialization/SceneSerializationTests.cpp
)

target_compile_definitions(AntSerializationTests PRIVATE
  ANT_SCRIPT_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Script/Private"
  ANT_SERIALIZATION_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Serialization/Fixtures"
  ANT_SERIALIZATION_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Serialization/Private"
)

target_link_libraries(AntSerializationTests PRIVATE
  Ant::Serialization
  Ant::Script
)

ant_add_test_executable(AntScriptTests
  Script/ScriptComponentTests.cpp
)

target_link_libraries(AntScriptTests PRIVATE
  Ant::Script
  Ant::Asset
)

ant_add_test_executable(AntRendererTests
  Renderer/BasePassProcessorTests.cpp
  Renderer/FirstLightRendererTests.cpp
  Renderer/FirstLightRendererLifetimeTests.cpp
  Renderer/RenderSceneTests.cpp
  Renderer/StaticMeshRenderResourceTests.cpp
)

target_compile_definitions(AntRendererTests PRIVATE
  ANT_RENDERER_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/Public"
  ANT_RENDERER_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/Private"
  ANT_RENDERER_CMAKE_FILE="${PROJECT_SOURCE_DIR}/engine/Runtime/Renderer/CMakeLists.txt"
  ANT_D3D12_RHI_PUBLIC_DIR="${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Public"
  ANT_SANDBOX_SOURCE_DIR="${PROJECT_SOURCE_DIR}/programs/Sandbox/src"
  ANT_EDITOR_SOURCE_DIR="${PROJECT_SOURCE_DIR}/programs/AntEditor/src"
  ANT_EDITOR_IMGUI_PRIVATE_DIR="${PROJECT_SOURCE_DIR}/engine/Editor/AntEditor/Private/ImGui"
)

target_link_libraries(AntRendererTests PRIVATE
  Ant::Renderer
  Ant::Asset
  Ant::NullRHI
  Ant::Scene
)

ant_add_test_executable(AntSandboxModeTests
  Sandbox/SandboxModeTests.cpp
)

target_include_directories(AntSandboxModeTests PRIVATE
  ${PROJECT_SOURCE_DIR}/programs/Sandbox/src
)

target_compile_definitions(AntSandboxModeTests PRIVATE
  ANT_SANDBOX_SOURCE_DIR="${PROJECT_SOURCE_DIR}/programs/Sandbox/src"
  ANT_DEFAULT_PROJECT_FILE="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/SampleProject/Sample.antproject"
)

target_link_libraries(AntSandboxModeTests PRIVATE
  Ant::Asset
  Ant::Project
  Ant::RHI
  Ant::Renderer
  Ant::Scene
  Ant::Serialization
)
