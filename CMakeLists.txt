cmake_minimum_required(VERSION 3.16)

project(ReliableAgentRuntime
    VERSION 1.0
    LANGUAGES CXX
)

add_library(runtime
    src/operation/execution_attempt.cpp
    src/operation/lifecycle_authorization.cpp
    src/operation/operation.cpp
    src/operation/operation_factory.cpp
    src/operation/attempt_creation_authorization.cpp
    src/operation/attempt_status_update_authorization.cpp
    src/operation/execution_authorization.cpp
    src/operation/verification_status_update_authorization.cpp
    src/restriction_registry/restriction_record.cpp
    src/restriction_registry/restriction_activation_authorization.cpp
    src/restriction_registry/restriction_release_authorization.cpp
    src/restriction_registry/restriction_registry.cpp
    src/operation_registry/operation_registry.cpp
    src/admission_control/policy_result_aggregator.cpp
    src/simulated_environment/warehouse_environment_validator.cpp
    src/simulated_environment/warehouse_simulator.cpp
    src/admission_control/policy_configuration_structural_validator.cpp
    src/admission_control/policy_configuration_validator.cpp
    src/admission_control/action_type_allowlist_policy.cpp
    src/admission_control/action_type_allowlist_parameters.cpp
    src/admission_control/policy_factory.cpp
    src/admission_control/admission_controller.cpp
    src/simulated_environment/warehouse_execution_port.cpp
    src/verification/verification_result.cpp
    src/simulated_environment/warehouse_environment_verifier.cpp
    src/execution/action_executor.cpp
    src/runtime_controller/runtime_controller.cpp
    src/event_logger/event_data_comparison.cpp
    src/event_logger/in_memory_event_storage.cpp
    src/event_logger/global_cooldown_controller.cpp
    src/event_logger/event_logger.cpp
    src/event_logger/event_history_query.cpp
    src/event_logger/live_event_log_view.cpp
    src/event_logger/historical_event_records_view.cpp
    src/event_logger/event_log_terminal_presenter.cpp
    src/event_logger/event_log_viewer_session.cpp
    src/environment_integration/environment_integration.cpp
    src/simulated_environment/warehouse_environment_integration_factory.cpp
    src/recovery/recovery_policy_configuration_validator.cpp
    src/recovery/recovery_policy.cpp
    src/recovery/reconciliation_configuration_validator.cpp
    src/recovery/reconciliation_coordinator.cpp
)

target_include_directories(runtime
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(runtime
    PUBLIC
        cxx_std_17
)

add_library(tests OBJECT
    tests/operation/move_semantics_check.cpp
    tests/operation/operation_failure_kind_compile_time_test.cpp
    tests/restriction_registry/compile_time_test.cpp
    tests/restriction_registry/foundational_types_check.cpp
    tests/restriction_registry/activation_authorization_compile_time_test.cpp
    tests/restriction_registry/activation_authorization_public_getter_sig_test.cpp
    tests/restriction_registry/restriction_release_authorization_compile_time_test.cpp
    tests/restriction_registry/restriction_release_authorization_public_getter_sig_test.cpp
    tests/common/action_intent_compile_time_test.cpp
    tests/simulated_environment/warehouse_payloads_compile_time_test.cpp
    tests/environment/environment_validator_contract_compile_time_test.cpp
    tests/simulated_environment/warehouse_validated_representations_compile_time_test.cpp
    tests/simulated_environment/warehouse_environment_validator_compile_time_test.cpp
    tests/admission_control/policy_configuration_validator_signature_test.cpp
    tests/admission_control/policy_result_aggregator_signature_test.cpp
    tests/admission_control/policy_factory_signature_test.cpp
    tests/execution/execution_result_compile_time_test.cpp
    tests/execution/environment_execution_port_compile_time_test.cpp
    tests/simulated_environment/warehouse_execution_port_compile_time_test.cpp
    tests/simulated_environment/warehouse_environment_verifier_compile_time_test.cpp
    tests/execution/execution_authorization_compile_test.cpp
    tests/execution/action_executor_compile_time_test.cpp
    tests/integration/environment_integration_contract_compile_time_test.cpp
    tests/event_logger/execution_authorization_intent_event_compile_time_test.cpp
    tests/event_logger/event_logger_runtime_service_compile_time_test.cpp
    tests/operation/verification_status_update_authorization_compile_time_test.cpp
    tests/runtime_controller/operation_result_retrieval_compile_time_test.cpp
    tests/event_logger/event_history_reader_compile_time_test.cpp
    tests/event_logger/event_history_query_compile_time_test.cpp
    tests/event_logger/live_event_log_view_compile_time_test.cpp
    tests/event_logger/historical_event_records_view_compile_time_test.cpp
    tests/event_logger/event_log_terminal_presenter_compile_time_test.cpp
    tests/event_logger/event_log_viewer_session_compile_time_test.cpp
    tests/recovery/recovery_failure_class_compile_time_test.cpp
    tests/recovery/retry_safety_compile_time_test.cpp
    tests/recovery/recovery_policy_contract_compile_time_test.cpp
    tests/recovery/reconciliation_contract_compile_time_test.cpp
    tests/execution/authoritative_execution_update_compile_time_test.cpp
    tests/runtime_controller/late_resolution_result_compile_time_test.cpp
    tests/event_logger/late_resolution_warning_event_compile_time_test.cpp
    tests/event_logger/operation_attempt_disposition_event_compile_time_test.cpp
)


include(CTest)

if(BUILD_TESTING)

    add_executable(runtime_behavioral_tests
        tests/behavioral/test_main.cpp
        tests/behavioral/warehouse/warehouse_simulator_behavior_test.cpp
        tests/behavioral/event_logger/event_logger_behavior_test.cpp
        tests/behavioral/admission_control/admission_control_behavior_test.cpp
        tests/behavioral/recovery/recovery_policy_behavior_test.cpp
        tests/behavioral/recovery/reconciliation_coordinator_behavior_test.cpp
        tests/integration/runtime_controller_integration_test.cpp
    )

    target_include_directories(runtime_behavioral_tests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/support
    )

    target_compile_features(runtime_behavioral_tests
        PRIVATE
            cxx_std_17
    )

    target_link_libraries(runtime_behavioral_tests
        PRIVATE
            runtime
    )

    add_test(
        NAME runtime_behavioral_tests
        COMMAND runtime_behavioral_tests
    )

endif()


target_include_directories(tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(tests
    PRIVATE
        cxx_std_17
)

# ------------------------------------------------------------
# Application executable
# ------------------------------------------------------------

add_executable(runtime_app
    app/main.cpp
    app/application.cpp
    app/cli/command_loop.cpp
    app/cli/warehouse_command_handler.cpp
)

set_target_properties(runtime_app
    PROPERTIES
        OUTPUT_NAME "runtime-app"
)

target_include_directories(runtime_app
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/app
)

target_compile_features(runtime_app
    PRIVATE
        cxx_std_17
)

target_link_libraries(runtime_app
    PRIVATE
        runtime
)
