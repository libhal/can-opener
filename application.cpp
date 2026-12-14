// Copyright 2024 - 2026 Khalil Estell and the libhal contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// The Lawicel serial CAN (slcan) protocol, as the CANUSB adapter speaks it:
// https://www.canusb.com/files/canusb_manual.pdf

module can_opener;

import std;

import hal;
import hal.util;
import hal.expander;

namespace {
/// Collects the bytes a serial port receives into lines ended by '\r'
class line_reader
{
public:
  explicit line_reader(hal::static_ref<hal::serial> p_serial)
    : m_serial(p_serial)
    , m_read_count(p_serial->receive_count())
  {
  }

  /**
   * @brief Read the next whole line
   *
   * @return the line, without its '\r', valid until the next call. A line
   * that didn't fit in the buffer, or lost bytes because the serial port's
   * receive buffer overran, comes back empty. Nothing if no whole line has
   * arrived yet.
   */
  std::optional<std::string_view> next()
  {
    auto const buffer = m_serial->receive_buffer();
    auto const count = m_serial->receive_count();

    // Unsigned, so it is right across the count's wrap
    if ((count - m_read_count) > buffer.size()) {
      // The port wrote over bytes that hadn't been read. The line in
      // progress lost some of them.
      m_read_count = count - buffer.size();
      m_size = 0;
      m_dropping = true;
    }

    while (m_read_count != count) {
      auto const character = static_cast<char>(buffer[m_read_count]);
      m_read_count++;

      if (character == '\r') {
        auto const size = m_dropping ? 0 : m_size;
        m_size = 0;
        m_dropping = false;
        return std::string_view(m_line.data(), size);
      }

      if (m_size == m_line.size()) {
        m_dropping = true;
      } else {
        m_line[m_size] = character;
        m_size++;
      }
    }
    return std::nullopt;
  }

private:
  hal::static_ref<hal::serial> m_serial;
  /// Fits the longest command, a frame, without its '\r'
  std::array<char, hal::expander::slcan::max_frame_size> m_line{};
  hal::usize m_size = 0;
  hal::usize m_read_count;
  /// Set while reading a line that has already lost characters
  bool m_dropping = false;
};

/// Reads a whole string of hexadecimal digits, either case
std::optional<hal::u32> hex_number(std::string_view p_digits)
{
  hal::u32 value = 0;
  auto const* const end = p_digits.data() + p_digits.size();
  auto const result = std::from_chars(p_digits.data(), end, value, 16);
  if (result.ec != std::errc{} or result.ptr != end) {
    return std::nullopt;
  }
  return value;
}

/// Runs slcan commands on a CAN bus and reports the messages it receives
class slcan_device
{
public:
  slcan_device(hal::static_ref<hal::serial> p_console,
               hal::static_ref<hal::can_transceiver> p_transceiver,
               hal::static_ref<hal::can_bus_manager> p_bus_manager)
    : m_console(p_console)
    , m_transceiver(p_transceiver)
    , m_bus_manager(p_bus_manager)
    , m_receive_count(p_transceiver->receive_count())
  {
  }

  /**
   * @brief Run one command and reply to it
   *
   * Replies with '\r' when the command succeeds, after any text the command
   * returns, and with a bell when it fails or isn't supported.
   *
   * @param p_command - the command, without its '\r'
   */
  void handle(std::string_view p_command)
  {
    using namespace std::string_view_literals;
    hal::write(*m_console, run(p_command) ? "\r"sv : "\a"sv);
  }

  /// Print each message received since the last call, while the channel is
  /// open and the message passes the acceptance filter
  void report_received()
  {
    auto const buffer = m_transceiver->receive_buffer();
    auto const count = m_transceiver->receive_count();
    // Unsigned, so it is right across the count's wrap
    auto const received = count - m_receive_count;
    // Skip the messages that were overwritten before they could be read
    auto const first = count - std::min<hal::usize>(received, buffer.size());
    m_receive_count = count;

    if (not m_open) {
      return;
    }

    for (auto index = first; index != count; index++) {
      auto const& message = buffer[index];
      if (m_filter.matches(message)) {
        hal::write(*m_console,
                   { hal::expander::slcan::encode(message).span() });
      }
    }
  }

private:
  /// @return true - if the command succeeded
  bool run(std::string_view p_command)
  {
    using namespace std::string_view_literals;

    // A lone '\r' does nothing and succeeds. Hosts send a few to clear any
    // partial command.
    if (p_command.empty()) {
      return true;
    }

    // TODO(#9): Add command 'N': serial number support.
    // TODO(#10): Finish command 'V': for version number. Figure out how to add
    //            versions into the build.
    // TODO(#11): Add command 'Z': timestamp control
    auto const arguments = p_command.substr(1);
    switch (p_command[0]) {
      case 'V':
        hal::write(*m_console, "V0000"sv);
        return true;
      // Commands for a closed channel
      case 'S':
        return not m_open and set_baud_rate(arguments);
      case 's':
        return not m_open and set_bit_timing(arguments);
      case 'M':
        return not m_open and set_acceptance(m_filter.id, arguments);
      case 'm':
        return not m_open and set_acceptance(m_filter.mask, arguments);
      case 'O':
        return not m_open and open();
      // Commands for an open channel
      case 'C':
        return m_open and close();
      case 'F':
        return m_open and status_flags();
      case 't':
      case 'T':
      case 'r':
      case 'R':
        return m_open and transmit(p_command);
      default:
        return false;
    }
  }

  /// `Sn`: set one of the standard baud rates
  bool set_baud_rate(std::string_view p_arguments)
  {
    constexpr std::array<hal::u32, 9> baud_rates = {
      10'000,  20'000,  50'000,  100'000,   125'000,
      250'000, 500'000, 800'000, 1'000'000,
    };

    if (p_arguments.size() != 1 or p_arguments[0] < '0' or
        p_arguments[0] > '8') {
      return false;
    }
    return apply_baud_rate(baud_rates[p_arguments[0] - '0']);
  }

  /**
   * @brief `sxxyy`: set the baud rate from SJA1000 bit timing registers
   *
   * `xx` is BTR0 and `yy` is BTR1, for an SJA1000 with a 16 MHz clock, as on
   * the CANUSB. The bit rate is:
   *
   *     16 MHz / (2 * (BRP + 1) * (3 + TSEG1 + TSEG2))
   *
   * For example, `s031C` is 125 kHz. The CAN controller picks its own timing
   * for that rate, so the sample point and jump width are not copied.
   */
  bool set_bit_timing(std::string_view p_arguments)
  {
    // TODO(#14): Test this command against a CANUSB host
    constexpr hal::u32 oscillator_hertz = 16'000'000;
    constexpr auto baud_rate_prescaler = hal::bit_mask::from<0, 5>();
    constexpr auto time_segment_1 = hal::bit_mask::from<0, 3>();
    constexpr auto time_segment_2 = hal::bit_mask::from<4, 6>();

    if (p_arguments.size() != 4) {
      return false;
    }
    auto const btr0 = hex_number(p_arguments.substr(0, 2));
    auto const btr1 = hex_number(p_arguments.substr(2, 2));
    if (not btr0 or not btr1) {
      return false;
    }

    auto const prescaler = hal::bit_extract<baud_rate_prescaler>(*btr0) + 1;
    auto const quanta = 3 + hal::bit_extract<time_segment_1>(*btr1) +
                        hal::bit_extract<time_segment_2>(*btr1);
    return apply_baud_rate(oscillator_hertz / ((2 * prescaler) * quanta));
  }

  bool apply_baud_rate(hal::u32 p_hertz)
  {
    try {
      m_bus_manager->baud_rate(p_hertz);
    } catch (hal::operation_not_supported const&) {
      // The CAN controller can't make this rate
      return false;
    } catch (hal::timed_out const&) {
      // The bus never went idle for the controller to stop and change it
      return false;
    }
    return true;
  }

  /**
   * @brief `Mxxxxxxxx` and `mxxxxxxxx`: set the acceptance ID or mask
   *
   * Messages are reported only when `(id & mask) == (code & mask)`. A mask of
   * 0, the default, reports every message. Unlike the SJA1000's mask, a set
   * bit means "must match". The filter compares IDs only, so it applies to
   * standard and extended messages alike.
   */
  bool set_acceptance(hal::u32& p_field, std::string_view p_arguments)
  {
    auto const value = hex_number(p_arguments);
    if (not value) {
      return false;
    }
    p_field = *value;
    return true;
  }

  /// `O`: open the channel, joining the bus if it was bus-off
  bool open()
  {
    try {
      m_bus_manager->bus_on();
    } catch (hal::timed_out const&) {
      return false;
    }
    // Report only the messages that arrive from now on
    m_receive_count = m_transceiver->receive_count();
    m_open = true;
    return true;
  }

  /// `C`: close the channel
  bool close()
  {
    m_open = false;
    return true;
  }

  /// `F`: print the status flags
  bool status_flags()
  {
    hal::u8 status = 0;

    // Bit 0: the receive buffer is full of messages not yet reported
    auto const unreported = m_transceiver->receive_count() - m_receive_count;
    if (unreported >= m_transceiver->receive_buffer().size()) {
      status |= 1U << 0U;
    }
    // Bit 1 (transmit FIFO full) stays clear: send() waits for a free mailbox
    // instead of queueing.

    // TODO(#4): Bit 2 Error warning (EI), see SJA1000
    // TODO(#5): Bit 3 Data Overrun (DOI), see SJA1000
    // TODO(#6): Bit 5 Error Passive (EPI), see SJA1000
    // TODO(#7): Bit 6 Arbitration Lost (ALI), see SJA1000
    // TODO(#8): Bit 7 Bus Error (BEI), see SJA1000

    // Written by hand: printf would add about 6 kB of formatting code
    constexpr std::string_view hex_digits = "0123456789ABCDEF";
    std::array const text{ 'F',
                           hex_digits[status >> 4U],
                           hex_digits[status & 0xFU] };
    hal::write(*m_console, std::string_view(text.data(), text.size()));
    return true;
  }

  /// `tiiildd...`, `Tiiiiiiiildd...`, `riiil` and `Riiiiiiiil`: send a frame
  bool transmit(std::string_view p_frame)
  {
    auto const message = hal::expander::slcan::decode(hal::as_bytes(p_frame));
    if (not message) {
      return false;
    }
    try {
      m_transceiver->send(*message);
    } catch (hal::timed_out const&) {
      // No other node acknowledged the messages waiting to go out
      return false;
    } catch (hal::operation_not_permitted const&) {
      // Bus-off. Closing and opening the channel rejoins the bus.
      return false;
    }
    return true;
  }

  hal::static_ref<hal::serial> m_console;
  hal::static_ref<hal::can_transceiver> m_transceiver;
  hal::static_ref<hal::can_bus_manager> m_bus_manager;
  hal::can_receive_filter m_filter{};
  hal::usize m_receive_count;
  bool m_open = false;
};
}  // namespace

void application()
{
  using namespace std::chrono_literals;

  auto status_led = resources::status_led();
  auto console = resources::console();

  line_reader reader(console);
  slcan_device device(
    console, resources::can_transceiver(), resources::can_bus_manager());

  while (true) {
    for (auto command = reader.next(); command.has_value();
         command = reader.next()) {
      status_led->level(true);
      device.handle(*command);
    }
    device.report_received();
    status_led->level(false);
    hal::sleep_for(1ms);
  }
}
