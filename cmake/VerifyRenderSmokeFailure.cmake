foreach(required_variable IN ITEMS
    ANT_SMOKE_EXECUTABLE
    ANT_SMOKE_PROGRAM
    ANT_SMOKE_FAILURE_STAGE)
  if(NOT DEFINED ${required_variable} OR "${${required_variable}}" STREQUAL "")
    message(FATAL_ERROR "Negative render smoke verifier requires ${required_variable}")
  endif()
endforeach()

execute_process(
  COMMAND "${ANT_SMOKE_EXECUTABLE}"
    --smoke-render
    --rhi=null
    "--smoke-fail-stage=${ANT_SMOKE_FAILURE_STAGE}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE standard_output
  ERROR_VARIABLE standard_error
  TIMEOUT 30
)
string(CONCAT output "${standard_output}" "${standard_error}")

if(NOT "${result}" STREQUAL "12")
  message(FATAL_ERROR "Expected listener tick exit 12, got '${result}'\n${output}")
endif()

set(expected_record
  "SmokeResult program=${ANT_SMOKE_PROGRAM} success=false frames=0 presented=0 draws=0 passes=0")
string(REGEX MATCHALL
  "SmokeResult program=${ANT_SMOKE_PROGRAM}[^\r\n]*"
  smoke_records
  "${output}")
list(LENGTH smoke_records smoke_record_count)
if(NOT smoke_record_count EQUAL 1)
  message(FATAL_ERROR "Expected exactly one failed SmokeResult\n${output}")
endif()
list(GET smoke_records 0 actual_record)
if(NOT "${actual_record}" STREQUAL "${expected_record}")
  message(FATAL_ERROR "Unexpected failed SmokeResult '${actual_record}'\n${output}")
endif()
if(output MATCHES "SmokeResult program=${ANT_SMOKE_PROGRAM} success=true")
  message(FATAL_ERROR "Negative smoke emitted a success record\n${output}")
endif()

string(FIND "${output}"
  "injected smoke failure stage=${ANT_SMOKE_FAILURE_STAGE}"
  injected_failure_position)
if(injected_failure_position EQUAL -1)
  message(FATAL_ERROR "Injected stage diagnostic was not found\n${output}")
endif()

if(ANT_SMOKE_FAILURE_STAGE STREQUAL "sync-world")
  set(renderer_stage_name "SyncWorld")
elseif(ANT_SMOKE_FAILURE_STAGE STREQUAL "viewport-allocation")
  set(renderer_stage_name "viewport allocation")
elseif(ANT_SMOKE_FAILURE_STAGE STREQUAL "graph-execution")
  set(renderer_stage_name "graph execution")
elseif(ANT_SMOKE_FAILURE_STAGE STREQUAL "submit")
  set(renderer_stage_name "submit")
else()
  message(FATAL_ERROR "Unsupported failure stage '${ANT_SMOKE_FAILURE_STAGE}'")
endif()
string(FIND "${output}" "${renderer_stage_name} failed" renderer_failure_position)
if(renderer_failure_position EQUAL -1)
  message(FATAL_ERROR "Renderer stage diagnostic was not found\n${output}")
endif()
