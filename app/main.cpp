#include "application.hpp"
#include "presentation/license.hpp"
#include "presentation/startup_banner.hpp"
#include <exception>
#include <iostream>
#include <string>

namespace
{

void printHelp()
{
    std::cout
        << "\n"
        << "Reliable Agent Runtime\n"
        << "\n"
        << "Usage:\n"
        << "  runtime-app              Start the application\n"
        << "  runtime-app --help       Display usage information\n"
        << "  runtime-app --license    Display licence information\n"
        << "\n";
}

} // namespace

int main(int argc, char* argv[])
{
    app::presentation::printStartupBanner();

    if (argc > 1)
    {
        const std::string argument{argv[1]};

        if (argument == "--help")
        {
            printHelp();
            return 0;
        }

        if (argument == "--license")
        {
            app::presentation::printLicenseNotice();
            return 0;
        }

        std::cerr
            << "Error: Unknown argument: "
            << argument
            << '\n';

        printHelp();
        return 1;
    }

    try
    {
        app::Application application;
        application.run();

        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr
            << "\nApplication startup/runtime failure: "
            << exception.what()
            << '\n';

        return 1;
    }
    catch (...)
    {
        std::cerr
            << "\nApplication failed with an unknown exception.\n";

        return 1;
    }
}
