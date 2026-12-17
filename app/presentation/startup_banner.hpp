#ifndef APP_STARTUP_BANNER_HPP
#define APP_STARTUP_BANNER_HPP

#include <iostream>
#include <ostream>

namespace app::presentation
{

inline void printStartupBanner(std::ostream& output = std::cout)
{
    output << R"(
+======================================================================+
|                                                                      |
|                     RELIABLE AGENT RUNTIME                           |
|                                                                      |
|             AGENT EXECUTION  |  VERIFICATION  |  RECOVERY            |
|                                                                      |
+======================================================================+
|                                                                      |
|  PROJECT       : Reliable Agent Runtime and Recovery Engine          |
|  AUTHOR        : Ayush Vats                                          |
|  GITHUB        : Ayush-Vats0                                         |
|  CONTACT       : 90127732+Ayush-Vats0@users.noreply.github.com       |
|                                                                      |
|  AI ASSISTANCE : ChatGPT (GPT-6)                                     |
|  COLLABORATION : Human-directed, AI-assisted engineering             |
|                                                                      |
|  FOCUS         : AI Agent Systems Engineering                        |
|                                                                      |
|                                                                      |
+======================================================================+
|                                                                      |
|  This is an independent project.                                     |
|  It is not an official OpenAI product, endorsement, or partnership.  |
|                                                                      |
+======================================================================+

)";
}

} // namespace app::presentation

#endif // APP_STARTUP_BANNER_HPP
