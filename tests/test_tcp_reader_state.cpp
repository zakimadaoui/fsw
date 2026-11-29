#include "tcp_reader_state.hpp"

#include "test/test_framework.hpp"

#include <chrono>
#include <cstdint>
#include <string>

namespace
{
    using namespace std::chrono_literals;

    using tcp_reader::CombinedOutputs;
    using tcp_reader::TcpReader;
    using tcp_reader::detail::TcpReaderState;

    TcpReaderState make_state()
    {
        return TcpReaderState(100ms,
                              TcpReader::Callback{},
                              TcpReader::Ports{4001, 4002, 4003});
    }
} // namespace

TEST_CASE(state_snapshot_without_lines_is_empty)
{
    TcpReaderState state = make_state();

    const CombinedOutputs first = state.take_snapshot();
    ASSERT(!first.out1.has_value());
    ASSERT(!first.out2.has_value());
    ASSERT(!first.out3.has_value());
    ASSERT(first.timestamp_ms > 0);

    const CombinedOutputs second = state.take_snapshot();
    ASSERT(second.timestamp_ms >= first.timestamp_ms);
}

TEST_CASE(state_handles_lines_for_all_ports)
{
    TcpReaderState state = make_state();

    state.handle_line(0, "1.0");
    state.handle_line(1, "-5.0");
    state.handle_line(2, "7.0");

    const CombinedOutputs snapshot = state.take_snapshot();

    ASSERT(snapshot.out1.has_value());
    ASSERT(snapshot.out1->parsed == 1.0);
    ASSERT(snapshot.out1->text == "1.0");

    ASSERT(snapshot.out2.has_value());
    ASSERT(snapshot.out2->parsed == -5.0);
    ASSERT(snapshot.out2->text == "-5.0");

    ASSERT(snapshot.out3.has_value());
    ASSERT(snapshot.out3->parsed == 7.0);
    ASSERT(snapshot.out3->text == "7.0");
}

TEST_CASE(state_keeps_only_the_most_recent_value_per_port)
{
    TcpReaderState state = make_state();

    state.handle_line(0, "1.0");
    state.handle_line(0, "2.5");
    state.handle_line(0, "3.25");

    const CombinedOutputs snapshot = state.take_snapshot();

    ASSERT(snapshot.out1.has_value());
    ASSERT(snapshot.out1->parsed == 3.25);
    ASSERT(snapshot.out1->text == "3.25");
    ASSERT(!snapshot.out2.has_value());
    ASSERT(!snapshot.out3.has_value());
}

TEST_CASE(state_snapshot_consumes_pending_values)
{
    TcpReaderState state = make_state();

    state.handle_line(1, "4.0");

    const CombinedOutputs first = state.take_snapshot();
    ASSERT(first.out2.has_value());
    ASSERT(first.out2->parsed == 4.0);
    ASSERT(first.out2->text == "4.0");

    const CombinedOutputs second = state.take_snapshot();
    ASSERT(!second.out1.has_value());
    ASSERT(!second.out2.has_value());
    ASSERT(!second.out3.has_value());
}

TEST_CASE(state_ignores_malformed_and_empty_lines)
{
    TcpReaderState state = make_state();

    state.handle_line(0, "");
    state.handle_line(1, "not-a-number");
    state.handle_line(2, "3.0x");

    const CombinedOutputs ignored = state.take_snapshot();
    ASSERT(!ignored.out1.has_value());
    ASSERT(!ignored.out2.has_value());
    ASSERT(!ignored.out3.has_value());

    state.handle_line(2, "3.0");

    const CombinedOutputs valid = state.take_snapshot();
    ASSERT(valid.out3.has_value());
    ASSERT(valid.out3->parsed == 3.0);
    ASSERT(valid.out3->text == "3.0");
}

TEST_CASE(state_preserves_the_received_text)
{
    TcpReaderState state = make_state();

    state.handle_line(0, "1.50");

    const CombinedOutputs snapshot = state.take_snapshot();
    ASSERT(snapshot.out1.has_value());
    ASSERT(snapshot.out1->parsed == 1.5);
    ASSERT(snapshot.out1->text == "1.50");
}

TEST_CASE(state_wraps_out_of_range_indexes)
{
    TcpReaderState state = make_state();

    ASSERT(state.port(0) == 4001);
    ASSERT(state.port(3) == 4001);
    ASSERT(state.port(4) == 4002);
    ASSERT(state.port(5) == 4003);
    ASSERT(state.port(6) == 4001);

    state.handle_line(3, "1.0"); // wraps to port 0
    state.handle_line(4, "2.0"); // wraps to port 1
    state.handle_line(5, "3.0"); // wraps to port 2
    state.handle_line(6, "4.0"); // wraps to port 0 and replaces 1.0

    const CombinedOutputs snapshot = state.take_snapshot();
    ASSERT(snapshot.out1.has_value());
    ASSERT(snapshot.out1->parsed == 4.0);
    ASSERT(snapshot.out1->text == "4.0");
    ASSERT(snapshot.out2.has_value());
    ASSERT(snapshot.out2->parsed == 2.0);
    ASSERT(snapshot.out2->text == "2.0");
    ASSERT(snapshot.out3.has_value());
    ASSERT(snapshot.out3->parsed == 3.0);
    ASSERT(snapshot.out3->text == "3.0");
}

TEST_CASE(state_prepare_start_discards_pending_values)
{
    TcpReaderState state = make_state();

    state.handle_line(0, "9.0");
    state.handle_line(1, "8.0");

    state.prepare_start({-1, -1, -1});

    const CombinedOutputs snapshot = state.take_snapshot();
    ASSERT(!snapshot.out1.has_value());
    ASSERT(!snapshot.out2.has_value());
    ASSERT(!snapshot.out3.has_value());
}
