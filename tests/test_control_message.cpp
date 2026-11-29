#include "control_channel/control_message.hpp"

#include "test/test_framework.hpp"

#include <cstdint>
#include <string>
#include <vector>

TEST_CASE(serializes_read_message)
{
    const auto message = control_channel::ControlMessage::builder()
                             .read()
                             .object(control_channel::Object::sine)
                             .property(control_channel::Property::frequency)
                             .build();

    ASSERT(message.has_value());

    const auto bytes = message->serialize();
    ASSERT(bytes.has_value());
    ASSERT((*bytes == std::vector<std::uint8_t>{0x00,
                                                0x01,
                                                0x00,
                                                0x01,
                                                0x00,
                                                0xFF}));
}

TEST_CASE(serializes_write_message)
{
    const auto message = control_channel::ControlMessage::builder()
                             .write()
                             .object(control_channel::Object::sine)
                             .property(control_channel::Property::frequency)
                             .value(0xFFEE)
                             .build();

    ASSERT(message.has_value());

    const auto bytes = message->serialize();
    ASSERT(bytes.has_value());
    ASSERT((*bytes == std::vector<std::uint8_t>{0x00,
                                                0x02,
                                                0x00,
                                                0x01,
                                                0x00,
                                                0xFF,
                                                0xFF,
                                                0xEE}));
}

TEST_CASE(read_message_rejects_value)
{
    const auto message = control_channel::ControlMessage::builder()
                             .read()
                             .object(control_channel::Object::sine)
                             .property(control_channel::Property::frequency)
                             .value(3)
                             .build();

    ASSERT(!message.has_value());
    ASSERT(message.error() == "read message must not contain a value");
}

TEST_CASE(write_message_requires_value)
{
    const auto message = control_channel::ControlMessage::builder()
                             .write()
                             .object(control_channel::Object::sine)
                             .property(control_channel::Property::frequency)
                             .build();

    ASSERT(!message.has_value());
    ASSERT(message.error() == "write message requires a value");
}

TEST_CASE(message_requires_all_mandatory_fields)
{
    const auto missing_operation =
        control_channel::ControlMessage::builder().object(control_channel::Object::sine).property(control_channel::Property::frequency).build();
    ASSERT(!missing_operation.has_value());
    ASSERT(missing_operation.error() == "operation must be set");

    const auto missing_object =
        control_channel::ControlMessage::builder().read().property(control_channel::Property::frequency).build();
    ASSERT(!missing_object.has_value());
    ASSERT(missing_object.error() == "object must be set");

    const auto missing_property =
        control_channel::ControlMessage::builder().read().object(control_channel::Object::sine).build();
    ASSERT(!missing_property.has_value());
    ASSERT(missing_property.error() == "property must be set");
}

TEST_CASE(builder_can_serialize_directly)
{
    const auto bytes = control_channel::ControlMessage::builder()
                           .write()
                           .object(control_channel::Object::sine)
                           .property(control_channel::Property::frequency)
                           .value(0x0506)
                           .serialize();

    ASSERT(bytes.has_value());
    ASSERT((*bytes == std::vector<std::uint8_t>{0x00,
                                                0x02,
                                                0x00,
                                                0x01,
                                                0x00,
                                                0xFF,
                                                0x05,
                                                0x06}));
}
