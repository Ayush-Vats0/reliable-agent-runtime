#ifndef APP_WAREHOUSE_COMMAND_HANDLER_HPP
#define APP_WAREHOUSE_COMMAND_HANDLER_HPP

#include "runtime/event_logger/event_history_reader.hpp"
#include "runtime/runtime_controller/runtime_controller.hpp"
#include "runtime/simulated_environment/warehouse_simulator.hpp"

#include <iosfwd>
#include <string>

namespace app::cli
{

class WarehouseCommandHandler final
{
public:
    WarehouseCommandHandler(
        runtime::RuntimeController& runtime_controller,
        const runtime::warehouse::WarehouseSimulator& warehouse_simulator,
        runtime::IEventHistoryReader& event_history_reader
    ) noexcept;

    WarehouseCommandHandler(const WarehouseCommandHandler&) = delete;
    WarehouseCommandHandler& operator=(const WarehouseCommandHandler&) = delete;

    WarehouseCommandHandler(WarehouseCommandHandler&&) = delete;
    WarehouseCommandHandler& operator=(WarehouseCommandHandler&&) = delete;

    // Returns false when the user requests application termination.
    // Returns true when command processing should continue.
    bool handleCommand(
        const std::string& command_line,
        std::istream& input,
        std::ostream& output
    );

private:
    runtime::RuntimeController& runtime_controller_;

    const runtime::warehouse::WarehouseSimulator& warehouse_simulator_;

    runtime::IEventHistoryReader& event_history_reader_;
};

} // namespace app::cli

#endif // APP_WAREHOUSE_COMMAND_HANDLER_HPP
