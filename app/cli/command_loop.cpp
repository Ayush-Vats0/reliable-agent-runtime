#include "command_loop.hpp"
#include <cstddef>
#include <deque>
#include <iostream>
#include <string>

#ifdef __linux__
#include <termios.h>
#include <unistd.h>
#endif

namespace app::cli
{

namespace
{

constexpr std::size_t MAX_COMMAND_HISTORY = 10;

using CommandHistory = std::deque<std::string>;

bool isBlankCommand(const std::string& command)
{
    return command.find_first_not_of(" \t\r\n") == std::string::npos;
}

void rememberCommand(const std::string& command, CommandHistory& history)
{
    if (isBlankCommand(command))
    {
        return;
    }

    history.push_back(command);

    if (history.size() > MAX_COMMAND_HISTORY)
    {
        history.pop_front();
    }
}

#ifdef __linux__

class TerminalModeGuard final
{
public:
    explicit TerminalModeGuard(int file_descriptor) noexcept
        : file_descriptor_(file_descriptor)
    {
        if (tcgetattr(file_descriptor_, &original_settings_) != 0)
        {
            return;
        }

        termios modified_settings = original_settings_;

        modified_settings.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO | ISIG));

        modified_settings.c_iflag &= static_cast<tcflag_t>(~(IXON | ICRNL));

        modified_settings.c_cc[VMIN] = 1;
        modified_settings.c_cc[VTIME] = 0;

        if (tcsetattr(
                file_descriptor_,
                TCSANOW,
                &modified_settings
            ) == 0)
        {
            active_ = true;
        }
    }

    TerminalModeGuard(const TerminalModeGuard&) = delete;
    TerminalModeGuard& operator=(const TerminalModeGuard&) = delete;

    ~TerminalModeGuard()
    {
        if (active_)
        {
            tcsetattr(
                file_descriptor_,
                TCSANOW,
                &original_settings_
            );
        }
    }

    bool active() const noexcept
    {
        return active_;
    }

private:
    int file_descriptor_;
    termios original_settings_{};
    bool active_ = false;
};


void redrawCommandLine(
    const std::string& prompt,
    const std::string& command,
    std::ostream& output
)
{
    output
        << '\r'
        << "\033[2K"
        << prompt
        << command
        << std::flush;
}


bool readInteractiveCommand(
    std::istream& input,
    std::ostream& output,
    const std::string& prompt,
    const CommandHistory& history,
    std::string& command_line
)
{
    std::string current_command;
    std::string unfinished_command;

    std::size_t history_position = history.size();

    bool unfinished_command_saved = false;

    output << prompt << std::flush;

    while (true)
    {
        char character;

        if (!input.get(character))
        {
            output << '\n';
            return false;
        }

        // Enter
        if (character == '\r' || character == '\n')
        {
            output << '\n';

            command_line = current_command;
            return true;
        }

        // Ctrl+C: cancel the current input line.
        if (character == '\x03')
        {
           current_command.clear();
           unfinished_command.clear();

           history_position = history.size();
           unfinished_command_saved = false;

           output << "\r\033[2K"
                  << "^C\n"
                  << std::flush;

           output << prompt << std::flush;

           continue;
         }

        // Ctrl+C: cancel the current input line.
        if (character == '\x03')
        {
            current_command.clear();
            unfinished_command.clear();

            history_position = history.size();
            unfinished_command_saved = false;

            output << "\r\033[2K^C\n"
                   << prompt
                   << std::flush;

            continue;
        }

        // Ctrl+D: exit when the current line is empty.
        if (character == '\x04')
        {
            if (current_command.empty())
            {
                output << '\n';
                return false;
            }

            continue;
        }

        // Backspace
        if (character == '\x7f' || character == '\b')
        {
            if (!current_command.empty())
            {
                current_command.pop_back();

                redrawCommandLine(
                    prompt,
                    current_command,
                    output
                );
            }

            continue;
        }

        // Escape sequence: detect Up and Down arrows.
        if (character == '\x1b')
        {
            char sequence_start;

            if (!input.get(sequence_start))
            {
                output << '\n';
                return false;
            }

            if (sequence_start != '[')
            {
                continue;
            }

            char arrow;

            if (!input.get(arrow))
            {
                output << '\n';
                return false;
            }

            // Up arrow
            if (arrow == 'A')
            {
                if (history.empty())
                {
                    continue;
                }

                if (history_position == history.size())
                {
                    unfinished_command = current_command;
                    unfinished_command_saved = true;
                }

                if (history_position > 0)
                {
                    --history_position;

                    current_command = history[history_position];

                    redrawCommandLine(
                        prompt,
                        current_command,
                        output
                    );
                }

                continue;
            }

            // Down arrow
            if (arrow == 'B')
            {
                if (history_position < history.size())
                {
                    ++history_position;

                    if (history_position == history.size())
                    {
                        current_command =
                            unfinished_command_saved
                                ? unfinished_command
                                : std::string{};
                    }
                    else
                    {
                        current_command = history[history_position];
                    }

                    redrawCommandLine(
                        prompt,
                        current_command,
                        output
                    );
                }

                continue;
            }

            continue;
        }

        // Ordinary printable input.
        if (static_cast<unsigned char>(character) >= 0x20 &&
            character != '\x7f')
        {
            current_command.push_back(character);

            output << character << std::flush;
        }
    }
}

#endif // __linux__


bool readCommandLine(
    std::istream& input,
    std::ostream& output,
    const std::string& prompt,
    const CommandHistory& history,
    std::string& command_line
)
{
#ifdef __linux__

    if (&input == &std::cin &&
        &output == &std::cout &&
        isatty(STDIN_FILENO) &&
        isatty(STDOUT_FILENO))
    {
        TerminalModeGuard terminal{STDIN_FILENO};

        if (terminal.active())
        {
            return readInteractiveCommand(
                input,
                output,
                prompt,
                history,
                command_line
            );
        }
    }

#endif

    output << prompt;

    if (!std::getline(input, command_line))
    {
        output << '\n';
        return false;
    }

    return true;
}

} // namespace


CommandLoop::CommandLoop(WarehouseCommandHandler& command_handler) noexcept : command_handler_(command_handler)
{
}


void CommandLoop::run(
    std::istream& input,
    std::ostream& output
)
{
    output
        << "\n"
        << "Interactive Warehouse CLI\n"
        << "Type 'help' to see available commands.\n"
        << "Type 'quit' to exit.\n\n";

    CommandHistory command_history;

    while (true)
    {
        std::string command_line;

        if (!readCommandLine(
                input,
                output,
                "runtime> ",
                command_history,
                command_line
            ))
        {
            break;
        }

        rememberCommand(command_line, command_history);

        const bool should_continue =
            command_handler_.handleCommand(
                command_line,
                input,
                output
            );

        if (!should_continue)
        {
            break;
        }
    }

    output << "Leaving Reliable Agent Runtime CLI.\n";
}

} // namespace app::cli
