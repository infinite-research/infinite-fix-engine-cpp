function(irfq_verify_infinite_dictionary_pins dictionary_dir)
  set(embed_perps OFF)
  if(ARGC GREATER 1)
    set(embed_perps "${ARGV1}")
  endif()
  if(NOT embed_perps STREQUAL "ON" AND NOT embed_perps STREQUAL "OFF")
    message(FATAL_ERROR "IRFQ_INFINITE_EMBED_PERPS_DICTIONARY must be ON or OFF, got '${embed_perps}'")
  endif()
  set(pins
      "infinite-rfq-1.0.0/INFINITE-FIXT11.xml|9242|75ecae3957f5f5b0cc8613ac8976bb33dfe3e2edf012cdf36087b349ad5f85e5"
      "infinite-rfq-1.0.0/INFINITE-RFQ-1.0.0-EP299.xml|80027|ceec6ca98a3e389ad4e5efe52613838a1404cda16e81ed15bdd3e5804c0fc7fe"
      "infinite-rfq-1.0.0/provenance.v1.json|2754|8037f35f5e13b57b1bffb9a23902e1ba3f975b97d2efe24b9f49e0dd8e4446cb"
      "infinite-rfq-1.0.0/license-inventory.v1.json|1076|f76489fe025d794f38f394f34569d899235af925ad24444ebba555f09710de31"
      "infinite-rfq-1.0.0/licenses/FIXTradingCommunity-orchestrations-Apache-2.0.txt|11357|b40930bbcf80744c86c46a12bc9da056641d722716c378f5659b9e555ef833e1")
  set(resources
      "infinite-rfq-1.0.0/INFINITE-FIXT11.xml|irfq_infinite_fixt11_xml"
      "infinite-rfq-1.0.0/INFINITE-RFQ-1.0.0-EP299.xml|irfq_infinite_rfq_1_0_0_ep299_xml")
  if(embed_perps STREQUAL "ON")
    list(APPEND pins
         "infinite-rfq-perps-1.0.0/INFINITE-RFQ-PERPS-1.0.0-EP299.xml|59591|fc9bcbbc56c807fb81c483d17b4113b7d8f82cb1d945dcc635b98ca5f54f9a8f"
         "infinite-rfq-perps-1.0.0/provenance-perps-1.0.0.v1.json|2595|f116fb38ebdc90429e8eeef7ed19fd2027dc79dace03e96d57eb16b96fe3ee41"
         "infinite-rfq-perps-1.0.0/license-inventory-perps-1.0.0.v1.json|964|9cbd9985b1bbf5add8e32112d94ebf33fc92475a10283b931f571462e1878f56")
    list(APPEND resources
         "infinite-rfq-perps-1.0.0/INFINITE-RFQ-PERPS-1.0.0-EP299.xml|irfq_infinite_rfq_perps_1_0_0_ep299_xml")
  endif()
  set(governed_inputs)
  foreach(pin IN LISTS pins)
    string(REPLACE "|" ";" fields "${pin}")
    list(GET fields 0 name)
    list(GET fields 1 expected_size)
    list(GET fields 2 expected_sha256)
    set(path "${dictionary_dir}/${name}")
    if(NOT EXISTS "${path}")
      message(FATAL_ERROR "${name} is missing")
    endif()
    file(SIZE "${path}" actual_size)
    if(NOT actual_size EQUAL expected_size)
      message(FATAL_ERROR "${name} size mismatch: expected ${expected_size}, found ${actual_size}")
    endif()
    file(SHA256 "${path}" actual_sha256)
    if(NOT actual_sha256 STREQUAL expected_sha256)
      message(FATAL_ERROR "${name} SHA-256 mismatch: expected ${expected_sha256}, found ${actual_sha256}")
    endif()
    list(APPEND governed_inputs "${name}")
  endforeach()
  set(IRFQ_INFINITE_GOVERNED_INPUTS "${governed_inputs}" PARENT_SCOPE)
  set(IRFQ_INFINITE_DICTIONARY_RESOURCES "${resources}" PARENT_SCOPE)
endfunction()

if("${CMAKE_SCRIPT_MODE_FILE}" STREQUAL "${CMAKE_CURRENT_LIST_FILE}")
  if(NOT DEFINED IRFQ_INFINITE_DICTIONARY_DIR)
    message(FATAL_ERROR "IRFQ_INFINITE_DICTIONARY_DIR is required")
  endif()
  set(_irfq_script_embed_perps OFF)
  if(DEFINED IRFQ_INFINITE_EMBED_PERPS_DICTIONARY)
    set(_irfq_script_embed_perps "${IRFQ_INFINITE_EMBED_PERPS_DICTIONARY}")
  endif()
  irfq_verify_infinite_dictionary_pins("${IRFQ_INFINITE_DICTIONARY_DIR}" "${_irfq_script_embed_perps}")
endif()
