add_definitions(-DCATCH_AMALGAMATED_CUSTOM_MAIN)

if (QUICKFIX_TESTS)
  file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test-runtime/log ${CMAKE_BINARY_DIR}/test-runtime/store)
  set(infinite_complete_frame_fixture
      ${PROJECT_SOURCE_DIR}/test/fixtures/complete-frame-gate.v1.tsv)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               ${infinite_complete_frame_fixture})
  set(INFINITE_COMPLETE_FRAME_FIXTURE_PATH ${infinite_complete_frame_fixture})
  include(${CMAKE_CURRENT_LIST_DIR}/VerifyInfiniteCompleteFrameFixture.cmake)
  set(infinite_frame_adapter_abi_fixture
      ${PROJECT_SOURCE_DIR}/test/fixtures/infinite-frame-adapter-abi.v2.tsv)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               ${infinite_frame_adapter_abi_fixture})

  configure_file(${infinite_complete_frame_fixture}
                 ${CMAKE_CURRENT_BINARY_DIR}/tampered-complete-frame-gate.v1.tsv
                 COPYONLY)
  file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/tampered-complete-frame-gate.v1.tsv "\n")
  add_test(
    NAME infinite_complete_frame_fixture_rejects_tampering
    COMMAND ${CMAKE_COMMAND}
            -DINFINITE_COMPLETE_FRAME_FIXTURE_PATH=${CMAKE_CURRENT_BINARY_DIR}/tampered-complete-frame-gate.v1.tsv
            -DINFINITE_COMPLETE_FRAME_EXPECT_REJECTION=ON
            -P ${CMAKE_CURRENT_LIST_DIR}/VerifyInfiniteCompleteFrameFixture.cmake)

  set (ut_SOURCES 
  ${PROJECT_SOURCE_DIR}/src/C++/InfiniteCompleteFrame.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/InfiniteFrameAdapter.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/catch_amalgamated.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/DataDictionaryTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/DataDictionaryProviderTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/DictionaryTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FieldBaseTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FieldConvertorsTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FieldMapTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FieldTypesTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FileLogTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FileStoreFactoryTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FileStoreTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/FileUtilitiesTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/GroupTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/HostDetailsProviderTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/HttpMessageTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/HttpParserTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/HttpServerTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/InfiniteCompleteFrameTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/InfiniteFrameAdapterTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/MemoryStoreTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/MessageSortersTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/MessagesTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/MessageCrackerTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/MySQLStoreTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/NullStoreTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/OdbcStoreTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/ParserTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/PostgreSQLStoreTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SessionFactoryTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SessionIDTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SessionSettingsTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SessionStateTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SessionTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SettingsTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SharedArrayTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SocketAcceptorTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SocketConnectionTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SocketConnectorTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SocketMonitorTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/SocketServerTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/StringUtilitiesTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/TestHelper.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/TimeRangeTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/UtcTimeOnlyTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/UtcTimeStampTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/UtilityTestCase.cpp
  ${PROJECT_SOURCE_DIR}/src/C++/test/UtilitySSLTestCase.cpp)
  list(APPEND ut_SOURCES ${PROJECT_SOURCE_DIR}/src/C++/test/TLSVerificationTestCase.cpp)

  add_executable(ut ut.cpp ${ut_SOURCES})
  if(HAVE_SSL)
    if(MSVC)
      # OpenSSL's Windows BIO layer resolves this bridge from the executable.
      target_sources(ut PRIVATE "${OPENSSL_INCLUDE_DIR}/openssl/applink.c")
    endif()
    find_program(QUICKFIX_TEST_SHELL NAMES sh HINTS "$ENV{ProgramFiles}/Git/bin")
    if(NOT QUICKFIX_TEST_SHELL)
      message(FATAL_ERROR "TLS tests require sh (Git for Windows provides it) to generate disposable PKI")
    endif()
    add_custom_command(
      OUTPUT ${CMAKE_BINARY_DIR}/test-runtime/certs/server.crt
      COMMAND ${CMAKE_COMMAND} -E env MSYS_NO_PATHCONV=1
                 ${QUICKFIX_TEST_SHELL} ${PROJECT_SOURCE_DIR}/test/generate-test-pki.sh
                 ${CMAKE_BINARY_DIR}/test-runtime/certs
      DEPENDS ${PROJECT_SOURCE_DIR}/test/generate-test-pki.sh
      VERBATIM)
    add_custom_target(quickfix_test_pki DEPENDS ${CMAKE_BINARY_DIR}/test-runtime/certs/server.crt)
    add_dependencies(ut quickfix_test_pki)
  endif()
  target_compile_definitions(ut PRIVATE
    QUICKFIX_TEST_PKI="${CMAKE_BINARY_DIR}/test-runtime/certs"
    INFINITE_COMPLETE_FRAME_FIXTURE_PATH="${infinite_complete_frame_fixture}"
    INFINITE_FRAME_ADAPTER_ABI_FIXTURE_PATH="${infinite_frame_adapter_abi_fixture}"
    IRFQ_INFINITE_TEST_SUPPORT=1)
  if(IRFQ_INFINITE_EMBED_DICTIONARIES)
    target_compile_definitions(ut PRIVATE IRFQ_INFINITE_EMBED_DICTIONARIES=1)
    if(IRFQ_INFINITE_EMBED_PERPS_DICTIONARY)
      target_compile_definitions(ut PRIVATE IRFQ_INFINITE_EMBED_PERPS_DICTIONARY=1)
    endif()
  endif()
  
  target_include_directories(ut PRIVATE ${PROJECT_SOURCE_DIR}/src/C++)
    
  target_link_libraries(ut ${PROJECT_NAME})

  function(add_quickfix_unit_test test_name)
    if(WIN32)
      add_test(
        NAME ${test_name}
        COMMAND ut ${ARGN}
                   --quickfix-config-file ${PROJECT_SOURCE_DIR}/test/cfg/ut.cfg
                   --quickfix-spec-path ${PROJECT_SOURCE_DIR}/spec)
    else()
      add_test(
        NAME ${test_name}
        COMMAND sh -c "ulimit -c 0 || exit 1; exec \"\$@\"" quickfix-unit
                   $<TARGET_FILE:ut> ${ARGN}
                   --quickfix-config-file ${PROJECT_SOURCE_DIR}/test/cfg/ut.cfg
                   --quickfix-spec-path ${PROJECT_SOURCE_DIR}/spec)
    endif()
    set_tests_properties(${test_name} PROPERTIES WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/test-runtime)
  endfunction()

  add_quickfix_unit_test(infinite_complete_frame_dispatcher "InfiniteCompleteFrameDispatcherTests")
  add_quickfix_unit_test(infinite_frame_adapter "[infinite][adapter][v2]")
  if(IRFQ_INFINITE_EMBED_DICTIONARIES)
    function(_irfq_attach_installed_consumer)
      set(_irfq_consumer_root "${CMAKE_BINARY_DIR}/infinite-adapter-installed-consumer")
      set(_irfq_consumer_header "${_irfq_consumer_root}/include/quickfix/InfiniteFrameAdapter.h")
      set(_irfq_consumer_object "${_irfq_consumer_root}/InfiniteFrameAdapterInstalledConsumer.o")
      set(_irfq_consumer_executable "${_irfq_consumer_root}/InfiniteFrameAdapterInstalledConsumer")
      set(_irfq_consumer_defs)
      if(IRFQ_INFINITE_EMBED_PERPS_DICTIONARY)
        list(APPEND _irfq_consumer_defs -DIRFQ_INFINITE_EMBED_PERPS_DICTIONARY=1)
      endif()
      add_custom_command(
        TARGET infinite_adapter_package POST_BUILD
        BYPRODUCTS
                "${_irfq_consumer_header}"
                "${_irfq_consumer_object}"
                "${_irfq_consumer_executable}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_irfq_consumer_root}/include/quickfix"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${CMAKE_BINARY_DIR}/infinite-adapter-package/InfiniteFrameAdapter.h"
                "${_irfq_consumer_header}"
        COMMAND "${CMAKE_C_COMPILER}" -std=c17 -Wall -Wextra -Werror -pedantic-errors
                ${_irfq_consumer_defs}
                "-I${_irfq_consumer_root}/include"
                -c "${PROJECT_SOURCE_DIR}/src/C++/test/InfiniteFrameAdapterInstalledConsumer.c"
                -o "${_irfq_consumer_object}"
        COMMAND "${CMAKE_CXX_COMPILER}"
                "${_irfq_consumer_object}"
                "${CMAKE_BINARY_DIR}/infinite-adapter-package/libquickfix.a"
                -pthread -o "${_irfq_consumer_executable}"
        COMMENT "Building the installed C17 Infinite adapter consumer"
        VERBATIM)
    endfunction()
    cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL _irfq_attach_installed_consumer)
    add_test(
      NAME infinite_frame_adapter_installed_consumer_build
      COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --parallel 2
              --target infinite_adapter_package)
    set_tests_properties(
      infinite_frame_adapter_installed_consumer_build
      PROPERTIES FIXTURES_SETUP irfq_infinite_adapter_installed_consumer
                 RUN_SERIAL TRUE
                 TIMEOUT 600)
    add_test(
      NAME infinite_frame_adapter_installed_consumer
      COMMAND "${CMAKE_BINARY_DIR}/infinite-adapter-installed-consumer/InfiniteFrameAdapterInstalledConsumer")
    set_tests_properties(
      infinite_frame_adapter_installed_consumer
      PROPERTIES FIXTURES_REQUIRED irfq_infinite_adapter_installed_consumer
                 TIMEOUT 30)
  endif()
  add_quickfix_unit_test(quickfix_unit)

  if(HAVE_SSL)
    add_quickfix_unit_test(quickfix_tls_transport "TLSVerificationTests")
    set_tests_properties(quickfix_tls_transport PROPERTIES LABELS "network;tls" RUN_SERIAL TRUE TIMEOUT 180)
  endif()

  if (NOT WIN32)
    add_test(
      NAME infinite_acceptance_harness_contract
      COMMAND sh ${PROJECT_SOURCE_DIR}/test/AcceptanceHarnessTest.sh
                 ${PROJECT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
    set_tests_properties(infinite_acceptance_harness_contract PROPERTIES TIMEOUT 30)
    add_test(
      NAME infinite_performance_harness_contract
      COMMAND sh ${PROJECT_SOURCE_DIR}/test/PerformanceHarnessTest.sh
                 ${PROJECT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
    set_tests_properties(infinite_performance_harness_contract PROPERTIES TIMEOUT 30)

    if(QUICKFIX_EXAMPLES)
      add_test(
        NAME quickfix_acceptance_nonthreaded
        COMMAND ${CMAKE_COMMAND} -E env
                QUICKFIX_TEST_SRCDIR=${PROJECT_SOURCE_DIR}/test
                QUICKFIX_TEST_BUILDDIR=${CMAKE_BINARY_DIR}/test
                sh ${PROJECT_SOURCE_DIR}/test/runat.sh nonthreaded 6666)
      add_test(
        NAME quickfix_acceptance_threaded
        COMMAND ${CMAKE_COMMAND} -E env
                QUICKFIX_TEST_SRCDIR=${PROJECT_SOURCE_DIR}/test
                QUICKFIX_TEST_BUILDDIR=${CMAKE_BINARY_DIR}/test
                sh ${PROJECT_SOURCE_DIR}/test/runat.sh threaded 6667)
      set_tests_properties(
        quickfix_acceptance_nonthreaded quickfix_acceptance_threaded
        PROPERTIES LABELS "acceptance;network" RUN_SERIAL TRUE TIMEOUT 600)
    endif()
  endif()
  
  if (NOT WIN32)
  ADD_CUSTOM_TARGET(ut_target ALL
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${PROJECT_BINARY_DIR}/test
                    COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE:ut> ${PROJECT_BINARY_DIR}/test/ut)
  else()
  set_target_properties(ut PROPERTIES
                        RUNTIME_OUTPUT_DIRECTORY_DEBUG ${PROJECT_BINARY_DIR}/test/debug/ut/
                        RUNTIME_OUTPUT_DIRECTORY_RELEASE ${PROJECT_BINARY_DIR}/test/release/ut/
                        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO ${PROJECT_BINARY_DIR}/test/release/ut/)
  endif()
endif()
