#ifndef APP_COMMAND_LOOP_HPP
#define APP_COMMAND_LOOP_HPP

#include "warehouse_command_handler.hpp"

#include <iosfwd>

namespace app::cli
{

class CommandLoop final
{
public:
    explicit CommandLoop(WarehouseCommandHandler& command_handler) noexcept;

    CommandLoop(const CommandLoop&) = delete;
    CommandLoop& operator=(const CommandLoop&) = delete;

    CommandLoop(CommandLoop&&) = delete;
    CommandLoop& operator=(CommandLoop&&) = delete;

    void run(std::istream& input, std::ostream& output);

private:
    WarehouseCommandHandler& command_handler_;
};

} // namespace app::cli

#endif // APP_COMMAND_LOOP_HPP
