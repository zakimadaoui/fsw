#pragma once

// Minimal, test framework.
//
// Define tests with TEST_CASE(name) { ... } in any translation unit that is
// linked into the test runner. Exactly one translation unit must call
// testfw::run_all() from main().
//
// Assertions:
//   ASSERT(condition)            - records a failure and aborts the test
//   ASSERT_MSG(condition, msg)   - same, with a custom message

#include <cstddef>
#include <iostream>
#include <string_view>
#include <vector>

namespace testfw
{

    struct TestCase
    {
        std::string_view name;
        void (*function)();
    };

    namespace detail
    {

        struct FailureCounts
        {
            std::size_t current = 0;
            std::size_t total = 0;
        };

        inline FailureCounts &counts()
        {
            static FailureCounts instance;
            return instance;
        }

        inline std::vector<TestCase> &registry()
        {
            static std::vector<TestCase> instance;
            return instance;
        }

        inline void report_failure(const char *file,
                                   int line,
                                   std::string_view expression,
                                   std::string_view message)
        {
            ++counts().current;
            ++counts().total;
            std::cerr << "    FAILED " << file << ':' << line << ": " << expression;
            if (!message.empty())
            {
                std::cerr << " -- " << message;
            }
            std::cerr << '\n';
        }

    } // namespace detail

    class Registrar
    {
    public:
        Registrar(std::string_view name, void (*function)())
        {
            detail::registry().push_back(TestCase{name, function});
        }
    };

    inline int run_all()
    {
        std::size_t failed_tests = 0;
        std::size_t passed_tests = 0;

        for (const TestCase &test : detail::registry())
        {
            detail::counts().current = 0;
            test.function();

            if (detail::counts().current == 0)
            {
                ++passed_tests;
                std::cout << "[  PASS  ] " << test.name << '\n';
            }
            else
            {
                ++failed_tests;
                std::cout << "[  FAIL  ] " << test.name << '\n';
            }
        }

        const std::size_t total = passed_tests + failed_tests;
        std::cout << "\n"
                  << total << " test(s), " << passed_tests << " passed, "
                  << failed_tests << " failed, " << detail::counts().total
                  << " assertion(s) failed\n";

        return failed_tests == 0 ? 0 : 1;
    }

} // namespace testfw

#define TESTFW_CAT_INNER(a, b) a##b
#define TESTFW_CAT(a, b) TESTFW_CAT_INNER(a, b)

#define TEST_CASE(name)                                                            \
    static void name();                                                            \
    [[maybe_unused]] static const testfw::Registrar TESTFW_CAT(testfw_reg_, name){ \
        #name, &name};                                                             \
    static void name()

#define ASSERT(condition)                                                       \
    do                                                                          \
    {                                                                           \
        if (!(condition))                                                       \
        {                                                                       \
            testfw::detail::report_failure(__FILE__, __LINE__, #condition, ""); \
            return;                                                             \
        }                                                                       \
    } while (false)

#define ASSERT_MSG(condition, message)                    \
    do                                                    \
    {                                                     \
        if (!(condition))                                 \
        {                                                 \
            testfw::detail::report_failure(               \
                __FILE__, __LINE__, #condition, message); \
            return;                                       \
        }                                                 \
    } while (false)
