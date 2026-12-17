#ifndef APP_LICENSE_HPP
#define APP_LICENSE_HPP

#include <iostream>
#include <ostream>

namespace app::presentation
{

inline constexpr const char* PROJECT_LICENSE_NAME = "LICENSE NOT YET SELECTED";

inline constexpr const char* PROJECT_LICENSE_IDENTIFIER = "TBD";

inline void printLicenseNotice(std::ostream& output = std::cout)
{
    output << "\n";
    output << "============================================================\n";
    output << "                    OPEN SOURCE LICENSE\n";
    output << "============================================================\n";
    output << "Project     : Reliable Agent Runtime and Recovery Engine\n";
    output << "License     : " << PROJECT_LICENSE_NAME << '\n';
    output << "SPDX ID     : " << PROJECT_LICENSE_IDENTIFIER << '\n';
    output << "Status      : License selection pending\n";
    output << "============================================================\n";
    output << "The project has not yet selected or adopted a license.\n";
    output << "============================================================\n\n";
}

} // namespace app::presentation

#endif // APP_LICENSE_HPP
