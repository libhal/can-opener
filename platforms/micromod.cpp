// Copyright 2026 Khalil Estell and the libhal contributors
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

// Any SparkFun MicroMod processor board that libhal-micromod supports. The
// `micromod_board` option picks the board.

module can_opener;

import std;

import hal;
import hal.micromod;

namespace resources {
hal::static_ref<hal::output_pin> status_led()
{
  return hal::micromod::led();
}

hal::static_ref<hal::serial> console()
{
  using namespace mp_units::si::unit_symbols;

  static std::array<hal::byte, 2048> receive_buffer{};
  hal::micromod::setup_console(receive_buffer);
  auto const port = hal::micromod::console();
  // 2,000,000 baud keeps up with a 1 Mbit/s bus carrying 8-byte frames back
  // to back
  port->configure({ .baud_rate = 2 * MHz });
  return port;
}

hal::static_ref<hal::can_transceiver> can_transceiver()
{
  static std::array<hal::can_message, 128> receive_buffer{};
  return hal::micromod::can_transceiver(receive_buffer);
}

hal::static_ref<hal::can_bus_manager> can_bus_manager()
{
  return hal::micromod::can_bus_manager();
}
}  // namespace resources

void initialize_platform()
{
  hal::micromod::initialize_platform();
}

void reset()
{
  hal::micromod::reset();
}
