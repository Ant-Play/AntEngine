set(required_variables
  ANT_SMOKE_EXECUTABLE
  ANT_SMOKE_PROGRAM
  ANT_SMOKE_MODE
  ANT_SMOKE_RHI
  ANT_SMOKE_EXPECTED_FRAMES
  ANT_SMOKE_EXPECTED_PRESENTED
  ANT_SMOKE_EXPECTED_DRAWS
  ANT_SMOKE_EXPECTED_PASSES
)
foreach(variable_name IN LISTS required_variables)
  if(NOT DEFINED ${variable_name} OR "${${variable_name}}" STREQUAL "")
    message(FATAL_ERROR "Render smoke verifier requires ${variable_name}")
  endif()
endforeach()

if(ANT_SMOKE_MODE STREQUAL "render")
  set(smoke_mode_argument "--smoke-render")
elseif(ANT_SMOKE_MODE STREQUAL "resize")
  set(smoke_mode_argument "--smoke-resize")
  foreach(variable_name IN ITEMS
      ANT_SMOKE_MAX_FRAMES
      ANT_SMOKE_EXPECTED_SUSPENDED
      ANT_SMOKE_EXPECTED_APPLIED)
    if(NOT DEFINED ${variable_name} OR "${${variable_name}}" STREQUAL "")
      message(FATAL_ERROR "Resize smoke verifier requires ${variable_name}")
    endif()
  endforeach()
else()
  message(FATAL_ERROR "Unsupported render smoke mode '${ANT_SMOKE_MODE}'")
endif()

set(smoke_arguments
  "${smoke_mode_argument}"
  "--rhi=${ANT_SMOKE_RHI}"
)
if(ANT_SMOKE_MODE STREQUAL "resize")
  list(APPEND smoke_arguments "--max-frames" "${ANT_SMOKE_MAX_FRAMES}")
endif()
if(ANT_SMOKE_VALIDATION_REQUIRED)
  list(APPEND smoke_arguments "--rhi-validation=required")
endif()
if(DEFINED ANT_SMOKE_EXTRA_ARGUMENT AND
   NOT "${ANT_SMOKE_EXTRA_ARGUMENT}" STREQUAL "")
  list(APPEND smoke_arguments "${ANT_SMOKE_EXTRA_ARGUMENT}")
endif()

execute_process(
  COMMAND "${ANT_SMOKE_EXECUTABLE}" ${smoke_arguments}
  RESULT_VARIABLE result
  OUTPUT_VARIABLE standard_output
  ERROR_VARIABLE standard_error
  TIMEOUT 30
)
string(CONCAT output "${standard_output}" "${standard_error}")

if(NOT "${result}" STREQUAL "0")
  message(FATAL_ERROR "Render smoke exited with '${result}'\n${output}")
endif()

foreach(unexpected_token "[Fatal]" "[Error]")
  string(FIND "${output}" "${unexpected_token}" token_position)
  if(NOT token_position EQUAL -1)
    message(FATAL_ERROR
      "Render smoke emitted unexpected ${unexpected_token}\n${output}")
  endif()
endforeach()

if(output MATCHES "D3D12 (ERROR|CORRUPTION)")
  message(FATAL_ERROR "D3D12 validation emitted an error or corruption message\n${output}")
endif()
string(TOLOWER "${output}" lowercase_output)
if(lowercase_output MATCHES "validation[^\r\n]*(unavailable|not available)")
  message(FATAL_ERROR "Required validation was unavailable\n${output}")
endif()
if(output MATCHES "SmokeResult program=${ANT_SMOKE_PROGRAM} success=false")
  message(FATAL_ERROR "Render smoke emitted a failure record\n${output}")
endif()

string(REGEX MATCHALL
  "SmokeResult program=${ANT_SMOKE_PROGRAM}[^\r\n]*"
  smoke_records
  "${output}"
)
list(LENGTH smoke_records smoke_record_count)
if(NOT smoke_record_count EQUAL 1)
  message(FATAL_ERROR
    "Expected exactly one ${ANT_SMOKE_PROGRAM} SmokeResult, found ${smoke_record_count}\n${output}")
endif()

set(expected_record
  "SmokeResult program=${ANT_SMOKE_PROGRAM} success=true frames=${ANT_SMOKE_EXPECTED_FRAMES} presented=${ANT_SMOKE_EXPECTED_PRESENTED} draws=${ANT_SMOKE_EXPECTED_DRAWS} passes=${ANT_SMOKE_EXPECTED_PASSES}"
)
list(GET smoke_records 0 actual_record)
if(NOT "${actual_record}" STREQUAL "${expected_record}")
  message(FATAL_ERROR
    "Render smoke record did not exactly match the expected counters\nExpected: ${expected_record}\nActual:   ${actual_record}\n${output}")
endif()

if(ANT_SMOKE_MODE STREQUAL "resize")
  string(REGEX MATCHALL
    "ResizeRecoveryResult program=${ANT_SMOKE_PROGRAM}[^\r\n]*"
    resize_smoke_records
    "${output}"
  )
  list(LENGTH resize_smoke_records resize_smoke_record_count)
  if(NOT resize_smoke_record_count EQUAL 1)
    message(FATAL_ERROR
      "Expected exactly one ${ANT_SMOKE_PROGRAM} ResizeRecoveryResult, found ${resize_smoke_record_count}\n${output}")
  endif()

  set(expected_resize_record
    "ResizeRecoveryResult program=${ANT_SMOKE_PROGRAM} success=true suspended=${ANT_SMOKE_EXPECTED_SUSPENDED} applied=${ANT_SMOKE_EXPECTED_APPLIED} presented=${ANT_SMOKE_EXPECTED_PRESENTED}"
  )
  list(GET resize_smoke_records 0 actual_resize_record)
  if(NOT "${actual_resize_record}" STREQUAL "${expected_resize_record}")
    message(FATAL_ERROR
      "Resize smoke record did not exactly match the expected counters\nExpected: ${expected_resize_record}\nActual:   ${actual_resize_record}\n${output}")
  endif()
endif()

if(ANT_SMOKE_VALIDATION_REQUIRED)
  string(FIND
    "${output}"
    "RHI validation required and available"
    validation_available_position
  )
  if(validation_available_position EQUAL -1)
    message(FATAL_ERROR "Required validation availability was not proven\n${output}")
  endif()
endif()

message(STATUS "${output}")
