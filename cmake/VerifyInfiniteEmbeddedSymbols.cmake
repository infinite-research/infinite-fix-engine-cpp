foreach(required IN ITEMS IRFQ_INFINITE_ARCHIVE IRFQ_INFINITE_AR IRFQ_INFINITE_READELF)
  if(NOT DEFINED ${required})
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

set(embed_perps OFF)
if(DEFINED IRFQ_INFINITE_EMBED_PERPS_DICTIONARY)
  if(NOT IRFQ_INFINITE_EMBED_PERPS_DICTIONARY STREQUAL "ON"
     AND NOT IRFQ_INFINITE_EMBED_PERPS_DICTIONARY STREQUAL "OFF")
    message(FATAL_ERROR "IRFQ_INFINITE_EMBED_PERPS_DICTIONARY must be ON or OFF")
  endif()
  set(embed_perps "${IRFQ_INFINITE_EMBED_PERPS_DICTIONARY}")
endif()

execute_process(
  COMMAND "${IRFQ_INFINITE_READELF}" -Ws "${IRFQ_INFINITE_ARCHIVE}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE symbols
  ERROR_VARIABLE stderr)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "readelf failed: ${stderr}")
endif()

set(scratch_dir "${CMAKE_CURRENT_BINARY_DIR}")
if(DEFINED IRFQ_INFINITE_SCRATCH_DIR)
  if("${IRFQ_INFINITE_SCRATCH_DIR}" STREQUAL ""
     OR NOT IS_ABSOLUTE "${IRFQ_INFINITE_SCRATCH_DIR}"
     OR NOT IS_DIRECTORY "${IRFQ_INFINITE_SCRATCH_DIR}"
     OR IS_SYMLINK "${IRFQ_INFINITE_SCRATCH_DIR}")
    message(FATAL_ERROR "IRFQ_INFINITE_SCRATCH_DIR must be an existing absolute non-symlink directory")
  endif()
  set(scratch_dir "${IRFQ_INFINITE_SCRATCH_DIR}")
endif()

set(embedded_object "${scratch_dir}/irfq-infinite-dictionaries.o")
file(REMOVE "${embedded_object}")
if(EXISTS "${embedded_object}" OR IS_SYMLINK "${embedded_object}")
  message(FATAL_ERROR "Could not remove stale embedded dictionary scratch object")
endif()
execute_process(
  COMMAND "${IRFQ_INFINITE_AR}" p "${IRFQ_INFINITE_ARCHIVE}" dictionaries.o
  RESULT_VARIABLE extract_result
  OUTPUT_FILE "${embedded_object}"
  ERROR_VARIABLE extract_stderr)
if(NOT extract_result EQUAL 0)
  message(FATAL_ERROR "ar failed: ${extract_stderr}")
endif()
execute_process(
  COMMAND "${IRFQ_INFINITE_READELF}" -SW "${embedded_object}"
  RESULT_VARIABLE sections_result
  OUTPUT_VARIABLE sections
  ERROR_VARIABLE sections_stderr)
file(REMOVE "${embedded_object}")
if(EXISTS "${embedded_object}")
  message(FATAL_ERROR "Embedded dictionary scratch object persists after inspection")
endif()
if(NOT sections_result EQUAL 0)
  message(FATAL_ERROR "readelf sections failed: ${sections_stderr}")
endif()
if(NOT sections MATCHES "[^\n]*\\.note\\.GNU-stack[^\n]*")
  message(FATAL_ERROR "Embedded dictionary object has no GNU stack note")
endif()
if(sections MATCHES "[^\n]*\\.note\\.GNU-stack[^\n]*[ \t][A-Z]*X[A-Z]*[ \t]")
  message(FATAL_ERROR "Embedded dictionary object requires an executable stack")
endif()
if(NOT sections MATCHES "[^\n]*\\.rodata[^\n]*[ \t]A[ \t]")
  message(FATAL_ERROR "Embedded dictionary object has no allocated read-only resource section")
endif()
if(sections MATCHES "[^\n]*\\.rodata[^\n]*[ \t]WA?[ \t]")
  message(FATAL_ERROR "Embedded dictionary resource section is writable")
endif()

string(
  REGEX MATCH
  "[^\n]*GLOBAL[^\n]*_binary_[^\n]*_(start|end|size)([ \t\n]|$)"
  exposed
  "${symbols}")
if(exposed)
  message(FATAL_ERROR "Embedded resource boundary symbol is globally visible: ${exposed}")
endif()

string(
  REGEX MATCHALL
  "[^\n]*LOCAL[ \t]+DEFAULT[^\n]*_binary_[^\n]*_(start|end|size)[^\n]*"
  localized
  "${symbols}")
list(LENGTH localized localized_count)
set(expected_symbols
    _binary_irfq_infinite_fixt11_xml_start
    _binary_irfq_infinite_fixt11_xml_end
    _binary_irfq_infinite_fixt11_xml_size
    _binary_irfq_infinite_rfq_1_0_0_ep299_xml_start
    _binary_irfq_infinite_rfq_1_0_0_ep299_xml_end
    _binary_irfq_infinite_rfq_1_0_0_ep299_xml_size)
set(expected_size_pins
    "_binary_irfq_infinite_fixt11_xml_size|000000000000241a"
    "_binary_irfq_infinite_rfq_1_0_0_ep299_xml_size|000000000001389b")
if(embed_perps STREQUAL "ON")
  set(expected_count 9)
  set(expected_table_size 48)
  list(APPEND expected_symbols
       _binary_irfq_infinite_rfq_perps_1_0_0_ep299_xml_start
       _binary_irfq_infinite_rfq_perps_1_0_0_ep299_xml_end
       _binary_irfq_infinite_rfq_perps_1_0_0_ep299_xml_size)
  list(APPEND expected_size_pins
       "_binary_irfq_infinite_rfq_perps_1_0_0_ep299_xml_size|000000000000e8c7")
else()
  set(expected_count 6)
  set(expected_table_size 32)
  if(symbols MATCHES "_binary_irfq_infinite_rfq_perps_1_0_0_ep299_xml")
    message(FATAL_ERROR "Track A perpetuals dictionary resource is unexpectedly embedded in v2 mode")
  endif()
endif()
if(NOT localized_count EQUAL expected_count)
  message(FATAL_ERROR "Expected ${expected_count} localized dictionary boundary symbols, found ${localized_count}")
endif()
foreach(symbol IN LISTS expected_symbols)
  if(NOT symbols MATCHES "[^\n]*LOCAL[ \t]+DEFAULT[^\n]*${symbol}([ \t\n]|$)")
    message(FATAL_ERROR "Embedded dictionary boundary is absent or not local: ${symbol}")
  endif()
endforeach()
foreach(pin IN LISTS expected_size_pins)
  string(REPLACE "|" ";" pin_fields "${pin}")
  list(GET pin_fields 0 size_symbol)
  list(GET pin_fields 1 expected_hex)
  if(NOT symbols MATCHES
     "(^|\n)[ \t]*[0-9]+:[ \t]+${expected_hex}[ \t]+0[ \t]+NOTYPE[ \t]+LOCAL[ \t]+DEFAULT[ \t]+ABS[ \t]+${size_symbol}([ \t\n]|$)")
    message(FATAL_ERROR "Embedded dictionary size symbol mismatch for ${size_symbol}: expected ABS ${expected_hex}")
  endif()
endforeach()
if(symbols MATCHES "_binary_[^\n]*(FIX40|FIX41|FIX42|FIX43|FIX44|FIX50|FIX50SP1|FIX50SP2|FIXT11)_xml")
  message(FATAL_ERROR "Stock QuickFIX dictionary resource is embedded")
endif()
string(
  REGEX MATCHALL
  "(^|\n)[ \t]*[0-9]+:[ \t]+[0-9a-fA-F]+[ \t]+[0-9]+[ \t]+OBJECT[ \t]+GLOBAL[ \t]+HIDDEN[ \t]+[0-9]+[ \t]+irfq_infinite_embedded_dictionaries_v1([ \t\n]|$)"
  defined_tables
  "${symbols}")
list(LENGTH defined_tables defined_table_count)
if(NOT defined_table_count EQUAL 1)
  message(FATAL_ERROR "Expected exactly 1 hidden embedded dictionary table definition, found ${defined_table_count}")
endif()
if(NOT symbols MATCHES
   "(^|\n)[ \t]*[0-9]+:[ \t]+[0-9a-fA-F]+[ \t]+${expected_table_size}[ \t]+OBJECT[ \t]+GLOBAL[ \t]+HIDDEN[ \t]+[0-9]+[ \t]+irfq_infinite_embedded_dictionaries_v1([ \t\n]|$)")
  message(FATAL_ERROR "Embedded dictionary table must be OBJECT GLOBAL HIDDEN of exact size ${expected_table_size}")
endif()
if(EXISTS "${embedded_object}" OR IS_SYMLINK "${embedded_object}")
  message(FATAL_ERROR "Embedded dictionary scratch object persists after successful verification")
endif()
