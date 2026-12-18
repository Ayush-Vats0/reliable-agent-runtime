#ifndef APP_LICENSE_HPP
#define APP_LICENSE_HPP

#include <iostream>
#include <ostream>

namespace app::presentation
{

inline constexpr const char* PROJECT_LICENSE_NAME = "MIT License";

inline constexpr const char* PROJECT_LICENSE_IDENTIFIER = "MIT";

inline void printLicenseNotice(std::ostream& output = std::cout)
{
    output << "\n";
    output << "===================================================================\n";
    output << "                    LICENSE STATUS\n";
    output << "===================================================================\n";
    output << "Project     : Reliable Agent Runtime and Recovery Engine\n";
    output << "License     : " << PROJECT_LICENSE_NAME << '\n';
    output << "SPDX ID     : " << PROJECT_LICENSE_IDENTIFIER << '\n';
    output << "Status      : License adopted\n";
    output << "===================================================================\n";
    output << "The project is distributed under the MIT License.\n";
    output << "See the LICENSE file for the complete license text.\n";
    output << "===================================================================\n";
}

} // namespace app::presentation

#endif // APP_LICENSE_HPP
