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

#include <libexcept/allocator.hpp>

import std;
import can_opener;
import can_opener.version;
import hal;
import hal.arm_mcu;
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
int main()
{
  using namespace std::chrono_literals;

  // A failure the firmware can't handle resets the device, so that the host
  // can reconnect to it. Set first, so that a failure while initializing the
  // platform resets too.
  std::set_terminate([]() noexcept {
    hal::cortex_m::reset();
    while (true) {
      // Wait for the reset to take effect.
    }
  });
  initialize_platform();

  auto status_led = resources::status_led();
  auto bus = resources::can_transceiver();

  static std::array<hal::can_message, 128> from_host{};
  // TODO(libhal/libhal-expander#64): `N` (serial number) is answered with a
  // bell
  // TODO(libhal/libhal-expander#65): `Z` (timestamps) is answered with a bell
  hal::expander::slcan::host host(resources::console(),
                                  from_host,
                                  resources::can_bus_manager(),
                                  100 * mp_units::si::unit_symbols::kHz,
                                  slcan_version);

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

// The firmware has no heap. Nothing calls these but code that should not be
// linked; they terminate to make that visible.
void* operator new(std::size_t)
{
  std::terminate();
}

void* operator new[](std::size_t)
{
  std::terminate();
}

void* operator new(std::size_t, std::align_val_t)
{
  std::terminate();
}

void operator delete(void*) noexcept
{
}

void operator delete[](void*) noexcept
{
}

void operator delete(void*, std::size_t) noexcept
{
}

void operator delete[](void*, std::size_t) noexcept
{
}

void operator delete[](void*, std::align_val_t) noexcept
{
}

void operator delete(void*, std::align_val_t) noexcept
{
}

// libexcept gets the memory for each thrown exception from this overload.
// There is no heap, so exceptions live in two static slots: one for the
// exception in flight, one for an exception thrown while it is alive. 64 bytes
// holds libexcept's header and any hal::exception.
namespace {
struct exception_slot
{
  alignas(std::max_align_t) std::array<std::byte, 64> bytes;
};
std::array<exception_slot, 2> exception_slots{};
std::uint32_t exception_slots_used = 0;
}  // namespace

void* operator new(std::size_t p_size, std::align_val_t, except::allocation_tag)
{
  auto const free_slot = std::countr_one(exception_slots_used);
  if (p_size > sizeof(exception_slot) or
      free_slot >= static_cast<int>(exception_slots.size())) {
    std::terminate();
  }
  exception_slots_used |= 1U << free_slot;
  return exception_slots[free_slot].bytes.data();
}

void operator delete(void* p_pointer,
                     std::size_t,
                     std::align_val_t,
                     except::allocation_tag)
{
  auto const slot =
    static_cast<exception_slot*>(p_pointer) - exception_slots.data();
  exception_slots_used &= ~(1U << slot);
}
