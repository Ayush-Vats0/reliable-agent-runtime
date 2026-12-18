#include "application.hpp"
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <iostream>
#include "cli/command_loop.hpp"

namespace app
{

Application::Application()
    : cooldown_controller_{
          runtime::GlobalCooldownController::CooldownDuration::zero()
      },
      event_logger_{
          event_storage_,
          cooldown_controller_,
          event_id_provider_
      },
      restriction_registry_{
          clock_,
          event_logger_,
          event_logger_
      },
      warehouse_simulator_{
          std::make_shared<runtime::warehouse::WarehouseSimulator>(
              std::vector<std::string>{
                  "SKU-1"
              },
              std::vector<runtime::warehouse::WarehouseLocationDefinition>{
                  {"LOCATION-A", 10},
                  {"LOCATION-B", 10}
              },
              std::vector<runtime::warehouse::WarehouseInventoryEntry>{
                  {"SKU-1", "LOCATION-A", 5}
              }
          )
      },
      environment_integration_{
          runtime::warehouse::WarehouseEnvironmentIntegrationFactory::create(
              warehouse_simulator_
          )
      },
      warehouse_simulator_view_{
          warehouse_simulator_
      }
{
    // ------------------------------------------------------------
    // 1. Initialize Admission Controller.
    // ------------------------------------------------------------

    const runtime::PolicyConfiguration policy_configuration{
        std::vector<runtime::PolicyConfigurationEntry>{
            {
                "warehouse-policy",
                runtime::admission_control::policy_types::ACTION_TYPE_ALLOWLIST,
                {
                    {
                        "allowed_action_types",
                        "warehouse.inspect_inventory,"
                        "warehouse.receive_stock,"
                        "warehouse.pick_stock,"
                        "warehouse.transfer_stock"
                    }
                }
            }
        }
    };

    const auto initialization_result = admission_controller_.initialize(policy_configuration);

    if (
        initialization_result.status !=
        runtime::AdmissionControllerInitializationStatus::SUCCESS
    )
    {
        throw std::runtime_error(
            "Application startup failed: Admission Controller initialization "
            "was unsuccessful."
        );
    }

    // ------------------------------------------------------------
    // 2. Bind ActionExecutor to the Environment Integration port.
    // ------------------------------------------------------------

    action_executor_ =
        std::make_unique<runtime::execution::ActionExecutor>(
            environment_integration_->executionPort()
        );

    // ------------------------------------------------------------
    // 3. Construct RuntimeController only after successful
    //    Admission Controller initialization.
    // ------------------------------------------------------------

    runtime_controller_ =
        std::make_unique<runtime::RuntimeController>(
            environment_integration_,
            event_logger_,
            restriction_registry_,
            admission_controller_,
            operation_registry_,
            *action_executor_,
            clock_,
            identifier_provider_,
            recovery_configuration_,
            reconciliation_configuration_
        );

     runtime_interface_ =
         std::make_unique<RuntimeApplicationInterface>(
             *runtime_controller_
        );
}

void Application::run()
{
    if (!runtime_controller_ || !runtime_interface_)
    {
        throw std::runtime_error(
            "Application cannot run: Runtime interface is not initialized."
        );
    }

    cli::WarehouseCommandHandler command_handler{
        *runtime_interface_,
        *warehouse_simulator_view_,
        event_storage_
    };

    cli::CommandLoop command_loop{
        command_handler
    };

    std::cout
        << "\nApplication initialization successful.\n"
        << "Runtime Controller is ready.\n"
        << "Warehouse environment is initialized.\n";

    command_loop.run(std::cin, std::cout);
}

} // namespace app
