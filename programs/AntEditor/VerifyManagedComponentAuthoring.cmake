cmake_minimum_required(VERSION 3.26)

string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef nonce)
set(run "${SCRATCH}/managed-authoring-${nonce}")
file(MAKE_DIRECTORY "${run}/Game")
file(COPY "${FIXTURE}/Content" DESTINATION "${run}")
set(project "${run}/ManagedFixture.antproject")
file(WRITE "${project}" [=[{
  "FileVersion":1,"Name":"ManagedFixture",
  "ContentRoots":[{"Name":"Game","Path":"Content"}],
  "StartupScene":"asset://Game/Scenes/Startup.antscene",
  "Modules":["Game/ManagedFixture.csproj"]
}]=])
file(WRITE "${run}/ManagedFixture.antcook" [=[{
  "Version":1, "Managed":{"Project":"Game/ManagedFixture.csproj","Assembly":"ManagedFixture","Inputs":[]}
}]=])
file(WRITE "${run}/Game/ManagedFixture.csproj" [=[
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <OutputType>Library</OutputType>
    <AssemblyName>ManagedFixture</AssemblyName>
    <GenerateRuntimeConfigurationFiles>true</GenerateRuntimeConfigurationFiles>
    <AllowUnsafeBlocks>true</AllowUnsafeBlocks>
    <Nullable>enable</Nullable>
  </PropertyGroup>
  <ItemGroup><Compile Include="$(AntManagedSource)" Link="AntManaged.cs" /></ItemGroup>
</Project>
]=])

function(write_code display extra)
  file(WRITE "${run}/Game/Router.cs" "
using Ant.Managed;
[Component(\"fixture.router\", \"${display}\")]
public sealed class Router : GameComponent
{
    [Field(\"capacity\", \"Capacity\", 4)] public int Capacity;
    [Field(\"owner\", \"Owner\")] public ActorReference Owner;
    [Field(\"target\", \"Target\")] public ActorReference Target;
    [Field(\"mesh\", \"Mesh\")] public AssetReference Mesh;
    [Field(\"useLimit\", \"Use limit\", true)] public bool UseLimit;
    [Field(\"weight\", \"Weight\", 2.5)] public double Weight;
    [Field(\"zone\", \"Zone\", \"north\")] public string Zone = \"\";
    ${extra}
}
")
endfunction()

function(commands label script)
  file(WRITE "${run}/${label}.commands.json" "${script}")
  execute_process(COMMAND "${EDITOR}" "--project=${project}"
    "--scene-commands=${run}/${label}.commands.json" WORKING_DIRECTORY "${run}"
    RESULT_VARIABLE code OUTPUT_VARIABLE report ERROR_VARIABLE error TIMEOUT 60)
  file(WRITE "${run}/${label}.report.json" "${report}")
  file(WRITE "${run}/${label}.stderr.log" "${error}")
  if(NOT code STREQUAL "0")
    message(FATAL_ERROR "Managed authoring command ${label} failed ${code}\n${report}\n${error}\nEvidence ${run}")
  endif()
  set(report "${report}" PARENT_SCOPE)
endfunction()

function(expect expected)
  string(JSON value GET "${report}" ${ARGN})
  if(NOT value STREQUAL expected)
    message(FATAL_ERROR "Expected '${expected}' at ${ARGN}, got '${value}'\n${report}\nEvidence ${run}")
  endif()
endfunction()

write_code("Router" "")
commands(author [=[{"commands":[
  {"op":"managed-types"},
  {"op":"create-actor","label":"Router","as":"owner"},
  {"op":"create-actor","label":"Target","as":"target"},
  {"op":"add-managed-component","target":"$owner","type":"fixture.router","as":"router"},
  {"op":"set-managed-field","target":"$router","field":"capacity","value":8},
  {"op":"set-managed-field","target":"$router","field":"owner","value":"$owner"},
  {"op":"set-managed-field","target":"$router","field":"target","value":"$target"},
  {"op":"set-managed-field","target":"$router","field":"mesh","value":"asset://Game/Meshes/Triangle.antmesh"},
  {"op":"duplicate-actor","target":"$owner","as":"copy"},
  {"op":"inspect-managed","target":"$router"},
  {"op":"list"},
  {"op":"save"}]}]=])
expect("Router" results 0 types 0 displayName)
expect("4" results 0 types 0 fields 0 default)
expect("8" results 9 fields 0 value)
expect("ON" results 9 fields 4 value)
expect("2.5" results 9 fields 5 value)
expect("north" results 9 fields 6 value)
string(JSON owner GET "${report}" results 1 id)
string(JSON target GET "${report}" results 2 id)
string(JSON binding GET "${report}" results 3 id)
string(JSON copy GET "${report}" results 8 id)
string(JSON count LENGTH "${report}" results 10 actors)
math(EXPR end "${count} - 1")
unset(copy_binding)
foreach(i RANGE ${end})
  string(JSON actor GET "${report}" results 10 actors ${i} id)
  if(actor STREQUAL copy)
    string(JSON size LENGTH "${report}" results 10 actors ${i} components)
    math(EXPR last "${size} - 1")
    foreach(j RANGE ${last})
      string(JSON type GET "${report}" results 10 actors ${i} components ${j} type)
      if(type STREQUAL "ManagedComponent")
        string(JSON copy_binding GET "${report}" results 10 actors ${i} components ${j} id)
      endif()
    endforeach()
  endif()
endforeach()
if(NOT copy_binding OR copy_binding STREQUAL binding)
  message(FATAL_ERROR "Duplicating the actor did not give its binding a distinct ID: ${report}")
endif()

commands(scalar_history "{\"commands\":[
  {\"op\":\"set-managed-field\",\"target\":\"${binding}\",\"field\":\"capacity\",\"value\":9},
  {\"op\":\"status\"},{\"op\":\"undo\"},{\"op\":\"status\"},{\"op\":\"redo\"},
  {\"op\":\"set-transform\",\"target\":\"${owner}\",\"value\":{\"location\":[2,0,0]}},
  {\"op\":\"set-managed-field\",\"target\":\"${binding}\",\"field\":\"capacity\",\"value\":8},
  {\"op\":\"status\"},
  {\"op\":\"set-transform\",\"target\":\"${owner}\",\"value\":{\"location\":[0,0,0]}},
  {\"op\":\"status\"},
  {\"op\":\"set-managed-field\",\"target\":\"${binding}\",\"field\":\"zone\",\"value\":\"south\"},
  {\"op\":\"inspect-managed\",\"target\":\"${binding}\"},{\"op\":\"undo\"},
  {\"op\":\"inspect-managed\",\"target\":\"${binding}\"},{\"op\":\"status\"}]}")
expect("ON" results 1 state dirty)
expect("OFF" results 3 state dirty)
expect("ON" results 7 state dirty)
expect("OFF" results 9 state dirty)
expect("south" results 11 fields 6 value)
expect("north" results 13 fields 6 value)
expect("OFF" results 14 state dirty)

write_code("Routing station" [=[[Field("priority", "Priority", 12)] public int Priority;]=])
commands(reopen "{\"commands\":[
  {\"op\":\"inspect-managed\",\"target\":\"${copy_binding}\"},
  {\"op\":\"set-managed-field\",\"target\":\"${copy_binding}\",\"field\":\"priority\",\"value\":6},
  {\"op\":\"delete-actor\",\"target\":\"${target}\"},
  {\"op\":\"inspect-managed\",\"target\":\"${copy_binding}\"},
  {\"op\":\"undo\"},
  {\"op\":\"inspect-managed\",\"target\":\"${copy_binding}\"},
  {\"op\":\"save\"}]}")
expect("Routing station" results 0 displayName)
expect("8" results 0 fields 0 value)
expect("${copy}" results 0 fields 2 value)
expect("12" results 0 fields 3 value)
expect("${target}" results 0 fields 4 value)
expect("6" results 3 fields 3 value)
string(JSON cleared TYPE "${report}" results 3 fields 4 value)
if(NOT cleared STREQUAL "NULL")
  message(FATAL_ERROR "Removing a referenced actor left a managed reference: ${report}")
endif()
expect("${target}" results 5 fields 4 value)

set(build "${run}/Saved/DerivedData/Cook/Managed")
file(READ "${build}/ManagedFixture.last-good.current" generation)
file(RENAME "${build}/${generation}/output/ManagedFixture.dll" "${build}/${generation}/output/ManagedFixture.missing")
file(APPEND "${run}/Game/Router.cs" "\nthis deliberately breaks the managed build\n")
commands(last_good "{\"commands\":[{\"op\":\"inspect-managed\",\"target\":\"${binding}\"}]}")
expect("Routing station" results 0 displayName)
expect("8" results 0 fields 0 value)
string(JSON diagnostic GET "${report}" results 0 diagnostic)
if(NOT diagnostic MATCHES "managed game build failed")
  message(FATAL_ERROR "Missing assembly did not report a recovery action: ${report}")
endif()

file(WRITE "${run}/Game/Router.cs" "using Ant.Managed; public sealed class Router : GameComponent {}")
commands(missing_type "{\"commands\":[
  {\"op\":\"inspect-managed\",\"target\":\"${binding}\"},
  {\"op\":\"save\"}]}")
expect("fixture.router" results 0 type)
string(JSON diagnostic GET "${report}" results 0 diagnostic)
if(NOT diagnostic MATCHES "is missing" OR NOT report MATCHES "${owner}")
  message(FATAL_ERROR "Missing type did not preserve its authored value and identify the type: ${report}")
endif()
execute_process(COMMAND "${COOK}" "--project=${project}" "--stage=${run}/RejectedStage"
  WORKING_DIRECTORY "${run}" RESULT_VARIABLE rejected OUTPUT_VARIABLE cook ERROR_VARIABLE error TIMEOUT 70)
file(WRITE "${run}/rejected-cook.log" "${cook}\n${error}")
if(rejected STREQUAL "0" OR EXISTS "${run}/RejectedStage" OR
    NOT "${cook}${error}" MATCHES "fixture.router.*missing from the current managed assembly")
  message(FATAL_ERROR "Cook accepted a missing managed type or lost its diagnostic: ${cook}\n${error}")
endif()
message(STATUS "Verified managed schema updates, stable field references, rollback and missing type preservation. Evidence ${run}")
