#include "tcp_reader_state.hpp"

#include "test/test_framework.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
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

    ASSERT(state.handle_line(0, "1.0").has_value());
    ASSERT(state.handle_line(1, "-5.0").has_value());
    ASSERT(state.handle_line(2, "7.0").has_value());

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

    ASSERT(state.handle_line(0, "1.0").has_value());
    ASSERT(state.handle_line(0, "2.5").has_value());
    ASSERT(state.handle_line(0, "3.25").has_value());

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

    ASSERT(state.handle_line(1, "4.0").has_value());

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

    ASSERT(state.handle_line(0, "").has_value());
    ASSERT(state.handle_line(1, "not-a-number").has_value());
    ASSERT(state.handle_line(2, "3.0x").has_value());

    const CombinedOutputs ignored = state.take_snapshot();
    ASSERT(!ignored.out1.has_value());
    ASSERT(!ignored.out2.has_value());
    ASSERT(!ignored.out3.has_value());

    ASSERT(state.handle_line(2, "3.0").has_value());

    const CombinedOutputs valid = state.take_snapshot();
    ASSERT(valid.out3.has_value());
    ASSERT(valid.out3->parsed == 3.0);
    ASSERT(valid.out3->text == "3.0");
}

TEST_CASE(state_preserves_the_received_text)
{
    TcpReaderState state = make_state();

    ASSERT(state.handle_line(0, "1.50").has_value());

    const CombinedOutputs snapshot = state.take_snapshot();
    ASSERT(snapshot.out1.has_value());
    ASSERT(snapshot.out1->parsed == 1.5);
    ASSERT(snapshot.out1->text == "1.50");
}

TEST_CASE(state_rejects_out_of_range_indexes)
{
    TcpReaderState state = make_state();

    // In-range indexes still resolve to the expected ports.
    ASSERT(state.port(0).has_value());
    ASSERT(*state.port(0) == 4001);
    ASSERT(state.port(1).has_value());
    ASSERT(*state.port(1) == 4002);
    ASSERT(state.port(2).has_value());
    ASSERT(*state.port(2) == 4003);

    // Out-of-range indexes are hard errors rather than silently wrapping.
    for (const std::size_t index : {std::size_t{3}, std::size_t{6}})
    {
        const auto bad_port = state.port(index);
        ASSERT(!bad_port.has_value());
        ASSERT(bad_port.error().find("out of range") != std::string::npos);

        const auto bad_socket = state.socket(index);
        ASSERT(!bad_socket.has_value());
        ASSERT(bad_socket.error().find("out of range") != std::string::npos);

        const auto bad_line = state.handle_line(index, "1.0");
        ASSERT(!bad_line.has_value());
        ASSERT(bad_line.error().find("out of range") != std::string::npos);
    }

    // Rejected lines must not be recorded against any port.
    const CombinedOutputs snapshot = state.take_snapshot();
    ASSERT(!snapshot.out1.has_value());
    ASSERT(!snapshot.out2.has_value());
    ASSERT(!snapshot.out3.has_value());
}

TEST_CASE(state_prepare_start_discards_pending_values)
{
    TcpReaderState state = make_state();

    ASSERT(state.handle_line(0, "9.0").has_value());
    ASSERT(state.handle_line(1, "8.0").has_value());

    state.prepare_start({-1, -1, -1});

    const CombinedOutputs snapshot = state.take_snapshot();
    ASSERT(!snapshot.out1.has_value());
    ASSERT(!snapshot.out2.has_value());
    ASSERT(!snapshot.out3.has_value());
}
