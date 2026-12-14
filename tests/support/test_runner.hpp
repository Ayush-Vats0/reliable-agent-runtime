#pragma once

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace reliable_agent_runtime::test
{

using TestFunction = void (*)();

struct TestCase
{
    const char* name;
    TestFunction function;
};

inline std::vector<TestCase>& registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

class TestRegistrar final
{
public:
    TestRegistrar(const char* name, TestFunction function)
    {
        registry().push_back({name, function});
    }
};

inline void failAssertion(
    const char* expression,
    const char* file,
    int line)
{
    throw std::runtime_error(std::string(file) + ":" + std::to_string(line) + ": assertion failed: " + expression);
}

inline int runAllTests()
{
    std::size_t passed = 0;
    std::size_t failed = 0;

    for (const TestCase& test : registry())
    {
        try
        {
            test.function();
            ++passed;

            std::cout << "[PASS] " << test.name << '\n';
        }
        catch (const std::exception& exception)
        {
            ++failed;

            std::cout << "[FAIL] " << test.name
                      << "\n       " << exception.what() << '\n';
        }
        catch (...)
        {
            ++failed;

            std::cout << "[FAIL] " << test.name
                      << "\n       Unknown exception\n";
        }
    }

    std::cout << "\nTest summary: "
              << passed << " passed, "
              << failed << " failed\n";

    return failed == 0 ? 0 : 1;
}

} // namespace reliable_agent_runtime::test

#define RELIABLE_AGENT_RUNTIME_TEST_CASE(name)                         \
    static void name();                                \
    static reliable_agent_runtime::test::TestRegistrar                 \
        registrar_##name(#name, &name);                \
    static void name()

#define RELIABLE_AGENT_RUNTIME_REQUIRE(expression)                     \
    do                                                 \
    {                                                  \
        if (!(expression))                             \
        {                                              \
            reliable_agent_runtime::test::failAssertion(               \
                #expression, __FILE__, __LINE__);      \
        }                                              \
    } while (false)
