#include "tcp_reader/tcp_reader.hpp"

#include "test/test_framework.hpp"

TEST_CASE(serializes_empty_outputs_as_json)
{
    tcp_reader::CombinedOutputs outputs;
    outputs.timestamp_ms = 42;

    ASSERT(outputs.to_json() ==
           R"({"timestamp": 42, "out1": "--", "out2": "--", "out3": "--"})");
}

TEST_CASE(serializes_parsed_outputs_as_json)
{
    tcp_reader::CombinedOutputs outputs;
    outputs.timestamp_ms = 1709286246830;
    outputs.out1 = tcp_reader::CombinedOutputs::Value{-4.8, "-4.8"};
    outputs.out2 = tcp_reader::CombinedOutputs::Value{8.0, "8.0"};

    ASSERT(outputs.to_json() ==
           R"({"timestamp": 1709286246830, "out1": "-4.8", "out2": "8.0", "out3": "--"})");
}
