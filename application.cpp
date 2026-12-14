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

module can_opener;

import std;

import hal;
import hal.expander;

namespace {
/**
 * @brief Send `p_to` each message `p_from` received since `p_read`
 *
 * @param p_from - the transceiver to read
 * @param p_to - the transceiver to send on
 * @param p_read - how many of `p_from`'s messages have been read. Moved past
 * the ones read now.
 * @return true - if there were any
 */
bool forward(hal::can_transceiver& p_from,
             hal::can_transceiver& p_to,
             hal::usize& p_read)
{
  auto const buffer = p_from.receive_buffer();
  auto const count = p_from.receive_count();
  // Unsigned, so it is right across the count's wrap. Skip the messages
  // overwritten before they could be read.
  if ((count - p_read) > buffer.size()) {
    p_read = count - buffer.size();
  }

  bool const any = (p_read != count);
  for (; p_read != count; p_read++) {
    try {
      p_to.send(buffer[p_read]);
    } catch (hal::timed_out const&) {
      // No node acknowledged it. Drop it, as a CAN controller gives up on a
      // message it can't send.
    } catch (hal::operation_not_permitted const&) {
      // Bus-off. Drop it until the host closes and opens the channel, which
      // rejoins the bus.
    }
  }
  return any;
}
}  // namespace

/// Copy messages between the host and the CAN bus, both ways
void application()
{
  using namespace std::chrono_literals;

  auto status_led = resources::status_led();
  auto bus = resources::can_transceiver();

  static std::array<hal::can_message, 32> from_host{};
  // TODO(#10): Pass the firmware's version, which `V` returns
  // TODO(#9), TODO(#11): `N` (serial number) and `Z` (timestamps) are
  // answered with a bell
  hal::expander::slcan::host host(
    resources::console(), from_host, resources::can_bus_manager());

  auto host_read = host.receive_count();
  auto bus_read = bus->receive_count();
  while (true) {
    bool const to_bus = forward(host, *bus, host_read);
    bool const to_host = forward(*bus, host, bus_read);
    // Lit for the millisecond after messages pass through
    status_led->level(to_bus or to_host);
    hal::sleep_for(1ms);
  }
}
