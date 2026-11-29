#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace control_channel
{
    // Operation field of a control message
    enum class Operation : std::uint16_t
    {
        read = 1,
        write = 2,
    };

    enum class Object : std::uint16_t
    {
        sine = 1,
        triangle = 2,
        square = 3,
    };

    enum class Property : std::uint16_t
    {
        enabled = 14,
        amplitude = 170,
        frequency = 255,
        min_duration = 42,
        max_duration = 43,
    };

    // A message type for controlling server behavior
    //
    // Every field is 16 bits wide, unsigned and encoded in network byte order
    // (Big-Endian). The first field is always the operation.
    //
    //   read:  operation, object, property
    //   write: operation, object, property, value
    //
    // Instances are created through the nested Builder so that an invalid
    // message (missing fields, or a value on a read, etc.) cannot be built.
    class ControlMessage
    {
    public:
        class Builder
        {
        public:
            // select operation manually
            Builder &operation(Operation operation);
            // select read operation
            Builder &read();
            // select write operation
            Builder &write();
            // select object to read/write
            Builder &object(Object object);
            // select property to read/write
            Builder &property(Property property);
            // set value to write.
            // Allowed only if the `operation` is `write`
            Builder &value(std::uint16_t value);

            // Validates the accumulated fields and creates the message.
            [[nodiscard]] std::expected<ControlMessage, std::string> build() const;

            // Convenience: build() followed by serialize().
            [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
            serialize() const;

        private:
            std::optional<Operation> operation_;
            std::optional<Object> object_;
            std::optional<Property> property_;
            std::optional<std::uint16_t> value_;
        };

        [[nodiscard]] static Builder builder();

        [[nodiscard]] Operation operation() const;
        [[nodiscard]] Object object() const;
        [[nodiscard]] Property property() const;
        [[nodiscard]] std::optional<std::uint16_t> value() const;

        // Serializes the message to big endian bytes.
        [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string>
        serialize() const;

    private:
        ControlMessage(Operation operation,
                       Object object,
                       Property property,
                       std::optional<std::uint16_t> value);

        Operation operation_;
        Object object_;
        Property property_;
        std::optional<std::uint16_t> value_;
    };

} // namespace control_channel
