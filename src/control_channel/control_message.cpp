#include "control_channel/control_message.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace control_channel
{
    namespace
    {
        constexpr std::size_t field_width_bytes = sizeof(std::uint16_t);

        void append_field(std::vector<std::uint8_t> &bytes, std::uint16_t value)
        {
            // Big-Endian: most significant byte first.
            bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
            bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        }
    } // namespace

    ControlMessage::Builder &ControlMessage::Builder::operation(Operation operation)
    {
        operation_ = operation;
        return *this;
    }

    ControlMessage::Builder &ControlMessage::Builder::read()
    {
        return operation(Operation::read);
    }

    ControlMessage::Builder &ControlMessage::Builder::write()
    {
        return operation(Operation::write);
    }

    ControlMessage::Builder &
    ControlMessage::Builder::object(Object object)
    {
        object_ = object;
        return *this;
    }

    ControlMessage::Builder &
    ControlMessage::Builder::property(Property property)
    {
        property_ = property;
        return *this;
    }

    ControlMessage::Builder &
    ControlMessage::Builder::value(std::uint16_t value)
    {
        value_ = value;
        return *this;
    }

    std::expected<ControlMessage, std::string>
    ControlMessage::Builder::build() const
    {
        if (!operation_)
        {
            return std::unexpected("operation must be set");
        }
        if (!object_)
        {
            return std::unexpected("object must be set");
        }
        if (!property_)
        {
            return std::unexpected("property must be set");
        }

        if (*operation_ == Operation::read && value_)
        {
            return std::unexpected("read message must not contain a value");
        }
        if (*operation_ == Operation::write && !value_)
        {
            return std::unexpected("write message requires a value");
        }

        return ControlMessage{*operation_, *object_, *property_, value_};
    }

    std::expected<std::vector<std::uint8_t>, std::string>
    ControlMessage::Builder::serialize() const
    {
        const std::expected<ControlMessage, std::string> message = build();
        if (!message)
        {
            return std::unexpected(message.error());
        }
        return message->serialize();
    }

    ControlMessage::Builder ControlMessage::builder()
    {
        return Builder{};
    }

    ControlMessage::ControlMessage(Operation operation,
                                   Object object,
                                   Property property,
                                   std::optional<std::uint16_t> value)
        : operation_(operation),
          object_(object),
          property_(property),
          value_(value)
    {
    }

    Operation ControlMessage::operation() const
    {
        return operation_;
    }

    Object ControlMessage::object() const
    {
        return object_;
    }

    Property ControlMessage::property() const
    {
        return property_;
    }

    std::optional<std::uint16_t> ControlMessage::value() const
    {
        return value_;
    }

    std::expected<std::vector<std::uint8_t>, std::string>
    ControlMessage::serialize() const
    {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(3U * field_width_bytes +
                      (value_ ? field_width_bytes : 0U));

        append_field(bytes, static_cast<std::uint16_t>(operation_));
        append_field(bytes, static_cast<std::uint16_t>(object_));
        append_field(bytes, static_cast<std::uint16_t>(property_));

        if (value_)
        {
            append_field(bytes, *value_);
        }

        return bytes;
    }

} // namespace control_channel
